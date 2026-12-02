/*
 * bionic_io.c — Virtual OBB filesystem + POSIX/stdio path remapping for Never Gone PS Vita.
 *
 * Key Never Gone asset contract (analysis/M0_FEASIBILITY.md §2.3):
 *   1. Cocos2dxHelper.getCocos2dxWritablePath() returns "/nevergone" -> getWritablePath() == "/nevergone/".
 *   2. AppDelegate::AddAllSearchPath() registers 60 search paths under "/nevergone/assets/<subdir>".
 *      CCFileUtilsAndroid::isFileExist / getFileData see path[0] == '/' and call fopen("/nevergone/assets/...").
 *   3. bionic_io.c intercepts "/nevergone/assets/<rel>" in O(1) RAM against the in-memory ZIP Central
 *      Directory index of ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb (100% STORED, 4KB-aligned)
 *      and serves reads via a persistent SceUID + 32x64KB (2 MiB) LRU block cache + 256 KB sequential prefetch.
 *   4. All other "/nevergone/<other>" paths (e.g. DMG_01.sData, DMG_01.sData.back) map to ux0:data/nevergone/save/<other>.
 *   5. Raw opens of main.9.com.hippiegame.nevergone.obb (from CCFileUtilsAndroid ZipFile / MiniZip) also
 *      route through the exact same persistent SceUID + 32x64KB LRU cache.
 */
#include "reimpl/bionic_io.h"
#include "reimpl/bionic_errno.h"
#include "reimpl/logger.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_DEFAULT_OBB_PATH DATA_PATH "main.9.com.hippiegame.nevergone.obb"

/* ARM Linux / Bionic open() flag bits */
#define BIONIC_O_WRONLY     00000001
#define BIONIC_O_RDWR       00000002
#define BIONIC_O_CREAT      00000100
#define BIONIC_O_EXCL       00000200
#define BIONIC_O_TRUNC      00001000
#define BIONIC_O_APPEND     00002000
#define BIONIC_O_NONBLOCK   00004000
#define BIONIC_O_DIRECTORY  00200000

#define MAP_FAILED_PTR      ((void *)-1)
#define BIONIC_MAP_FIXED    0x10
#define BIONIC_MAP_ANON     0x20

/* 64 x 64 KB = 4 MiB LRU block cache + 256 KB sequential prefetch */
#define OBB_CACHE_SLOTS     64
#define OBB_BLK_HASH_SIZE   128
#define OBB_BLK_SIZE        (64u * 1024u)
#define OBB_PREFETCH_BLKS   4
#define OBB_DIRECT_THRESH   (256u * 1024u)

/* Open-addressing hash table for 8,644 ZIP entries (32768 slots -> 26% load, 128 KB) */
#define OBB_ENTRY_HASH_SIZE 32768u
#define OBB_ENTRY_HASH_MASK (OBB_ENTRY_HASH_SIZE - 1u)

#define MAX_VIRTUAL_FILES   64
#define MAX_TRACKED_FDS     512
#define VFD_BASE            256

typedef struct {
    uint8_t *data;
    int64_t  off;
    size_t   len;
    uint32_t lru;
    int      valid;
} ObbCacheSlot;

typedef struct {
    uint32_t name_off;   /* offset into g_obb.cd_buf */
    uint16_t name_len;   /* length (trailing '/' stripped for dirs) */
    uint16_t comp_method;
    uint32_t lh_off;
    int64_t  data_off;   /* 0 until lazily resolved from 30-byte LFH (or resolved at mount) */
    uint32_t comp_size;
    uint32_t uncomp_size;
    uint32_t hash;
    uint8_t  is_dir;
} ObbZipEntry;

typedef struct {
    SceKernelLwMutexWork mtx;
    int          mtx_init;
    int          mounted;
    int          has_loose_assets;
    SceUID       fd;
    int64_t      size;
    int64_t      phys_pos;
    SceIoStat    st;
    int          st_valid;
    char         path[512];

    SceUID       slab_uid;
    uint8_t     *slab;
    uint8_t     *prefetch_buf;
    uint32_t     lru_tick;
    int64_t      last_miss_blk;
    int          seq_miss_streak;
    int16_t      blk_hash[OBB_BLK_HASH_SIZE];
    ObbCacheSlot slots[OBB_CACHE_SLOTS];

    /* Persistent in-memory Central Directory (~1.09 MiB) + O(1) lookup table */
    uint8_t     *cd_buf;
    uint32_t     cd_size;
    ObbZipEntry *entries;
    uint32_t     entry_cnt;
    int32_t     *entry_hash; /* OBB_ENTRY_HASH_SIZE slots, -1 = empty */

    uint64_t     cache_hits;
    uint64_t     cache_misses;
    uint64_t     direct_reads;
    uint64_t     bytes_read;
    uint64_t     asset_hits;
    uint64_t     asset_misses;
} ObbState;

typedef struct {
    int      in_use;
    int      is_virtual;
    int      is_obb_slice; /* 1 = OBB raw or asset slice; 0 = regular fd */
    int      flags;
    int64_t  slice_base;   /* byte offset in OBB */
    int64_t  slice_len;    /* virtual file size */
    int64_t  pos;          /* current read offset in [0, slice_len] */
    uint8_t *mem_buf;      /* non-NULL only if DEFLATED fallback was inflated to RAM */
    char     path[512];
} TrackedFd;

typedef struct {
    int in_use;
    int vfd;
    int eof;
    int err;
    int unget_ch;          /* -1 if none */
} VirtualFile;

static ObbState             g_obb = { .fd = -1, .slab_uid = -1 };
static SceKernelLwMutexWork g_fd_mtx;
static int                  g_fd_mtx_init = 0;
static TrackedFd            g_fd_table[MAX_TRACKED_FDS];
static VirtualFile          g_vfiles[MAX_VIRTUAL_FILES];
static volatile int         g_synthetic_done = 0;

static const char *k_cpuinfo =
    "Processor\t: ARMv7 Processor rev 1 (v7l)\n"
    "processor\t: 0\n"
    "BogoMIPS\t: 888.00\n"
    "processor\t: 1\n"
    "BogoMIPS\t: 888.00\n"
    "processor\t: 2\n"
    "BogoMIPS\t: 888.00\n"
    "Features\t: half thumb fastmult vfp edsp neon vfpv3 tls\n"
    "CPU implementer\t: 0x41\n"
    "CPU architecture: 7\n"
    "CPU variant\t: 0x2\n"
    "CPU part\t: 0xc09\n"
    "CPU revision\t: 1\n"
    "Hardware\t: PSVita\n";

static const char *k_meminfo =
    "MemTotal:         450000 kB\n"
    "MemFree:          260000 kB\n"
    "MemAvailable:     260000 kB\n"
    "Buffers:            2048 kB\n"
    "Cached:            16384 kB\n";

static inline uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t fnv1a_bytes(const char *s, size_t len) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    }
    return h ? h : 1u;
}

static void ensure_fd_mtx(void) {
    if (!g_fd_mtx_init) {
        sceKernelCreateLwMutex(&g_fd_mtx, "ng_fd_mtx", 0, 0, NULL);
        g_fd_mtx_init = 1;
    }
}

static void ensure_obb_mtx(void) {
    if (!g_obb.mtx_init) {
        sceKernelCreateLwMutex(&g_obb.mtx, "ng_obb_mtx", 0, 0, NULL);
        g_obb.mtx_init = 1;
    }
}

static void ensure_synthetic_files(void) {
    if (__atomic_load_n(&g_synthetic_done, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&g_synthetic_done, 1, __ATOMIC_RELEASE);

    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);
    sceIoMkdir(DATA_PATH "save", 0777);
    sceIoMkdir(DATA_PATH "shader_cache", 0777);
    sceIoMkdir(DATA_PATH "proc", 0777);
    sceIoMkdir(DATA_PATH "cache", 0777);

    FILE *f = fopen(DATA_PATH "proc/cpuinfo", "wb");
    if (f) { fwrite(k_cpuinfo, 1, strlen(k_cpuinfo), f); fclose(f); }
    f = fopen(DATA_PATH "proc/meminfo", "wb");
    if (f) { fwrite(k_meminfo, 1, strlen(k_meminfo), f); fclose(f); }
    f = fopen(DATA_PATH "proc/urandom", "wb");
    if (f) {
        uint32_t s = 0x4E471090u;
        uint8_t buf[1024];
        for (size_t i = 0; i < sizeof(buf); i++) {
            s = s * 1664525u + 1013904223u;
            buf[i] = (uint8_t)(s >> 24);
        }
        fwrite(buf, 1, sizeof(buf), f);
        fclose(f);
    }
}

/* --------------------------------------------------------------------------
 * Low-level Persistent OBB LRU Block Cache (32 x 64 KB = 2 MiB)
 * -------------------------------------------------------------------------- */
static inline uint32_t blk_hash_idx(int64_t blk_off) {
    uint32_t x = (uint32_t)((uint64_t)blk_off >> 16);
    return (x * 2654435761u) & (OBB_BLK_HASH_SIZE - 1u);
}

static int blk_hash_find_locked(int64_t blk_off) {
    uint32_t h = blk_hash_idx(blk_off);
    for (uint32_t step = 0; step < OBB_BLK_HASH_SIZE; step++) {
        int16_t slot = g_obb.blk_hash[(h + step) & (OBB_BLK_HASH_SIZE - 1u)];
        if (slot == -1) return -1;
        if (slot >= 0 && g_obb.slots[slot].valid && g_obb.slots[slot].off == blk_off) {
            return (int)slot;
        }
    }
    return -1;
}

static void blk_hash_rebuild_locked(void) {
    for (uint32_t i = 0; i < OBB_BLK_HASH_SIZE; i++) g_obb.blk_hash[i] = -1;
    for (int i = 0; i < OBB_CACHE_SLOTS; i++) {
        if (!g_obb.slots[i].valid) continue;
        uint32_t h = blk_hash_idx(g_obb.slots[i].off);
        for (uint32_t step = 0; step < OBB_BLK_HASH_SIZE; step++) {
            uint32_t pos = (h + step) & (OBB_BLK_HASH_SIZE - 1u);
            if (g_obb.blk_hash[pos] < 0) {
                g_obb.blk_hash[pos] = (int16_t)i;
                break;
            }
        }
    }
}

static int obb_phys_read_locked(int64_t off, uint8_t *dst, size_t len) {
    if (g_obb.fd < 0 || off < 0 || off >= g_obb.size) return 0;
    if (off + (int64_t)len > g_obb.size) {
        len = (size_t)(g_obb.size - off);
    }
    if (len == 0) return 0;
    if (g_obb.phys_pos != off) {
        SceOff s = sceIoLseek(g_obb.fd, (SceOff)off, SCE_SEEK_SET);
        if (s < 0) return -1;
        g_obb.phys_pos = (int64_t)s;
    }
    size_t done = 0;
    while (done < len) {
        SceSize chunk = (len - done) > (1024u * 1024u) ? (1024u * 1024u) : (SceSize)(len - done);
        int rd = sceIoRead(g_obb.fd, dst + done, chunk);
        if (rd <= 0) {
            g_obb.phys_pos = -1;
            return (done > 0) ? (int)done : -1;
        }
        done += (size_t)rd;
        g_obb.phys_pos += (int64_t)rd;
    }
    return (int)done;
}

static int obb_alloc_victim_locked(void) {
    int victim = 0;
    uint32_t best_lru = 0xffffffffu;
    for (int i = 0; i < OBB_CACHE_SLOTS; i++) {
        if (!g_obb.slots[i].valid) return i;
        if (g_obb.slots[i].lru < best_lru) {
            best_lru = g_obb.slots[i].lru;
            victim = i;
        }
    }
    return victim;
}

static int obb_load_block_locked(int64_t blk_off) {
    int existing = blk_hash_find_locked(blk_off);
    if (existing >= 0) {
        g_obb.slots[existing].lru = ++g_obb.lru_tick;
        return existing;
    }

    int sequential = (blk_off == g_obb.last_miss_blk + (int64_t)OBB_BLK_SIZE);
    g_obb.last_miss_blk = blk_off;
    g_obb.seq_miss_streak = sequential ? (g_obb.seq_miss_streak + 1) : 0;

    if (g_obb.prefetch_buf && g_obb.seq_miss_streak >= 1 &&
        blk_off + (int64_t)(OBB_PREFETCH_BLKS * OBB_BLK_SIZE) <= g_obb.size) {
        int rd = obb_phys_read_locked(blk_off, g_obb.prefetch_buf, OBB_PREFETCH_BLKS * OBB_BLK_SIZE);
        if (rd > 0) {
            int first_slot = -1;
            size_t pos = 0;
            for (int b = 0; b < OBB_PREFETCH_BLKS && pos < (size_t)rd; b++) {
                int64_t bo = blk_off + (int64_t)b * (int64_t)OBB_BLK_SIZE;
                size_t blen = ((size_t)rd - pos > OBB_BLK_SIZE) ? OBB_BLK_SIZE : ((size_t)rd - pos);
                int slot = blk_hash_find_locked(bo);
                if (slot < 0) {
                    slot = obb_alloc_victim_locked();
                    sceClibMemcpy(g_obb.slots[slot].data, g_obb.prefetch_buf + pos, blen);
                    g_obb.slots[slot].off = bo;
                    g_obb.slots[slot].len = blen;
                    g_obb.slots[slot].valid = 1;
                }
                g_obb.slots[slot].lru = ++g_obb.lru_tick;
                if (b == 0) first_slot = slot;
                pos += blen;
            }
            blk_hash_rebuild_locked();
            return first_slot;
        }
    }

    int victim = obb_alloc_victim_locked();
    int rd = obb_phys_read_locked(blk_off, g_obb.slots[victim].data, OBB_BLK_SIZE);
    if (rd <= 0) return -1;
    g_obb.slots[victim].off = blk_off;
    g_obb.slots[victim].len = (size_t)rd;
    g_obb.slots[victim].valid = 1;
    g_obb.slots[victim].lru = ++g_obb.lru_tick;
    blk_hash_rebuild_locked();
    return victim;
}

static ssize_t obb_read_at_locked(int64_t off, uint8_t *dst, size_t count) {
    if (!g_obb.mounted || g_obb.fd < 0 || off < 0) return -1;
    if (off >= g_obb.size || count == 0) return 0;
    if (off + (int64_t)count > g_obb.size) {
        count = (size_t)(g_obb.size - off);
    }

    /* Large single reads bypass the 64 KB block cache to avoid thrashing */
    if (!g_obb.slab || count >= OBB_DIRECT_THRESH) {
        int rd = obb_phys_read_locked(off, dst, count);
        if (rd > 0) {
            g_obb.direct_reads++;
            g_obb.bytes_read += (uint64_t)rd;
        }
        return (rd < 0) ? -1 : (ssize_t)rd;
    }

    size_t done = 0;
    while (done < count) {
        int64_t cur = off + (int64_t)done;
        int64_t blk_off = cur & ~((int64_t)OBB_BLK_SIZE - 1LL);
        size_t  in_blk  = (size_t)(cur - blk_off);

        int slot = blk_hash_find_locked(blk_off);
        if (slot >= 0) {
            g_obb.cache_hits++;
            g_obb.slots[slot].lru = ++g_obb.lru_tick;
        } else {
            g_obb.cache_misses++;
            slot = obb_load_block_locked(blk_off);
            if (slot < 0) return (done > 0) ? (ssize_t)done : -1;
        }

        if (in_blk >= g_obb.slots[slot].len) break;
        size_t avail = g_obb.slots[slot].len - in_blk;
        size_t take = (count - done < avail) ? (count - done) : avail;
        sceClibMemcpy(dst + done, g_obb.slots[slot].data + in_blk, take);
        done += take;
    }
    g_obb.bytes_read += (uint64_t)done;
    return (ssize_t)done;
}

ssize_t bionic_io_obb_read_at(int64_t off, void *buf, size_t len) {
    if (!buf || len == 0) return 0;
    ensure_obb_mtx();
    sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
    ssize_t r = obb_read_at_locked(off, (uint8_t *)buf, len);
    sceKernelUnlockLwMutex(&g_obb.mtx, 1);
    return r;
}

/* --------------------------------------------------------------------------
 * ZIP Central Directory Parser & O(1) Virtual Asset Lookup
 * -------------------------------------------------------------------------- */
static int obb_parse_cd_locked(void) {
    if (g_obb.fd < 0 || g_obb.size < 22LL) return -1;

    size_t tail_sz = (g_obb.size > 4096LL) ? 4096u : (size_t)g_obb.size;
    uint8_t tail[4096];
    int tr = obb_phys_read_locked(g_obb.size - (int64_t)tail_sz, tail, tail_sz);
    if (tr < 22) return -2;

    int eocd = -1;
    for (int i = tr - 22; i >= 0; i--) {
        if (rd_le32(tail + i) == 0x06054B50u) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        LOGE("[OBB] EOCD not found in %s", g_obb.path);
        return -3;
    }

    uint16_t total_entries = rd_le16(tail + eocd + 10);
    uint32_t cd_size       = rd_le32(tail + eocd + 12);
    uint32_t cd_off        = rd_le32(tail + eocd + 16);

    if (cd_size == 0 || (int64_t)cd_off + (int64_t)cd_size > g_obb.size) {
        LOGE("[OBB] Invalid CD bounds (off=%u sz=%u fsz=%lld)",
             (unsigned)cd_off, (unsigned)cd_size, (long long)g_obb.size);
        return -4;
    }

    uint8_t *cd = (uint8_t *)malloc(cd_size);
    if (!cd) {
        LOGE("[OBB] OOM allocating %u B for Central Directory", (unsigned)cd_size);
        return -5;
    }
    if (obb_phys_read_locked((int64_t)cd_off, cd, cd_size) != (int)cd_size) {
        free(cd);
        LOGE("[OBB] Failed reading Central Directory (%u B)", (unsigned)cd_size);
        return -6;
    }

    /* Count actual entries in CD (handles archives >65535 if ever needed) */
    uint32_t count = 0;
    uint32_t pos = 0;
    while (pos + 46u <= cd_size) {
        if (rd_le32(cd + pos) != 0x02014B50u) break;
        uint16_t nlen = rd_le16(cd + pos + 28);
        uint16_t elen = rd_le16(cd + pos + 30);
        uint16_t clen = rd_le16(cd + pos + 32);
        pos += 46u + nlen + elen + clen;
        count++;
    }

    ObbZipEntry *entries = (ObbZipEntry *)calloc(count ? count : 1u, sizeof(ObbZipEntry));
    int32_t *ht = (int32_t *)malloc(OBB_ENTRY_HASH_SIZE * sizeof(int32_t));
    if (!entries || !ht) {
        free(entries);
        free(ht);
        free(cd);
        LOGE("[OBB] OOM allocating entry table (%u entries)", (unsigned)count);
        return -7;
    }
    for (uint32_t i = 0; i < OBB_ENTRY_HASH_SIZE; i++) ht[i] = -1;

    uint32_t idx = 0;
    uint32_t stored_cnt = 0;
    uint32_t deflated_cnt = 0;
    pos = 0;
    while (pos + 46u <= cd_size && idx < count) {
        if (rd_le32(cd + pos) != 0x02014B50u) break;
        uint16_t method = rd_le16(cd + pos + 10);
        uint32_t csize  = rd_le32(cd + pos + 20);
        uint32_t usize  = rd_le32(cd + pos + 24);
        uint16_t nlen   = rd_le16(cd + pos + 28);
        uint16_t elen   = rd_le16(cd + pos + 30);
        uint16_t clen   = rd_le16(cd + pos + 32);
        uint32_t lhoff  = rd_le32(cd + pos + 42);
        uint32_t name_off = pos + 46u;

        if (name_off + nlen > cd_size) break;

        uint8_t is_dir = 0;
        uint16_t key_len = nlen;
        if (key_len > 0 && cd[name_off + key_len - 1] == '/') {
            is_dir = 1;
            key_len--;
        }

        ObbZipEntry *e = &entries[idx];
        e->name_off    = name_off;
        e->name_len    = key_len;
        e->comp_method = method;
        e->lh_off      = lhoff;
        e->data_off    = 0; /* resolved lazily on first open */
        e->comp_size   = csize;
        e->uncomp_size = usize;
        e->is_dir      = is_dir;
        e->hash        = fnv1a_bytes((const char *)(cd + name_off), key_len);

        if (method == 0) stored_cnt++;
        else deflated_cnt++;

        uint32_t slot = e->hash & OBB_ENTRY_HASH_MASK;
        for (uint32_t step = 0; step < OBB_ENTRY_HASH_SIZE; step++) {
            uint32_t p = (slot + step) & OBB_ENTRY_HASH_MASK;
            if (ht[p] < 0) {
                ht[p] = (int32_t)idx;
                break;
            }
        }

        idx++;
        pos += 46u + nlen + elen + clen;
    }

    g_obb.cd_buf     = cd;
    g_obb.cd_size    = cd_size;
    g_obb.entries    = entries;
    g_obb.entry_cnt  = idx;
    g_obb.entry_hash = ht;

    LOGI("[OBB] Indexed %s: %u entries (eocd=%u, stored=%u, deflated=%u, cd=%u KB, size=%.2f MiB)",
         g_obb.path, (unsigned)idx, (unsigned)total_entries,
         (unsigned)stored_cnt, (unsigned)deflated_cnt,
         (unsigned)(cd_size / 1024u), (double)g_obb.size / (1024.0 * 1024.0));
    return 0;
}

/* Normalize "/nevergone/assets/<rel>" (or "assets/<rel>") into canonical "assets/<clean>" */
static int normalize_obb_asset_key(const char *path, char *out, size_t out_sz) {
    if (!path || !path[0]) return 0;
    const char *rel = NULL;
    if (strncmp(path, "/nevergone/assets/", 18) == 0) {
        rel = path + 18;
    } else if (strcmp(path, "/nevergone/assets") == 0) {
        snprintf(out, out_sz, "assets");
        return 1;
    } else if (strncmp(path, "assets/", 7) == 0) {
        rel = path + 7;
    } else {
        return 0;
    }

    /* Stack-based component normalization (handles //, ./, ../) */
    char segs[32][128];
    int nsegs = 0;
    snprintf(segs[nsegs++], sizeof(segs[0]), "assets");

    const char *p = rel;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        size_t len = (size_t)(p - start);
        if (len == 1 && start[0] == '.') {
            continue;
        }
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (nsegs > 1) nsegs--;
            continue;
        }
        if (nsegs < 32) {
            if (len >= sizeof(segs[0])) len = sizeof(segs[0]) - 1u;
            memcpy(segs[nsegs], start, len);
            segs[nsegs][len] = '\0';
            nsegs++;
        }
    }

    size_t w = 0;
    for (int i = 0; i < nsegs; i++) {
        size_t sl = strlen(segs[i]);
        if (i > 0) {
            if (w + 1 >= out_sz) return 0;
            out[w++] = '/';
        }
        if (w + sl >= out_sz) return 0;
        memcpy(out + w, segs[i], sl);
        w += sl;
    }
    out[w] = '\0';
    return 1;
}

static ObbZipEntry *obb_find_entry_locked(const char *key, size_t key_len) {
    if (!g_obb.mounted || !g_obb.entry_hash || !key || key_len == 0) return NULL;
    uint32_t h = fnv1a_bytes(key, key_len);
    uint32_t slot = h & OBB_ENTRY_HASH_MASK;
    for (uint32_t step = 0; step < OBB_ENTRY_HASH_SIZE; step++) {
        int32_t idx = g_obb.entry_hash[(slot + step) & OBB_ENTRY_HASH_MASK];
        if (idx < 0) return NULL;
        ObbZipEntry *e = &g_obb.entries[idx];
        if (e->hash == h && e->name_len == key_len &&
            memcmp(g_obb.cd_buf + e->name_off, key, key_len) == 0) {
            return e;
        }
    }
    return NULL;
}

static int obb_resolve_data_off_locked(ObbZipEntry *e) {
    if (!e) return -1;
    if (e->is_dir) return 0;
    if (e->data_off > 0) return 0;
    uint8_t lfh[30];
    if (obb_read_at_locked((int64_t)e->lh_off, lfh, 30) != 30) return -1;
    if (rd_le32(lfh) != 0x04034B50u) {
        LOGE("[OBB] Bad LFH magic at 0x%x", (unsigned)e->lh_off);
        return -2;
    }
    uint16_t fn_len = rd_le16(lfh + 26);
    uint16_t ex_len = rd_le16(lfh + 28);
    e->data_off = (int64_t)e->lh_off + 30LL + (int64_t)fn_len + (int64_t)ex_len;
    return 0;
}

int bionic_io_obb_lookup(const char *rel_path, int64_t *out_data_off,
                         uint32_t *out_size, uint16_t *out_method) {
    if (!rel_path || !rel_path[0]) return -1;
    char key[512];
    if (strncmp(rel_path, "/nevergone/assets/", 18) == 0 ||
        strncmp(rel_path, "assets/", 7) == 0) {
        if (!normalize_obb_asset_key(rel_path, key, sizeof(key))) return -1;
    } else {
        char tmp[512];
        snprintf(tmp, sizeof(tmp), "assets/%s", rel_path[0] == '/' ? rel_path + 1 : rel_path);
        if (!normalize_obb_asset_key(tmp, key, sizeof(key))) return -1;
    }

    ensure_obb_mtx();
    sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
    ObbZipEntry *e = obb_find_entry_locked(key, strlen(key));
    if (!e || e->is_dir || obb_resolve_data_off_locked(e) != 0) {
        sceKernelUnlockLwMutex(&g_obb.mtx, 1);
        return -1;
    }
    if (out_data_off) *out_data_off = e->data_off;
    if (out_size)     *out_size     = e->uncomp_size;
    if (out_method)   *out_method   = e->comp_method;
    sceKernelUnlockLwMutex(&g_obb.mtx, 1);
    return 0;
}

int bionic_io_init(const char *obb_path) {
    ensure_synthetic_files();
    ensure_fd_mtx();
    ensure_obb_mtx();

    const char *path = (obb_path && obb_path[0]) ? obb_path : NG_DEFAULT_OBB_PATH;

    sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
    if (g_obb.mounted) {
        sceKernelUnlockLwMutex(&g_obb.mtx, 1);
        return 0;
    }

    /* Check once whether unpacked ux0:data/nevergone/assets exists (fast negative cache if absent) */
    SceIoStat loose_st;
    g_obb.has_loose_assets = (sceIoGetstat(DATA_PATH "assets", &loose_st) >= 0 &&
                              SCE_S_ISDIR(loose_st.st_mode)) ? 1 : 0;

    snprintf(g_obb.path, sizeof(g_obb.path), "%s", path);
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) {
        LOGW("[OBB] Could not open %s (rc=0x%08x); loose_assets=%d",
             path, (unsigned)fd, g_obb.has_loose_assets);
        sceKernelUnlockLwMutex(&g_obb.mtx, 1);
        return -1;
    }

    SceOff fsz = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    g_obb.fd = fd;
    g_obb.size = (int64_t)fsz;
    g_obb.phys_pos = 0;
    g_obb.st_valid = (sceIoGetstat(path, &g_obb.st) >= 0) ? 1 : 0;

    /* Allocate 32 x 64 KB = 2 MiB LRU slab via OS MemBlock (fallback to heap) */
    size_t slab_bytes = (size_t)OBB_CACHE_SLOTS * OBB_BLK_SIZE;
    void *slab_ptr = NULL;
    SceUID uid = sceKernelAllocMemBlock("ng_obb_cache", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                        (SceSize)slab_bytes, NULL);
    if (uid >= 0 && sceKernelGetMemBlockBase(uid, &slab_ptr) >= 0 && slab_ptr) {
        g_obb.slab_uid = uid;
        g_obb.slab = (uint8_t *)slab_ptr;
    } else {
        if (uid >= 0) sceKernelFreeMemBlock(uid);
        g_obb.slab_uid = -1;
        g_obb.slab = (uint8_t *)memalign(4096, slab_bytes);
    }
    g_obb.prefetch_buf = (uint8_t *)memalign(4096, OBB_PREFETCH_BLKS * OBB_BLK_SIZE);

    for (uint32_t i = 0; i < OBB_BLK_HASH_SIZE; i++) g_obb.blk_hash[i] = -1;
    for (int i = 0; i < OBB_CACHE_SLOTS; i++) {
        g_obb.slots[i].data = g_obb.slab ? (g_obb.slab + (size_t)i * OBB_BLK_SIZE) : NULL;
        g_obb.slots[i].off = 0;
        g_obb.slots[i].len = 0;
        g_obb.slots[i].lru = 0;
        g_obb.slots[i].valid = 0;
    }

    int rc = obb_parse_cd_locked();
    if (rc == 0) {
        g_obb.mounted = 1;
        LOGI("[OBB] Mounted direct-OBB VFS (lru=%ux%uKB, loose_fallback=%d)",
             (unsigned)OBB_CACHE_SLOTS, (unsigned)(OBB_BLK_SIZE / 1024u), g_obb.has_loose_assets);
    } else {
        LOGE("[OBB] Failed to parse Central Directory of %s (rc=%d)", path, rc);
    }
    sceKernelUnlockLwMutex(&g_obb.mtx, 1);
    return rc;
}

void bionic_io_log_obb_stats(const char *tag) {
    if (!g_obb.mtx_init) return;
    sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
    if (g_obb.mounted) {
        uint64_t total_blk = g_obb.cache_hits + g_obb.cache_misses;
        double hit_pct = total_blk ? (100.0 * (double)g_obb.cache_hits / (double)total_blk) : 0.0;
        LOGI("[OBB-STATS] stage=%s entries=%u asset_hits=%llu asset_misses=%llu cache_hits=%llu cache_misses=%llu hit_rate=%.1f%% direct_reads=%llu read=%.2fMB",
             tag ? tag : "snap",
             (unsigned)g_obb.entry_cnt,
             (unsigned long long)g_obb.asset_hits, (unsigned long long)g_obb.asset_misses,
             (unsigned long long)g_obb.cache_hits, (unsigned long long)g_obb.cache_misses,
             hit_pct, (unsigned long long)g_obb.direct_reads,
             (double)g_obb.bytes_read / (1024.0 * 1024.0));
    }
    sceKernelUnlockLwMutex(&g_obb.mtx, 1);
}

void bionic_io_shutdown(void) {
    if (!g_obb.mtx_init) return;
    bionic_io_log_obb_stats("shutdown");
    sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
    if (g_obb.fd >= 0) {
        sceIoClose(g_obb.fd);
        g_obb.fd = -1;
    }
    if (g_obb.slab_uid >= 0) {
        sceKernelFreeMemBlock(g_obb.slab_uid);
        g_obb.slab_uid = -1;
        g_obb.slab = NULL;
    } else if (g_obb.slab) {
        free(g_obb.slab);
        g_obb.slab = NULL;
    }
    free(g_obb.prefetch_buf); g_obb.prefetch_buf = NULL;
    free(g_obb.cd_buf);       g_obb.cd_buf = NULL;
    free(g_obb.entries);      g_obb.entries = NULL;
    free(g_obb.entry_hash);   g_obb.entry_hash = NULL;
    g_obb.mounted = 0;
    sceKernelUnlockLwMutex(&g_obb.mtx, 1);
}

/* --------------------------------------------------------------------------
 * Path Remapping
 * -------------------------------------------------------------------------- */
static int is_obb_path(const char *p) {
    if (!p) return 0;
    if (g_obb.path[0] && strcmp(p, g_obb.path) == 0) return 1;
    size_t n = strlen(p);
    return (n >= 4 && strcmp(p + n - 4, ".obb") == 0);
}

static int is_virtual_assets_path(const char *p) {
    return p && (strncmp(p, "/nevergone/assets/", 18) == 0 || strcmp(p, "/nevergone/assets") == 0);
}

void bionic_io_remap_path(const char *in, char *out, size_t out_sz) {
    if (!in || !in[0]) {
        if (out_sz > 0) out[0] = '\0';
        return;
    }
    ensure_synthetic_files();

    if (strncmp(in, "ux0:", 4) == 0 || strncmp(in, "app0:", 5) == 0 || strncmp(in, "ur0:", 4) == 0) {
        snprintf(out, out_sz, "%s", in);
        return;
    }
    if (strcmp(in, "/proc/cpuinfo") == 0) {
        snprintf(out, out_sz, DATA_PATH "proc/cpuinfo");
        return;
    }
    if (strcmp(in, "/proc/meminfo") == 0) {
        snprintf(out, out_sz, DATA_PATH "proc/meminfo");
        return;
    }
    if (strcmp(in, "/dev/urandom") == 0 || strcmp(in, "/dev/random") == 0) {
        snprintf(out, out_sz, DATA_PATH "proc/urandom");
        return;
    }

    /* /nevergone/assets/<rel> -> ux0:data/nevergone/assets/<rel> (only used if unpacked fallback exists) */
    if (strncmp(in, "/nevergone/assets/", 18) == 0) {
        snprintf(out, out_sz, DATA_PATH "assets/%s", in + 18);
        return;
    }
    if (strcmp(in, "/nevergone/assets") == 0) {
        snprintf(out, out_sz, DATA_PATH "assets");
        return;
    }

    /* /nevergone/<other> (e.g. DMG_01.sData) -> ux0:data/nevergone/save/<other> */
    if (strncmp(in, "/nevergone/", 11) == 0) {
        const char *sub = in + 11;
        while (*sub == '/') sub++;
        snprintf(out, out_sz, DATA_PATH "save/%s", sub);
        return;
    }
    if (strcmp(in, "/nevergone") == 0) {
        snprintf(out, out_sz, DATA_PATH "save");
        return;
    }

    if (strncmp(in, "/data/data/com.hippiegame.nevergone/files/", 42) == 0) {
        snprintf(out, out_sz, DATA_PATH "save/%s", in + 42);
        return;
    }
    if (strncmp(in, "/data/user/0/com.hippiegame.nevergone/files/", 44) == 0) {
        snprintf(out, out_sz, DATA_PATH "save/%s", in + 44);
        return;
    }
    if (strncmp(in, "/tmp/", 5) == 0) {
        snprintf(out, out_sz, DATA_PATH "cache/%s", in + 5);
        return;
    }

    if (in[0] == '/') {
        if (strncmp(in, "/proc/", 6) == 0 || strncmp(in, "/sys/", 5) == 0 ||
            strncmp(in, "/dev/", 5) == 0 || strncmp(in, "/system/", 8) == 0) {
            snprintf(out, out_sz, "%s", in);
            return;
        }
        snprintf(out, out_sz, DATA_PATH "%s", in + 1);
        return;
    }
    snprintf(out, out_sz, DATA_PATH "%s", in);
}

/* --------------------------------------------------------------------------
 * Virtual FD & Virtual FILE* Allocation (for OBB slices + raw OBB)
 * -------------------------------------------------------------------------- */
static int is_vfd(int fd) {
    return (fd >= VFD_BASE && fd < MAX_TRACKED_FDS &&
            g_fd_table[fd].in_use && g_fd_table[fd].is_virtual);
}

static VirtualFile *as_vfile(FILE *f) {
    uintptr_t a = (uintptr_t)f;
    if (a >= (uintptr_t)&g_vfiles[0] && a < (uintptr_t)&g_vfiles[MAX_VIRTUAL_FILES]) {
        VirtualFile *vf = (VirtualFile *)f;
        if (vf->in_use) return vf;
    }
    return NULL;
}

int bionic_io_is_virtual_file(FILE *f) {
    return as_vfile(f) != NULL;
}

static int alloc_vfd_slice(int64_t base_off, int64_t len, uint8_t *mem_buf, const char *label) {
    ensure_fd_mtx();
    sceKernelLockLwMutex(&g_fd_mtx, 1, NULL);
    int slot = -1;
    for (int i = VFD_BASE; i < MAX_TRACKED_FDS; i++) {
        if (!g_fd_table[i].in_use) {
            g_fd_table[i].in_use       = 1;
            g_fd_table[i].is_virtual   = 1;
            g_fd_table[i].is_obb_slice = 1;
            g_fd_table[i].flags        = O_RDONLY;
            g_fd_table[i].slice_base   = base_off;
            g_fd_table[i].slice_len    = len;
            g_fd_table[i].pos          = 0;
            g_fd_table[i].mem_buf      = mem_buf;
            snprintf(g_fd_table[i].path, sizeof(g_fd_table[i].path), "%s", label ? label : "");
            slot = i;
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_fd_mtx, 1);
    return slot;
}

static FILE *wrap_vfd_as_file(int vfd) {
    ensure_fd_mtx();
    sceKernelLockLwMutex(&g_fd_mtx, 1, NULL);
    VirtualFile *vf = NULL;
    for (int i = 0; i < MAX_VIRTUAL_FILES; i++) {
        if (!g_vfiles[i].in_use) {
            g_vfiles[i].in_use   = 1;
            g_vfiles[i].vfd      = vfd;
            g_vfiles[i].eof      = 0;
            g_vfiles[i].err      = 0;
            g_vfiles[i].unget_ch = -1;
            vf = &g_vfiles[i];
            break;
        }
    }
    sceKernelUnlockLwMutex(&g_fd_mtx, 1);
    return (FILE *)vf;
}

/* Open a read-only virtual fd for either "/nevergone/assets/<rel>" or the raw OBB file.
 * Returns vfd >= VFD_BASE on hit, -2 if not handled by OBB, or -1 (ENOENT) on definitive miss. */
static int try_open_obb_vfd(const char *orig_path, const char *mapped_path) {
    if (!g_obb.mounted) return -2;

    if (is_obb_path(mapped_path) || is_obb_path(orig_path)) {
        int vfd = alloc_vfd_slice(0, g_obb.size, NULL, g_obb.path);
        if (vfd < 0) {
            bionic_errno_set_bionic(24); /* EMFILE */
            return -1;
        }
        return vfd;
    }

    if (is_virtual_assets_path(orig_path)) {
        char key[512];
        if (!normalize_obb_asset_key(orig_path, key, sizeof(key))) {
            bionic_errno_set_bionic(2); /* ENOENT */
            return -1;
        }
        ensure_obb_mtx();
        sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
        ObbZipEntry *e = obb_find_entry_locked(key, strlen(key));
        if (!e || e->is_dir) {
            g_obb.asset_misses++;
            sceKernelUnlockLwMutex(&g_obb.mtx, 1);
            if (g_obb.has_loose_assets) return -2; /* fall through to loose files on disk */
            bionic_errno_set_bionic(2); /* ENOENT */
            return -1;
        }
        if (obb_resolve_data_off_locked(e) != 0) {
            sceKernelUnlockLwMutex(&g_obb.mtx, 1);
            bionic_errno_set_bionic(5); /* EIO */
            return -1;
        }
        int64_t  doff = e->data_off;
        uint32_t csz  = e->comp_size;
        uint32_t usz  = e->uncomp_size;
        uint16_t meth = e->comp_method;
        g_obb.asset_hits++;

        uint8_t *inflated = NULL;
        if (meth == 8 && usz > 0) {
            /* Graceful DEFLATE fallback if someone mounts an un-repacked OBB */
            uint8_t *cbuf = (uint8_t *)malloc(csz);
            inflated = (uint8_t *)malloc(usz);
            int ok = 0;
            if (cbuf && inflated && obb_read_at_locked(doff, cbuf, csz) == (ssize_t)csz) {
                z_stream zs;
                memset(&zs, 0, sizeof(zs));
                zs.next_in   = cbuf;
                zs.avail_in  = csz;
                zs.next_out  = inflated;
                zs.avail_out = usz;
                if (inflateInit2(&zs, -MAX_WBITS) == Z_OK) {
                    int zrc = inflate(&zs, Z_FINISH);
                    inflateEnd(&zs);
                    ok = (zrc == Z_STREAM_END || zs.total_out == usz);
                }
            }
            free(cbuf);
            if (!ok) {
                free(inflated);
                sceKernelUnlockLwMutex(&g_obb.mtx, 1);
                LOGE("[OBB] Deflate fallback failed for %s", key);
                bionic_errno_set_bionic(5);
                return -1;
            }
        }
        sceKernelUnlockLwMutex(&g_obb.mtx, 1);

        int vfd = alloc_vfd_slice(doff, (int64_t)usz, inflated, key);
        if (vfd < 0) {
            free(inflated);
            bionic_errno_set_bionic(24); /* EMFILE */
            return -1;
        }
        return vfd;
    }

    return -2;
}

/* --------------------------------------------------------------------------
 * Format String Helper (%zu/%zd/%zx -> %lu/%ld/%lx for VitaSDK newlib)
 * -------------------------------------------------------------------------- */
const char *bionic_rewrite_z_fmt(const char *fmt, char *tmp, size_t tmp_sz) {
    if (!fmt) return "";
    int has_z = 0;
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        while (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0' || *p == '\'') p++;
        if (*p == '*') p++;
        else while (*p >= '0' && *p <= '9') p++;
        if (*p == '.') {
            p++;
            if (*p == '*') p++;
            else while (*p >= '0' && *p <= '9') p++;
        }
        if (*p == 'z' && (p[1] == 'u' || p[1] == 'd' || p[1] == 'i' ||
                          p[1] == 'x' || p[1] == 'X' || p[1] == 'o' || p[1] == 'n')) {
            has_z = 1;
            break;
        }
        if (!*p) break;
    }
    if (!has_z) return fmt;

    size_t out = 0;
    for (const char *p = fmt; *p && out + 1 < tmp_sz; p++) {
        if (*p == '%' && p[1] != '%') {
            const char *start = p;
            p++;
            while (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0' || *p == '\'') p++;
            if (*p == '*') p++;
            else while (*p >= '0' && *p <= '9') p++;
            if (*p == '.') {
                p++;
                if (*p == '*') p++;
                else while (*p >= '0' && *p <= '9') p++;
            }
            size_t pre = (size_t)(p - start);
            if (out + pre >= tmp_sz) break;
            sceClibMemcpy(tmp + out, start, pre);
            out += pre;
            if (*p == 'z' && (p[1] == 'u' || p[1] == 'd' || p[1] == 'i' ||
                              p[1] == 'x' || p[1] == 'X' || p[1] == 'o' || p[1] == 'n')) {
                tmp[out++] = 'l';
            } else if (*p) {
                tmp[out++] = *p;
            } else {
                break;
            }
        } else {
            tmp[out++] = *p;
        }
    }
    tmp[out] = '\0';
    return tmp;
}

/* --------------------------------------------------------------------------
 * Stdio Implementations
 * -------------------------------------------------------------------------- */
FILE *bionic_fopen(const char *path, const char *mode) {
    if (!path || !mode) { bionic_errno_set_bionic(22); return NULL; }
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));

    int is_write = (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+'));
    if (!is_write) {
        int vfd = try_open_obb_vfd(path, mapped);
        if (vfd >= VFD_BASE) {
            FILE *vf = wrap_vfd_as_file(vfd);
            if (!vf) {
                bionic_close(vfd);
                bionic_errno_set_bionic(24);
                return NULL;
            }
            return vf;
        }
        if (vfd == -1) {
            return NULL; /* Definitive ENOENT in OBB (0 disk seeks!) */
        }
    }

    FILE *f = fopen(mapped, mode);
    if (!f) {
        bionic_errno_set_from_newlib(errno);
    }
    return f;
}

FILE *bionic_freopen(const char *path, const char *mode, FILE *stream) {
    if (stream && !bionic_stdstream_kind(stream)) {
        bionic_fclose(stream);
    }
    if (!path) return stream;
    return bionic_fopen(path, mode ? mode : "rb");
}

FILE *bionic_fdopen(int fd, const char *mode) {
    if (is_vfd(fd)) {
        FILE *vf = wrap_vfd_as_file(fd);
        if (!vf) bionic_errno_set_bionic(24);
        return vf;
    }
    FILE *f = fdopen(fd, mode);
    if (!f) bionic_errno_set_from_newlib(errno);
    return f;
}

static volatile uint32_t g_tmp_seq = 0;

FILE *bionic_tmpfile(void) {
    ensure_synthetic_files();
    uint32_t id = __atomic_add_fetch(&g_tmp_seq, 1u, __ATOMIC_RELAXED);
    char path[256];
    snprintf(path, sizeof(path), DATA_PATH "cache/tmp_%u.bin", (unsigned)id);
    return fopen(path, "w+b");
}

char *bionic_tmpnam(char *s) {
    static char s_buf[256];
    ensure_synthetic_files();
    uint32_t id = __atomic_add_fetch(&g_tmp_seq, 1u, __ATOMIC_RELAXED);
    char *dst = s ? s : s_buf;
    snprintf(dst, 256, DATA_PATH "cache/tmpnam_%u", (unsigned)id);
    return dst;
}

int bionic_fclose(FILE *f) {
    if (!f) return 0;
    if (bionic_stdstream_kind(f)) return 0;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        int vfd = vf->vfd;
        ensure_fd_mtx();
        sceKernelLockLwMutex(&g_fd_mtx, 1, NULL);
        vf->in_use = 0;
        vf->vfd = -1;
        vf->unget_ch = -1;
        sceKernelUnlockLwMutex(&g_fd_mtx, 1);
        return bionic_close(vfd);
    }
    return fclose(f);
}

size_t bionic_fread(void *ptr, size_t size, size_t nmemb, FILE *f) {
    if (!ptr || !f || size == 0 || nmemb == 0) return 0;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        size_t want = size * nmemb;
        size_t got = 0;
        uint8_t *out = (uint8_t *)ptr;
        if (vf->unget_ch >= 0 && got < want) {
            out[got++] = (uint8_t)vf->unget_ch;
            vf->unget_ch = -1;
        }
        while (got < want) {
            ssize_t r = bionic_read(vf->vfd, out + got, want - got);
            if (r < 0) { vf->err = 1; break; }
            if (r == 0) { vf->eof = 1; break; }
            got += (size_t)r;
        }
        return got / size;
    }
    return fread(ptr, size, nmemb, f);
}

size_t bionic_fwrite(const void *ptr, size_t size, size_t nmemb, FILE *f) {
    if (!ptr || !f || size == 0 || nmemb == 0) return 0;
    int kind = bionic_stdstream_kind(f);
    if (kind == 2 || kind == 3) {
#ifdef NG_TEST_HARNESS
        size_t total = size * nmemb;
        char buf[512];
        size_t n = total < sizeof(buf) - 1 ? total : sizeof(buf) - 1;
        memcpy(buf, ptr, n);
        buf[n] = '\0';
        LOGI("[%s] %s", kind == 2 ? "STDOUT" : "STDERR", buf);
#endif
        return nmemb;
    }
    if (as_vfile(f)) return 0;
    return fwrite(ptr, size, nmemb, f);
}

int bionic_fseek(FILE *f, long offset, int whence) {
    if (!f) return -1;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        int64_t off64 = (whence == SEEK_SET) ? (int64_t)(uint32_t)offset : (int64_t)offset;
        int64_t r = bionic_lseek64(vf->vfd, off64, whence);
        if (r < 0) { vf->err = 1; return -1; }
        vf->eof = 0;
        vf->unget_ch = -1;
        return 0;
    }
    return fseek(f, offset, whence);
}

long bionic_ftell(FILE *f) {
    if (!f) return -1L;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        int64_t r = bionic_lseek64(vf->vfd, 0, SEEK_CUR);
        if (r < 0) return -1L;
        if (vf->unget_ch >= 0 && r > 0) r--;
        return (long)(uint32_t)r;
    }
    return ftell(f);
}

int bionic_fflush(FILE *f) {
    if (!f || bionic_stdstream_kind(f) || as_vfile(f)) return 0;
    return fflush(f);
}

char *bionic_fgets(char *s, int size, FILE *f) {
    if (!s || !f || size <= 1) return NULL;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        int i = 0;
        while (i < size - 1) {
            int c = bionic_getc(f);
            if (c == EOF) break;
            s[i++] = (char)c;
            if (c == '\n') break;
        }
        if (i == 0) return NULL;
        s[i] = '\0';
        return s;
    }
    return fgets(s, size, f);
}

int bionic_fputs(const char *s, FILE *f) {
    if (!s || !f) return EOF;
    int kind = bionic_stdstream_kind(f);
    if (kind == 2 || kind == 3) {
#ifdef NG_TEST_HARNESS
        LOGI("[%s] %s", kind == 2 ? "STDOUT" : "STDERR", s);
#endif
        return 0;
    }
    if (as_vfile(f)) return EOF;
    return fputs(s, f);
}

int bionic_fputc(int c, FILE *f) {
    if (!f) return EOF;
    int kind = bionic_stdstream_kind(f);
    if (kind == 2 || kind == 3) return (unsigned char)c;
    if (as_vfile(f)) return EOF;
    return fputc(c, f);
}

int bionic_putc(int c, FILE *f) {
    return bionic_fputc(c, f);
}

int bionic_getc(FILE *f) {
    if (!f) return EOF;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        if (vf->unget_ch >= 0) {
            int c = vf->unget_ch;
            vf->unget_ch = -1;
            return c;
        }
        uint8_t b = 0;
        ssize_t r = bionic_read(vf->vfd, &b, 1);
        if (r <= 0) {
            if (r == 0) vf->eof = 1;
            else vf->err = 1;
            return EOF;
        }
        return (int)b;
    }
    return fgetc(f);
}

int bionic_ungetc(int c, FILE *f) {
    if (!f || c == EOF) return EOF;
    VirtualFile *vf = as_vfile(f);
    if (vf) {
        vf->unget_ch = (unsigned char)c;
        vf->eof = 0;
        return (unsigned char)c;
    }
    return ungetc(c, f);
}

int bionic_setvbuf(FILE *f, char *buf, int mode, size_t size) {
    if (!f || bionic_stdstream_kind(f) || as_vfile(f)) return 0;
    return setvbuf(f, buf, mode, size);
}

int bionic_printf(const char *fmt, ...) {
#ifndef NG_TEST_HARNESS
    (void)fmt;
    return 0;
#else
    char fbuf[512], buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    va_end(ap);
    LOGI("[STDOUT] %s", buf);
    return n;
#endif
}

int bionic_vprintf(const char *fmt, va_list ap) {
#ifndef NG_TEST_HARNESS
    (void)fmt;
    (void)ap;
    return 0;
#else
    char fbuf[512], buf[1024];
    int n = vsnprintf(buf, sizeof(buf), bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    LOGI("[STDOUT] %s", buf);
    return n;
#endif
}

int bionic_puts(const char *s) {
#ifdef NG_TEST_HARNESS
    LOGI("[STDOUT] %s", s ? s : "(null)");
#else
    (void)s;
#endif
    return 0;
}

int bionic_fprintf(FILE *f, const char *fmt, ...) {
    int kind = bionic_stdstream_kind(f);
    if (kind == 2 || kind == 3) {
#ifndef NG_TEST_HARNESS
        (void)fmt;
        return 0;
#else
        char fbuf[512], buf[1024];
        const char *rfmt = bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf));
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf, sizeof(buf), rfmt, ap);
        va_end(ap);
        LOGI("[%s] %s", kind == 2 ? "STDOUT" : "STDERR", buf);
        return n;
#endif
    }
    if (!f || as_vfile(f)) return -1;
    char fbuf[512];
    const char *rfmt = bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf));
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(f, rfmt, ap);
    va_end(ap);
    return n;
}

int bionic_vfprintf(FILE *f, const char *fmt, va_list ap) {
    int kind = bionic_stdstream_kind(f);
    if (kind == 2 || kind == 3) {
#ifndef NG_TEST_HARNESS
        (void)fmt;
        (void)ap;
        return 0;
#else
        char fbuf[512], buf[1024];
        int n = vsnprintf(buf, sizeof(buf), bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
        LOGI("[%s] %s", kind == 2 ? "STDOUT" : "STDERR", buf);
        return n;
#endif
    }
    if (!f || as_vfile(f)) return -1;
    char fbuf[512];
    return vfprintf(f, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
}

int bionic_sprintf(char *buf, const char *fmt, ...) {
    char fbuf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsprintf(buf, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    va_end(ap);
    return n;
}

int bionic_vsprintf(char *buf, const char *fmt, va_list ap) {
    char fbuf[512];
    return vsprintf(buf, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
}

int bionic_snprintf(char *buf, size_t size, const char *fmt, ...) {
    char fbuf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, size, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    va_end(ap);
    return n;
}

int bionic_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
    char fbuf[512];
    return vsnprintf(buf, size, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
}

int bionic_fscanf(FILE *f, const char *fmt, ...) {
    if (!f || !fmt) return EOF;
    char fbuf[512];
    const char *rfmt = bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf));
    va_list ap;
    va_start(ap, fmt);
    int n;
    if (as_vfile(f)) {
        char line[1024];
        if (!bionic_fgets(line, sizeof(line), f)) {
            va_end(ap);
            return EOF;
        }
        n = vsscanf(line, rfmt, ap);
    } else {
        n = vfscanf(f, rfmt, ap);
    }
    va_end(ap);
    return n;
}

int bionic_sscanf(const char *str, const char *fmt, ...) {
    if (!str || !fmt) return EOF;
    char fbuf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsscanf(str, bionic_rewrite_z_fmt(fmt, fbuf, sizeof(fbuf)), ap);
    va_end(ap);
    return n;
}

void bionic_perror(const char *s) {
    int e = *bionic_errno();
    LOGW("[PERROR] %s: %s (%d)", s ? s : "", bionic_strerror(e), e);
}

wint_t bionic_getwc(FILE *f) {
    int c = bionic_getc(f);
    return (c == EOF) ? WEOF : (wint_t)(unsigned char)c;
}

wint_t bionic_putwc(wchar_t wc, FILE *f) {
    int r = bionic_fputc((int)(wc & 0xff), f);
    return (r == EOF) ? WEOF : (wint_t)wc;
}

wint_t bionic_ungetwc(wint_t wc, FILE *f) {
    if (wc == WEOF) return WEOF;
    int r = bionic_ungetc((int)(wc & 0xff), f);
    return (r == EOF) ? WEOF : wc;
}

/* --------------------------------------------------------------------------
 * POSIX fd / Filesystem / mmap Implementations
 * -------------------------------------------------------------------------- */
static int oflags_bionic_to_newlib(int flags) {
    int out = 0;
    if (flags & BIONIC_O_RDWR)        out |= O_RDWR;
    else if (flags & BIONIC_O_WRONLY) out |= O_WRONLY;
    else                              out |= O_RDONLY;
    if (flags & BIONIC_O_CREAT)       out |= O_CREAT;
    if (flags & BIONIC_O_EXCL)        out |= O_EXCL;
    if (flags & BIONIC_O_TRUNC)       out |= O_TRUNC;
    if (flags & BIONIC_O_APPEND)      out |= O_APPEND;
    if (flags & BIONIC_O_NONBLOCK)    out |= O_NONBLOCK;
    return out;
}

static void stat_newlib_to_bionic(const struct stat *src, stat_bionic *dst) {
    memset(dst, 0, sizeof(*dst));
    dst->st_dev          = (uint64_t)src->st_dev;
    dst->__st_ino        = (uint32_t)src->st_ino;
    dst->st_ino          = (uint64_t)src->st_ino;
    dst->st_mode         = (uint32_t)src->st_mode;
    dst->st_nlink        = (uint32_t)src->st_nlink;
    dst->st_uid          = (uint32_t)src->st_uid;
    dst->st_gid          = (uint32_t)src->st_gid;
    dst->st_rdev         = (uint64_t)src->st_rdev;
    dst->st_size         = (int64_t)src->st_size;
    dst->st_blksize      = (uint32_t)(src->st_blksize ? src->st_blksize : 4096);
    dst->st_blocks       = (uint64_t)src->st_blocks;
    dst->st_atim.tv_sec  = (uint32_t)src->st_atime;
    dst->st_mtim.tv_sec  = (uint32_t)src->st_mtime;
    dst->st_ctim.tv_sec  = (uint32_t)src->st_ctime;
}

static void sce_stat_to_bionic(const SceIoStat *src, stat_bionic *dst) {
    memset(dst, 0, sizeof(*dst));
    dst->st_mode    = SCE_S_ISDIR(src->st_mode) ? (S_IFDIR | 0755u) : (S_IFREG | 0644u);
    dst->st_nlink   = 1;
    dst->st_size    = (int64_t)src->st_size;
    dst->st_blksize = 4096;
    dst->st_blocks  = (uint64_t)((src->st_size + 511LL) / 512LL);
}

int bionic_open(const char *path, int flags, ...) {
    if (!path) { bionic_errno_set_bionic(22); return -1; }
    mode_t mode = 0666;
    if (flags & BIONIC_O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        va_end(ap);
    }

    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));

    int is_write = (flags & (BIONIC_O_WRONLY | BIONIC_O_RDWR | BIONIC_O_CREAT | BIONIC_O_TRUNC));
    if (!is_write) {
        int vfd = try_open_obb_vfd(path, mapped);
        if (vfd >= VFD_BASE) return vfd;
        if (vfd == -1) return -1;
    }

    int nflags = oflags_bionic_to_newlib(flags);
    int fd = open(mapped, nflags, mode);
    if (fd < 0) {
        bionic_errno_set_from_newlib(errno);
        return -1;
    }
    if (fd < VFD_BASE) {
        ensure_fd_mtx();
        sceKernelLockLwMutex(&g_fd_mtx, 1, NULL);
        g_fd_table[fd].in_use       = 1;
        g_fd_table[fd].is_virtual   = 0;
        g_fd_table[fd].is_obb_slice = 0;
        g_fd_table[fd].flags        = nflags & ~(O_CREAT | O_TRUNC | O_EXCL);
        g_fd_table[fd].mem_buf      = NULL;
        snprintf(g_fd_table[fd].path, sizeof(g_fd_table[fd].path), "%s", mapped);
        sceKernelUnlockLwMutex(&g_fd_mtx, 1);
    }
    return fd;
}

int bionic_mkstemp(char *tmpl) {
    ensure_synthetic_files();
    uint32_t id = __atomic_add_fetch(&g_tmp_seq, 1u, __ATOMIC_RELAXED);
    char mapped[512];
    if (tmpl && tmpl[0]) {
        size_t len = strlen(tmpl);
        if (len >= 6 && strcmp(tmpl + len - 6, "XXXXXX") == 0) {
            snprintf(tmpl + len - 6, 7, "%06u", (unsigned)(id % 1000000u));
        }
        bionic_io_remap_path(tmpl, mapped, sizeof(mapped));
    } else {
        snprintf(mapped, sizeof(mapped), DATA_PATH "cache/mkstemp_%06u", (unsigned)(id % 1000000u));
    }
    int fd = open(mapped, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) bionic_errno_set_from_newlib(errno);
    return fd;
}

int bionic_close(int fd) {
    if (is_vfd(fd)) {
        uint8_t *mb = NULL;
        ensure_fd_mtx();
        sceKernelLockLwMutex(&g_fd_mtx, 1, NULL);
        mb = g_fd_table[fd].mem_buf;
        g_fd_table[fd].in_use       = 0;
        g_fd_table[fd].is_virtual   = 0;
        g_fd_table[fd].is_obb_slice = 0;
        g_fd_table[fd].mem_buf      = NULL;
        sceKernelUnlockLwMutex(&g_fd_mtx, 1);
        free(mb);
        return 0;
    }
    if (fd >= 0 && fd < VFD_BASE) {
        g_fd_table[fd].in_use = 0;
    }
    return close(fd);
}

int bionic_dup2(int oldfd, int newfd) {
    if (oldfd < 0 || newfd < 0) {
        bionic_errno_set_bionic(9); /* EBADF */
        return -1;
    }
    if (oldfd == newfd) return newfd;
    if (is_vfd(oldfd)) {
        TrackedFd *src = &g_fd_table[oldfd];
        uint8_t *dup_buf = NULL;
        if (src->mem_buf && src->slice_len > 0) {
            dup_buf = (uint8_t *)malloc((size_t)src->slice_len);
            if (dup_buf) memcpy(dup_buf, src->mem_buf, (size_t)src->slice_len);
        }
        int nfd = alloc_vfd_slice(src->slice_base, src->slice_len, dup_buf, src->path);
        if (nfd >= 0) g_fd_table[nfd].pos = src->pos;
        return nfd;
    }
    bionic_errno_set_bionic(38); /* ENOSYS: VitaSDK newlib has no dup2 */
    return -1;
}

ssize_t bionic_read(int fd, void *buf, size_t count) {
    if (!buf) { bionic_errno_set_bionic(14); return -1; }
    if (is_vfd(fd)) {
        TrackedFd *tf = &g_fd_table[fd];
        if (tf->pos >= tf->slice_len || count == 0) return 0;
        int64_t avail = tf->slice_len - tf->pos;
        size_t want = ((int64_t)count > avail) ? (size_t)avail : count;
        if (tf->mem_buf) {
            sceClibMemcpy(buf, tf->mem_buf + tf->pos, want);
            tf->pos += (int64_t)want;
            return (ssize_t)want;
        }
        ssize_t r = bionic_io_obb_read_at(tf->slice_base + tf->pos, buf, want);
        if (r < 0) { bionic_errno_set_bionic(5); return -1; }
        tf->pos += (int64_t)r;
        return r;
    }
    ssize_t r = read(fd, buf, count);
    if (r < 0) bionic_errno_set_from_newlib(errno);
    return r;
}

ssize_t bionic_write(int fd, const void *buf, size_t count) {
    if (is_vfd(fd)) { bionic_errno_set_bionic(9); return -1; }
    ssize_t r = write(fd, buf, count);
    if (r < 0) bionic_errno_set_from_newlib(errno);
    return r;
}

typedef struct { void *iov_base; size_t iov_len; } bionic_iovec;

ssize_t bionic_writev(int fd, const void *iov_ptr, int iovcnt) {
    if (!iov_ptr || iovcnt <= 0) return 0;
    const bionic_iovec *iov = (const bionic_iovec *)iov_ptr;
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; i++) {
        if (iov[i].iov_len == 0) continue;
        ssize_t w = bionic_write(fd, iov[i].iov_base, iov[i].iov_len);
        if (w < 0) return total > 0 ? total : -1;
        total += w;
    }
    return total;
}

static int64_t vfd_lseek64(int fd, int64_t offset, int whence) {
    TrackedFd *tf = &g_fd_table[fd];
    int64_t base;
    if (whence == SEEK_CUR) base = tf->pos;
    else if (whence == SEEK_END) base = tf->slice_len;
    else base = 0LL;
    int64_t npos = base + offset;
    if (npos < 0) { bionic_errno_set_bionic(22); return -1LL; }
    tf->pos = npos;
    return npos;
}

off_t bionic_lseek(int fd, off_t offset, int whence) {
    if (is_vfd(fd)) {
        int64_t off64 = (whence == SEEK_SET) ? (int64_t)(uint32_t)offset : (int64_t)offset;
        int64_t r = vfd_lseek64(fd, off64, whence);
        return (r < 0) ? (off_t)-1 : (off_t)r;
    }
    off_t r = lseek(fd, offset, whence);
    if (r < 0) bionic_errno_set_from_newlib(errno);
    return r;
}

int64_t bionic_lseek64(int fd, int64_t offset, int whence) {
    if (is_vfd(fd)) {
        return vfd_lseek64(fd, offset, whence);
    }
    off_t r = lseek(fd, (off_t)offset, whence);
    if (r < 0) {
        bionic_errno_set_from_newlib(errno);
        return -1LL;
    }
    return (int64_t)r;
}

int bionic_stat(const char *path, stat_bionic *buf) {
    if (!path || !buf) { bionic_errno_set_bionic(22); return -1; }

    /* Virtual OBB asset / directory stat in O(1) RAM */
    if (g_obb.mounted && is_virtual_assets_path(path)) {
        char key[512];
        if (normalize_obb_asset_key(path, key, sizeof(key))) {
            if (strcmp(key, "assets") == 0) {
                memset(buf, 0, sizeof(*buf));
                buf->st_mode    = S_IFDIR | 0755u;
                buf->st_nlink   = 1;
                buf->st_blksize = 4096;
                return 0;
            }
            ensure_obb_mtx();
            sceKernelLockLwMutex(&g_obb.mtx, 1, NULL);
            ObbZipEntry *e = obb_find_entry_locked(key, strlen(key));
            if (e) {
                memset(buf, 0, sizeof(*buf));
                buf->st_mode    = e->is_dir ? (S_IFDIR | 0755u) : (S_IFREG | 0644u);
                buf->st_nlink   = 1;
                buf->st_size    = (int64_t)e->uncomp_size;
                buf->st_blksize = 4096;
                buf->st_blocks  = (uint64_t)((e->uncomp_size + 511u) / 512u);
                sceKernelUnlockLwMutex(&g_obb.mtx, 1);
                return 0;
            }
            sceKernelUnlockLwMutex(&g_obb.mtx, 1);
            if (!g_obb.has_loose_assets) {
                bionic_errno_set_bionic(2); /* ENOENT */
                return -1;
            }
        }
    }

    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));

    if (g_obb.mounted && g_obb.st_valid && strcmp(mapped, g_obb.path) == 0) {
        sce_stat_to_bionic(&g_obb.st, buf);
        return 0;
    }

    SceIoStat sst;
    if (sceIoGetstat(mapped, &sst) >= 0) {
        sce_stat_to_bionic(&sst, buf);
        return 0;
    }
    bionic_errno_set_bionic(2); /* ENOENT */
    return -1;
}

int bionic_lstat(const char *path, stat_bionic *buf) {
    return bionic_stat(path, buf);
}

int bionic_fstat(int fd, stat_bionic *buf) {
    if (!buf) { bionic_errno_set_bionic(22); return -1; }
    if (is_vfd(fd)) {
        TrackedFd *tf = &g_fd_table[fd];
        memset(buf, 0, sizeof(*buf));
        buf->st_mode    = S_IFREG | 0644u;
        buf->st_nlink   = 1;
        buf->st_size    = tf->slice_len;
        buf->st_blksize = 4096;
        buf->st_blocks  = (uint64_t)((tf->slice_len + 511LL) / 512LL);
        return 0;
    }
    struct stat st;
    int rc = fstat(fd, &st);
    if (rc == 0) {
        stat_newlib_to_bionic(&st, buf);
    } else {
        bionic_errno_set_from_newlib(errno);
    }
    return rc;
}

int bionic_access(const char *path, int mode) {
    (void)mode;
    stat_bionic st;
    return bionic_stat(path, &st);
}

int bionic_chmod(const char *path, mode_t mode) { (void)path; (void)mode; return 0; }

int bionic_mkdir(const char *path, mode_t mode) {
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));
    int rc = mkdir(mapped, mode);
    if (rc < 0) bionic_errno_set_from_newlib(errno);
    return rc;
}

int bionic_unlink(const char *path) {
    if (!path) return -1;
    /* Never allow removing the mounted OBB */
    if (is_obb_path(path)) {
        LOGW("[OBB] Blocked unlink(\"%s\")", path);
        return 0;
    }
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));
    int rc = unlink(mapped);
    if (rc < 0) bionic_errno_set_from_newlib(errno);
    return rc;
}

int bionic_rmdir(const char *path) {
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));
    int rc = rmdir(mapped);
    if (rc < 0) bionic_errno_set_from_newlib(errno);
    return rc;
}

int bionic_rename(const char *oldpath, const char *newpath) {
    char m1[512], m2[512];
    bionic_io_remap_path(oldpath, m1, sizeof(m1));
    bionic_io_remap_path(newpath, m2, sizeof(m2));
    int rc = rename(m1, m2);
    if (rc < 0) bionic_errno_set_from_newlib(errno);
    return rc;
}

DIR *bionic_opendir(const char *path) {
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));
    DIR *d = opendir(mapped);
    if (!d) bionic_errno_set_from_newlib(errno);
    return d;
}

dirent_bionic *bionic_readdir(DIR *dir) {
    static __thread dirent_bionic entry;
    if (!dir) return NULL;
    struct dirent *d = readdir(dir);
    if (!d) return NULL;
    memset(&entry, 0, sizeof(entry));
    entry.d_ino    = 1;
    entry.d_reclen = sizeof(entry);
    entry.d_type   = SCE_S_ISDIR(d->d_stat.st_mode) ? 4 : 8; /* DT_DIR : DT_REG */
    snprintf(entry.d_name, sizeof(entry.d_name), "%s", d->d_name);
    return &entry;
}

int bionic_closedir(DIR *dir) { return dir ? closedir(dir) : 0; }
int bionic_fcntl(int fd, int cmd, ...) { (void)fd; (void)cmd; return 0; }
int bionic_ioctl(int fd, unsigned long req, ...) { (void)fd; (void)req; return 0; }
int bionic_isatty(int fd) { (void)fd; return 0; }

/* mmap / munmap */
#define MMAP_TRACK_MAX 1024
static struct { void *base; size_t len; SceUID mb_uid; } g_mmap_regions[MMAP_TRACK_MAX];
static SceKernelLwMutexWork g_mmap_mtx;
static int                  g_mmap_mtx_init = 0;

static void mmap_lock(void) {
    if (!g_mmap_mtx_init) {
        sceKernelCreateLwMutex(&g_mmap_mtx, "ng_mmap", 0, 0, NULL);
        g_mmap_mtx_init = 1;
    }
    sceKernelLockLwMutex(&g_mmap_mtx, 1, NULL);
}
static void mmap_unlock(void) { sceKernelUnlockLwMutex(&g_mmap_mtx, 1); }

static void mmap_populate_region(void *mem, size_t length, int flags, int fd, off_t offset, int zero_if_anon) {
    if (!(flags & BIONIC_MAP_ANON) && fd >= 0) {
        int64_t cur = bionic_lseek64(fd, 0, SEEK_CUR);
        if (bionic_lseek64(fd, (int64_t)(uint32_t)offset, SEEK_SET) >= 0) {
            size_t total = 0;
            while (total < length) {
                ssize_t r = bionic_read(fd, (uint8_t *)mem + total, length - total);
                if (r <= 0) break;
                total += (size_t)r;
            }
            if (total < length) sceClibMemset((uint8_t *)mem + total, 0, length - total);
        } else {
            sceClibMemset(mem, 0, length);
        }
        if (cur >= 0) bionic_lseek64(fd, cur, SEEK_SET);
    } else if (zero_if_anon) {
        sceClibMemset(mem, 0, length);
    }
}

void *bionic_mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset) {
    (void)prot;
    if (length == 0) {
        bionic_errno_set_bionic(22); /* EINVAL */
        return MAP_FAILED_PTR;
    }

    if ((flags & BIONIC_MAP_FIXED) != 0) {
        if (!addr || (((uintptr_t)addr) & 4095u) != 0) {
            bionic_errno_set_bionic(22); /* EINVAL */
            return MAP_FAILED_PTR;
        }
        /* Support MAP_FIXED in-place within an already-mapped tracked region */
        int inside = 0;
        uintptr_t req_start = (uintptr_t)addr;
        uintptr_t req_end   = req_start + length;
        if (req_end > req_start) {
            mmap_lock();
            for (int i = 0; i < MMAP_TRACK_MAX; i++) {
                if (!g_mmap_regions[i].base) continue;
                uintptr_t r_start = (uintptr_t)g_mmap_regions[i].base;
                uintptr_t r_end   = r_start + g_mmap_regions[i].len;
                if (req_start >= r_start && req_end <= r_end) {
                    inside = 1;
                    break;
                }
            }
            mmap_unlock();
        }
        if (!inside) {
            LOGW("[MMAP] MAP_FIXED at %p (len=%u) outside tracked regions -> EINVAL",
                 addr, (unsigned)length);
            bionic_errno_set_bionic(22); /* EINVAL */
            return MAP_FAILED_PTR;
        }
        mmap_populate_region(addr, length, flags, fd, offset, 1);
        return addr;
    }

    SceUID mb_uid = -1;
    void *mem = memalign(4096, length);
    if (!mem) {
        SceSize aligned_sz = (SceSize)((length + 4095u) & ~4095u);
        SceUID uid = sceKernelAllocMemBlock("ng_mmap", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, aligned_sz, NULL);
        if (uid >= 0 && sceKernelGetMemBlockBase(uid, &mem) >= 0 && mem) {
            mb_uid = uid;
        } else {
            if (uid >= 0) sceKernelFreeMemBlock(uid);
            mem = NULL;
        }
    }
    if (!mem) {
        bionic_errno_set_bionic(12); /* ENOMEM */
        return MAP_FAILED_PTR;
    }

    mmap_populate_region(mem, length, flags, fd, offset, (mb_uid < 0));

    mmap_lock();
    for (int i = 0; i < MMAP_TRACK_MAX; i++) {
        if (!g_mmap_regions[i].base) {
            g_mmap_regions[i].base   = mem;
            g_mmap_regions[i].len    = length;
            g_mmap_regions[i].mb_uid = mb_uid;
            break;
        }
    }
    mmap_unlock();
    return mem;
}

int bionic_munmap(void *addr, size_t length) {
    if (!addr || addr == MAP_FAILED_PTR) return 0;
    mmap_lock();
    for (int i = 0; i < MMAP_TRACK_MAX; i++) {
        if (g_mmap_regions[i].base == addr && length >= g_mmap_regions[i].len) {
            SceUID uid = g_mmap_regions[i].mb_uid;
            g_mmap_regions[i].base   = NULL;
            g_mmap_regions[i].len    = 0;
            g_mmap_regions[i].mb_uid = -1;
            mmap_unlock();
            if (uid >= 0) sceKernelFreeMemBlock(uid);
            else free(addr);
            return 0;
        }
    }
    mmap_unlock();
    return 0;
}
