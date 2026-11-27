/*
 * input_vita.c — PS Vita front touch + hardware buttons -> Cocos2d-x JNI input exports.
 * Uses __attribute__((pcs("aapcs"))) for nativeTouchesBegin & nativeTouchesEnd!
 */
#include "reimpl/input_vita.h"
#include "reimpl/egl_shim.h"
#include "reimpl/logger.h"
#ifdef NG_TEST_HARNESS
#include "reimpl/test_harness.h"
#endif

#include <string.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>

#define MAX_TOUCH_POINTS 6
#define ANDROID_KEYCODE_BACK 4
#define ANDROID_KEYCODE_MENU 82

typedef struct {
    int   active;
    jint  id;
    float x;
    float y;
} TouchPoint;

static JNIEnv              *g_env             = NULL;
static ng_touches_single_fn g_fn_touch_begin  = NULL;
static ng_touches_single_fn g_fn_touch_end    = NULL;
static ng_touches_multi_fn  g_fn_touch_move   = NULL;
static ng_touches_multi_fn  g_fn_touch_cancel = NULL;
static ng_key_down_fn       g_fn_key_down     = NULL;

static float      g_touch_max_x = 1920.0f;
static float      g_touch_max_y = 1088.0f;
static uint32_t   g_buttons     = 0;
static uint32_t   g_prev_btns   = 0;
static TouchPoint g_prev_touch[MAX_TOUCH_POINTS];

void input_vita_init(so_module *mod_cocos, JNIEnv *env) {
    g_env = env;
    memset(g_prev_touch, 0, sizeof(g_prev_touch));

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

    SceTouchPanelInfo pinfo;
    memset(&pinfo, 0, sizeof(pinfo));
    if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &pinfo) >= 0 &&
        pinfo.maxAaX > 0 && pinfo.maxAaY > 0) {
        g_touch_max_x = (float)pinfo.maxAaX;
        g_touch_max_y = (float)pinfo.maxAaY;
    }

    if (mod_cocos) {
        g_fn_touch_begin  = (ng_touches_single_fn)so_symbol(mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesBegin");
        g_fn_touch_end    = (ng_touches_single_fn)so_symbol(mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesEnd");
        g_fn_touch_move   = (ng_touches_multi_fn)so_symbol(mod_cocos,  "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesMove");
        g_fn_touch_cancel = (ng_touches_multi_fn)so_symbol(mod_cocos,  "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesCancel");
        g_fn_key_down     = (ng_key_down_fn)so_symbol(mod_cocos,       "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeKeyDown");
    }

    LOGI("[INPUT] Initialized (touch_panel=%.0fx%.0f, begin=%p move=%p end=%p key=%p)",
         (double)g_touch_max_x, (double)g_touch_max_y,
         (void *)g_fn_touch_begin, (void *)g_fn_touch_move,
         (void *)g_fn_touch_end, (void *)g_fn_key_down);
}

uint32_t input_vita_get_buttons(void) {
    return g_buttons;
}

static int find_touch(const TouchPoint *arr, int count, jint id) {
    for (int i = 0; i < count; i++) {
        if (arr[i].active && arr[i].id == id) return i;
    }
    return -1;
}

void input_vita_poll(void) {
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    pad.lx = pad.ly = pad.rx = pad.ry = 128;
    sceCtrlPeekBufferPositive(0, &pad, 1);

#ifdef NG_TEST_HARNESS
    test_harness_apply_ctrl(&pad);
#endif

    g_prev_btns = g_buttons;
    g_buttons   = pad.buttons;
    uint32_t pressed = g_buttons & ~g_prev_btns;

    if (g_env && g_fn_key_down) {
        if ((pressed & SCE_CTRL_SELECT) && !(g_buttons & SCE_CTRL_START)) {
            g_fn_key_down(g_env, NULL, ANDROID_KEYCODE_BACK);
        }
        if ((pressed & SCE_CTRL_START) && !(g_buttons & SCE_CTRL_SELECT)) {
            g_fn_key_down(g_env, NULL, ANDROID_KEYCODE_MENU);
        }
    }

    SceTouchData td;
    memset(&td, 0, sizeof(td));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &td, 1);

#ifdef NG_TEST_HARNESS
    test_harness_apply_touch(&td, g_touch_max_x, g_touch_max_y);
#endif

    if (!g_env) return;

    const float disp_w = (float)egl_shim_get_display_width();
    const float disp_h = (float)egl_shim_get_display_height();

    TouchPoint cur[MAX_TOUCH_POINTS];
    memset(cur, 0, sizeof(cur));
    int n_cur = (int)td.reportNum;
    if (n_cur > MAX_TOUCH_POINTS) n_cur = MAX_TOUCH_POINTS;

    for (int i = 0; i < n_cur; i++) {
        cur[i].active = 1;
        cur[i].id     = (jint)td.report[i].id;
        cur[i].x      = ((float)td.report[i].x / g_touch_max_x) * disp_w;
        cur[i].y      = ((float)td.report[i].y / g_touch_max_y) * disp_h;
    }

    /* Newly pressed touches */
    jint   move_ids[MAX_TOUCH_POINTS];
    jfloat move_xs[MAX_TOUCH_POINTS];
    jfloat move_ys[MAX_TOUCH_POINTS];
    int    move_cnt = 0;

    for (int i = 0; i < n_cur; i++) {
        if (find_touch(g_prev_touch, MAX_TOUCH_POINTS, cur[i].id) < 0) {
            if (g_fn_touch_begin) {
                g_fn_touch_begin(g_env, NULL, cur[i].id, cur[i].x, cur[i].y);
            }
        } else {
            move_ids[move_cnt] = cur[i].id;
            move_xs[move_cnt]  = cur[i].x;
            move_ys[move_cnt]  = cur[i].y;
            move_cnt++;
        }
    }

    /* Active moved touches */
    if (move_cnt > 0 && g_fn_touch_move) {
        jintArray   jids = (*g_env)->NewIntArray(g_env, move_cnt);
        jfloatArray jxs  = (*g_env)->NewFloatArray(g_env, move_cnt);
        jfloatArray jys  = (*g_env)->NewFloatArray(g_env, move_cnt);
        if (jids && jxs && jys) {
            (*g_env)->SetIntArrayRegion(g_env, jids, 0, move_cnt, move_ids);
            (*g_env)->SetFloatArrayRegion(g_env, jxs, 0, move_cnt, move_xs);
            (*g_env)->SetFloatArrayRegion(g_env, jys, 0, move_cnt, move_ys);
            g_fn_touch_move(g_env, NULL, jids, jxs, jys);
        }
        if (jids) (*g_env)->DeleteGlobalRef(g_env, (jobject)jids);
        if (jxs)  (*g_env)->DeleteGlobalRef(g_env, (jobject)jxs);
        if (jys)  (*g_env)->DeleteGlobalRef(g_env, (jobject)jys);
    }

    /* Released touches */
    for (int i = 0; i < MAX_TOUCH_POINTS; i++) {
        if (g_prev_touch[i].active && find_touch(cur, n_cur, g_prev_touch[i].id) < 0) {
            if (g_fn_touch_end) {
                g_fn_touch_end(g_env, NULL, g_prev_touch[i].id, g_prev_touch[i].x, g_prev_touch[i].y);
            }
        }
    }

    memcpy(g_prev_touch, cur, sizeof(g_prev_touch));
}
