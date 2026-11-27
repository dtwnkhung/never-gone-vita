/*
 * cocos_bitmap.c — M1 Cocos2dxBitmap bridge (fleshed out with stb_truetype + bundled TTF in M2).
 *
 * CRITICAL PIXEL BYTE ORDER (analysis/JNI_SURFACE.md §4.1):
 * Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC rotates every 32-bit word via ror #24
 * ([b0, b1, b2, b3] -> [b3, b0, b1, b2]) and marks m_bPreMulti = 1.
 * Premultiplied white pixels (a, a, a, a) are invariant under ror #24 and render cleanly!
 */
#include "reimpl/cocos_bitmap.h"
#include "reimpl/logger.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ng_init_bitmap_dc_fn g_init_dc_cb = NULL;

void cocos_bitmap_set_init_dc_cb(ng_init_bitmap_dc_fn fn) {
    __atomic_store_n(&g_init_dc_cb, fn, __ATOMIC_RELEASE);
}

void cocos_bitmap_create_text(const char *text, const char *font_name,
                              int font_size, int align_mask, int width, int height) {
    static int logged = 0;
    if (++logged <= 5) {
        LOGI("[BITMAP] createTextBitmap(\"%.40s\", font=\"%s\", sz=%d, align=0x%x, %dx%d) [M1 placeholder]",
             text ? text : "", font_name ? font_name : "", font_size, align_mask, width, height);
    }

    ng_init_bitmap_dc_fn cb = __atomic_load_n(&g_init_dc_cb, __ATOMIC_ACQUIRE);
    if (!cb) {
        LOGW("[BITMAP] nativeInitBitmapDC callback not wired!");
        return;
    }

    if (font_size < 8) font_size = 16;
    size_t len = text ? strlen(text) : 0;
    int out_w = (width > 0) ? width : (int)((len > 0 ? len : 1u) * (size_t)(font_size / 2 + 2));
    int out_h = (height > 0) ? height : (font_size + 4);
    if (out_w < 4) out_w = 4;
    if (out_h < 4) out_h = 4;
    if (out_w > 1024) out_w = 1024;
    if (out_h > 512)  out_h = 512;

    size_t nbytes = (size_t)out_w * (size_t)out_h * 4u;
    uint8_t *rgba = (uint8_t *)calloc(1, nbytes);
    if (!rgba) return;

    /* Emit premultiplied white (a, a, a, a) transparent background so ror #24 stays clean */
    jbyteArray jarr = jni->NewByteArray(&jni, (jsize)nbytes);
    if (jarr) {
        jni->SetByteArrayRegion(&jni, jarr, 0, (jsize)nbytes, (const jbyte *)rgba);
        cb(&jni, NULL, (jint)out_w, (jint)out_h, jarr);
        jni->DeleteGlobalRef(&jni, (jobject)jarr);
    }
    free(rgba);
}

int cocos_bitmap_get_font_size_for_height(int height) {
    int sz = (height * 3) / 4;
    return (sz >= 8) ? sz : 8;
}

void cocos_bitmap_get_string_with_ellipsis(const char *text, float max_width, float font_size,
                                           char *out_buf, size_t out_sz) {
    if (!out_buf || out_sz == 0) return;
    if (!text) { out_buf[0] = '\0'; return; }
    if (font_size < 1.0f) font_size = 16.0f;
    size_t max_chars = (max_width > 0.0f) ? (size_t)(max_width / (font_size * 0.55f)) : strlen(text);
    size_t len = strlen(text);
    if (len <= max_chars || max_chars == 0) {
        snprintf(out_buf, out_sz, "%s", text);
    } else if (max_chars > 3 && max_chars + 1 < out_sz) {
        memcpy(out_buf, text, max_chars - 3);
        memcpy(out_buf + max_chars - 3, "...", 4);
    } else {
        snprintf(out_buf, out_sz, "%.3s", text);
    }
}
