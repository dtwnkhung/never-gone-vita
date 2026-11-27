/*
 * vita_overlay.c — vitaGL 2D loading progress bar, boot stage text, and optional
 * SELECT+L [PERF]/[MEM] HUD for Never Gone (NVGN00001).
 *
 * Uses a self-contained 2D shader + dynamic VBO + 5x7 uppercase bitmap font,
 * saving and restoring ONLY vitaGL-verified GL state queries (0 GL_INVALID_*).
 */
#include "reimpl/vita_overlay.h"
#include "reimpl/logger.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <vitaGL.h>

#define OVL_SCREEN_W  960.0f
#define OVL_SCREEN_H  544.0f
#define OVL_MAX_VERTS 16384

typedef struct {
    float   x, y, z, w;
    uint8_t r, g, b, a;
} OvlVert;

typedef struct {
    GLint     fbo;
    GLint     program;
    GLint     array_buf;
    GLint     elem_buf;
    GLint     vp[4];
    GLint     sc[4];
    GLint     blend_src_rgb;
    GLint     blend_dst_rgb;
    GLint     blend_src_a;
    GLint     blend_dst_a;
    GLint     depth_mask;
    GLint     color_mask[4];
    GLboolean scissor_en;
    GLboolean depth_en;
    GLboolean cull_en;
    GLboolean stencil_en;
    GLboolean blend_en;
    GLint     attrib_en[4];
    GLint     attrib_size[4];
    GLint     attrib_type[4];
    GLint     attrib_norm[4];
    GLint     attrib_stride[4];
    GLint     attrib_vbo[4];
    void     *attrib_ptr[4];
} OvlSavedGL;

static OvlVert g_verts[OVL_MAX_VERTS];
static int     g_nverts          = 0;
static GLuint  g_ovl_prog        = 0;
static GLuint  g_ovl_vbo         = 0;
static GLint   g_loc_pos         = 0;
static GLint   g_loc_col         = 1;
static int     g_ovl_ready       = 0;
static int     g_overlay_enabled = 0;
static int     g_loading_active  = 0;

/* Compact 5x7 uppercase bitmap font (ASCII 32..95, 5 columns per char, bit 0 = top row) */
static const uint8_t g_font5x7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' 32 */
    {0x00,0x00,0x5F,0x00,0x00}, /* '!' 33 */
    {0x00,0x07,0x00,0x07,0x00}, /* '"' 34 */
    {0x14,0x7F,0x14,0x7F,0x14}, /* '#' 35 */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' 36 */
    {0x23,0x13,0x08,0x64,0x62}, /* '%' 37 */
    {0x36,0x49,0x55,0x22,0x50}, /* '&' 38 */
    {0x00,0x05,0x03,0x00,0x00}, /* ''' 39 */
    {0x00,0x1C,0x22,0x41,0x00}, /* '(' 40 */
    {0x00,0x41,0x22,0x1C,0x00}, /* ')' 41 */
    {0x14,0x08,0x3E,0x08,0x14}, /* '*' 42 */
    {0x08,0x08,0x3E,0x08,0x08}, /* '+' 43 */
    {0x00,0x50,0x30,0x00,0x00}, /* ',' 44 */
    {0x08,0x08,0x08,0x08,0x08}, /* '-' 45 */
    {0x00,0x60,0x60,0x00,0x00}, /* '.' 46 */
    {0x20,0x10,0x08,0x04,0x02}, /* '/' 47 */
    {0x3E,0x51,0x49,0x45,0x3E}, /* '0' 48 */
    {0x00,0x42,0x7F,0x40,0x00}, /* '1' 49 */
    {0x42,0x61,0x51,0x49,0x46}, /* '2' 50 */
    {0x21,0x41,0x45,0x4B,0x31}, /* '3' 51 */
    {0x18,0x14,0x12,0x7F,0x10}, /* '4' 52 */
    {0x27,0x45,0x45,0x45,0x39}, /* '5' 53 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* '6' 54 */
    {0x01,0x71,0x09,0x05,0x03}, /* '7' 55 */
    {0x36,0x49,0x49,0x49,0x36}, /* '8' 56 */
    {0x06,0x49,0x49,0x29,0x1E}, /* '9' 57 */
    {0x00,0x36,0x36,0x00,0x00}, /* ':' 58 */
    {0x00,0x56,0x36,0x00,0x00}, /* ';' 59 */
    {0x08,0x14,0x22,0x41,0x00}, /* '<' 60 */
    {0x14,0x14,0x14,0x14,0x14}, /* '=' 61 */
    {0x00,0x41,0x22,0x14,0x08}, /* '>' 62 */
    {0x02,0x01,0x51,0x09,0x06}, /* '?' 63 */
    {0x32,0x49,0x79,0x41,0x3E}, /* '@' 64 */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' 65 */
    {0x7F,0x49,0x49,0x49,0x36}, /* 'B' 66 */
    {0x3E,0x41,0x41,0x41,0x22}, /* 'C' 67 */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' 68 */
    {0x7F,0x49,0x49,0x49,0x41}, /* 'E' 69 */
    {0x7F,0x09,0x09,0x09,0x01}, /* 'F' 70 */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' 71 */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' 72 */
    {0x00,0x41,0x7F,0x41,0x00}, /* 'I' 73 */
    {0x20,0x40,0x41,0x3F,0x01}, /* 'J' 74 */
    {0x7F,0x08,0x14,0x22,0x41}, /* 'K' 75 */
    {0x7F,0x40,0x40,0x40,0x40}, /* 'L' 76 */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' 77 */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' 78 */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' 79 */
    {0x7F,0x09,0x09,0x09,0x06}, /* 'P' 80 */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' 81 */
    {0x7F,0x09,0x19,0x29,0x46}, /* 'R' 82 */
    {0x46,0x49,0x49,0x49,0x31}, /* 'S' 83 */
    {0x01,0x01,0x7F,0x01,0x01}, /* 'T' 84 */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' 85 */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' 86 */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' 87 */
    {0x63,0x14,0x08,0x14,0x63}, /* 'X' 88 */
    {0x07,0x08,0x70,0x08,0x07}, /* 'Y' 89 */
    {0x61,0x51,0x49,0x45,0x43}, /* 'Z' 90 */
    {0x00,0x7F,0x41,0x41,0x00}, /* '[' 91 */
    {0x02,0x04,0x08,0x10,0x20}, /* '\' 92 */
    {0x00,0x41,0x41,0x7F,0x00}, /* ']' 93 */
    {0x04,0x02,0x01,0x02,0x04}, /* '^' 94 */
    {0x40,0x40,0x40,0x40,0x40}, /* '_' 95 */
};

static const char *k_ovl_vs =
    "attribute highp vec4 a_pos;\n"
    "attribute lowp vec4 a_col;\n"
    "varying lowp vec4 v_col;\n"
    "void main() {\n"
    "    gl_Position = a_pos;\n"
    "    v_col = a_col;\n"
    "}\n";

static const char *k_ovl_fs =
    "precision mediump float;\n"
    "varying lowp vec4 v_col;\n"
    "void main() {\n"
    "    gl_FragColor = v_col;\n"
    "}\n";

void vita_overlay_init(void) {
    if (g_ovl_ready) return;

    GLuint vs = glCreateShader(GL_VERTEX_SHADER);
    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(vs, 1, &k_ovl_vs, NULL);
    glCompileShader(vs);
    glShaderSource(fs, 1, &k_ovl_fs, NULL);
    glCompileShader(fs);

    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_col");
    glLinkProgram(p);

    GLint ok = GL_FALSE;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    glDeleteShader(fs);

    if (ok == GL_TRUE) {
        g_ovl_prog = p;
        g_loc_pos = glGetAttribLocation(p, "a_pos");
        g_loc_col = glGetAttribLocation(p, "a_col");
        if (g_loc_pos < 0) g_loc_pos = 0;
        if (g_loc_col < 0) g_loc_col = 1;
        glGenBuffers(1, &g_ovl_vbo);
        g_ovl_ready = 1;
        LOGI("[OVERLAY] 2D vitaGL overlay ready (prog=%u vbo=%u pos=%d col=%d)",
             (unsigned)g_ovl_prog, (unsigned)g_ovl_vbo, (int)g_loc_pos, (int)g_loc_col);
    } else {
        glDeleteProgram(p);
        LOGW("[OVERLAY] 2D overlay shader link failed");
    }
}

void vita_overlay_toggle(void) {
    g_overlay_enabled = !g_overlay_enabled;
    LOGI("[OVERLAY] HUD %s", g_overlay_enabled ? "enabled" : "disabled");
}

int vita_overlay_is_enabled(void) {
    return g_overlay_enabled;
}

static inline float px_to_ndc_x(float x) { return (x / OVL_SCREEN_W) * 2.0f - 1.0f; }
static inline float px_to_ndc_y(float y) { return 1.0f - (y / OVL_SCREEN_H) * 2.0f; }

static void ovl_rect(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (g_nverts + 6 > OVL_MAX_VERTS) return;
    float x0 = px_to_ndc_x(x), x1 = px_to_ndc_x(x + w);
    float y0 = px_to_ndc_y(y), y1 = px_to_ndc_y(y + h);
    OvlVert *v = &g_verts[g_nverts];
    v[0] = (OvlVert){ x0, y0, 0.0f, 1.0f, r, g, b, a };
    v[1] = (OvlVert){ x1, y0, 0.0f, 1.0f, r, g, b, a };
    v[2] = (OvlVert){ x1, y1, 0.0f, 1.0f, r, g, b, a };
    v[3] = (OvlVert){ x0, y0, 0.0f, 1.0f, r, g, b, a };
    v[4] = (OvlVert){ x1, y1, 0.0f, 1.0f, r, g, b, a };
    v[5] = (OvlVert){ x0, y1, 0.0f, 1.0f, r, g, b, a };
    g_nverts += 6;
}

static void ovl_rect_grad_v(float x, float y, float w, float h,
                            uint8_t r0, uint8_t g0, uint8_t b0, uint8_t a0,
                            uint8_t r1, uint8_t g1, uint8_t b1, uint8_t a1) {
    if (g_nverts + 6 > OVL_MAX_VERTS) return;
    float x0 = px_to_ndc_x(x), x1 = px_to_ndc_x(x + w);
    float y0 = px_to_ndc_y(y), y1 = px_to_ndc_y(y + h);
    OvlVert *v = &g_verts[g_nverts];
    v[0] = (OvlVert){ x0, y0, 0.0f, 1.0f, r0, g0, b0, a0 };
    v[1] = (OvlVert){ x1, y0, 0.0f, 1.0f, r0, g0, b0, a0 };
    v[2] = (OvlVert){ x1, y1, 0.0f, 1.0f, r1, g1, b1, a1 };
    v[3] = (OvlVert){ x0, y0, 0.0f, 1.0f, r0, g0, b0, a0 };
    v[4] = (OvlVert){ x1, y1, 0.0f, 1.0f, r1, g1, b1, a1 };
    v[5] = (OvlVert){ x0, y1, 0.0f, 1.0f, r1, g1, b1, a1 };
    g_nverts += 6;
}

static void ovl_text(float x, float y, float scale, const char *txt,
                     uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!txt) return;
    float cx = x;
    for (const char *p = txt; *p; p++) {
        int ch = toupper((unsigned char)*p);
        if (ch >= 32 && ch <= 95) {
            const uint8_t *cols = g_font5x7[ch - 32];
            for (int col = 0; col < 5; col++) {
                uint8_t bits = cols[col];
                if (!bits) continue;
                int row = 0;
                while (row < 7) {
                    if (bits & (1u << row)) {
                        int run = 1;
                        while (row + run < 7 && (bits & (1u << (row + run)))) run++;
                        ovl_rect(cx + (float)col * scale, y + (float)row * scale,
                                 scale, (float)run * scale, r, g, b, a);
                        row += run;
                    } else {
                        row++;
                    }
                }
            }
        }
        cx += 6.0f * scale;
    }
}

static float ovl_text_width(const char *txt, float scale) {
    if (!txt || !txt[0]) return 0.0f;
    size_t len = strlen(txt);
    return (float)len * 6.0f * scale - scale;
}

static void save_gl_state(OvlSavedGL *s) {
    memset(s, 0, sizeof(*s));
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s->fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->array_buf);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &s->elem_buf);
    glGetIntegerv(GL_VIEWPORT, s->vp);
    glGetIntegerv(GL_SCISSOR_BOX, s->sc);
    glGetIntegerv(GL_BLEND_SRC_RGB, &s->blend_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &s->blend_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &s->blend_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &s->blend_dst_a);
    glGetIntegerv(GL_DEPTH_WRITEMASK, &s->depth_mask);
    glGetIntegerv(GL_COLOR_WRITEMASK, s->color_mask);

    s->scissor_en = glIsEnabled(GL_SCISSOR_TEST);
    s->depth_en   = glIsEnabled(GL_DEPTH_TEST);
    s->cull_en    = glIsEnabled(GL_CULL_FACE);
    s->stencil_en = glIsEnabled(GL_STENCIL_TEST);
    s->blend_en   = glIsEnabled(GL_BLEND);

    for (GLuint a = 0; a < 4; a++) {
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_ENABLED,        &s->attrib_en[a]);
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_SIZE,           &s->attrib_size[a]);
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_TYPE,           &s->attrib_type[a]);
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,     &s->attrib_norm[a]);
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_STRIDE,         &s->attrib_stride[a]);
        glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &s->attrib_vbo[a]);
        glGetVertexAttribPointerv(a, GL_VERTEX_ATTRIB_ARRAY_POINTER,  &s->attrib_ptr[a]);
    }
}

static void restore_gl_state(const OvlSavedGL *s) {
    for (GLuint a = 0; a < 4; a++) {
        if (s->attrib_size[a] >= 1 && s->attrib_size[a] <= 4 && s->attrib_stride[a] >= 0) {
            glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s->attrib_vbo[a]);
            glVertexAttribPointer(a, s->attrib_size[a], (GLenum)s->attrib_type[a],
                                  s->attrib_norm[a] ? GL_TRUE : GL_FALSE,
                                  (GLsizei)s->attrib_stride[a], s->attrib_ptr[a]);
        }
        if (s->attrib_en[a]) glEnableVertexAttribArray(a);
        else                 glDisableVertexAttribArray(a);
    }

    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)s->array_buf);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)s->elem_buf);
    glUseProgram((GLuint)s->program);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)s->fbo);
    glViewport(s->vp[0], s->vp[1], s->vp[2], s->vp[3]);
    if (s->scissor_en) {
        glScissor(s->sc[0], s->sc[1], s->sc[2], s->sc[3]);
        if (!glIsEnabled(GL_SCISSOR_TEST)) glEnable(GL_SCISSOR_TEST);
    } else if (glIsEnabled(GL_SCISSOR_TEST)) {
        glDisable(GL_SCISSOR_TEST);
    }
    if (s->depth_en != glIsEnabled(GL_DEPTH_TEST)) {
        if (s->depth_en) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    }
    if (s->cull_en != glIsEnabled(GL_CULL_FACE)) {
        if (s->cull_en) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    }
    if (s->stencil_en != glIsEnabled(GL_STENCIL_TEST)) {
        if (s->stencil_en) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
    }
    if (s->blend_en != glIsEnabled(GL_BLEND)) {
        if (s->blend_en) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    }

    glDepthMask(s->depth_mask ? GL_TRUE : GL_FALSE);
    glColorMask(s->color_mask[0] ? GL_TRUE : GL_FALSE,
                s->color_mask[1] ? GL_TRUE : GL_FALSE,
                s->color_mask[2] ? GL_TRUE : GL_FALSE,
                s->color_mask[3] ? GL_TRUE : GL_FALSE);
    glBlendFuncSeparate((GLenum)s->blend_src_rgb, (GLenum)s->blend_dst_rgb,
                        (GLenum)s->blend_src_a,   (GLenum)s->blend_dst_a);
}

static void ovl_flush(int clear_first, int save_restore) {
    if (!g_ovl_ready || g_nverts <= 0) {
        g_nverts = 0;
        return;
    }

    OvlSavedGL saved;
    if (save_restore) save_gl_state(&saved);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (clear_first) {
        /* Call glClear FIRST so vitaGL invokes scene_reset() / sceGxmBeginScene()
         * BEFORE any sceGxm state mutation, avoiding out-of-scene state corruption. */
        glClearColor(0.04f, 0.03f, 0.05f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    if (glIsEnabled(GL_SCISSOR_TEST)) glDisable(GL_SCISSOR_TEST);
    if (glIsEnabled(GL_DEPTH_TEST))   glDisable(GL_DEPTH_TEST);
    if (glIsEnabled(GL_CULL_FACE))    glDisable(GL_CULL_FACE);
    if (glIsEnabled(GL_STENCIL_TEST)) glDisable(GL_STENCIL_TEST);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, (GLsizei)OVL_SCREEN_W, (GLsizei)OVL_SCREEN_H);

    glUseProgram(g_ovl_prog);
    for (GLuint a = 0; a < 4; a++) {
        if ((GLint)a != g_loc_pos && (GLint)a != g_loc_col) {
            glDisableVertexAttribArray(a);
        }
    }

    glBindBuffer(GL_ARRAY_BUFFER, g_ovl_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)g_nverts * sizeof(OvlVert)),
                 g_verts, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray((GLuint)g_loc_pos);
    glEnableVertexAttribArray((GLuint)g_loc_col);
    glVertexAttribPointer((GLuint)g_loc_pos, 4, GL_FLOAT, GL_FALSE,
                          (GLsizei)sizeof(OvlVert), (const void *)0);
    glVertexAttribPointer((GLuint)g_loc_col, 4, GL_UNSIGNED_BYTE, GL_TRUE,
                          (GLsizei)sizeof(OvlVert), (const void *)16);
    glDrawArrays(GL_TRIANGLES, 0, g_nverts);

    if (save_restore) {
        restore_gl_state(&saved);
    } else {
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDisableVertexAttribArray((GLuint)g_loc_pos);
        glDisableVertexAttribArray((GLuint)g_loc_col);
        glUseProgram(0);
    }
    g_nverts = 0;
}

void vita_overlay_draw_hud(float fps, float avg_ms, float max_ms,
                           uint32_t free_lpddr_mb, uint32_t free_cdram_mb,
                           uint32_t heap_used_mb) {
    if (!g_ovl_ready) return;
    g_nverts = 0;

    char l1[96], l2[96];
    snprintf(l1, sizeof(l1), "FPS:%4.1f  AVG:%4.1fMS  MAX:%4.1fMS",
             (double)fps, (double)avg_ms, (double)max_ms);
    snprintf(l2, sizeof(l2), "LPDDR:%uMB  CDRAM:%uMB  HEAP:%uMB",
             (unsigned)free_lpddr_mb, (unsigned)free_cdram_mb, (unsigned)heap_used_mb);

    float sc = 1.4f;
    float w1 = ovl_text_width(l1, sc);
    float w2 = ovl_text_width(l2, sc);
    float bw = (w1 > w2 ? w1 : w2) + 16.0f;
    float bh = 36.0f;
    float bx = (OVL_SCREEN_W - bw) * 0.5f;
    float by = 6.0f;

    ovl_rect(bx, by, bw, bh, 12, 8, 14, 195);
    ovl_rect(bx, by, bw, 2.0f, 196, 44, 58, 230);

    uint8_t fr = (fps >= 55.0f) ? 110 : (fps >= 28.0f ? 245 : 255);
    uint8_t fg = (fps >= 55.0f) ? 245 : (fps >= 28.0f ? 205 : 100);
    uint8_t fb = (fps >= 55.0f) ? 140 : (fps >= 28.0f ? 90  : 90);
    ovl_text(bx + 8.0f, by + 6.0f, sc, l1, fr, fg, fb, 255);
    ovl_text(bx + 8.0f, by + 20.0f, sc, l2, 224, 210, 200, 245);

    ovl_flush(0, 1);
}

void vita_overlay_loading_begin(void) {
    g_loading_active = 1;
}

void vita_overlay_loading_set_stage(const char *stage, int pct, int present_now) {
    LOGI("[BOOT-STAGE] %3d%% %s", pct, stage ? stage : "");
    if (!g_ovl_ready) return;

    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    float progress01 = (float)pct / 100.0f;

    g_nverts = 0;

    /* Gothic obsidian-to-crimson background gradient */
    ovl_rect_grad_v(0.0f, 0.0f, 960.0f, 544.0f, 10, 8, 14, 255, 24, 12, 18, 255);
    /* Subtle crimson horizon glow */
    ovl_rect_grad_v(0.0f, 165.0f, 960.0f, 115.0f, 22, 10, 16, 0, 82, 18, 28, 72);
    ovl_rect_grad_v(0.0f, 280.0f, 960.0f, 115.0f, 82, 18, 28, 72, 16, 8, 12, 0);

    /* Top & bottom gothic accent rules */
    ovl_rect(80.0f, 66.0f, 800.0f, 2.0f, 188, 42, 56, 175);
    ovl_rect(80.0f, 476.0f, 800.0f, 2.0f, 188, 42, 56, 125);

    /* Title */
    const char *title = "NEVER GONE";
    float tw = ovl_text_width(title, 6.0f);
    ovl_text((960.0f - tw) * 0.5f + 2.0f, 146.0f, 6.0f, title, 120, 20, 32, 225);
    ovl_text((960.0f - tw) * 0.5f, 144.0f, 6.0f, title, 244, 232, 220, 255);

    const char *sub = "PS VITA PORT  -  NVGN00001";
    float sw = ovl_text_width(sub, 2.2f);
    ovl_text((960.0f - sw) * 0.5f, 206.0f, 2.2f, sub, 224, 178, 112, 240);

    /* Stage label above bar */
    if (stage && stage[0]) {
        float lw = ovl_text_width(stage, 2.1f);
        ovl_text((960.0f - lw) * 0.5f, 286.0f, 2.1f, stage, 236, 224, 218, 255);
    }

    /* Progress bar frame */
    float bx = 180.0f, by = 322.0f, bw = 600.0f, bh = 22.0f;
    ovl_rect(bx - 2.0f, by - 2.0f, bw + 4.0f, bh + 4.0f, 200, 52, 66, 215);
    ovl_rect(bx, by, bw, bh, 16, 10, 14, 255);
    float fill_w = (bw - 4.0f) * progress01;
    if (fill_w > 2.0f) {
        ovl_rect_grad_v(bx + 2.0f, by + 2.0f, fill_w, bh - 4.0f,
                        232, 74, 72, 255, 142, 20, 32, 255);
    }

    /* Percentage readout */
    char pct_buf[16];
    snprintf(pct_buf, sizeof(pct_buf), "%d%%", pct);
    ovl_text(bx + bw + 14.0f, by + 4.0f, 2.0f, pct_buf, 238, 198, 138, 255);

    const char *hint = "DIRECT-OBB VFS  |  SELECT+L: HUD  |  SELECT+START: EXIT";
    float hw = ovl_text_width(hint, 1.4f);
    ovl_text((960.0f - hw) * 0.5f, 444.0f, 1.4f, hint, 172, 148, 152, 215);

    ovl_flush(1, 0);
    if (present_now) {
        vglSwapBuffers(GL_FALSE);
    }
}

void vita_overlay_loading_on_frame(uint32_t frame_idx) {
    if (g_loading_active && frame_idx >= 1) {
        vita_overlay_loading_end(frame_idx, "first_game_frame");
    }
}

void vita_overlay_loading_end(uint32_t frame_idx, const char *reason) {
    if (!g_loading_active) return;
    g_loading_active = 0;
    LOGI("[BOOT-STAGE] Loading overlay ended at frame=%u (%s)",
         (unsigned)frame_idx, reason ? reason : "done");
}

int vita_overlay_loading_is_active(void) {
    return g_loading_active;
}
