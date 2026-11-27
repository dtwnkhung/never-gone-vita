#ifndef NG_VIDEO_VITA_H
#define NG_VIDEO_VITA_H

#include <FalsoJNI.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ng_send_info_fn)(JNIEnv *env, jclass cls, jstring msg);

void video_vita_set_done_cb(ng_send_info_fn fn);
void video_vita_play(const char *rel_path);
void video_vita_tick(void);

#ifdef __cplusplus
}
#endif

#endif /* NG_VIDEO_VITA_H */
