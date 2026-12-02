/*
 * input_vita.c — Unified PS Vita Front Touch + Hardware Controller input bridge for Never Gone.
 *
 * Physical front touch (id = 0..5) and controller-synthesized virtual HUD touches (id = 100..107)
 * coexist in a single 16-slot touch table dispatched through Cocos2d-x's nativeTouchesBegin /
 * nativeTouchesMove / nativeTouchesEnd pipeline (using pcs("aapcs") on Begin/End!).
 *
 * Calibrated 960x544 HUD coordinates (verified from Controls::init @ 0x297e2c,
 * ToolsQuickUseUI::setHandleActived @ 0x455d98, design height 640 -> scale 0.85,
 * and live Vita3K screenshots):
 *   - CCJoyStick dock (Dock.png, r=165 design = 140.25 px): center (173.4, 397.0), deflection 102 px
 *   - Attack (ab.png, tag=1):             (757.7, 467.5)  <- SQUARE
 *   - Defend / Parry (db.png, tag=2):     (878.4, 467.5)  <- CIRCLE
 *   - Jump (jb.png, tag=3):               (844.4, 353.6)  <- CROSS
 *   - Special / Unique Skill (A+J):       Attack + Jump   <- TRIANGLE
 *   - Quick-Use Item 1 (stage_use_a.png): (650.6, 489.6)  <- L (when SELECT not held)
 *   - Quick-Use Item 2 (stage_use_b.png): (679.5, 397.0)  <- R
 *   - System: START -> KEYCODE_MENU (82), SELECT (tap alone) -> KEYCODE_BACK (4),
 *             SELECT+L -> vita_overlay HUD toggle (no combat touch / no BACK),
 *             SELECT+START -> exit chord in main.c (no combat touch / no BACK/MENU).
 */
#include "reimpl/input_vita.h"
#include "reimpl/egl_shim.h"
#include "reimpl/logger.h"
#ifdef NG_TEST_HARNESS
#include "reimpl/test_harness.h"
#endif

#include <math.h>
#include <string.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>

#define MAX_TOUCH_POINTS     16
#define MAX_PHYS_TOUCHES     6
#define STICK_DEADZONE       40
#define ANDROID_KEYCODE_BACK 4
#define ANDROID_KEYCODE_MENU 82

/* Virtual touch IDs (disjoint from real-Vita SceTouch report IDs 0..127) */
#define VTOUCH_ID_STICK      1000
#define VTOUCH_ID_ATTACK     1001
#define VTOUCH_ID_DEFEND     1002
#define VTOUCH_ID_JUMP       1003
#define VTOUCH_ID_SKILL_A    1004
#define VTOUCH_ID_SKILL_J    1005
#define VTOUCH_ID_ITEM1      1006
#define VTOUCH_ID_ITEM2      1007

/* Reference 960x544 HUD coordinates (scaled proportionally if display size ever differs) */
#define NG_REF_W             960.0f
#define NG_REF_H             544.0f
#define NG_HUD_STICK_CX      173.4f
#define NG_HUD_STICK_CY      397.0f
#define NG_HUD_STICK_R       102.0f
#define NG_HUD_ATK_X         757.7f
#define NG_HUD_ATK_Y         467.5f
#define NG_HUD_DEF_X         878.4f
#define NG_HUD_DEF_Y         467.5f
#define NG_HUD_JMP_X         844.4f
#define NG_HUD_JMP_Y         353.6f
#define NG_HUD_ITEM1_X       650.6f
#define NG_HUD_ITEM1_Y       489.6f
#define NG_HUD_ITEM2_X       679.5f
#define NG_HUD_ITEM2_Y       397.0f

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

static float      g_touch_max_x     = 1920.0f;
static float      g_touch_max_y     = 1088.0f;
static uint32_t   g_buttons         = 0;
static uint32_t   g_prev_btns       = 0;
static int        g_select_combo    = 0; /* 1 if L or START was pressed while SELECT held */
static TouchPoint g_prev_touch[MAX_TOUCH_POINTS];

void input_vita_get_hud_coords(NgHudCoords *out) {
    if (!out) return;
    float sx = (float)egl_shim_get_display_width() / NG_REF_W;
    float sy = (float)egl_shim_get_display_height() / NG_REF_H;
    out->stick_cx = NG_HUD_STICK_CX * sx;
    out->stick_cy = NG_HUD_STICK_CY * sy;
    out->stick_r  = NG_HUD_STICK_R * ((sx < sy) ? sx : sy);
    out->atk_x    = NG_HUD_ATK_X * sx;
    out->atk_y    = NG_HUD_ATK_Y * sy;
    out->def_x    = NG_HUD_DEF_X * sx;
    out->def_y    = NG_HUD_DEF_Y * sy;
    out->jmp_x    = NG_HUD_JMP_X * sx;
    out->jmp_y    = NG_HUD_JMP_Y * sy;
    out->item1_x  = NG_HUD_ITEM1_X * sx;
    out->item1_y  = NG_HUD_ITEM1_Y * sy;
    out->item2_x  = NG_HUD_ITEM2_X * sx;
    out->item2_y  = NG_HUD_ITEM2_Y * sy;
}

void input_vita_init(so_module *mod_cocos, JNIEnv *env) {
    g_env          = env;
    g_buttons      = 0;
    g_prev_btns    = 0;
    g_select_combo = 0;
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

    LOGI("[INPUT] Initialized (touch=%.0fx%.0f, max_pts=%d, stick=(%.1f,%.1f,r=%.0f), atk=(%.1f,%.1f), def=(%.1f,%.1f), jmp=(%.1f,%.1f))",
         (double)g_touch_max_x, (double)g_touch_max_y, MAX_TOUCH_POINTS,
         (double)NG_HUD_STICK_CX, (double)NG_HUD_STICK_CY, (double)NG_HUD_STICK_R,
         (double)NG_HUD_ATK_X, (double)NG_HUD_ATK_Y,
         (double)NG_HUD_DEF_X, (double)NG_HUD_DEF_Y,
         (double)NG_HUD_JMP_X, (double)NG_HUD_JMP_Y);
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

static void push_touch(TouchPoint *arr, int *n_cur, jint id, float x, float y) {
    if (*n_cur >= MAX_TOUCH_POINTS) return;
    if (find_touch(arr, *n_cur, id) >= 0) return;
    arr[*n_cur].active = 1;
    arr[*n_cur].id     = id;
    arr[*n_cur].x      = x;
    arr[*n_cur].y      = y;
    (*n_cur)++;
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
    uint32_t pressed  = g_buttons & ~g_prev_btns;
    uint32_t released = g_prev_btns & ~g_buttons;

    int select_held = (g_buttons & SCE_CTRL_SELECT) != 0;
    int exit_chord  = ((g_buttons & (SCE_CTRL_SELECT | SCE_CTRL_START)) == (SCE_CTRL_SELECT | SCE_CTRL_START));
    int hud_chord   = ((g_buttons & (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER)) == (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER));

    if (select_held && (g_buttons & (SCE_CTRL_LTRIGGER | SCE_CTRL_START))) {
        g_select_combo = 1;
    }

    if (g_env && g_fn_key_down) {
        /* Fire KEYCODE_BACK only on clean SELECT tap release (not SELECT+L HUD or SELECT+START exit) */
        if (released & SCE_CTRL_SELECT) {
            if (!g_select_combo) {
                g_fn_key_down(g_env, NULL, ANDROID_KEYCODE_BACK);
            }
            g_select_combo = 0;
        }
        /* Fire KEYCODE_MENU on START press when SELECT is not held */
        if ((pressed & SCE_CTRL_START) && !select_held) {
            g_fn_key_down(g_env, NULL, ANDROID_KEYCODE_MENU);
        }
    } else if (released & SCE_CTRL_SELECT) {
        g_select_combo = 0;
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
    int n_cur = 0;

    /* 1. Physical Front Touch (IDs 0..5, always active for menus, dialogues & direct touch) */
    int n_phys = (int)td.reportNum;
    if (n_phys > MAX_PHYS_TOUCHES) n_phys = MAX_PHYS_TOUCHES;
    for (int i = 0; i < n_phys; i++) {
        float x = ((float)td.report[i].x / g_touch_max_x) * disp_w;
        float y = ((float)td.report[i].y / g_touch_max_y) * disp_h;
        push_touch(cur, &n_cur, (jint)td.report[i].id, x, y);
    }

    /* 2. Controller-synthesized Virtual HUD Touches (IDs 100..107)
     *    Suppressed during SELECT+START exit chord so system chords never fire combat actions. */
    if (!exit_chord) {
        NgHudCoords hud;
        input_vita_get_hud_coords(&hud);

        /* Movement: D-pad (8-way) + Left Analog Stick (deadzone +-40) -> CCJoyStick virtual touch */
        float mx = 0.0f;
        float my = 0.0f;
        if (g_buttons & SCE_CTRL_LEFT)  mx -= 1.0f;
        if (g_buttons & SCE_CTRL_RIGHT) mx += 1.0f;
        if (g_buttons & SCE_CTRL_UP)    my -= 1.0f; /* framebuffer Y-down: up is negative */
        if (g_buttons & SCE_CTRL_DOWN)  my += 1.0f;

        if (mx == 0.0f && my == 0.0f) {
            int dx = (int)pad.lx - 128;
            int dy = (int)pad.ly - 128;
            if (dx > STICK_DEADZONE || dx < -STICK_DEADZONE) {
                mx = (float)(dx > 0 ? (dx - STICK_DEADZONE) : (dx + STICK_DEADZONE)) /
                     (float)(127 - STICK_DEADZONE);
            }
            if (dy > STICK_DEADZONE || dy < -STICK_DEADZONE) {
                my = (float)(dy > 0 ? (dy - STICK_DEADZONE) : (dy + STICK_DEADZONE)) /
                     (float)(127 - STICK_DEADZONE);
            }
        }

        if (mx != 0.0f || my != 0.0f) {
            float mag = sqrtf(mx * mx + my * my);
            if (mag > 1.0f) {
                mx /= mag;
                my /= mag;
            }
            /* Ensure deflection stays well past CCJoyStick inner deadzone (10 design = 8.5 px) */
            float r = hud.stick_r;
            float tx = hud.stick_cx + mx * r;
            float ty = hud.stick_cy + my * r;
            if (tx < 2.0f) tx = 2.0f;
            if (ty < 2.0f) ty = 2.0f;
            if (tx > disp_w - 2.0f) tx = disp_w - 2.0f;
            if (ty > disp_h - 2.0f) ty = disp_h - 2.0f;
            push_touch(cur, &n_cur, VTOUCH_ID_STICK, tx, ty);
        }

        /* Combat action buttons (multi-touch safe: simultaneous Move + Attack + Jump + Defend) */
        if (g_buttons & SCE_CTRL_SQUARE) {
            push_touch(cur, &n_cur, VTOUCH_ID_ATTACK, hud.atk_x, hud.atk_y);
        }
        if (g_buttons & SCE_CTRL_CIRCLE) {
            push_touch(cur, &n_cur, VTOUCH_ID_DEFEND, hud.def_x, hud.def_y);
        }
        if (g_buttons & SCE_CTRL_CROSS) {
            push_touch(cur, &n_cur, VTOUCH_ID_JUMP, hud.jmp_x, hud.jmp_y);
        }
        if (g_buttons & SCE_CTRL_TRIANGLE) {
            /* Never Gone Unique / Special Skill: simultaneous Attack (ab) + Jump (jb) */
            push_touch(cur, &n_cur, VTOUCH_ID_SKILL_A, hud.atk_x, hud.atk_y);
            push_touch(cur, &n_cur, VTOUCH_ID_SKILL_J, hud.jmp_x, hud.jmp_y);
        }
        if ((g_buttons & SCE_CTRL_LTRIGGER) && !select_held && !hud_chord) {
            push_touch(cur, &n_cur, VTOUCH_ID_ITEM1, hud.item1_x, hud.item1_y);
        }
        if (g_buttons & SCE_CTRL_RTRIGGER) {
            push_touch(cur, &n_cur, VTOUCH_ID_ITEM2, hud.item2_x, hud.item2_y);
        }
    }

    /* 3. Diff current vs previous touch set -> Begin / Move / End */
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

    for (int i = 0; i < MAX_TOUCH_POINTS; i++) {
        if (g_prev_touch[i].active && find_touch(cur, n_cur, g_prev_touch[i].id) < 0) {
            if (g_fn_touch_end) {
                g_fn_touch_end(g_env, NULL, g_prev_touch[i].id, g_prev_touch[i].x, g_prev_touch[i].y);
            }
        }
    }

    memcpy(g_prev_touch, cur, sizeof(g_prev_touch));
}
