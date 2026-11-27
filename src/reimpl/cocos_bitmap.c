/*
 * cocos_bitmap.c — Real stb_truetype.h text rasterizer for Cocos2dxBitmap (Never Gone PS Vita).
 *
 * Loads NotoSans-Regular.ttf once (thread-safe) from ux0:data/nevergone/font.ttf
 * with fallback to app0:assets/font.ttf (bundled in VPK).
 *
 * CRITICAL PIXEL BYTE ORDER (analysis/JNI_SURFACE.md §4.1):
 * Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC rotates every 32-bit word via ror #24
 * ([b0, b1, b2, b3] -> [b3, b0, b1, b2]) and marks m_bPreMulti = 1.
 * Premultiplied white pixels (a, a, a, a) are invariant under ror #24 and render crisp
 * anti-aliased text on a transparent background!
 */
#include "reimpl/cocos_bitmap.h"
#include "reimpl/logger.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_FONT_PRIMARY  DATA_PATH "font.ttf"
#define NG_FONT_FALLBACK "app0:assets/font.ttf"

#define NG_MAX_BMP_W 2048
#define NG_MAX_BMP_H 1024
#define NG_MAX_LINES 128

static ng_init_bitmap_dc_fn g_init_dc_cb = NULL;

/* Thread-safe one-time TTF font state */
static SceKernelLwMutexWork g_font_mtx;
static volatile int         g_font_mtx_state = 0; /* 0=uninit, 1=initing, 2=ready */
static int                  g_font_load_attempted = 0;
static int                  g_font_ready = 0;
static uint8_t             *g_ttf_data = NULL;
static size_t               g_ttf_size = 0;
static stbtt_fontinfo       g_font;
static int                  g_font_ascent = 0;
static int                  g_font_descent = 0;
static int                  g_font_line_gap = 0;

static void font_mtx_lock(void) {
    int st = __atomic_load_n(&g_font_mtx_state, __ATOMIC_ACQUIRE);
    if (st != 2) {
        int expected = 0;
        if (__atomic_compare_exchange_n(&g_font_mtx_state, &expected, 1, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            sceKernelCreateLwMutex(&g_font_mtx, "ng_font", 0, 0, NULL);
            __atomic_store_n(&g_font_mtx_state, 2, __ATOMIC_RELEASE);
        } else {
            while (__atomic_load_n(&g_font_mtx_state, __ATOMIC_ACQUIRE) != 2) {
                sceKernelDelayThread(100);
            }
        }
    }
    sceKernelLockLwMutex(&g_font_mtx, 1, NULL);
}

static void font_mtx_unlock(void) {
    sceKernelUnlockLwMutex(&g_font_mtx, 1);
}

static uint8_t *read_whole_file(const char *path, size_t *out_size) {
    SceIoStat st;
    if (sceIoGetstat(path, &st) < 0 || st.st_size <= 0 || st.st_size > 32 * 1024 * 1024) {
        return NULL;
    }
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return NULL;

    size_t sz = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) {
        sceIoClose(fd);
        return NULL;
    }

    size_t got = 0;
    while (got < sz) {
        SceSSize n = sceIoRead(fd, buf + got, (SceSize)(sz - got));
        if (n <= 0) break;
        got += (size_t)n;
    }
    sceIoClose(fd);

    if (got != sz) {
        free(buf);
        return NULL;
    }
    *out_size = sz;
    return buf;
}

/* Caller MUST hold g_font_mtx */
static int ensure_font_loaded_locked(void) {
    if (g_font_load_attempted) return g_font_ready;
    g_font_load_attempted = 1;

    static const char *const k_paths[2] = { NG_FONT_PRIMARY, NG_FONT_FALLBACK };
    for (int i = 0; i < 2; i++) {
        size_t sz = 0;
        uint8_t *data = read_whole_file(k_paths[i], &sz);
        if (!data) continue;

        int offset = stbtt_GetFontOffsetForIndex(data, 0);
        if (offset >= 0 && stbtt_InitFont(&g_font, data, offset)) {
            g_ttf_data = data;
            g_ttf_size = sz;
            stbtt_GetFontVMetrics(&g_font, &g_font_ascent, &g_font_descent, &g_font_line_gap);
            g_font_ready = 1;
            LOGI("[BITMAP] Loaded TTF font %s (%u bytes, ascent=%d descent=%d lineGap=%d)",
                 k_paths[i], (unsigned)sz, g_font_ascent, g_font_descent, g_font_line_gap);
            return 1;
        }
        LOGW("[BITMAP] Failed to parse TTF font at %s (%u bytes)", k_paths[i], (unsigned)sz);
        free(data);
    }

    LOGE("[BITMAP] No usable TTF font found at %s or %s!", NG_FONT_PRIMARY, NG_FONT_FALLBACK);
    return 0;
}

/* Decode one UTF-8 codepoint from *p; returns 0 at NUL terminator. */
static uint32_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!s || *s == 0) return 0;

    unsigned char c0 = s[0];
    if (c0 < 0x80u) {
        *p += 1;
        return (uint32_t)c0;
    }
    if ((c0 & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(c0 & 0x1Fu) << 6) | (uint32_t)(s[1] & 0x3Fu);
        *p += 2;
        return (cp >= 0x80u) ? cp : 0xFFFDu;
    }
    if ((c0 & 0xF0u) == 0xE0u && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(c0 & 0x0Fu) << 12) |
                      ((uint32_t)(s[1] & 0x3Fu) << 6) |
                      (uint32_t)(s[2] & 0x3Fu);
        *p += 3;
        return (cp >= 0x800u) ? cp : 0xFFFDu;
    }
    if ((c0 & 0xF8u) == 0xF0u && (s[1] & 0xC0u) == 0x80u &&
        (s[2] & 0xC0u) == 0x80u && (s[3] & 0xC0u) == 0x80u) {
        uint32_t cp = ((uint32_t)(c0 & 0x07u) << 18) |
                      ((uint32_t)(s[1] & 0x3Fu) << 12) |
                      ((uint32_t)(s[2] & 0x3Fu) << 6) |
                      (uint32_t)(s[3] & 0x3Fu);
        *p += 4;
        return (cp >= 0x10000u && cp <= 0x10FFFFu) ? cp : 0xFFFDu;
    }
    *p += 1;
    return 0xFFFDu;
}

static int resolve_glyph(uint32_t cp) {
    if (cp == '\t') cp = ' ';
    int g = stbtt_FindGlyphIndex(&g_font, (int)cp);
    if (g == 0 && cp != ' ') {
        /* Avoid missing-glyph boxes for occasional non-Latin punctuation */
        g = stbtt_FindGlyphIndex(&g_font, '?');
    }
    return g;
}

static float cp_step_width(uint32_t prev_cp, uint32_t cp, float scale) {
    if (cp == '\t') {
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&g_font, ' ', &adv, &lsb);
        return (float)adv * scale * 4.0f;
    }
    int g = resolve_glyph(cp);
    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&g_font, g, &adv, &lsb);
    float w = (float)adv * scale;
    if (prev_cp != 0 && prev_cp != '\t') {
        int prev_g = resolve_glyph(prev_cp);
        int kern = stbtt_GetGlyphKernAdvance(&g_font, prev_g, g);
        w += (float)kern * scale;
    }
    return w;
}

typedef struct {
    const char *start;
    const char *end;
    float       width;
} TextLine;

static float measure_span(const char *start, const char *end, float scale) {
    float x = 0.0f;
    float max_x = 0.0f;
    uint32_t prev = 0;
    const char *p = start;
    while (p < end) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0 || cp == '\r') continue;
        if (cp == '\t') {
            x += cp_step_width(prev, cp, scale);
            if (x > max_x) max_x = x;
            prev = 0;
            continue;
        }
        int g = resolve_glyph(cp);
        if (prev != 0) {
            int kern = stbtt_GetGlyphKernAdvance(&g_font, resolve_glyph(prev), g);
            x += (float)kern * scale;
        }
        int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
        stbtt_GetGlyphBitmapBox(&g_font, g, scale, scale, &ix0, &iy0, &ix1, &iy1);
        float right = x + (float)ix1;
        if (right > max_x) max_x = right;

        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(&g_font, g, &adv, &lsb);
        x += (float)adv * scale;
        if (x > max_x) max_x = x;
        prev = cp;
    }
    return max_x;
}

/* Split UTF-8 text into wrapped lines; respects '\n', spaces, and breaks overlong tokens. */
static int layout_lines(const char *text, float scale, float max_w, TextLine *lines, int max_lines) {
    int count = 0;
    if (!text || !text[0]) {
        lines[0].start = "";
        lines[0].end   = "";
        lines[0].width = 0.0f;
        return 1;
    }

    const char *p = text;
    while (*p && count < max_lines) {
        /* Locate paragraph up to '\n' or NUL */
        const char *para_start = p;
        const char *para_end = para_start;
        while (*para_end && *para_end != '\n') para_end++;
        p = (*para_end == '\n') ? (para_end + 1) : para_end;

        /* Strip trailing '\r' */
        const char *clean_end = para_end;
        while (clean_end > para_start && clean_end[-1] == '\r') clean_end--;

        if (clean_end == para_start) {
            lines[count].start = para_start;
            lines[count].end   = para_start;
            lines[count].width = 0.0f;
            count++;
            continue;
        }

        if (max_w <= 0.0f) {
            lines[count].start = para_start;
            lines[count].end   = clean_end;
            lines[count].width = measure_span(para_start, clean_end, scale);
            count++;
            continue;
        }

        /* Word-wrap within [para_start, clean_end) */
        const char *line_start = para_start;
        while (line_start < clean_end && count < max_lines) {
            const char *cur = line_start;
            const char *last_break = NULL;
            const char *last_fit = line_start;
            float w = 0.0f;
            uint32_t prev_cp = 0;
            int fit_any = 0;

            while (cur < clean_end) {
                const char *cp_start = cur;
                uint32_t cp = utf8_next(&cur);
                if (cp == '\r') continue;

                float step = cp_step_width(prev_cp, cp, scale);
                if (fit_any && (w + step > max_w)) {
                    break;
                }
                w += step;
                prev_cp = (cp == '\t') ? 0 : cp;
                last_fit = cur;
                fit_any = 1;
                if (cp == ' ' || cp == '\t') {
                    last_break = cp_start; /* Break before this space if needed */
                }
            }

            const char *line_end = last_fit;
            const char *next_start = last_fit;

            if (last_fit < clean_end && last_break != NULL && last_break > line_start) {
                /* Wrap at last space boundary */
                line_end = last_break;
                next_start = last_break;
                while (next_start < clean_end && (*next_start == ' ' || *next_start == '\t')) {
                    next_start++;
                }
            } else if (last_fit < clean_end) {
                /* Long unspaced token broken character-by-character */
                line_end = last_fit;
                next_start = last_fit;
                if (next_start == line_start) {
                    /* Guarantee forward progress on tiny max_w */
                    const char *adv = line_start;
                    (void)utf8_next(&adv);
                    line_end = adv;
                    next_start = adv;
                }
            }

            /* Trim trailing spaces for crisp RIGHT/CENTER alignment */
            const char *trim_end = line_end;
            while (trim_end > line_start && (trim_end[-1] == ' ' || trim_end[-1] == '\t')) {
                trim_end--;
            }

            lines[count].start = line_start;
            lines[count].end   = trim_end;
            lines[count].width = measure_span(line_start, trim_end, scale);
            count++;

            line_start = next_start;
        }
    }

    /* Preserve trailing empty line if text ended with '\n' */
    size_t tlen = strlen(text);
    if (tlen > 0 && text[tlen - 1] == '\n' && count < max_lines) {
        lines[count].start = text + tlen;
        lines[count].end   = text + tlen;
        lines[count].width = 0.0f;
        count++;
    }

    if (count == 0) {
        lines[0].start = "";
        lines[0].end   = "";
        lines[0].width = 0.0f;
        count = 1;
    }
    return count;
}

void cocos_bitmap_set_init_dc_cb(ng_init_bitmap_dc_fn fn) {
    __atomic_store_n(&g_init_dc_cb, fn, __ATOMIC_RELEASE);
}

void cocos_bitmap_create_text(const char *text, const char *font_name,
                              int font_size, int align_mask, int width, int height) {
    static int s_log_count = 0;
    if (++s_log_count <= 8) {
        LOGI("[BITMAP] createTextBitmap(\"%.48s\", font=\"%s\", sz=%d, align=0x%x, %dx%d)",
             text ? text : "", font_name ? font_name : "", font_size, align_mask, width, height);
    }

    ng_init_bitmap_dc_fn cb = __atomic_load_n(&g_init_dc_cb, __ATOMIC_ACQUIRE);
    if (!cb) {
        LOGW("[BITMAP] nativeInitBitmapDC callback not wired!");
        return;
    }

    if (font_size < 6) font_size = 16;
    if (font_size > 256) font_size = 256;

    font_mtx_lock();
    int have_font = ensure_font_loaded_locked();

    int out_w = 4;
    int out_h = 4;
    uint8_t *rgba = NULL;

    if (have_font) {
        float scale = stbtt_ScaleForPixelHeight(&g_font, (float)font_size);
        float f_ascent  = (float)g_font_ascent * scale;
        float f_descent = (float)g_font_descent * scale;
        float f_gap     = (float)g_font_line_gap * scale;
        int line_h = (int)ceilf(f_ascent - f_descent + f_gap);
        if (line_h < font_size) line_h = font_size;
        if (line_h < 4) line_h = 4;
        int baseline_off = (int)ceilf(f_ascent);

        TextLine lines[NG_MAX_LINES];
        int nlines = layout_lines(text ? text : "", scale, (width > 0) ? (float)width : 0.0f,
                                  lines, NG_MAX_LINES);

        float max_line_w = 0.0f;
        for (int i = 0; i < nlines; i++) {
            if (lines[i].width > max_line_w) max_line_w = lines[i].width;
        }

        int total_h = nlines * line_h;
        out_w = (width > 0)  ? width  : (int)ceilf(max_line_w) + 2;
        out_h = (height > 0) ? height : total_h + 2;
        if (out_w < 2) out_w = 2;
        if (out_h < 2) out_h = 2;
        if (out_w > NG_MAX_BMP_W) out_w = NG_MAX_BMP_W;
        if (out_h > NG_MAX_BMP_H) out_h = NG_MAX_BMP_H;

        uint8_t *alpha = (uint8_t *)calloc((size_t)out_w * (size_t)out_h, 1u);
        uint8_t *glyph_tmp = NULL;
        size_t   glyph_cap = 0;

        if (alpha) {
            int h_align = align_mask & 0x0F; /* 1=LEFT, 2=RIGHT, 3=CENTER */
            int v_align = align_mask & 0xF0; /* 0x10=TOP, 0x20=BOTTOM, 0x30=CENTER */

            int y_origin = 0;
            if (v_align == 0x20) {
                y_origin = out_h - total_h;
            } else if (v_align == 0x30) {
                y_origin = (out_h - total_h) / 2;
            }

            for (int li = 0; li < nlines; li++) {
                float x_origin = 1.0f;
                if (h_align == 2) {
                    x_origin = (float)out_w - lines[li].width - 1.0f;
                } else if (h_align == 3) {
                    x_origin = ((float)out_w - lines[li].width) * 0.5f;
                }
                if (x_origin < 0.0f && width <= 0) x_origin = 0.0f;

                int baseline_y = y_origin + li * line_h + baseline_off;
                float pen_x = x_origin;
                uint32_t prev_cp = 0;
                const char *p = lines[li].start;

                while (p < lines[li].end) {
                    uint32_t cp = utf8_next(&p);
                    if (cp == 0 || cp == '\r') continue;
                    if (cp == '\t') {
                        pen_x += cp_step_width(prev_cp, cp, scale);
                        prev_cp = 0;
                        continue;
                    }

                    int g = resolve_glyph(cp);
                    if (prev_cp != 0) {
                        int kern = stbtt_GetGlyphKernAdvance(&g_font, resolve_glyph(prev_cp), g);
                        pen_x += (float)kern * scale;
                    }

                    float x_floor = floorf(pen_x);
                    float shift_x = pen_x - x_floor;
                    int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
                    stbtt_GetGlyphBitmapBoxSubpixel(&g_font, g, scale, scale, shift_x, 0.0f,
                                                    &ix0, &iy0, &ix1, &iy1);
                    int gw = ix1 - ix0;
                    int gh = iy1 - iy0;

                    if (gw > 0 && gh > 0) {
                        size_t need = (size_t)gw * (size_t)gh;
                        if (need > glyph_cap) {
                            uint8_t *nb = (uint8_t *)realloc(glyph_tmp, need);
                            if (nb) {
                                glyph_tmp = nb;
                                glyph_cap = need;
                            }
                        }
                        if (glyph_tmp && need <= glyph_cap) {
                            stbtt_MakeGlyphBitmapSubpixel(&g_font, glyph_tmp, gw, gh, gw,
                                                          scale, scale, shift_x, 0.0f, g);
                            int dst_x0 = (int)x_floor + ix0;
                            int dst_y0 = baseline_y + iy0;

                            for (int gy = 0; gy < gh; gy++) {
                                int dy = dst_y0 + gy;
                                if (dy < 0 || dy >= out_h) continue;
                                uint8_t *dst_row = alpha + (size_t)dy * (size_t)out_w;
                                const uint8_t *src_row = glyph_tmp + (size_t)gy * (size_t)gw;
                                for (int gx = 0; gx < gw; gx++) {
                                    int dx = dst_x0 + gx;
                                    if (dx < 0 || dx >= out_w) continue;
                                    uint8_t sa = src_row[gx];
                                    if (sa == 0) continue;
                                    uint8_t da = dst_row[dx];
                                    /* Porter-Duff over on alpha coverage */
                                    dst_row[dx] = (uint8_t)(sa + ((int)da * (255 - (int)sa) + 127) / 255);
                                }
                            }
                        }
                    }

                    int adv = 0, lsb = 0;
                    stbtt_GetGlyphHMetrics(&g_font, g, &adv, &lsb);
                    pen_x += (float)adv * scale;
                    prev_cp = cp;
                }
            }

            free(glyph_tmp);

            size_t npix = (size_t)out_w * (size_t)out_h;
            rgba = (uint8_t *)malloc(npix * 4u);
            if (rgba) {
                /* Emit premultiplied white (a, a, a, a): invariant under nativeInitBitmapDC's ror #24! */
                for (size_t i = 0; i < npix; i++) {
                    uint8_t a = alpha[i];
                    uint8_t *px = rgba + i * 4u;
                    px[0] = a;
                    px[1] = a;
                    px[2] = a;
                    px[3] = a;
                }
            }
            free(alpha);
        }
    } else {
        /* Fallback transparent premultiplied buffer if TTF file is missing */
        size_t len = text ? strlen(text) : 0;
        out_w = (width > 0) ? width : (int)((len > 0 ? len : 1u) * (size_t)(font_size / 2 + 2));
        out_h = (height > 0) ? height : (font_size + 4);
        if (out_w < 4) out_w = 4;
        if (out_h < 4) out_h = 4;
        if (out_w > 1024) out_w = 1024;
        if (out_h > 512)  out_h = 512;
        rgba = (uint8_t *)calloc((size_t)out_w * (size_t)out_h * 4u, 1u);
    }

    font_mtx_unlock();

    if (!rgba) return;

    size_t nbytes = (size_t)out_w * (size_t)out_h * 4u;
    jbyteArray jarr = jni->NewByteArray(&jni, (jsize)nbytes);
    if (jarr) {
        jni->SetByteArrayRegion(&jni, jarr, 0, (jsize)nbytes, (const jbyte *)rgba);
        cb(&jni, NULL, (jint)out_w, (jint)out_h, jarr);
        jni->DeleteGlobalRef(&jni, (jobject)jarr);
    }
    free(rgba);
}

int cocos_bitmap_get_font_size_for_height(int height) {
    if (height <= 0) return 8;
    font_mtx_lock();
    int have_font = ensure_font_loaded_locked();
    int sz = (height * 3) / 4;
    if (have_font) {
        int ascent = 0, descent = 0, line_gap = 0;
        stbtt_GetFontVMetrics(&g_font, &ascent, &descent, &line_gap);
        int span = ascent - descent;
        int total = span + line_gap;
        if (span > 0 && total > 0) {
            sz = (int)floorf((float)height * ((float)span / (float)total));
        }
    }
    font_mtx_unlock();
    return (sz >= 8) ? sz : 8;
}

void cocos_bitmap_get_string_with_ellipsis(const char *text, float max_width, float font_size,
                                           char *out_buf, size_t out_sz) {
    if (!out_buf || out_sz == 0) return;
    if (!text) { out_buf[0] = '\0'; return; }
    if (font_size < 1.0f) font_size = 16.0f;

    size_t text_len = strlen(text);
    if (max_width <= 0.0f || text_len == 0) {
        snprintf(out_buf, out_sz, "%s", text);
        return;
    }

    font_mtx_lock();
    int have_font = ensure_font_loaded_locked();
    if (!have_font) {
        font_mtx_unlock();
        size_t max_chars = (size_t)(max_width / (font_size * 0.55f));
        if (text_len <= max_chars || max_chars == 0) {
            snprintf(out_buf, out_sz, "%s", text);
        } else if (max_chars > 3 && max_chars + 1 < out_sz) {
            memcpy(out_buf, text, max_chars - 3);
            memcpy(out_buf + max_chars - 3, "...", 4);
        } else {
            snprintf(out_buf, out_sz, "%.3s", text);
        }
        return;
    }

    float scale = stbtt_ScaleForPixelHeight(&g_font, font_size);
    float full_w = measure_span(text, text + text_len, scale);
    if (full_w <= max_width) {
        font_mtx_unlock();
        snprintf(out_buf, out_sz, "%s", text);
        return;
    }

    const char *ell = "...";
    float ell_w = measure_span(ell, ell + 3, scale);
    float budget = max_width - ell_w;
    if (budget <= 0.0f) {
        font_mtx_unlock();
        snprintf(out_buf, out_sz, "%s", (out_sz >= 4) ? "..." : "");
        return;
    }

    const char *p = text;
    const char *fit_end = text;
    float w = 0.0f;
    uint32_t prev_cp = 0;
    while (*p) {
        const char *next = p;
        uint32_t cp = utf8_next(&next);
        if (cp == 0) break;
        if (cp == '\n' || cp == '\r') break;

        float step = cp_step_width(prev_cp, cp, scale);
        if (w + step > budget) break;
        w += step;
        fit_end = next;
        prev_cp = (cp == '\t') ? 0 : cp;
        p = next;
    }
    font_mtx_unlock();

    size_t prefix_len = (size_t)(fit_end - text);
    if (prefix_len + 4u > out_sz) {
        prefix_len = (out_sz > 4u) ? (out_sz - 4u) : 0u;
    }
    if (prefix_len > 0) memcpy(out_buf, text, prefix_len);
    if (out_sz >= prefix_len + 4u) {
        memcpy(out_buf + prefix_len, "...", 4u);
    } else {
        out_buf[prefix_len] = '\0';
    }
}
