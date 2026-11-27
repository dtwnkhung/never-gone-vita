#ifndef NG_JNI_H
#define NG_JNI_H

#include <FalsoJNI.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ng_edittext_result_fn)(JNIEnv *env, jclass cls, jbyteArray utf8Bytes);

void     ng_jni_init(void);
void     ng_jni_set_edittext_cb(ng_edittext_result_fn fn);
uint64_t ng_jni_get_target_frame_us(void);

#ifdef __cplusplus
}
#endif

#endif /* NG_JNI_H */
