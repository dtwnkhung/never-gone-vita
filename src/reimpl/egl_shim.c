/*
 * egl_shim.c — vitaGL initialization, swap loop, 7 softfp pcs("aapcs") GLES2
 * trampolines, M2 GLSL ES 1.00 sanitizer/telemetry, GL enum filter, and HUD wiring.
 */
#include "reimpl/egl_shim.h"
#include "reimpl/input_vita.h"
#include "reimpl/logger.h"
#include "reimpl/vita_overlay.h"
#ifdef NG_TEST_HARNESS
#include "reimpl/test_harness.h"
#endif

#include <ctype.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/ctrl.h>
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_DISPLAY_W 960
#define NG_DISPLAY_H 544

/* Standard GLES2 query enums omitted by vitaGL get_info.c (prevents GL_INVALID_ENUM) */
#ifndef GL_SUBPIXEL_BITS
#define GL_SUBPIXEL_BITS 0x0D50
#endif
#ifndef GL_ALIASED_POINT_SIZE_RANGE
#define GL_ALIASED_POINT_SIZE_RANGE 0x846D
#endif
#ifndef GL_ALIASED_LINE_WIDTH_RANGE
#define GL_ALIASED_LINE_WIDTH_RANGE 0x846E
#endif
#ifndef GL_SAMPLE_BUFFERS
#define GL_SAMPLE_BUFFERS 0x80A8
#endif
#ifndef GL_SAMPLES
#define GL_SAMPLES 0x80A9
#endif
#ifndef GL_IMPLEMENTATION_COLOR_READ_TYPE
#define GL_IMPLEMENTATION_COLOR_READ_TYPE 0x8B9A
#endif
#ifndef GL_IMPLEMENTATION_COLOR_READ_FORMAT
#define GL_IMPLEMENTATION_COLOR_READ_FORMAT 0x8B9B
#endif
#ifndef GL_SHADER_COMPILER
#define GL_SHADER_COMPILER 0x8DFA
#endif

static int      g_vgl_inited = 0;
static uint32_t g_swap_count = 0;

/* Rolling 2.0-second FPS & memory metrics (also feeds SELECT+L HUD) */
static uint64_t g_prev_swap_us     = 0;
static uint64_t g_fps_win_start_us = 0;
static uint32_t g_fps_win_swap     = 0;
static uint64_t g_fps_win_max_us   = 0;
static float    g_last_fps         = 60.0f;
static float    g_last_avg_ms      = 16.7f;
static float    g_last_max_ms      = 16.7f;
static uint32_t g_last_lpddr_mb    = 0;
static uint32_t g_last_cdram_mb    = 0;
static uint32_t g_last_heap_mb     = 0;
static int      g_hud_combo_held   = 0;

/* Shader telemetry counters */
static uint32_t g_shader_src_calls    = 0;
static uint32_t g_shader_preprocessed = 0;
static uint32_t g_shader_compile_ok   = 0;
static uint32_t g_shader_compile_fail = 0;
static uint64_t g_shader_compile_us   = 0;
#ifdef NG_TEST_HARNESS
static uint32_t g_gl_error_count      = 0;
#endif

/* Track last preprocessed shader source per shader handle for diagnostic dump on error */
#define NG_SHADER_LOG_SLOTS 128
typedef struct {
    GLuint shader;
    char  *src;
    int    modified;
} NgShaderSrcSlot;
static NgShaderSrcSlot g_shader_srcs[NG_SHADER_LOG_SLOTS];

static void remember_shader_src(GLuint shader, const char *src, int modified) {
    int empty = -1;
    for (int i = 0; i < NG_SHADER_LOG_SLOTS; i++) {
        if (g_shader_srcs[i].shader == shader) {
            free(g_shader_srcs[i].src);
            g_shader_srcs[i].src = src ? strdup(src) : NULL;
            g_shader_srcs[i].modified = modified;
            return;
        }
        if (empty < 0 && g_shader_srcs[i].shader == 0) empty = i;
    }
    int slot = (empty >= 0) ? empty : (int)(shader % NG_SHADER_LOG_SLOTS);
    free(g_shader_srcs[slot].src);
    g_shader_srcs[slot].shader   = shader;
    g_shader_srcs[slot].src      = src ? strdup(src) : NULL;
    g_shader_srcs[slot].modified = modified;
}

static const NgShaderSrcSlot *lookup_shader_slot(GLuint shader) {
    for (int i = 0; i < NG_SHADER_LOG_SLOTS; i++) {
        if (g_shader_srcs[i].shader == shader) return &g_shader_srcs[i];
    }
    return NULL;
}

static void sample_mem_stats(uint32_t *lpddr_mb, uint32_t *cdram_mb, uint32_t *heap_mb) {
    SceKernelFreeMemorySizeInfo mi;
    memset(&mi, 0, sizeof(mi));
    mi.size = sizeof(mi);
    if (sceKernelGetFreeMemorySize(&mi) >= 0) {
        *lpddr_mb = (uint32_t)(mi.size_user / (1024u * 1024u));
#ifdef NG_TEST_HARNESS
        *cdram_mb = (uint32_t)(mi.size_cdram / (1024u * 1024u));
#endif
    }
#ifdef NG_TEST_HARNESS
    struct mallinfo heap = mallinfo();
    *heap_mb = (uint32_t)((size_t)heap.uordblks / (1024u * 1024u));
#else
    *cdram_mb = (uint32_t)(vglMemFree(VGL_MEM_VRAM) / (1024u * 1024u));
    *heap_mb  = (uint32_t)(vglMemFree(VGL_MEM_RAM) / (1024u * 1024u));
#endif
}

void egl_shim_ensure_vgl_init(void) {
    if (g_vgl_inited) return;

    SceIoStat st;
    if (sceIoGetstat("ur0:data/libshacccg.suprx", &st) >= 0) {
        LOGI("[EGL] Found ur0:data/libshacccg.suprx (%lld bytes)", (long long)st.st_size);
    } else if (sceIoGetstat("ux0:data/libshacccg.suprx", &st) >= 0) {
        LOGI("[EGL] Found ux0:data/libshacccg.suprx (%lld bytes)", (long long)st.st_size);
    } else {
        LOGW("[EGL] libshacccg.suprx not found on ur0:/ux0: (OK under Vita3K, required on real PS Vita)");
    }

    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);
    sceIoMkdir(DATA_PATH "shader_cache", 0777);

    /* Multi-scene render targets (4 display, 2 FBO), Core 2 GC thread, expanded 90 MB CDRAM + 12 MB circular pool */
    LOGI("[EGL] Initializing vitaGL (%dx%d, legacy=1MB, ram=36MB, cdram=90MB, phycont=16MB, circular=12MB, rt_scenes=4/2)...",
         NG_DISPLAY_W, NG_DISPLAY_H);

    vglSetupRenderTargetScenesNum(4, 2);
    vglSetupGarbageCollector(0x10000100, SCE_KERNEL_CPU_MASK_USER_2);
    vglSetSemanticBindingMode(VGL_MODE_POSTPONED);
    vglUseExtraMem(GL_TRUE);
    vglSetShaderCachePath(DATA_PATH "shader_cache");
    vglSetCircularPoolSize(12 * 1024 * 1024);

    GLboolean res_fallback = vglInitWithCustomSizes(
        0x100000,               /* 1 MB legacy pool */
        NG_DISPLAY_W, NG_DISPLAY_H,
        36 * 1024 * 1024,       /* 36 MB LPDDR2 GPU pool */
        90 * 1024 * 1024,       /* 90 MB CDRAM VRAM pool */
        16 * 1024 * 1024,       /* 16 MB phycont pool */
        0,                      /* 0 MB common dialog pool */
        SCE_GXM_MULTISAMPLE_NONE
    );
    if (res_fallback) {
        LOGW("[EGL] vglInitWithCustomSizes used display resolution fallback.");
    }

    g_vgl_inited = 1;

    const char *vendor   = (const char *)glGetString(GL_VENDOR);
    const char *renderer = (const char *)glGetString(GL_RENDERER);
    const char *version  = (const char *)glGetString(GL_VERSION);
    LOGI("[EGL] vitaGL ready: vendor=\"%s\" renderer=\"%s\" version=\"%s\"",
         vendor ? vendor : "(null)",
         renderer ? renderer : "(null)",
         version ? version : "(null)");

    sample_mem_stats(&g_last_lpddr_mb, &g_last_cdram_mb, &g_last_heap_mb);
    vita_overlay_init();
#ifdef NG_TEST_HARNESS
    test_harness_init();
#endif
}

int egl_shim_is_initialized(void) { return g_vgl_inited; }
int egl_shim_get_display_width(void) { return NG_DISPLAY_W; }
int egl_shim_get_display_height(void) { return NG_DISPLAY_H; }
uint32_t egl_shim_get_swap_count(void) { return g_swap_count; }

void egl_shim_get_shader_stats(uint32_t *compiled_ok, uint32_t *compile_fail, uint32_t *preprocessed) {
    if (compiled_ok)  *compiled_ok  = g_shader_compile_ok;
    if (compile_fail) *compile_fail = g_shader_compile_fail;
    if (preprocessed) *preprocessed = g_shader_preprocessed;
}

void egl_shim_swap_buffers(void) {
    if (!g_vgl_inited) return;

    uint32_t swap_idx = ++g_swap_count;
    uint64_t now = sceKernelGetProcessTimeWide();

    /* Optional SELECT+L toggle for live [PERF]/[MEM] HUD (exclude SELECT+START exit chord) */
    uint32_t btns = input_vita_get_buttons();
    int hud_combo = ((btns & (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER)) == (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER)) &&
                    !(btns & SCE_CTRL_START);
    if (hud_combo && !g_hud_combo_held) {
        vita_overlay_toggle();
    }
    g_hud_combo_held = hud_combo;

#ifdef NG_TEST_HARNESS
    /* Check for any stray GL errors at frame boundary (must stay 0!) */
    GLenum gl_err = glGetError();
    if (gl_err != GL_NO_ERROR) {
        g_gl_error_count++;
        if (g_gl_error_count <= 20) {
            LOGW("[EGL] GL error 0x%04x at swap=%u (total=%u)",
                 (unsigned)gl_err, (unsigned)swap_idx, (unsigned)g_gl_error_count);
        }
    }
#endif

    if (swap_idx == 1) {
        g_fps_win_start_us = now;
        g_prev_swap_us = now;
        g_fps_win_swap = 1;
        g_fps_win_max_us = 0;
        sample_mem_stats(&g_last_lpddr_mb, &g_last_cdram_mb, &g_last_heap_mb);
    } else {
        uint64_t frame_us = (now > g_prev_swap_us) ? (now - g_prev_swap_us) : 0;
        if (frame_us > g_fps_win_max_us) g_fps_win_max_us = frame_us;
        uint64_t dt_us = (now > g_fps_win_start_us) ? (now - g_fps_win_start_us) : 1;
        if (dt_us >= 2000000ULL) {
            uint32_t dframes = swap_idx - g_fps_win_swap;
            if (dframes == 0) dframes = 1;
            double fps    = (double)dframes * 1000000.0 / (double)dt_us;
            double avg_ms = (double)dt_us / ((double)dframes * 1000.0);
            double max_ms = (double)g_fps_win_max_us / 1000.0;

            uint32_t lpddr_mb = 0, cdram_mb = 0, heap_mb = 0;
            sample_mem_stats(&lpddr_mb, &cdram_mb, &heap_mb);

            g_last_fps      = (float)fps;
            g_last_avg_ms   = (float)avg_ms;
            g_last_max_ms   = (float)max_ms;
            g_last_lpddr_mb = lpddr_mb;
            g_last_cdram_mb = cdram_mb;
            g_last_heap_mb  = heap_mb;

#ifdef NG_TEST_HARNESS
            LOGI("[PERF] swap=%u fps=%.1f avg=%.1fms max=%.1fms lpddr=%uMB cdram=%uMB heap=%uMB shdr=%u/%u glerr=%u",
                 (unsigned)swap_idx, fps, avg_ms, max_ms,
                 (unsigned)lpddr_mb, (unsigned)cdram_mb, (unsigned)heap_mb,
                 (unsigned)g_shader_compile_ok, (unsigned)g_shader_compile_fail,
                 (unsigned)g_gl_error_count);
#else
            LOGI("[PERF] swap=%u fps=%.1f avg=%.1fms max=%.1fms lpddr=%uMB vram_free=%uMB gram_free=%uMB shdr=%u/%u",
                 (unsigned)swap_idx, fps, avg_ms, max_ms,
                 (unsigned)lpddr_mb, (unsigned)cdram_mb, (unsigned)heap_mb,
                 (unsigned)g_shader_compile_ok, (unsigned)g_shader_compile_fail);
#endif

            g_fps_win_start_us = now;
            g_fps_win_swap = swap_idx;
            g_fps_win_max_us = 0;
        }
        g_prev_swap_us = now;
    }

    if (vita_overlay_is_enabled()) {
        vita_overlay_draw_hud(g_last_fps, g_last_avg_ms, g_last_max_ms,
                              g_last_lpddr_mb, g_last_cdram_mb, g_last_heap_mb);
    }

#ifdef NG_TEST_HARNESS
    test_harness_before_swap(swap_idx);
#endif
    vglSwapBuffers(GL_FALSE);
}

/* --------------------------------------------------------------------------
 * ALL 7 mandatory pcs("aapcs") GLES2 wrappers (SoftFP guest -> HardFP vitaGL)
 * -------------------------------------------------------------------------- */
NG_EGL_SOFTFP void sfp_glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha) {
    glClearColor(red, green, blue, alpha);
}

NG_EGL_SOFTFP void sfp_glClearDepthf(GLclampf depth) {
    glClearDepthf(depth);
}

NG_EGL_SOFTFP void sfp_glLineWidth(GLfloat width) {
    glLineWidth(width);
}

NG_EGL_SOFTFP void sfp_glUniform1f(GLint location, GLfloat x) {
    glUniform1f(location, x);
}

NG_EGL_SOFTFP void sfp_glUniform2f(GLint location, GLfloat x, GLfloat y) {
    glUniform2f(location, x, y);
}

NG_EGL_SOFTFP void sfp_glUniform3f(GLint location, GLfloat x, GLfloat y, GLfloat z) {
    glUniform3f(location, x, y, z);
}

NG_EGL_SOFTFP void sfp_glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    glUniform4f(location, x, y, z, w);
}

/* --------------------------------------------------------------------------
 * GLSL ES 1.00 Preprocessor (M0_SYSTEMS.md §1.5) & Shader Compile Telemetry
 * Prevents CCGLProgram::compileShader() from calling abort() on SceShaccCg quirks.
 * -------------------------------------------------------------------------- */
static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static char *str_replace_all(const char *src, const char *needle, const char *repl) {
    if (!src || !needle || !needle[0]) return src ? strdup(src) : NULL;
    size_t nlen = strlen(needle);
    size_t rlen = strlen(repl);
    size_t count = 0;
    const char *p = src;
    while ((p = strstr(p, needle)) != NULL) { count++; p += nlen; }
    if (count == 0) return strdup(src);

    size_t slen = strlen(src);
    char *out = (char *)malloc(slen + count * (rlen > nlen ? (rlen - nlen) : 0) + 1u);
    if (!out) return strdup(src);
    char *dst = out;
    p = src;
    while (*p) {
        const char *hit = strstr(p, needle);
        if (!hit) {
            strcpy(dst, p);
            break;
        }
        size_t pre = (size_t)(hit - p);
        memcpy(dst, p, pre);
        dst += pre;
        memcpy(dst, repl, rlen);
        dst += rlen;
        p = hit + nlen;
    }
    if (*p == '\0') *dst = '\0';
    return out;
}

static char *replace_whole_ident(const char *src, const char *ident, const char *repl) {
    size_t ilen = strlen(ident);
    size_t rlen = strlen(repl);
    size_t slen = strlen(src);
    size_t cap  = slen + 256u;
    char *out = (char *)malloc(cap);
    if (!out) return strdup(src);
    size_t w = 0;

    for (size_t i = 0; i < slen; ) {
        if (i + ilen <= slen && memcmp(src + i, ident, ilen) == 0) {
            char prev = (i > 0) ? src[i - 1] : '\0';
            char next = (i + ilen < slen) ? src[i + ilen] : '\0';
            if (!is_ident_char(prev) && prev != '.' && !is_ident_char(next)) {
                if (w + rlen + 1u > cap) {
                    cap = (cap + rlen) * 2u;
                    char *nb = (char *)realloc(out, cap);
                    if (!nb) { free(out); return strdup(src); }
                    out = nb;
                }
                memcpy(out + w, repl, rlen);
                w += rlen;
                i += ilen;
                continue;
            }
        }
        if (w + 2u > cap) {
            cap *= 2u;
            char *nb = (char *)realloc(out, cap);
            if (!nb) { free(out); return strdup(src); }
            out = nb;
        }
        out[w++] = src[i++];
    }
    out[w] = '\0';
    return out;
}

/* Pass 1: strip // and block comments, replace non-ASCII >= 0x80 with space */
static char *glsl_strip_comments_and_nonascii(const char *src) {
    size_t slen = strlen(src);
    char *out = (char *)malloc(slen + 1u);
    if (!out) return strdup(src);
    size_t w = 0;
    for (size_t i = 0; i < slen; ) {
        if (src[i] == '/' && i + 1 < slen && src[i + 1] == '/') {
            i += 2;
            while (i < slen && src[i] != '\n') i++;
        } else if (src[i] == '/' && i + 1 < slen && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < slen && !(src[i] == '*' && src[i + 1] == '/')) {
                if (src[i] == '\n') out[w++] = '\n';
                i++;
            }
            if (i + 1 < slen) i += 2;
        } else {
            unsigned char c = (unsigned char)src[i++];
            out[w++] = (c >= 0x80u) ? ' ' : (char)c;
        }
    }
    out[w] = '\0';
    return out;
}

/* Pass 2: strip illegal GLSL ES 1.00 float 'f'/'F' suffixes & normalize trailing-dot floats */
static char *glsl_strip_float_suffixes(const char *src) {
    size_t slen = strlen(src);
    char *out = (char *)malloc(slen * 2u + 16u);
    if (!out) return strdup(src);
    size_t w = 0;
    for (size_t i = 0; i < slen; ) {
        if (isdigit((unsigned char)src[i]) && (i == 0 || !is_ident_char(src[i - 1]))) {
            size_t j = i;
            int has_dot = 0;
            while (j < slen && isdigit((unsigned char)src[j])) j++;
            if (j < slen && src[j] == '.') {
                has_dot = 1;
                j++;
                size_t frac_start = j;
                while (j < slen && isdigit((unsigned char)src[j])) j++;
                memcpy(out + w, src + i, j - i);
                w += (j - i);
                /* Normalize trailing dot like "3." -> "3.0" */
                if (j == frac_start && (j >= slen || !is_ident_char(src[j]))) {
                    out[w++] = '0';
                }
                if (j < slen && (src[j] == 'e' || src[j] == 'E')) {
                    size_t e0 = j++;
                    if (j < slen && (src[j] == '+' || src[j] == '-')) j++;
                    while (j < slen && isdigit((unsigned char)src[j])) j++;
                    memcpy(out + w, src + e0, j - e0);
                    w += (j - e0);
                }
                if (has_dot && j < slen && (src[j] == 'f' || src[j] == 'F') &&
                    (j + 1 >= slen || !is_ident_char(src[j + 1]))) {
                    j++;
                }
                i = j;
                continue;
            }
        }
        out[w++] = src[i++];
    }
    out[w] = '\0';
    return out;
}

/* Pass 3: rewrite illegal "uniform <type> <name> = <expr>;" -> "const <type> <name> = <expr>;" */
static char *glsl_fix_uniform_initializers(const char *src) {
    size_t slen = strlen(src);
    char *out = (char *)malloc(slen + 64u);
    if (!out) return strdup(src);
    size_t w = 0;
    size_t i = 0;
    while (i < slen) {
        size_t line_start = i;
        while (i < slen && src[i] != '\n') i++;
        size_t line_len = i - line_start;
        if (i < slen && src[i] == '\n') i++;

        const char *p = src + line_start;
        size_t rem = line_len;
        while (rem > 0 && (*p == ' ' || *p == '\t')) { p++; rem--; }

        if (rem > 8 && strncmp(p, "uniform", 7) == 0 && isspace((unsigned char)p[7])) {
            const char *semi = (const char *)memchr(p, ';', rem);
            const char *eq   = semi ? (const char *)memchr(p, '=', (size_t)(semi - p)) : NULL;
            if (eq) {
                size_t lead = (size_t)(p - (src + line_start));
                memcpy(out + w, src + line_start, lead);
                w += lead;
                memcpy(out + w, "const", 5);
                w += 5;
                memcpy(out + w, p + 7, rem - 7);
                w += (rem - 7);
                out[w++] = '\n';
                continue;
            }
        }

        memcpy(out + w, src + line_start, line_len);
        w += line_len;
        if (line_start + line_len < slen) out[w++] = '\n';
    }
    out[w] = '\0';
    return out;
}

/* Replace an entire GLSL function definition (signature + balanced { ... }) */
static char *glsl_replace_func_def(const char *src, const char *sig, const char *replacement) {
    const char *fn = strstr(src, sig);
    if (!fn) return strdup(src);
    const char *body_open = strchr(fn, '{');
    if (!body_open) return strdup(src);

    int depth = 0;
    const char *p = body_open;
    const char *body_close = NULL;
    while (*p) {
        if (*p == '{') depth++;
        else if (*p == '}') {
            depth--;
            if (depth == 0) { body_close = p; break; }
        }
        p++;
    }
    if (!body_close) return strdup(src);

    size_t pre_len  = (size_t)(fn - src);
    size_t rep_len  = strlen(replacement);
    size_t post_len = strlen(body_close + 1);
    char *out = (char *)malloc(pre_len + rep_len + post_len + 1u);
    if (!out) return strdup(src);
    memcpy(out, src, pre_len);
    memcpy(out + pre_len, replacement, rep_len);
    memcpy(out + pre_len + rep_len, body_close + 1, post_len + 1u);
    return out;
}

/*
 * B001 fix (adjObjColor.glsl / Grey.glsl / PostProcessingOrg.glsl):
 * SceShaccCg fuses `H *= 60.0; if (H < 0.0)` and `S = S * S_Param; if (S == 0.0)`
 * into USSE2 VTEST (op=0x09) instructions whose FMUL writeback is dropped during
 * shader translation (leaving H in [0..6] instead of [0..360] and S unscaled,
 * turning Dawn's blue-masked coat bright green H~114-131 deg instead of crimson
 * red H~5.8 deg). Replacing RGBtoHSV/HSVtoRGB with algebraically equivalent
 * branchless GLSL (max error < 1.4e-6 across [0,1]^3, avoiding vitaGL's s/t macros
 * and `/`+`*` adjacency) eliminates every VTEST hazard and runs faster on SGX543.
 */
static const char *k_ng_branchless_rgb_to_hsv =
    "vec3 RGBtoHSV(vec3 rgba, float H_Param, float S_Param, float V_Param)\n"
    "{\n"
    "    vec4 k0 = vec4(0.0, -0.33333333, 0.66666667, -1.0);\n"
    "    vec4 p0 = mix(vec4(rgba.bg, k0.wz), vec4(rgba.gb, k0.xy), step(rgba.b, rgba.g));\n"
    "    vec4 q0 = mix(vec4(p0.xyw, rgba.r), vec4(rgba.r, p0.yzx), step(p0.x, rgba.r));\n"
    "    float dd = q0.x - min(q0.w, q0.y);\n"
    "    float ee = 0.000001;\n"
    "    float hue = abs(q0.z + (q0.w - q0.y) / (6.0 * dd + ee)) * 360.0;\n"
    "    float sat = dd / (q0.x + ee);\n"
    "    float val = q0.x;\n"
    "    hue = hue * step(ee, dd);\n"
    "    sat = sat * step(ee, q0.x);\n"
    "    return vec3(hue + H_Param, sat * S_Param, val * V_Param);\n"
    "}";

static const char *k_ng_branchless_hsv_to_rgb =
    "vec3 HSVtoRGB(vec3 HSV)\n"
    "{\n"
    "    float hue = fract(HSV.x * 0.0027777778 + 10.0);\n"
    "    float sat = HSV.y;\n"
    "    float val = HSV.z;\n"
    "    vec3 pp = abs(fract(vec3(hue, hue, hue) + vec3(1.0, 0.66666667, 0.33333333)) * 6.0 - vec3(3.0, 3.0, 3.0));\n"
    "    return val * mix(vec3(1.0, 1.0, 1.0), clamp(pp - vec3(1.0, 1.0, 1.0), vec3(0.0, 0.0, 0.0), vec3(1.0, 1.0, 1.0)), sat);\n"
    "}";

/* Defensive water.fsh rewrite: rename local `float col` inside `float col(vec2 coord)` -> `_ng_col_acc` */
static char *glsl_fix_water_local_col(const char *src) {
    const char *fn = strstr(src, "float col(vec2 coord)");
    if (!fn) return strdup(src);
    const char *body_open = strchr(fn, '{');
    if (!body_open) return strdup(src);

    /* Find matching closing brace of float col(vec2 coord) */
    int depth = 0;
    const char *p = body_open;
    const char *body_close = NULL;
    while (*p) {
        if (*p == '{') depth++;
        else if (*p == '}') {
            depth--;
            if (depth == 0) { body_close = p; break; }
        }
        p++;
    }
    if (!body_close) return strdup(src);

    size_t body_len = (size_t)(body_close - body_open + 1);
    char *body = (char *)malloc(body_len + 1u);
    if (!body) return strdup(src);
    memcpy(body, body_open, body_len);
    body[body_len] = '\0';

    if (strstr(body, "float col") == NULL) {
        free(body);
        return strdup(src);
    }

    char *fixed_body = replace_whole_ident(body, "col", "_ng_col_acc");
    free(body);

    size_t pre_len  = (size_t)(body_open - src);
    size_t post_len = strlen(body_close + 1);
    size_t fb_len   = strlen(fixed_body);
    char *out = (char *)malloc(pre_len + fb_len + post_len + 1u);
    if (!out) { free(fixed_body); return strdup(src); }
    memcpy(out, src, pre_len);
    memcpy(out + pre_len, fixed_body, fb_len);
    memcpy(out + pre_len + fb_len, body_close + 1, post_len + 1u);
    free(fixed_body);
    return out;
}

static char *ng_preprocess_glsl(const char *raw, int *out_modified) {
    char *s = glsl_strip_comments_and_nonascii(raw);
    char *t;

    t = glsl_strip_float_suffixes(s); free(s); s = t;
    t = glsl_fix_uniform_initializers(s); free(s); s = t;

    /* Pass 4: reserved/shadowed Cg identifiers */
    if (strstr(s, "sample") != NULL) {
        t = replace_whole_ident(s, "sample", "_ng_sample"); free(s); s = t;
    }
    if (strstr(s, "vec3 noise(") != NULL || strstr(s, "float noise(") != NULL) {
        t = replace_whole_ident(s, "noise", "_ng_noise"); free(s); s = t;
    }
    if (strstr(s, "float distance") != NULL) {
        t = replace_whole_ident(s, "distance", "_ng_dist"); free(s); s = t;
    }

    /* Pass 5: known OBB shader fixes (M0_SYSTEMS.md §1.5) */
    static const struct {
        const char *from;
        const char *to;
    } k_rewrites[] = {
        /* lightningBolt.vsh / efx_blur.fsh / Glow.glsl / Blur.glsl / Ripple.glsl */
        { "vec4(a_position.xy,0,1)",      "vec4(a_position.xy, 0.0, 1.0)" },
        { "vec4(0, 0, 0, 0)",             "vec4(0.0, 0.0, 0.0, 0.0)" },
        { "aryAttenuation[g_iFilterTime]", "aryAttenuation[9]" },
        { "if(g_glowColorIdx == 0)",      "gl_FragColor = vec4OrgColor;\nif(g_glowColorIdx == 0)" },
        { "dir /= dist;",                 "dir /= max(dist, 0.0001);" },
        { "toPixel / _ng_dist",           "toPixel / max(_ng_dist, 0.0001)" },
        /* efx_stream.fsh clean vector swizzles */
        { "v_texCoord[0]",                "v_texCoord.x" },
        { "v_texCoord[1]",                "v_texCoord.y" },
        { "color[0]",                     "color.x" },
        { "color[1]",                     "color.y" },
        { "color[2]",                     "color.z" },
        { "texColor[0]",                  "texColor.x" },
        { "texColor[1]",                  "texColor.y" },
        { "texColor[2]",                  "texColor.z" },
        { "texColor[3]",                  "texColor.w" },
        { "_ng_sample[0]",                "_ng_sample.x" },
        { "_ng_sample[1]",                "_ng_sample.y" },
        { "_ng_sample[2]",                "_ng_sample.z" },
        { "_ng_sample[3]",                "_ng_sample.w" },
        /* Defensive water.fsh rules (M0_SYSTEMS.md §1.3 #16 & §1.5) */
        { "vec2(500, 500)",               "vec2(500.0, 500.0)" },
        { "vec2(500,500)",                "vec2(500.0, 500.0)" },
        { "/ 500;",                       "/ 500.0;" },
        { "/ 500)",                       "/ 500.0)" },
        { "dot(dx,dy)",                   "(dx * dy)" },
        { "dot(dx, dy)",                  "(dx * dy)" },
    };

    for (size_t i = 0; i < sizeof(k_rewrites) / sizeof(k_rewrites[0]); i++) {
        if (strstr(s, k_rewrites[i].from) != NULL) {
            t = str_replace_all(s, k_rewrites[i].from, k_rewrites[i].to);
            free(s);
            s = t;
        }
    }

    if (strstr(s, "float col(vec2 coord)") != NULL) {
        t = glsl_fix_water_local_col(s);
        free(s);
        s = t;
    }

    if (strstr(s, "vec3 RGBtoHSV(vec3 rgba, float H_Param, float S_Param, float V_Param)") != NULL) {
        t = glsl_replace_func_def(
            s,
            "vec3 RGBtoHSV(vec3 rgba, float H_Param, float S_Param, float V_Param)",
            k_ng_branchless_rgb_to_hsv);
        free(s);
        s = t;
    }
    if (strstr(s, "vec3 HSVtoRGB(vec3 HSV)") != NULL) {
        t = glsl_replace_func_def(s, "vec3 HSVtoRGB(vec3 HSV)", k_ng_branchless_hsv_to_rgb);
        free(s);
        s = t;
    }

    /* Pass 6: SGX543 fragment shader performance rewrites (bilinear tap reduction & branch deduplication) */
    if (strstr(s, "uniform vec2 pix_size;") != NULL && strstr(s, "4.0 * pix_size") != NULL) {
        static const char *k_fast_efx_blur_main =
            "void main(void)\n"
            "{\n"
            "    vec4 sum = texture2D(u_texture, v_texCoord) * 0.16;\n"
            "    vec2 o1 = pix_size * 1.4444444;\n"
            "    vec2 o2 = pix_size * 3.3571429;\n"
            "    sum += (texture2D(u_texture, v_texCoord - o1) + texture2D(u_texture, v_texCoord + o1)) * 0.27;\n"
            "    sum += (texture2D(u_texture, v_texCoord - o2) + texture2D(u_texture, v_texCoord + o2)) * 0.14;\n"
            "    gl_FragColor = sum;\n"
            "}";
        t = glsl_replace_func_def(s, "void main(void)", k_fast_efx_blur_main);
        free(s);
        s = t;
    } else if (strstr(s, "g_glowColorIdx") != NULL && strstr(s, "g_fGlowGene") != NULL) {
        static const char *k_fast_glow_main =
            "void main()\n"
            "{\n"
            "    vec4 vec4OrgColor = texture2D(u_texture, v_texCoord);\n"
            "    if (g_glowColorIdx <= 0 || g_glowColorIdx > 8) {\n"
            "        gl_FragColor = vec4OrgColor;\n"
            "        return;\n"
            "    }\n"
            "    vec4 vec4Color = vec4OrgColor;\n"
            "    vec4Color += (texture2D(u_texture, v_texCoord + vec2(0.0, 0.00058497)) + texture2D(u_texture, v_texCoord - vec2(0.0, 0.00058497))) * 1.73;\n"
            "    vec4Color += (texture2D(u_texture, v_texCoord + vec2(0.0, 0.00138462)) + texture2D(u_texture, v_texCoord - vec2(0.0, 0.00138462))) * 1.30;\n"
            "    vec4Color += (texture2D(u_texture, v_texCoord + vec2(0.0, 0.00219469)) + texture2D(u_texture, v_texCoord - vec2(0.0, 0.00219469))) * 1.13;\n"
            "    vec4Color += (texture2D(u_texture, v_texCoord + vec2(0.0, 0.00314545)) + texture2D(u_texture, v_texCoord - vec2(0.0, 0.00314545))) * 1.10;\n"
            "    vec4Color *= (0.08680556 * g_fGlowGene);\n"
            "    vec4 tint = vec4(1.0, 1.0, 1.0, 1.0);\n"
            "    if (g_glowColorIdx == 2) tint = g_yelColor;\n"
            "    else if (g_glowColorIdx == 3) tint = g_redColor;\n"
            "    else if (g_glowColorIdx == 4) tint = g_blueColor;\n"
            "    else if (g_glowColorIdx == 5) tint = g_purpleColor;\n"
            "    else if (g_glowColorIdx == 6) tint = g_orangeColor;\n"
            "    else if (g_glowColorIdx == 7) tint = g_greenColor;\n"
            "    else if (g_glowColorIdx == 8) tint = g_blackColor;\n"
            "    gl_FragColor = tint * vec4Color + vec4OrgColor;\n"
            "}";
        t = glsl_replace_func_def(s, "void main()", k_fast_glow_main);
        free(s);
        s = t;
    } else if (strstr(s, "uniform float SNumber;") != NULL && strstr(s, "vec4 greyColor") != NULL) {
        static const char *k_fast_grey_main =
            "void main()\n"
            "{\n"
            "    vec4 texColor = texture2D(u_texture, v_texCoord);\n"
            "    float vv = max(texColor.r, max(texColor.g, texColor.b));\n"
            "    gl_FragColor = vec4(mix(vec3(vv, vv, vv), texColor.rgb, SNumber), texColor.a);\n"
            "}";
        t = glsl_replace_func_def(s, "void main()", k_fast_grey_main);
        free(s);
        s = t;
    } else if (strstr(s, "uniform float fSampleDist;") != NULL && strstr(s, "v_playerPos") != NULL) {
        static const char *k_fast_radial_blur_main =
            "void main()\n"
            "{\n"
            "    vec2 dir = v_playerPos - v_texCoord;\n"
            "    float dist = length(dir);\n"
            "    vec2 stepDir = (dir / max(dist, 0.0001)) * fSampleDist;\n"
            "    vec4 color = texture2D(u_texture, v_texCoord);\n"
            "    vec4 sum = color;\n"
            "    sum += (texture2D(u_texture, v_texCoord + stepDir * 0.02) + texture2D(u_texture, v_texCoord - stepDir * 0.02)) * 2.0;\n"
            "    sum += (texture2D(u_texture, v_texCoord + stepDir * 0.05) + texture2D(u_texture, v_texCoord - stepDir * 0.05)) * 2.0;\n"
            "    sum *= 0.11111111;\n"
            "    float blendT = clamp(dist * fSampleStrength, 0.0, 1.0);\n"
            "    gl_FragColor = mix(color, sum, blendT);\n"
            "}";
        t = glsl_replace_func_def(s, "void main()", k_fast_radial_blur_main);
        free(s);
        s = t;
    } else if (strstr(s, "enableColorAdjust") != NULL && strstr(s, "blendColorType") != NULL && strstr(s, "baseColorRangeOffset") != NULL) {
        static const char *k_fast_adj_obj_main =
            "void main()\n"
            "{\n"
            "    vec4 texColor = texture2D(u_texture, v_texCoord);\n"
            "    if (texColor.a > 0.0) {\n"
            "        if (enableColorAdjust == 1) {\n"
            "            vec3 old_RGB = texColor.xyz;\n"
            "            bool doAdj = (0 == blendColorType) ||\n"
            "                (1 == blendColorType && old_RGB.x > (old_RGB.z + baseColorRangeOffset) && old_RGB.x > (old_RGB.y + baseColorRangeOffset)) ||\n"
            "                (2 == blendColorType && old_RGB.y > (old_RGB.x + baseColorRangeOffset) && old_RGB.y > (old_RGB.z + baseColorRangeOffset)) ||\n"
            "                (3 == blendColorType && old_RGB.z > (old_RGB.x + baseColorRangeOffset) && old_RGB.z > (old_RGB.y + baseColorRangeOffset));\n"
            "            if (doAdj) {\n"
            "                vec3 change_RGB = RGBtoHSV(old_RGB, HNumber, SNumber, VNumber);\n"
            "                vec3 new_RGB = HSVtoRGB(change_RGB);\n"
            "                texColor = vec4(new_RGB, texColor.a);\n"
            "            }\n"
            "        }\n"
            "        if (blendColorAdjust == 1) {\n"
            "            texColor = vec4(blendColor.r * texColor.r, blendColor.g * texColor.g, blendColor.b * texColor.b, texColor.a) * blendColor.a;\n"
            "        }\n"
            "    }\n"
            "    gl_FragColor = texColor;\n"
            "}";
        t = glsl_replace_func_def(s, "void main()", k_fast_adj_obj_main);
        free(s);
        s = t;
    }

    if (out_modified) {
        *out_modified = (strcmp(raw, s) != 0) ? 1 : 0;
    }
    return s;
}

void gl_shim_ShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
    if (count <= 0 || !string) {
        glShaderSource(shader, count, string, length);
        return;
    }

    size_t total = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i]) continue;
        size_t len = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
        total += len;
    }

    char *concat = (char *)malloc(total + 1u);
    if (!concat) {
        glShaderSource(shader, count, string, length);
        return;
    }
    size_t pos = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i]) continue;
        size_t len = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
        memcpy(concat + pos, string[i], len);
        pos += len;
    }
    concat[pos] = '\0';

    int modified = 0;
    char *clean = ng_preprocess_glsl(concat, &modified);
    free(concat);

    g_shader_src_calls++;
    if (modified) g_shader_preprocessed++;

    const GLchar *src_ptr = clean;
    GLint src_len = (GLint)strlen(clean);
#ifdef NG_TEST_HARNESS
    remember_shader_src(shader, clean, modified);
#endif
    glShaderSource(shader, 1, &src_ptr, &src_len);
    free(clean);
}

void gl_shim_CompileShader(GLuint shader) {
    uint64_t t0 = sceKernelGetProcessTimeWide();
    glCompileShader(shader);
    uint64_t dt_us = sceKernelGetProcessTimeWide() - t0;
    g_shader_compile_us += dt_us;

    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        g_shader_compile_fail++;
        char info[1024];
        GLsizei ilen = 0;
        memset(info, 0, sizeof(info));
        glGetShaderInfoLog(shader, (GLsizei)sizeof(info) - 1, &ilen, info);
        LOGE("[SHADER] Compile FAILED shader=%u (fail=%u ok=%u dt=%.1fms): %s",
             (unsigned)shader, (unsigned)g_shader_compile_fail,
             (unsigned)g_shader_compile_ok, (double)dt_us / 1000.0, info);
#ifdef NG_TEST_HARNESS
        const NgShaderSrcSlot *slot = lookup_shader_slot(shader);
        if (slot && slot->src) {
            LOGE("[SHADER] Failing preprocessed source:\n%.1200s", slot->src);
        }
#endif
        ng_log_flush();
    } else {
        g_shader_compile_ok++;
        if (g_shader_compile_ok == 1 || (g_shader_compile_ok % 8u) == 0u || dt_us >= 20000ULL) {
            LOGI("[SHADER] compile ok=%u fail=%u src=%u preprocessed=%u last=%.1fms total=%.1fms",
                 (unsigned)g_shader_compile_ok, (unsigned)g_shader_compile_fail,
                 (unsigned)g_shader_src_calls, (unsigned)g_shader_preprocessed,
                 (double)dt_us / 1000.0, (double)g_shader_compile_us / 1000.0);
        }
    }
}

void gl_shim_DeleteProgram(GLuint program) {
    if (program == 0) return;
    glDeleteProgram(program);
}

void gl_shim_GetIntegerv(GLenum pname, GLint *params) {
    if (!params) return;
    /* Handle standard GLES2 query enums unsupported by vitaGL get_info.c to prevent GL_INVALID_ENUM */
    switch (pname) {
        case GL_SUBPIXEL_BITS:
            *params = 4;
            return;
        case GL_ALIASED_POINT_SIZE_RANGE:
            params[0] = 1;
            params[1] = 64;
            return;
        case GL_ALIASED_LINE_WIDTH_RANGE:
            params[0] = 1;
            params[1] = 16;
            return;
        case GL_SAMPLE_BUFFERS:
        case GL_SAMPLES:
            *params = 0;
            return;
        case GL_IMPLEMENTATION_COLOR_READ_TYPE:
            *params = GL_UNSIGNED_BYTE;
            return;
        case GL_IMPLEMENTATION_COLOR_READ_FORMAT:
            *params = GL_RGBA;
            return;
        case GL_SHADER_COMPILER:
            *params = GL_TRUE;
            return;
        default:
            break;
    }

    glGetIntegerv(pname, params);
    if (pname == GL_MAX_TEXTURE_SIZE && *params < 2048) {
        *params = 4096;
    }
}

const GLubyte *gl_shim_GetString(GLenum name) {
    const GLubyte *s = glGetString(name);
    if (s) return s;
    switch (name) {
        case GL_VENDOR:     return (const GLubyte *)"Imagination Technologies";
        case GL_RENDERER:   return (const GLubyte *)"PowerVR SGX543MP4+ (vitaGL)";
        case GL_VERSION:    return (const GLubyte *)"OpenGL ES 2.0 vitaGL";
        case GL_EXTENSIONS: return (const GLubyte *)"GL_OES_rgb8_rgba8 GL_OES_texture_npot";
        default:            return (const GLubyte *)"";
    }
}
