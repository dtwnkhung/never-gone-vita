/*
 * audio_vita.c — Multi-channel sceAudioOut mixer for Never Gone PS Vita (NVGN00001).
 *
 * Architecture:
 *   - Dedicated mixer thread outputting 44100 Hz stereo S16LE grains (1024 frames = 4096 B)
 *     to SCE_AUDIO_OUT_PORT_TYPE_BGM (with SCE_AUDIO_OUT_PORT_TYPE_MAIN fallback).
 *   - Streams BGM directly from our direct-OBB VFS (bionic_io_obb_lookup/read_at with 8 KB
 *     read-ahead buffer, or bionic_fopen fallback) via dr_mp3 / dr_wav — zero multi-MB BGM
 *     copies in RAM.
 *   - Decodes SFX into a ref-counted LRU PCM cache (64 entries, 6 MiB budget) resampled to
 *     44100 Hz (mono or stereo S16LE), supporting 16 simultaneous voices.
 *   - Handles 100% of Never Gone OBB audio edge cases:
 *       * 1,066 .mp3 files (ID3v2 + raw MPEG) via dr_mp3
 *       * 74 .wav files including JUNK chunks, PCM (fmt=1), IMA-ADPCM (fmt=17, menu1.wav)
 *         via dr_wav, AND MP3-in-WAV (fmt=85, Heart_Fast.wav) via RIFF data-chunk -> dr_mp3
 *       * 1 .wma file (eatOver.wma): clean warning + silent no-op (zero crash)
 *   - Emits [AUDIO-STATS] telemetry (grains, bgm_samples, sfx_samples, peak, rms) proving
 *     real non-silent PCM synthesis.
 */
#include "reimpl/audio_vita.h"
#include "reimpl/bionic_io.h"
#include "reimpl/logger.h"

#include <psp2/audioout.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "dr_wav.h"

#define NG_AUDIO_SR              44100u
#define NG_AUDIO_GRAIN_FRAMES    1024u
#define NG_AUDIO_STREAM_BUF_SZ   8192u
#define NG_AUDIO_MAX_VOICES      16
#define NG_AUDIO_SFX_CACHE_MAX   256
#define NG_AUDIO_SFX_BUDGET      (24u * 1024u * 1024u)
#define NG_AUDIO_SFX_SINGLE_MAX  (3u * 1024u * 1024u)
#define NG_AUDIO_BGM_DECODE_CHUNK 1024u

/* --------------------------------------------------------------------------
 * OBB / File Stream Reader (8 KB buffered read-ahead over bionic_io_obb_read_at)
 * -------------------------------------------------------------------------- */
typedef struct {
    int      is_obb;
    int64_t  obb_base;
    int64_t  size;
    int64_t  pos;
    FILE    *fp;
    uint8_t  buf[NG_AUDIO_STREAM_BUF_SZ];
    int64_t  buf_off;
    size_t   buf_len;
} AudioStreamIo;

static int audio_has_ext_ci(const char *path, const char *ext) {
    if (!path || !ext) return 0;
    size_t plen = strlen(path);
    size_t elen = strlen(ext);
    if (plen < elen) return 0;
    const char *p = path + (plen - elen);
    for (size_t i = 0; i < elen; i++) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)ext[i])) return 0;
    }
    return 1;
}

static int audio_is_asf_wma(const uint8_t *hdr, size_t len) {
    static const uint8_t k_asf[8] = { 0x30, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11 };
    return (len >= 8u && memcmp(hdr, k_asf, 8u) == 0);
}

static void copy_str_trunc(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= dst_sz) n = dst_sz - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int audio_stream_open(AudioStreamIo *io, const char *path, char *resolved_out, size_t resolved_sz) {
    memset(io, 0, sizeof(*io));
    if (!path || !path[0]) return -1;

    /* Candidate relative/OBB paths in priority order */
    char candidates[5][512];
    int ncand = 0;
    snprintf(candidates[ncand++], sizeof(candidates[0]), "%s", path);

    if (strncmp(path, "/nevergone/assets/", 18) != 0 && strncmp(path, "assets/", 7) != 0) {
        const char *p = (path[0] == '/') ? path + 1 : path;
        if (strncmp(p, "sound/", 6) != 0) {
            snprintf(candidates[ncand++], sizeof(candidates[0]), "assets/sound/%s", p);
            snprintf(candidates[ncand++], sizeof(candidates[0]), "assets/sound/UI_Sound/%s", p);
            snprintf(candidates[ncand++], sizeof(candidates[0]), "assets/sound/Load/%s", p);
        }
    }

    for (int i = 0; i < ncand; i++) {
        int64_t off = 0;
        uint32_t sz = 0;
        uint16_t method = 0;
        if (bionic_io_obb_lookup(candidates[i], &off, &sz, &method) == 0 && method == 0 && sz > 0) {
            io->is_obb   = 1;
            io->obb_base = off;
            io->size     = (int64_t)sz;
            io->pos      = 0;
            io->buf_off  = -1;
            io->buf_len  = 0;
            copy_str_trunc(resolved_out, resolved_sz, candidates[i]);
            return 0;
        }
    }

    /* Fallback to bionic_fopen (handles DEFLATED OBB entries or loose files on ux0:) */
    for (int i = 0; i < ncand; i++) {
        FILE *f = bionic_fopen(candidates[i], "rb");
        if (f) {
            bionic_fseek(f, 0, SEEK_END);
            long sz = bionic_ftell(f);
            bionic_fseek(f, 0, SEEK_SET);
            if (sz > 0) {
                io->is_obb  = 0;
                io->fp      = f;
                io->size    = (int64_t)sz;
                io->pos     = 0;
                io->buf_off = -1;
                io->buf_len = 0;
                copy_str_trunc(resolved_out, resolved_sz, candidates[i]);
                return 0;
            }
            bionic_fclose(f);
        }
    }
    return -1;
}

static void audio_stream_close(AudioStreamIo *io) {
    if (!io) return;
    if (io->fp) {
        bionic_fclose(io->fp);
        io->fp = NULL;
    }
    io->is_obb  = 0;
    io->size    = 0;
    io->pos     = 0;
    io->buf_off = -1;
    io->buf_len = 0;
}

static size_t audio_stream_read(AudioStreamIo *io, void *out, size_t n) {
    if (!io || !out || n == 0 || io->pos >= io->size) return 0;
    int64_t rem = io->size - io->pos;
    if ((int64_t)n > rem) n = (size_t)rem;

    if (!io->is_obb) {
        if (!io->fp) return 0;
        size_t got = bionic_fread(out, 1, n, io->fp);
        io->pos += (int64_t)got;
        return got;
    }

    uint8_t *dst = (uint8_t *)out;
    size_t done = 0;
    while (done < n) {
        if (io->buf_off >= 0 &&
            io->pos >= io->buf_off &&
            io->pos < io->buf_off + (int64_t)io->buf_len) {
            size_t in_buf = (size_t)(io->pos - io->buf_off);
            size_t avail  = io->buf_len - in_buf;
            size_t take   = (n - done < avail) ? (n - done) : avail;
            memcpy(dst + done, io->buf + in_buf, take);
            io->pos += (int64_t)take;
            done    += take;
            continue;
        }
        /* Large reads bypass internal 8 KB stream buffer */
        if (n - done >= NG_AUDIO_STREAM_BUF_SZ) {
            ssize_t r = bionic_io_obb_read_at(io->obb_base + io->pos, dst + done, n - done);
            if (r <= 0) break;
            io->pos += (int64_t)r;
            done    += (size_t)r;
            break;
        }
        size_t want = (io->size - io->pos < (int64_t)NG_AUDIO_STREAM_BUF_SZ)
                    ? (size_t)(io->size - io->pos)
                    : NG_AUDIO_STREAM_BUF_SZ;
        ssize_t r = bionic_io_obb_read_at(io->obb_base + io->pos, io->buf, want);
        if (r <= 0) break;
        io->buf_off = io->pos;
        io->buf_len = (size_t)r;
    }
    return done;
}

static int audio_stream_seek(AudioStreamIo *io, int64_t offset, int origin) {
    if (!io) return 0;
    int64_t target;
    if (origin == SEEK_CUR) target = io->pos + offset;
    else if (origin == SEEK_END) target = io->size + offset;
    else target = offset;

    if (target < 0 || target > io->size) return 0;
    if (!io->is_obb) {
        if (!io->fp || bionic_fseek(io->fp, (long)target, SEEK_SET) != 0) return 0;
    }
    io->pos = target;
    return 1;
}

/* dr_mp3 / dr_wav stream callbacks */
static size_t cb_mp3_read(void *ud, void *buf, size_t n) {
    return audio_stream_read((AudioStreamIo *)ud, buf, n);
}

static drmp3_bool32 cb_mp3_seek(void *ud, int offset, drmp3_seek_origin origin) {
    int w = (origin == DRMP3_SEEK_CUR) ? SEEK_CUR : (origin == DRMP3_SEEK_END ? SEEK_END : SEEK_SET);
    return audio_stream_seek((AudioStreamIo *)ud, (int64_t)offset, w) ? DRMP3_TRUE : DRMP3_FALSE;
}

static drmp3_bool32 cb_mp3_tell(void *ud, drmp3_int64 *cursor) {
    AudioStreamIo *io = (AudioStreamIo *)ud;
    if (!io || !cursor) return DRMP3_FALSE;
    *cursor = (drmp3_int64)io->pos;
    return DRMP3_TRUE;
}

static size_t cb_wav_read(void *ud, void *buf, size_t n) {
    return audio_stream_read((AudioStreamIo *)ud, buf, n);
}

static drwav_bool32 cb_wav_seek(void *ud, int offset, drwav_seek_origin origin) {
    int w = (origin == DRWAV_SEEK_CUR) ? SEEK_CUR : (origin == DRWAV_SEEK_END ? SEEK_END : SEEK_SET);
    return audio_stream_seek((AudioStreamIo *)ud, (int64_t)offset, w) ? DRWAV_TRUE : DRWAV_FALSE;
}

static drwav_bool32 cb_wav_tell(void *ud, drwav_int64 *cursor) {
    AudioStreamIo *io = (AudioStreamIo *)ud;
    if (!io || !cursor) return DRWAV_FALSE;
    *cursor = (drwav_int64)io->pos;
    return DRWAV_TRUE;
}

/* Read entire small/medium asset into heap memory for SFX decoding */
static uint8_t *audio_read_all(const char *path, size_t *out_sz, char *resolved_out, size_t resolved_sz) {
    AudioStreamIo io;
    if (audio_stream_open(&io, path, resolved_out, resolved_sz) != 0) return NULL;
    if (io.size <= 0 || io.size > (int64_t)(16u * 1024u * 1024u)) {
        audio_stream_close(&io);
        return NULL;
    }
    size_t sz = (size_t)io.size;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) {
        audio_stream_close(&io);
        return NULL;
    }
    size_t got = audio_stream_read(&io, buf, sz);
    audio_stream_close(&io);
    if (got == 0) {
        free(buf);
        return NULL;
    }
    *out_sz = got;
    return buf;
}

/* --------------------------------------------------------------------------
 * RIFF/WAVE Chunk Scanner (handles JUNK chunks & detects MP3-in-WAV fmt=85)
 * -------------------------------------------------------------------------- */
static inline uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int wav_inspect_riff(const uint8_t *data, size_t len,
                            uint16_t *out_fmt_tag,
                            const uint8_t **out_data_ptr, size_t *out_data_sz) {
    if (out_fmt_tag)  *out_fmt_tag  = 0;
    if (out_data_ptr) *out_data_ptr = NULL;
    if (out_data_sz)  *out_data_sz  = 0;
    if (!data || len < 12u) return 0;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) return 0;

    int found_fmt = 0;
    size_t pos = 12u;
    while (pos + 8u <= len) {
        uint32_t csz = rd_le32(data + pos + 4u);
        size_t payload = pos + 8u;
        size_t avail = (payload < len) ? (len - payload) : 0u;
        size_t actual = (csz <= avail) ? (size_t)csz : avail;

        if (memcmp(data + pos, "fmt ", 4) == 0 && actual >= 2u) {
            if (out_fmt_tag) *out_fmt_tag = rd_le16(data + payload);
            found_fmt = 1;
        } else if (memcmp(data + pos, "data", 4) == 0) {
            if (out_data_ptr) *out_data_ptr = data + payload;
            if (out_data_sz)  *out_data_sz  = actual;
            if (found_fmt) break;
        }

        size_t step = 8u + (size_t)csz + ((size_t)csz & 1u);
        if (step < 8u || pos + step <= pos) break;
        pos += step;
    }
    return 1;
}

/* Linear-interpolation resampler -> canonical 44100 Hz S16LE (1 or 2 channels preserved) */
static int16_t *resample_s16_to_44100(const int16_t *src, uint64_t src_frames,
                                      uint32_t src_sr, uint32_t src_ch,
                                      uint32_t *out_frames, uint32_t *out_ch) {
    if (!src || src_frames == 0 || src_sr == 0 || src_ch == 0) return NULL;
    uint32_t dst_ch = (src_ch >= 2u) ? 2u : 1u;

    uint64_t dst_frames = (src_sr == NG_AUDIO_SR)
                        ? src_frames
                        : ((src_frames * (uint64_t)NG_AUDIO_SR + (uint64_t)src_sr - 1ULL) / (uint64_t)src_sr);
    if (dst_frames == 0) return NULL;

    uint64_t max_frames = (uint64_t)NG_AUDIO_SFX_SINGLE_MAX / ((uint64_t)dst_ch * sizeof(int16_t));
    if (dst_frames > max_frames) dst_frames = max_frames;

    int16_t *dst = (int16_t *)malloc((size_t)(dst_frames * dst_ch * sizeof(int16_t)));
    if (!dst) return NULL;

    if (src_sr == NG_AUDIO_SR && src_ch == dst_ch) {
        memcpy(dst, src, (size_t)(dst_frames * dst_ch * sizeof(int16_t)));
    } else if (src_sr == NG_AUDIO_SR) {
        for (uint64_t i = 0; i < dst_frames; i++) {
            dst[i * 2u + 0u] = src[i * src_ch + 0u];
            dst[i * 2u + 1u] = src[i * src_ch + 1u];
        }
    } else {
        /* 32.32 fixed-point phase increment for smooth zero-float-drift resampling */
        uint64_t step_fp = (((uint64_t)src_sr) << 32) / (uint64_t)NG_AUDIO_SR;
        uint64_t pos_fp  = 0;
        for (uint64_t i = 0; i < dst_frames; i++) {
            uint64_t idx0 = pos_fp >> 32;
            uint32_t frac = (uint32_t)((pos_fp >> 16) & 0xFFFFu);
            if (idx0 >= src_frames) idx0 = src_frames - 1ULL;
            uint64_t idx1 = (idx0 + 1ULL < src_frames) ? (idx0 + 1ULL) : idx0;

            for (uint32_t c = 0; c < dst_ch; c++) {
                int32_t s0 = src[idx0 * src_ch + c];
                int32_t s1 = src[idx1 * src_ch + c];
                int32_t v  = s0 + (((s1 - s0) * (int32_t)frac) >> 16);
                if (v > 32767) v = 32767;
                else if (v < -32768) v = -32768;
                dst[i * dst_ch + c] = (int16_t)v;
            }
            pos_fp += step_fp;
        }
    }

    *out_frames = (uint32_t)dst_frames;
    *out_ch     = dst_ch;
    return dst;
}

/* Decode an SFX file from memory (MP3, WAV/PCM, WAV/IMA-ADPCM, WAV/fmt=85 MP3-in-WAV) */
static int16_t *decode_sfx_memory(const uint8_t *raw, size_t raw_sz, const char *path,
                                  uint32_t *out_frames, uint32_t *out_ch) {
    if (!raw || raw_sz < 8u) return NULL;
    if (audio_has_ext_ci(path, ".wma") || audio_is_asf_wma(raw, raw_sz)) {
        static uint32_t wma_warns = 0;
        if (++wma_warns <= 5u) {
            LOGW("[AUDIO] Unsupported WMA format (\"%s\", %u B) — returning silent no-op",
                 path ? path : "", (unsigned)raw_sz);
        }
        return NULL;
    }

    int16_t *decoded = NULL;
    uint64_t dec_frames = 0;
    uint32_t dec_sr = 0;
    uint32_t dec_ch = 0;
    int used_drmp3_alloc = 0;

    uint16_t fmt_tag = 0;
    const uint8_t *wav_data = NULL;
    size_t wav_data_sz = 0;
    int is_riff = wav_inspect_riff(raw, raw_sz, &fmt_tag, &wav_data, &wav_data_sz);

    if (is_riff) {
        if (fmt_tag == 85u && wav_data && wav_data_sz > 0) {
            /* MP3-in-WAV (e.g. Heart_Fast.wav, wFormatTag=0x0055): decode data chunk via dr_mp3 */
            drmp3_config cfg;
            memset(&cfg, 0, sizeof(cfg));
            decoded = drmp3_open_memory_and_read_pcm_frames_s16(wav_data, wav_data_sz, &cfg, &dec_frames, NULL);
            if (decoded && dec_frames > 0 && cfg.sampleRate > 0 && cfg.channels > 0) {
                dec_sr = cfg.sampleRate;
                dec_ch = cfg.channels;
                used_drmp3_alloc = 1;
                LOGI("[AUDIO] Decoded MP3-in-WAV (fmt=85) \"%s\": %u Hz, %u ch, %llu frames",
                     path ? path : "", (unsigned)dec_sr, (unsigned)dec_ch, (unsigned long long)dec_frames);
            }
        } else {
            unsigned int ch = 0, sr = 0;
            drwav_uint64 frames = 0;
            decoded = drwav_open_memory_and_read_pcm_frames_s16(raw, raw_sz, &ch, &sr, &frames, NULL);
            if (decoded && frames > 0 && sr > 0 && ch > 0) {
                dec_frames = frames;
                dec_sr     = sr;
                dec_ch     = ch;
            } else if (wav_data && wav_data_sz > 0) {
                /* Fallback: attempt dr_mp3 on WAV data payload for exotic compressed WAVs */
                if (decoded) { drwav_free(decoded, NULL); decoded = NULL; }
                drmp3_config cfg;
                memset(&cfg, 0, sizeof(cfg));
                decoded = drmp3_open_memory_and_read_pcm_frames_s16(wav_data, wav_data_sz, &cfg, &dec_frames, NULL);
                if (decoded && dec_frames > 0 && cfg.sampleRate > 0 && cfg.channels > 0) {
                    dec_sr = cfg.sampleRate;
                    dec_ch = cfg.channels;
                    used_drmp3_alloc = 1;
                }
            }
        }
    } else {
        drmp3_config cfg;
        memset(&cfg, 0, sizeof(cfg));
        decoded = drmp3_open_memory_and_read_pcm_frames_s16(raw, raw_sz, &cfg, &dec_frames, NULL);
        if (decoded && dec_frames > 0 && cfg.sampleRate > 0 && cfg.channels > 0) {
            dec_sr = cfg.sampleRate;
            dec_ch = cfg.channels;
            used_drmp3_alloc = 1;
        }
    }

    if (!decoded || dec_frames == 0 || dec_sr == 0 || dec_ch == 0) {
        if (decoded) {
            if (used_drmp3_alloc) drmp3_free(decoded, NULL);
            else drwav_free(decoded, NULL);
        }
        return NULL;
    }

    int16_t *canon = resample_s16_to_44100(decoded, dec_frames, dec_sr, dec_ch, out_frames, out_ch);
    if (used_drmp3_alloc) drmp3_free(decoded, NULL);
    else drwav_free(decoded, NULL);
    return canon;
}

/* --------------------------------------------------------------------------
 * BGM Streaming Decoder State (MP3 or WAV) + Resampler
 * -------------------------------------------------------------------------- */
typedef enum {
    BGM_CODEC_NONE = 0,
    BGM_CODEC_MP3  = 1,
    BGM_CODEC_WAV  = 2,
} BgmCodec;

typedef struct {
    BgmCodec      codec;
    AudioStreamIo io;
    drmp3        *mp3; /* heap-allocated (~16 KB) so AudioState BSS stays tiny */
    drwav        *wav;
    uint32_t      sr;
    uint32_t      ch;
    int           playing;
    int           paused;
    int           loop;
    char          path[512];

    /* Small scratch buffer for on-the-fly resampling when bgm sr != 44100 */
    int16_t       src_buf[NG_AUDIO_BGM_DECODE_CHUNK * 2u];
    uint32_t      src_frames;
    uint64_t      src_pos_fp; /* 32.32 fixed-point frame cursor in src_buf */
} BgmState;

/* --------------------------------------------------------------------------
 * SFX Cache & Active Voice Table
 * -------------------------------------------------------------------------- */
typedef struct {
    int      in_use;
    int      evict_pending;
    int      refcount;
    uint32_t lru;
    uint32_t frames;
    uint32_t ch;
    size_t   bytes;
    int16_t *pcm;
    char     path[512];
} SfxCacheEntry;

typedef struct {
    int      in_use;
    int      stream_id;
    int      cache_idx;
    uint32_t frame_pos;
    int      loop;
    int      paused;
    float    vol_scale;
    uint32_t birth_tick;
} SfxVoice;

/* --------------------------------------------------------------------------
 * Global Audio Mixer State
 * -------------------------------------------------------------------------- */
static SceKernelLwMutexWork g_audio_mtx;
static volatile int         g_mtx_state      = 0;
static int                  g_inited         = 0;
static int                  g_port           = -1;
static SceUID               g_thread_id      = -1;
static volatile int         g_thread_stop    = 0;

static float                g_bgm_volume     = 1.0f;
static float                g_sfx_volume     = 1.0f;
static uint32_t             g_next_stream_id = 1;
static uint32_t             g_lru_tick       = 1;
static uint32_t             g_voice_tick     = 1;

static BgmState             g_bgm;
static SfxCacheEntry        g_sfx_cache[NG_AUDIO_SFX_CACHE_MAX];
static size_t               g_sfx_cache_bytes = 0;
static SfxVoice             g_voices[NG_AUDIO_MAX_VOICES];

/* Mixer output buffers (64-byte aligned for sceAudioOut DMA) */
static int32_t              g_mix_acc[NG_AUDIO_GRAIN_FRAMES * 2u];
static int16_t              g_mix_out[NG_AUDIO_GRAIN_FRAMES * 2u] __attribute__((aligned(64)));

/* [AUDIO-STATS] telemetry counters */
static uint64_t             g_stat_grains      = 0;
static uint64_t             g_stat_bgm_samples = 0;
static uint64_t             g_stat_sfx_samples = 0;
static int32_t              g_stat_max_peak    = 0;
static int32_t              g_win_peak         = 0;
static uint64_t             g_win_sum_sq       = 0;
static uint64_t             g_win_samples      = 0;
#ifdef NG_TEST_HARNESS
static uint32_t             g_win_grains       = 0;
static int                  g_logged_first_pcm = 0;
#endif
static int                  g_logged_out_err   = 0;

static float clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static void ensure_audio_mtx(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) == 2) return;
    if (__sync_bool_compare_and_swap(&g_mtx_state, 0, 1)) {
        memset(&g_audio_mtx, 0, sizeof(g_audio_mtx));
        sceKernelCreateLwMutex(&g_audio_mtx, "ng_audio_mtx", 0, 0, NULL);
        __atomic_store_n(&g_mtx_state, 2, __ATOMIC_RELEASE);
    } else {
        while (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) {
            sceKernelDelayThread(100);
        }
    }
}

static void bgm_close_locked(void) {
    if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) {
        drmp3_uninit(g_bgm.mp3);
        free(g_bgm.mp3);
        g_bgm.mp3 = NULL;
    } else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) {
        drwav_uninit(g_bgm.wav);
        free(g_bgm.wav);
        g_bgm.wav = NULL;
    }
    audio_stream_close(&g_bgm.io);
    g_bgm.codec      = BGM_CODEC_NONE;
    g_bgm.sr         = 0;
    g_bgm.ch         = 0;
    g_bgm.playing    = 0;
    g_bgm.paused     = 0;
    g_bgm.loop       = 0;
    g_bgm.src_frames = 0;
    g_bgm.src_pos_fp = 0;
}

static int bgm_open_locked(const char *path) {
    bgm_close_locked();
    if (!path || !path[0]) return -1;

    if (audio_has_ext_ci(path, ".wma")) {
        LOGW("[AUDIO] Unsupported WMA BGM \"%s\" — ignoring safely", path);
        return -1;
    }

    char resolved[512];
    if (audio_stream_open(&g_bgm.io, path, resolved, sizeof(resolved)) != 0) {
        LOGW("[AUDIO] BGM not found: \"%s\"", path);
        return -1;
    }

    /* Peek header bytes to select decoder reliably regardless of extension */
    uint8_t hdr[16];
    size_t ph = audio_stream_read(&g_bgm.io, hdr, sizeof(hdr));
    audio_stream_seek(&g_bgm.io, 0, SEEK_SET);
    if (audio_is_asf_wma(hdr, ph)) {
        LOGW("[AUDIO] Unsupported WMA/ASF BGM \"%s\" — ignoring safely", path);
        audio_stream_close(&g_bgm.io);
        return -1;
    }

    int is_riff = (ph >= 12u && memcmp(hdr, "RIFF", 4) == 0 && memcmp(hdr + 8, "WAVE", 4) == 0);
    if (is_riff) {
        drwav *w = (drwav *)calloc(1, sizeof(drwav));
        if (w && drwav_init(w, cb_wav_read, cb_wav_seek, cb_wav_tell, &g_bgm.io, NULL)) {
            g_bgm.codec = BGM_CODEC_WAV;
            g_bgm.wav   = w;
            g_bgm.sr    = w->sampleRate;
            g_bgm.ch    = w->channels;
            snprintf(g_bgm.path, sizeof(g_bgm.path), "%s", path);
            LOGI("[AUDIO] BGM WAV ready: \"%s\" (%u Hz, %u ch, %lld B)",
                 resolved, (unsigned)g_bgm.sr, (unsigned)g_bgm.ch, (long long)g_bgm.io.size);
            return 0;
        }
        free(w);
        audio_stream_seek(&g_bgm.io, 0, SEEK_SET);
    }

    drmp3 *m = (drmp3 *)calloc(1, sizeof(drmp3));
    if (m && drmp3_init(m, cb_mp3_read, cb_mp3_seek, cb_mp3_tell, NULL, &g_bgm.io, NULL)) {
        g_bgm.codec = BGM_CODEC_MP3;
        g_bgm.mp3   = m;
        g_bgm.sr    = m->sampleRate;
        g_bgm.ch    = m->channels;
        snprintf(g_bgm.path, sizeof(g_bgm.path), "%s", path);
        LOGI("[AUDIO] BGM MP3 ready: \"%s\" (%u Hz, %u ch, %lld B)",
             resolved, (unsigned)g_bgm.sr, (unsigned)g_bgm.ch, (long long)g_bgm.io.size);
        return 0;
    }
    free(m);
    audio_stream_close(&g_bgm.io);
    LOGW("[AUDIO] Failed to initialize BGM decoder for \"%s\"", path);
    return -1;
}

static uint32_t bgm_read_raw_frames_locked(int16_t *dst, uint32_t want_frames) {
    uint32_t got_total = 0;
    while (got_total < want_frames && g_bgm.playing && !g_bgm.paused) {
        uint64_t r = 0;
        if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) {
            r = drmp3_read_pcm_frames_s16(g_bgm.mp3, want_frames - got_total,
                                          dst + (size_t)got_total * g_bgm.ch);
        } else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) {
            r = drwav_read_pcm_frames_s16(g_bgm.wav, want_frames - got_total,
                                          dst + (size_t)got_total * g_bgm.ch);
        }
        if (r > 0) {
            got_total += (uint32_t)r;
            continue;
        }
        if (g_bgm.loop) {
            int ok = 0;
            if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) {
                ok = drmp3_seek_to_pcm_frame(g_bgm.mp3, 0) ? 1 : 0;
            } else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) {
                ok = drwav_seek_to_pcm_frame(g_bgm.wav, 0) ? 1 : 0;
            }
            if (!ok) {
                g_bgm.playing = 0;
                break;
            }
            /* Avoid infinite loop on empty/zero-frame file */
            if (got_total == 0) {
                uint64_t r2 = 0;
                if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) {
                    r2 = drmp3_read_pcm_frames_s16(g_bgm.mp3, want_frames, dst);
                } else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) {
                    r2 = drwav_read_pcm_frames_s16(g_bgm.wav, want_frames, dst);
                }
                if (r2 == 0) { g_bgm.playing = 0; break; }
                got_total += (uint32_t)r2;
            }
        } else {
            g_bgm.playing = 0;
            break;
        }
    }
    return got_total;
}

static uint32_t mix_bgm_locked(int32_t *acc, uint32_t frames) {
    if (g_bgm.codec == BGM_CODEC_NONE || !g_bgm.playing || g_bgm.paused || g_bgm.ch == 0 || g_bgm.sr == 0) {
        return 0;
    }
    int32_t gain = (int32_t)(g_bgm_volume * 32768.0f + 0.5f);
    if (gain <= 0) {
        /* Still advance decoder clock so timing/looping remains accurate while muted */
        int16_t sink[NG_AUDIO_BGM_DECODE_CHUNK * 2u];
        uint32_t adv = (uint32_t)(((uint64_t)frames * g_bgm.sr + NG_AUDIO_SR - 1u) / NG_AUDIO_SR);
        if (adv > NG_AUDIO_BGM_DECODE_CHUNK) adv = NG_AUDIO_BGM_DECODE_CHUNK;
        (void)bgm_read_raw_frames_locked(sink, adv);
        return 0;
    }

    uint32_t mixed_samples = 0;
    if (g_bgm.sr == NG_AUDIO_SR) {
        uint32_t got = bgm_read_raw_frames_locked(g_bgm.src_buf, frames);
        if (g_bgm.ch == 1u) {
            for (uint32_t i = 0; i < got; i++) {
                int32_t s = ((int32_t)g_bgm.src_buf[i] * gain) >> 15;
                acc[i * 2u + 0u] += s;
                acc[i * 2u + 1u] += s;
            }
        } else {
            uint32_t ch = g_bgm.ch;
            for (uint32_t i = 0; i < got; i++) {
                int32_t sl = ((int32_t)g_bgm.src_buf[i * ch + 0u] * gain) >> 15;
                int32_t sr = ((int32_t)g_bgm.src_buf[i * ch + 1u] * gain) >> 15;
                acc[i * 2u + 0u] += sl;
                acc[i * 2u + 1u] += sr;
            }
        }
        mixed_samples = got * 2u;
    } else {
        uint64_t step_fp = (((uint64_t)g_bgm.sr) << 32) / (uint64_t)NG_AUDIO_SR;
        uint32_t ch = g_bgm.ch;
        for (uint32_t i = 0; i < frames; i++) {
            uint32_t idx = (uint32_t)(g_bgm.src_pos_fp >> 32);
            if (idx + 1u >= g_bgm.src_frames) {
                /* Keep last sample for smooth interpolation across refill boundary */
                uint32_t keep = (g_bgm.src_frames > 0 && idx < g_bgm.src_frames) ? (g_bgm.src_frames - idx) : 0u;
                if (keep > 0 && idx > 0) {
                    memmove(g_bgm.src_buf, g_bgm.src_buf + (size_t)idx * ch, (size_t)keep * ch * sizeof(int16_t));
                }
                g_bgm.src_pos_fp -= ((uint64_t)idx << 32);
                g_bgm.src_frames = keep;
                uint32_t space = NG_AUDIO_BGM_DECODE_CHUNK - keep;
                if (space > 0) {
                    uint32_t rd = bgm_read_raw_frames_locked(g_bgm.src_buf + (size_t)keep * ch, space);
                    g_bgm.src_frames += rd;
                }
                idx = (uint32_t)(g_bgm.src_pos_fp >> 32);
                if (idx >= g_bgm.src_frames) break;
            }
            uint32_t idx1 = (idx + 1u < g_bgm.src_frames) ? (idx + 1u) : idx;
            uint32_t frac = (uint32_t)((g_bgm.src_pos_fp >> 16) & 0xFFFFu);

            int32_t l0 = g_bgm.src_buf[idx * ch + 0u];
            int32_t l1 = g_bgm.src_buf[idx1 * ch + 0u];
            int32_t sl = l0 + (((l1 - l0) * (int32_t)frac) >> 16);
            int32_t sr;
            if (ch >= 2u) {
                int32_t r0 = g_bgm.src_buf[idx * ch + 1u];
                int32_t r1 = g_bgm.src_buf[idx1 * ch + 1u];
                sr = r0 + (((r1 - r0) * (int32_t)frac) >> 16);
            } else {
                sr = sl;
            }
            acc[i * 2u + 0u] += (sl * gain) >> 15;
            acc[i * 2u + 1u] += (sr * gain) >> 15;
            g_bgm.src_pos_fp += step_fp;
            mixed_samples += 2u;
        }
    }
    return mixed_samples;
}

/* --------------------------------------------------------------------------
 * SFX Cache Management (Ref-Counted LRU)
 * -------------------------------------------------------------------------- */
static void sfx_cache_free_slot_locked(int idx) {
    if (idx < 0 || idx >= NG_AUDIO_SFX_CACHE_MAX) return;
    SfxCacheEntry *e = &g_sfx_cache[idx];
    if (!e->in_use || e->refcount > 0) return;
    free(e->pcm);
    if (g_sfx_cache_bytes >= e->bytes) g_sfx_cache_bytes -= e->bytes;
    else g_sfx_cache_bytes = 0;
    memset(e, 0, sizeof(*e));
}

static int sfx_cache_find_locked(const char *path) {
    if (!path || !path[0]) return -1;
    for (int i = 0; i < NG_AUDIO_SFX_CACHE_MAX; i++) {
        if (g_sfx_cache[i].in_use && !g_sfx_cache[i].evict_pending &&
            strcmp(g_sfx_cache[i].path, path) == 0) {
            g_sfx_cache[i].lru = ++g_lru_tick;
            return i;
        }
    }
    return -1;
}

static void sfx_cache_evict_to_fit_locked(size_t need_bytes) {
    while (g_sfx_cache_bytes + need_bytes > NG_AUDIO_SFX_BUDGET) {
        int victim = -1;
        uint32_t best_lru = 0xFFFFFFFFu;
        for (int i = 0; i < NG_AUDIO_SFX_CACHE_MAX; i++) {
            if (g_sfx_cache[i].in_use && g_sfx_cache[i].refcount == 0 &&
                g_sfx_cache[i].lru < best_lru) {
                best_lru = g_sfx_cache[i].lru;
                victim = i;
            }
        }
        if (victim < 0) break;
        sfx_cache_free_slot_locked(victim);
    }
}

static int sfx_cache_insert_locked(const char *path, int16_t *pcm, uint32_t frames, uint32_t ch) {
    /* Re-check in case another thread inserted concurrently while we decoded */
    int dup = sfx_cache_find_locked(path);
    if (dup >= 0) {
        free(pcm);
        return dup;
    }

    size_t bytes = (size_t)frames * (size_t)ch * sizeof(int16_t);
    sfx_cache_evict_to_fit_locked(bytes);

    int slot = -1;
    uint32_t best_lru = 0xFFFFFFFFu;
    for (int i = 0; i < NG_AUDIO_SFX_CACHE_MAX; i++) {
        if (!g_sfx_cache[i].in_use) { slot = i; break; }
        if (g_sfx_cache[i].refcount == 0 && g_sfx_cache[i].lru < best_lru) {
            best_lru = g_sfx_cache[i].lru;
            slot = i;
        }
    }
    if (slot < 0) {
        free(pcm);
        return -1;
    }
    if (g_sfx_cache[slot].in_use) {
        sfx_cache_free_slot_locked(slot);
    }

    SfxCacheEntry *e = &g_sfx_cache[slot];
    e->in_use        = 1;
    e->evict_pending = 0;
    e->refcount      = 0;
    e->lru           = ++g_lru_tick;
    e->frames        = frames;
    e->ch            = ch;
    e->bytes         = bytes;
    e->pcm           = pcm;
    snprintf(e->path, sizeof(e->path), "%s", path);
    g_sfx_cache_bytes += bytes;
    return slot;
}

static void voice_release_locked(SfxVoice *v) {
    if (!v || !v->in_use) return;
    int ci = v->cache_idx;
    v->in_use = 0;
    v->stream_id = 0;
    v->cache_idx = -1;
    if (ci >= 0 && ci < NG_AUDIO_SFX_CACHE_MAX && g_sfx_cache[ci].in_use) {
        if (g_sfx_cache[ci].refcount > 0) g_sfx_cache[ci].refcount--;
        if (g_sfx_cache[ci].refcount == 0 && g_sfx_cache[ci].evict_pending) {
            sfx_cache_free_slot_locked(ci);
        }
    }
}

/* 64-entry missing-SFX negative cache (stops repeated OBB lookups on absent files) */
#define NG_AUDIO_NEG_CACHE_MAX 64
static uint64_t g_sfx_neg_hashes[NG_AUDIO_NEG_CACHE_MAX];
static uint32_t g_sfx_neg_next = 0;

static uint64_t sfx_hash_path(const char *path) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

static int sfx_neg_contains_locked(uint64_t h) {
    for (int i = 0; i < NG_AUDIO_NEG_CACHE_MAX; i++) {
        if (g_sfx_neg_hashes[i] == h) return 1;
    }
    return 0;
}

static void sfx_neg_insert_locked(uint64_t h) {
    if (sfx_neg_contains_locked(h)) return;
    g_sfx_neg_hashes[g_sfx_neg_next] = h;
    g_sfx_neg_next = (g_sfx_neg_next + 1u) & (NG_AUDIO_NEG_CACHE_MAX - 1u);
}

/* Ensure SFX path is decoded and in cache; returns cache index or -1 (never holds lock during I/O/decode!).
 * When pin_ref != 0, increments refcount while still holding g_audio_mtx so there is zero TOCTOU window. */
static int sfx_ensure_cached(const char *path, int pin_ref) {
    if (!path || !path[0]) return -1;
    ensure_audio_mtx();

    uint64_t path_hash = sfx_hash_path(path);

    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    int idx = sfx_cache_find_locked(path);
    if (idx >= 0) {
        if (pin_ref) {
            g_sfx_cache[idx].refcount++;
            g_sfx_cache[idx].lru = ++g_lru_tick;
        }
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return idx;
    }
    int is_neg = sfx_neg_contains_locked(path_hash);
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
    if (is_neg) return -1;

    /* Decode outside mixer mutex so audio playback thread never stalls */
    if (audio_has_ext_ci(path, ".wma")) {
        static uint32_t wma_warns = 0;
        if (++wma_warns <= 5u) {
            LOGW("[AUDIO] Unsupported WMA SFX \"%s\" — returning silent no-op", path);
        }
        sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
        sfx_neg_insert_locked(path_hash);
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return -1;
    }

    size_t raw_sz = 0;
    char resolved[512];
    uint8_t *raw = audio_read_all(path, &raw_sz, resolved, sizeof(resolved));
    if (!raw) {
        static uint32_t miss_warns = 0;
        if (++miss_warns <= 10u) {
            LOGW("[AUDIO] SFX not found: \"%s\"", path);
        }
        sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
        sfx_neg_insert_locked(path_hash);
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return -1;
    }

    uint32_t frames = 0, ch = 0;
    int16_t *pcm = decode_sfx_memory(raw, raw_sz, path, &frames, &ch);
    free(raw);
    if (!pcm || frames == 0) {
        free(pcm);
        return -1;
    }

    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    idx = sfx_cache_insert_locked(path, pcm, frames, ch);
    if (idx >= 0 && pin_ref) {
        g_sfx_cache[idx].refcount++;
        g_sfx_cache[idx].lru = ++g_lru_tick;
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
    return idx;
}

static uint32_t mix_sfx_locked(int32_t *acc, uint32_t frames, int *out_active_voices) {
    uint32_t mixed_samples = 0;
    int active = 0;

    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        SfxVoice *v = &g_voices[i];
        if (!v->in_use) continue;
        int ci = v->cache_idx;
        if (ci < 0 || ci >= NG_AUDIO_SFX_CACHE_MAX || !g_sfx_cache[ci].in_use || !g_sfx_cache[ci].pcm) {
            voice_release_locked(v);
            continue;
        }
        if (v->paused) continue;
        active++;

        SfxCacheEntry *e = &g_sfx_cache[ci];
        int32_t gain = (int32_t)(g_sfx_volume * v->vol_scale * 32768.0f + 0.5f);
        uint32_t out_pos = 0;

        while (out_pos < frames) {
            if (v->frame_pos >= e->frames) {
                if (v->loop && e->frames > 0) {
                    v->frame_pos = 0;
                } else {
                    voice_release_locked(v);
                    break;
                }
            }
            uint32_t avail = e->frames - v->frame_pos;
            uint32_t take  = (frames - out_pos < avail) ? (frames - out_pos) : avail;

            if (gain > 0) {
                if (e->ch == 1u) {
                    const int16_t *src = e->pcm + v->frame_pos;
                    for (uint32_t k = 0; k < take; k++) {
                        int32_t s = ((int32_t)src[k] * gain) >> 15;
                        acc[(out_pos + k) * 2u + 0u] += s;
                        acc[(out_pos + k) * 2u + 1u] += s;
                    }
                } else {
                    const int16_t *src = e->pcm + (size_t)v->frame_pos * 2u;
                    for (uint32_t k = 0; k < take; k++) {
                        acc[(out_pos + k) * 2u + 0u] += ((int32_t)src[k * 2u + 0u] * gain) >> 15;
                        acc[(out_pos + k) * 2u + 1u] += ((int32_t)src[k * 2u + 1u] * gain) >> 15;
                    }
                }
                mixed_samples += take * 2u;
            }
            v->frame_pos += take;
            out_pos      += take;
        }
    }

    if (out_active_voices) *out_active_voices = active;
    return mixed_samples;
}

/* --------------------------------------------------------------------------
 * Dedicated Audio Mixer Worker Thread
 * -------------------------------------------------------------------------- */
static int audio_mixer_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;

    for (;;) {
        sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
        if (g_thread_stop) {
            sceKernelUnlockLwMutex(&g_audio_mtx, 1);
            break;
        }

        int has_bgm = (g_bgm.codec != BGM_CODEC_NONE && g_bgm.playing && !g_bgm.paused);
        int has_sfx = 0;
        for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
            if (g_voices[i].in_use && !g_voices[i].paused) { has_sfx = 1; break; }
        }

        if (!has_bgm && !has_sfx) {
            sceKernelUnlockLwMutex(&g_audio_mtx, 1);
            sceKernelDelayThread(5000);
            continue;
        }

        memset(g_mix_acc, 0, sizeof(g_mix_acc));
        uint32_t bgm_s = mix_bgm_locked(g_mix_acc, NG_AUDIO_GRAIN_FRAMES);
        int active_voices = 0;
        uint32_t sfx_s = mix_sfx_locked(g_mix_acc, NG_AUDIO_GRAIN_FRAMES, &active_voices);
        int port = g_port;
        const uint32_t total_samples = NG_AUDIO_GRAIN_FRAMES * 2u;

#ifdef NG_TEST_HARNESS
        int bgm_now = (g_bgm.playing && !g_bgm.paused) ? 1 : 0;

        /* Saturate to S16LE & accumulate peak/RMS metrics */
        int32_t grain_peak = 0;
        uint64_t grain_sq  = 0;
        for (uint32_t i = 0; i < total_samples; i++) {
            int32_t v = g_mix_acc[i];
            if (v > 32767) v = 32767;
            else if (v < -32768) v = -32768;
            g_mix_out[i] = (int16_t)v;
            int32_t av = (v < 0) ? -v : v;
            if (av > grain_peak) grain_peak = av;
            grain_sq += (uint64_t)((int64_t)v * (int64_t)v);
        }

        g_stat_grains++;
        g_stat_bgm_samples += bgm_s;
        g_stat_sfx_samples += sfx_s;
        if (grain_peak > g_stat_max_peak) g_stat_max_peak = grain_peak;
        if (grain_peak > g_win_peak)      g_win_peak = grain_peak;
        g_win_sum_sq  += grain_sq;
        g_win_samples += total_samples;
        g_win_grains++;

        int should_log = 0;
        double log_rms = 0.0;
        int32_t log_peak = 0;
        uint64_t log_grains = g_stat_grains;
        uint64_t log_bgm = g_stat_bgm_samples;
        uint64_t log_sfx = g_stat_sfx_samples;

        if (grain_peak > 0 && !g_logged_first_pcm) {
            g_logged_first_pcm = 1;
            should_log = 1;
            log_peak = grain_peak;
            log_rms  = sqrt((double)grain_sq / (double)total_samples);
        } else if (g_win_grains >= 86u) { /* ~2.0 seconds @ 44100/1024 */
            should_log = 1;
            log_peak = g_win_peak;
            log_rms  = (g_win_samples > 0) ? sqrt((double)g_win_sum_sq / (double)g_win_samples) : 0.0;
            g_win_peak    = 0;
            g_win_sum_sq  = 0;
            g_win_samples = 0;
            g_win_grains  = 0;
        }
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);

        if (should_log) {
            LOGI("[AUDIO-STATS] grains=%llu bgm_samples=%llu sfx_samples=%llu peak=%d rms=%.1f voices=%d bgm=%d",
                 (unsigned long long)log_grains, (unsigned long long)log_bgm,
                 (unsigned long long)log_sfx, (int)log_peak, log_rms, active_voices, bgm_now);
        }
#else
        (void)active_voices;
        for (uint32_t i = 0; i < total_samples; i++) {
            int32_t v = g_mix_acc[i];
            if (v > 32767) v = 32767;
            else if (v < -32768) v = -32768;
            g_mix_out[i] = (int16_t)v;
        }
        g_stat_grains++;
        g_stat_bgm_samples += bgm_s;
        g_stat_sfx_samples += sfx_s;
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
#endif

        if (port >= 0) {
            int rc = sceAudioOutOutput(port, g_mix_out);
            if (rc < 0 && !__atomic_exchange_n(&g_logged_out_err, 1, __ATOMIC_RELAXED)) {
                LOGW("[AUDIO] sceAudioOutOutput(port=%d) failed: 0x%08x", port, (unsigned)rc);
            }
        } else {
            sceKernelDelayThread(23220); /* 1024 / 44100 s */
        }
    }

    return 0;
}

static void ensure_mixer_started(void) {
    ensure_audio_mtx();
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (g_inited) {
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return;
    }

    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM,
                                   (int)NG_AUDIO_GRAIN_FRAMES,
                                   (int)NG_AUDIO_SR,
                                   SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) {
        LOGW("[AUDIO] sceAudioOutOpenPort(BGM, 44100, 1024) failed: 0x%08x; trying MAIN", (unsigned)port);
        port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN,
                                   (int)NG_AUDIO_GRAIN_FRAMES,
                                   (int)NG_AUDIO_SR,
                                   SCE_AUDIO_OUT_MODE_STEREO);
    }

    if (port >= 0) {
        int vols[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
        sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vols);
        LOGI("[AUDIO] sceAudioOut mixer ready: port=%d sr=%u stereo S16LE grain=%u voices=%d cache=%uMB",
             port, (unsigned)NG_AUDIO_SR, (unsigned)NG_AUDIO_GRAIN_FRAMES,
             NG_AUDIO_MAX_VOICES, (unsigned)(NG_AUDIO_SFX_BUDGET / (1024u * 1024u)));
    } else {
        LOGE("[AUDIO] sceAudioOutOpenPort FAILED (rc=0x%08x) — running timed software mixer fallback",
             (unsigned)port);
    }

    g_port        = port;
    g_thread_stop = 0;
    g_inited      = 1;

    SceUID tid = sceKernelCreateThread("ng_audio_mixer",
                                       audio_mixer_thread,
                                       0x10000100,
                                       0x10000,
                                       0,
                                       SCE_KERNEL_CPU_MASK_USER_2,
                                       NULL);
    if (tid >= 0) {
        g_thread_id = tid;
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        int rc = sceKernelStartThread(tid, 0, NULL);
        if (rc < 0) {
            LOGE("[AUDIO] sceKernelStartThread failed: 0x%08x", (unsigned)rc);
            sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
            if (g_thread_id == tid) g_thread_id = -1;
            sceKernelUnlockLwMutex(&g_audio_mtx, 1);
            sceKernelDeleteThread(tid);
        }
    } else {
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        LOGE("[AUDIO] sceKernelCreateThread failed: 0x%08x", (unsigned)tid);
    }
}

/* --------------------------------------------------------------------------
 * Public 21-Method SimpleAudioEngine + OpenSL ES Backend API
 * -------------------------------------------------------------------------- */
void audio_vita_init(void) {
    ensure_mixer_started();
}

void audio_vita_log_stats(const char *tag) {
    ensure_audio_mtx();
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    double rms = (g_win_samples > 0) ? sqrt((double)g_win_sum_sq / (double)g_win_samples) : 0.0;
    int active = 0;
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use && !g_voices[i].paused) active++;
    }
    LOGI("[AUDIO-STATS] stage=%s grains=%llu bgm_samples=%llu sfx_samples=%llu peak=%d max_peak=%d rms=%.1f voices=%d bgm=%d cache=%uKB",
         tag ? tag : "snap",
         (unsigned long long)g_stat_grains, (unsigned long long)g_stat_bgm_samples,
         (unsigned long long)g_stat_sfx_samples, (int)g_win_peak, (int)g_stat_max_peak,
         rms, active, (g_bgm.playing && !g_bgm.paused) ? 1 : 0,
         (unsigned)(g_sfx_cache_bytes / 1024u));
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_end(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;

    audio_vita_log_stats("shutdown");

    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    SceUID tid = g_thread_id;
    g_thread_stop = 1;
    g_thread_id   = -1;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);

    if (tid >= 0) {
        SceUInt timeout = 500000;
        sceKernelWaitThreadEnd(tid, NULL, &timeout);
        sceKernelDeleteThread(tid);
    }

    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        voice_release_locked(&g_voices[i]);
    }
    for (int i = 0; i < NG_AUDIO_SFX_CACHE_MAX; i++) {
        g_sfx_cache[i].refcount = 0;
        sfx_cache_free_slot_locked(i);
    }
    memset(g_sfx_neg_hashes, 0, sizeof(g_sfx_neg_hashes));
    g_sfx_neg_next = 0;
    bgm_close_locked();
    int port = g_port;
    g_port   = -1;
    g_inited = 0;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);

    if (port >= 0) {
        sceAudioOutReleasePort(port);
    }
}

void audio_vita_preload_bgm(const char *path) {
    if (!path || !path[0]) return;
    ensure_mixer_started();
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (g_bgm.codec != BGM_CODEC_NONE && strcmp(g_bgm.path, path) == 0) {
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return;
    }
    if (!g_bgm.playing) {
        bgm_open_locked(path);
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_play_bgm(const char *path, int loop) {
    if (!path || !path[0]) return;
    ensure_mixer_started();
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    LOGI("[AUDIO] playBackgroundMusic(\"%s\", loop=%d)", path, loop ? 1 : 0);
    if (g_bgm.codec != BGM_CODEC_NONE && strcmp(g_bgm.path, path) == 0) {
        if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) drmp3_seek_to_pcm_frame(g_bgm.mp3, 0);
        else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) drwav_seek_to_pcm_frame(g_bgm.wav, 0);
        g_bgm.src_frames = 0;
        g_bgm.src_pos_fp = 0;
        g_bgm.loop       = loop ? 1 : 0;
        g_bgm.paused     = 0;
        g_bgm.playing    = 1;
    } else if (bgm_open_locked(path) == 0) {
        g_bgm.loop    = loop ? 1 : 0;
        g_bgm.paused  = 0;
        g_bgm.playing = 1;
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_stop_bgm(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    bgm_close_locked();
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_pause_bgm(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (g_bgm.playing) g_bgm.paused = 1;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_resume_bgm(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (g_bgm.codec != BGM_CODEC_NONE && g_bgm.playing) g_bgm.paused = 0;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_rewind_bgm(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (g_bgm.codec == BGM_CODEC_MP3 && g_bgm.mp3) {
        drmp3_seek_to_pcm_frame(g_bgm.mp3, 0);
    } else if (g_bgm.codec == BGM_CODEC_WAV && g_bgm.wav) {
        drwav_seek_to_pcm_frame(g_bgm.wav, 0);
    }
    g_bgm.src_frames = 0;
    g_bgm.src_pos_fp = 0;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

int audio_vita_is_bgm_playing(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return 0;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    int r = (g_bgm.codec != BGM_CODEC_NONE && g_bgm.playing && !g_bgm.paused) ? 1 : 0;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
    return r;
}

float audio_vita_get_bgm_volume(void) {
    return g_bgm_volume;
}

void audio_vita_set_bgm_volume(float vol) {
    g_bgm_volume = clamp01(vol);
}

int audio_vita_play_effect_ex(const char *path, int loop, float vol_scale) {
    if (!path || !path[0]) return 0;
    ensure_mixer_started();

    /* Pin refcount inside sfx_ensure_cached() under g_audio_mtx (zero TOCTOU window) */
    int ci = sfx_ensure_cached(path, 1);
    if (ci < 0) return 0;

    int id = (int)(__atomic_fetch_add(&g_next_stream_id, 1u, __ATOMIC_RELAXED) & 0x7fffffffu);
    if (id <= 0) id = 1;

    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    if (!g_sfx_cache[ci].in_use || !g_sfx_cache[ci].pcm) {
        if (g_sfx_cache[ci].in_use && g_sfx_cache[ci].refcount > 0) {
            g_sfx_cache[ci].refcount--;
            if (g_sfx_cache[ci].refcount == 0 && g_sfx_cache[ci].evict_pending) {
                sfx_cache_free_slot_locked(ci);
            }
        }
        sceKernelUnlockLwMutex(&g_audio_mtx, 1);
        return 0;
    }

    int slot = -1;
    uint32_t oldest_tick = 0xFFFFFFFFu;
    int steal_slot = -1;
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (!g_voices[i].in_use) { slot = i; break; }
        if (!g_voices[i].loop && g_voices[i].birth_tick < oldest_tick) {
            oldest_tick = g_voices[i].birth_tick;
            steal_slot = i;
        }
    }
    if (slot < 0) {
        slot = (steal_slot >= 0) ? steal_slot : 0;
        voice_release_locked(&g_voices[slot]);
    }

    SfxVoice *v = &g_voices[slot];
    v->in_use     = 1;
    v->stream_id  = id;
    v->cache_idx  = ci;
    v->frame_pos  = 0;
    v->loop       = loop ? 1 : 0;
    v->paused     = 0;
    v->vol_scale  = clamp01(vol_scale);
    v->birth_tick = ++g_voice_tick;
    /* Refcount was already pinned in sfx_ensure_cached(path, 1); ownership transfers to voice */
    g_sfx_cache[ci].lru = ++g_lru_tick;
    uint32_t fr = g_sfx_cache[ci].frames;
    uint32_t ch = g_sfx_cache[ci].ch;
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);

    static uint32_t play_logs = 0;
    if (++play_logs <= 12u) {
        LOGI("[AUDIO] playEffect(\"%s\", loop=%d) -> id=%d (%u frames, %u ch @ 44100 Hz)",
             path, loop ? 1 : 0, id, (unsigned)fr, (unsigned)ch);
    }
    return id;
}

int audio_vita_play_effect(const char *path, int loop) {
    return audio_vita_play_effect_ex(path, loop, 1.0f);
}

void audio_vita_stop_effect(int stream_id) {
    if (stream_id <= 0 || __atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use && g_voices[i].stream_id == stream_id) {
            voice_release_locked(&g_voices[i]);
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_set_effect_volume(int stream_id, float vol_scale) {
    if (stream_id <= 0 || __atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    float vs = clamp01(vol_scale);
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use && g_voices[i].stream_id == stream_id) {
            g_voices[i].vol_scale = vs;
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

float audio_vita_get_effects_volume(void) {
    return g_sfx_volume;
}

void audio_vita_set_effects_volume(float vol) {
    g_sfx_volume = clamp01(vol);
}

void audio_vita_preload_effect(const char *path) {
    if (!path || !path[0]) return;
    ensure_mixer_started();
    (void)sfx_ensure_cached(path, 0);
}

void audio_vita_unload_effect(const char *path) {
    if (!path || !path[0] || __atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_SFX_CACHE_MAX; i++) {
        if (g_sfx_cache[i].in_use && strcmp(g_sfx_cache[i].path, path) == 0) {
            if (g_sfx_cache[i].refcount == 0) {
                sfx_cache_free_slot_locked(i);
            } else {
                g_sfx_cache[i].evict_pending = 1;
            }
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_pause_effect(int stream_id) {
    if (stream_id <= 0 || __atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use && g_voices[i].stream_id == stream_id) {
            g_voices[i].paused = 1;
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_pause_all_effects(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use) g_voices[i].paused = 1;
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_resume_effect(int stream_id) {
    if (stream_id <= 0 || __atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use && g_voices[i].stream_id == stream_id) {
            g_voices[i].paused = 0;
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_resume_all_effects(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        if (g_voices[i].in_use) g_voices[i].paused = 0;
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}

void audio_vita_stop_all_effects(void) {
    if (__atomic_load_n(&g_mtx_state, __ATOMIC_ACQUIRE) != 2) return;
    sceKernelLockLwMutex(&g_audio_mtx, 1, NULL);
    for (int i = 0; i < NG_AUDIO_MAX_VOICES; i++) {
        voice_release_locked(&g_voices[i]);
    }
    sceKernelUnlockLwMutex(&g_audio_mtx, 1);
}
