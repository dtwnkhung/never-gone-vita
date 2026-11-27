#ifndef NG_COCOS_BITMAP_H
#define NG_COCOS_BITMAP_H

#include <stddef.h>
#include <FalsoJNI.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ng_init_bitmap_dc_fn)(JNIEnv *env, jclass cls, jint width, jint height, jbyteArray pixels);

void cocos_bitmap_set_init_dc_cb(ng_init_bitmap_dc_fn fn);

void cocos_bitmap_create_text(const char *text, const char *font_name,
                              int font_size, int align_mask, int width, int height);
int  cocos_bitmap_get_font_size_for_height(int height);
void cocos_bitmap_get_string_with_ellipsis(const char *text, float max_width, float font_size,
                                           char *out_buf, size_t out_sz);

#ifdef __cplusplus
}
#endif

#endif /* NG_COCOS_BITMAP_H */
