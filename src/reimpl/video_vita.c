/*
 * video_vita.c — Video handler for TJ_P_01.playVideo("enemy/enemy_video/enemy10_01.mp4").
 * Verifies asset presence in OBB and queues Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo
 * so GameSceneUI::playVideoDone() clears m_bIsPlayingVideo without blocking or soft-locking.
 */
#include "reimpl/video_vita.h"
#include "reimpl/bionic_io.h"
#include "reimpl/logger.h"

#include <stddef.h>
#include <stdint.h>

static ng_send_info_fn g_send_info_cb   = NULL;
static volatile int    g_finish_pending = 0;

void video_vita_set_done_cb(ng_send_info_fn fn) {
    __atomic_store_n(&g_send_info_cb, fn, __ATOMIC_RELEASE);
}

void video_vita_play(const char *rel_path) {
    int64_t off = 0;
    uint32_t sz = 0;
    uint16_t method = 0;
    int in_obb = (rel_path && bionic_io_obb_lookup(rel_path, &off, &sz, &method) == 0);
    LOGI("[VIDEO] TJ_P_01.playVideo(\"%s\") (obb=%s, %u B) -> queueing non-blocking SendInfo completion",
         rel_path ? rel_path : "(null)", in_obb ? "found" : "missing", (unsigned)sz);
    __atomic_store_n(&g_finish_pending, 1, __ATOMIC_RELEASE);
}

void video_vita_tick(void) {
    if (__atomic_exchange_n(&g_finish_pending, 0, __ATOMIC_ACQ_REL) != 0) {
        ng_send_info_fn cb = __atomic_load_n(&g_send_info_cb, __ATOMIC_ACQUIRE);
        if (cb) {
            jstring msg = jni->NewStringUTF(&jni, "send info seccesfully!");
            LOGI("[VIDEO] Dispatching Cocos2dxHelper_SendInfo -> GameSceneUI::playVideoDone()");
            cb(&jni, NULL, msg);
        } else {
            LOGW("[VIDEO] SendInfo callback not registered!");
        }
    }
}
