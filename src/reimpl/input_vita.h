#ifndef NG_INPUT_VITA_H
#define NG_INPUT_VITA_H

#include "loader/so_util.h"
#include <FalsoJNI.h>
#include <stdint.h>

#ifdef __arm__
#define NG_JNI_SOFTFP __attribute__((pcs("aapcs")))
#else
#define NG_JNI_SOFTFP
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Softfp pcs("aapcs") prototypes for the 3 scalar-float Java_* exports in libcocos2dcpp.so */
typedef NG_JNI_SOFTFP void (*ng_touches_single_fn)(JNIEnv *env, jclass cls, jint id, jfloat x, jfloat y);
typedef NG_JNI_SOFTFP void (*ng_sensor_changed_fn)(JNIEnv *env, jclass cls, jfloat x, jfloat y, jfloat z, jlong ts);

/* Pointer/integer-only input exports */
typedef void     (*ng_touches_multi_fn)(JNIEnv *env, jclass cls, jintArray ids, jfloatArray xs, jfloatArray ys);
typedef jboolean (*ng_key_down_fn)(JNIEnv *env, jclass cls, jint keyCode);

void     input_vita_init(so_module *mod_cocos, JNIEnv *env);
void     input_vita_poll(void);
uint32_t input_vita_get_buttons(void);

#ifdef __cplusplus
}
#endif

#endif /* NG_INPUT_VITA_H */
