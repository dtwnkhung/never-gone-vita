/*
 * egl_shim.c — vitaGL initialization, swap loop, 7 softfp pcs("aapcs") GLES2
 * trampolines, and M1 GLSL ES 1.00 sanitizer/diagnostic hooks for Never Gone.
 */
#include "reimpl/egl_shim.h"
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
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_DISPLAY_W 960
#define NG_DISPLAY_H 544

static int      g_vgl_inited = 0;
static uint32_t g_swap_count = 0;

/* Rolling 2.0-second FPS & memory metrics */
static uint64_t g_prev_swap_us     = 0;
static uint64_t g_fps_win_start_us = 0;
static uint32_t g_fps_win_swap     = 0;
static uint64_t g_fps_win_max_us   = 0;

/* Track last preprocessed shader source per shader handle for diagnostic dump on error */
#define NG_SHADER_LOG_SLOTS 128
typedef struct {
    GLuint shader;
    char  *src;
} NgShaderSrcSlot;
static NgShaderSrcSlot g_shader_srcs[NG_SHADER_LOG_SLOTS];

static void remember_shader_src(GLuint shader, const char *src) {
    int empty = -1;
    for (int i = 0; i < NG_SHADER_LOG_SLOTS; i++) {
        if (g_shader_srcs[i].shader == shader) {
            free(g_shader_srcs[i].src);
            g_shader_srcs[i].src = src ? strdup(src) : NULL;
            return;
        }
        if (empty < 0 && g_shader_srcs[i].shader == 0) empty = i;
    }
    int slot = (empty >= 0) ? empty : (int)(shader % NG_SHADER_LOG_SLOTS);
    free(g_shader_srcs[slot].src);
    g_shader_srcs[slot].shader = shader;
    g_shader_srcs[slot].src    = src ? strdup(src) : NULL;
}

static const char *lookup_shader_src(GLuint shader) {
    for (int i = 0; i < NG_SHADER_LOG_SLOTS; i++) {
        if (g_shader_srcs[i].shader == shader) return g_shader_srcs[i].src;
    }
    return NULL;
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

    /* M0 Budget (§4.2/§4.3): legacy=1MB, ram=36MB, cdram=80MB, phycont=16MB, circular=8MB */
    LOGI("[EGL] Initializing vitaGL (%dx%d, legacy=1MB, ram=36MB, cdram=80MB, phycont=16MB, circular=8MB)...",
         NG_DISPLAY_W, NG_DISPLAY_H);

    vglSetSemanticBindingMode(VGL_MODE_POSTPONED);
    vglUseExtraMem(GL_TRUE);
    vglSetShaderCachePath(DATA_PATH "shader_cache");
    vglSetCircularPoolSize(8 * 1024 * 1024);

    GLboolean res_fallback = vglInitWithCustomSizes(
        0x100000,               /* 1 MB legacy pool */
        NG_DISPLAY_W, NG_DISPLAY_H,
        36 * 1024 * 1024,       /* 36 MB LPDDR2 GPU pool */
        80 * 1024 * 1024,       /* 80 MB CDRAM VRAM pool */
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

    vita_overlay_init();
#ifdef NG_TEST_HARNESS
    test_harness_init();
#endif
}

int egl_shim_is_initialized(void) { return g_vgl_inited; }
int egl_shim_get_display_width(void) { return NG_DISPLAY_W; }
int egl_shim_get_display_height(void) { return NG_DISPLAY_H; }
uint32_t egl_shim_get_swap_count(void) { return g_swap_count; }

void egl_shim_swap_buffers(void) {
    if (!g_vgl_inited) return;

    uint32_t swap_idx = ++g_swap_count;
    uint64_t now = sceKernelGetProcessTimeWide();

    if (swap_idx == 1) {
        g_fps_win_start_us = now;
        g_prev_swap_us = now;
        g_fps_win_swap = 1;
        g_fps_win_max_us = 0;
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

            SceKernelFreeMemorySizeInfo mi;
            memset(&mi, 0, sizeof(mi));
            mi.size = sizeof(mi);
            uint32_t lpddr_mb = 0, cdram_mb = 0;
            if (sceKernelGetFreeMemorySize(&mi) >= 0) {
                lpddr_mb = (uint32_t)(mi.size_user / (1024u * 1024u));
                cdram_mb = (uint32_t)(mi.size_cdram / (1024u * 1024u));
            }
            struct mallinfo heap = mallinfo();
            uint32_t heap_mb = (uint32_t)((size_t)heap.uordblks / (1024u * 1024u));

            LOGI("[PERF] swap=%u fps=%.1f avg=%.1fms max=%.1fms lpddr=%uMB cdram=%uMB heap=%uMB",
                 (unsigned)swap_idx, fps, avg_ms, max_ms,
                 (unsigned)lpddr_mb, (unsigned)cdram_mb, (unsigned)heap_mb);

            g_fps_win_start_us = now;
            g_fps_win_swap = swap_idx;
            g_fps_win_max_us = 0;
        }
        g_prev_swap_us = now;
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
 * GLSL ES 1.00 Preprocessor (M0_SYSTEMS.md §1.5) & Shader Compile Diagnostics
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

/* Pass 2: strip illegal GLSL ES 1.00 float 'f'/'F' suffixes (e.g. 0.3f -> 0.3) */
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
                /* Copy digits + '.' */
                memcpy(out + w, src + i, j - i);
                w += (j - i);
                /* Normalize trailing dot like "3." -> "3.0" */
                if (j == frac_start && (j >= slen || !is_ident_char(src[j]))) {
                    out[w++] = '0';
                }
                /* Exponent */
                if (j < slen && (src[j] == 'e' || src[j] == 'E')) {
                    size_t e0 = j++;
                    if (j < slen && (src[j] == '+' || src[j] == '-')) j++;
                    while (j < slen && isdigit((unsigned char)src[j])) j++;
                    memcpy(out + w, src + e0, j - e0);
                    w += (j - e0);
                }
                /* Strip trailing f/F */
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

static char *ng_preprocess_glsl(const char *raw) {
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
    if (strstr(s, "vec4(a_position.xy,0,1)") != NULL) {
        t = str_replace_all(s, "vec4(a_position.xy,0,1)", "vec4(a_position.xy, 0.0, 1.0)");
        free(s); s = t;
    }
    if (strstr(s, "vec4(0, 0, 0, 0)") != NULL) {
        t = str_replace_all(s, "vec4(0, 0, 0, 0)", "vec4(0.0, 0.0, 0.0, 0.0)");
        free(s); s = t;
    }
    if (strstr(s, "aryAttenuation[g_iFilterTime]") != NULL) {
        t = str_replace_all(s, "aryAttenuation[g_iFilterTime]", "aryAttenuation[9]");
        free(s); s = t;
    }
    if (strstr(s, "if(g_glowColorIdx == 0)") != NULL) {
        t = str_replace_all(s, "if(g_glowColorIdx == 0)",
                            "gl_FragColor = vec4OrgColor;\nif(g_glowColorIdx == 0)");
        free(s); s = t;
    }
    if (strstr(s, "dir /= dist;") != NULL) {
        t = str_replace_all(s, "dir /= dist;", "dir /= max(dist, 0.0001);");
        free(s); s = t;
    }
    if (strstr(s, "toPixel / _ng_dist") != NULL) {
        t = str_replace_all(s, "toPixel / _ng_dist", "toPixel / max(_ng_dist, 0.0001)");
        free(s); s = t;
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

    char *clean = ng_preprocess_glsl(concat);
    free(concat);

    const GLchar *src_ptr = clean;
    GLint src_len = (GLint)strlen(clean);
    remember_shader_src(shader, clean);
    glShaderSource(shader, 1, &src_ptr, &src_len);
    free(clean);
}

void gl_shim_CompileShader(GLuint shader) {
    glCompileShader(shader);
    GLint status = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == GL_FALSE) {
        char info[1024];
        GLsizei ilen = 0;
        memset(info, 0, sizeof(info));
        glGetShaderInfoLog(shader, (GLsizei)sizeof(info) - 1, &ilen, info);
        LOGE("[GLSL] Compile FAILED for shader=%u: %s", (unsigned)shader, info);
        const char *src = lookup_shader_src(shader);
        if (src) {
            LOGE("[GLSL] Failing preprocessed source:\n%.1200s", src);
        }
        ng_log_flush();
    }
}

void gl_shim_DeleteProgram(GLuint program) {
    if (program == 0) return;
    glFinish();
    glDeleteProgram(program);
}

void gl_shim_GetIntegerv(GLenum pname, GLint *params) {
    if (!params) return;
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
