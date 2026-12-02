/*
 * main.c — Never Gone (Android v1.0.9) PS Vita Loader & Entry Point (NVGN00001).
 *
 * Boot sequence (verified against analysis/M0_FEASIBILITY.md & analysis/JNI_SURFACE.md):
 *   1. Clock setup, directories, buffered RAM logger (ux0:data/nevergone/nevergone.log).
 *   2. Initialize direct-OBB virtual filesystem (bionic_io_init) BEFORE guest ctors/nativeInit.
 *   3. Initialize vitaGL (960x544, ram=36MB, cdram=80MB, phycont=16MB) BEFORE nativeInit.
 *   4. Load & SHA-256 verify libffmpeg.so FIRST -> relocate -> resolve -> 48 __kuser_* patches -> flush -> init.
 *   5. Load & SHA-256 verify libcocos2dcpp.so SECOND -> relocate -> resolve (26 FFmpeg + 343 platform)
 *      -> 18 __kuser_* patches -> flush -> init (537 ctors).
 *   6. Initialize FalsoJNI (65 static methods across 7 classes) & wire native callbacks.
 *   7. JNI_OnLoad -> nativeSetApkPath(OBB) -> nativeInit(960, 544) [starts AppDelegate & StartLua.lua].
 *   8. Main loop: input_vita_poll -> video_vita_tick -> nativeRender -> egl_shim_swap_buffers.
 */
#include "jni/ng_jni.h"
#include "loader/so_util.h"
#include "reimpl/audio_vita.h"
#include "reimpl/bionic_io.h"
#include "reimpl/cocos_bitmap.h"
#include "reimpl/dynlib.h"
#include "reimpl/egl_shim.h"
#include "reimpl/input_vita.h"
#include "reimpl/local_storage.h"
#include "reimpl/logger.h"
#include "reimpl/video_vita.h"
#include "reimpl/vita_overlay.h"

#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_FFMPEG_SO_PATH DATA_PATH "libffmpeg.so"
#define NG_COCOS_SO_PATH  DATA_PATH "libcocos2dcpp.so"
#define NG_OBB_PATH       DATA_PATH "main.9.com.hippiegame.nevergone.obb"

/* Extended memory mode (ATTRIBUTE2=12): ~332 MiB user LPDDR2, ~108 MiB CDRAM.
 * 192 MiB newlib heap + 30.8 MiB dual-SO PT_LOAD + 36 MiB vitaGL RAM + 10 MiB pools + 4 MiB stack
 * leaves ~41 MiB OS LPDDR2 headroom for libshacccg.suprx.
 * Marked __attribute__((used)) and locked with -Wl,-u,... in CMakeLists.txt! */
__attribute__((used)) int          sceUserMainThreadStackSize = 4 * 1024 * 1024;
__attribute__((used)) int          _newlib_heap_size_user     = 192 * 1024 * 1024;
__attribute__((used)) const char   sceUserMainThreadName[]    = "NeverGoneMain";
__attribute__((used)) int          sceUserMainThreadPriority  = 0x10000100;

static so_module g_mod_ffmpeg;
static so_module g_mod_cocos;

static void log_free_mem(const char *stage) {
    SceKernelFreeMemorySizeInfo info;
    memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    if (sceKernelGetFreeMemorySize(&info) >= 0) {
        LOGI("[MEM] %-24s lpddr=%u MB, cdram=%u MB, phycont=%u MB",
             stage,
             (unsigned)(info.size_user / (1024u * 1024u)),
             (unsigned)(info.size_cdram / (1024u * 1024u)),
             (unsigned)(info.size_phycont / (1024u * 1024u)));
    }
}

static void check_plugin_file(const char *name, const char *primary_path, const char *alt_path) {
    SceIoStat st;
    if (sceIoGetstat(primary_path, &st) >= 0) {
        LOGI("[CHK] %-18s FOUND at %s (%lld bytes)", name, primary_path, (long long)st.st_size);
        return;
    }
    if (alt_path && sceIoGetstat(alt_path, &st) >= 0) {
        LOGI("[CHK] %-18s FOUND at %s (%lld bytes)", name, alt_path, (long long)st.st_size);
        return;
    }
    LOGW("[CHK] %-18s NOT FOUND at %s%s%s (OK on Vita3K; required on real PS Vita)",
         name, primary_path, alt_path ? " or " : "", alt_path ? alt_path : "");
}

static void check_required_plugins(void) {
    check_plugin_file("kubridge.skprx",   "ur0:tai/kubridge.skprx",   "ux0:tai/kubridge.skprx");
    check_plugin_file("libshacccg.suprx", "ur0:data/libshacccg.suprx", "ux0:data/libshacccg.suprx");
    check_plugin_file("fd_fix.skprx",     "ur0:tai/fd_fix.skprx",     "ux0:tai/fd_fix.skprx");
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);

    SceAppUtilInitParam app_init;
    SceAppUtilBootParam app_boot;
    memset(&app_init, 0, sizeof(app_init));
    memset(&app_boot, 0, sizeof(app_boot));
    sceAppUtilInit(&app_init, &app_boot);

    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/nevergone", 0777);
    sceIoMkdir(DATA_PATH "save", 0777);
    sceIoMkdir(DATA_PATH "shader_cache", 0777);
    sceIoMkdir(DATA_PATH "proc", 0777);

    ng_log_init(DATA_PATH "nevergone.log");
    LOGI("=== Never Gone (Android v1.0.9) PS Vita Loader (NVGN00001) ===");
    log_free_mem("startup");
    check_required_plugins();

    /* 1. Initialize virtual OBB filesystem & sceAudioOut mixer BEFORE guest ctors and nativeInit */
    if (bionic_io_init(NG_OBB_PATH) != 0) {
        LOGW("[BOOT] Direct-OBB mount warning for %s (continuing; check data deployment)", NG_OBB_PATH);
    }
    audio_vita_init();

    /* 2. Initialize vitaGL BEFORE loading/init so GL context is ready for Cocos2d-x nativeInit */
    egl_shim_ensure_vgl_init();
    log_free_mem("after_vitaGL");
    vita_overlay_loading_begin();

    /* 3. Load libffmpeg.so FIRST (DT_NEEDED dependency of libcocos2dcpp.so) */
    vita_overlay_loading_set_stage("VERIFYING LIBFFMPEG.SO...", 10, 1);
    LOGI("[BOOT] Loading %s (expected size=%u)...", NG_FFMPEG_SO_PATH, (unsigned)NG_FFMPEG_SO_SIZE);
    if (so_file_load_verified(&g_mod_ffmpeg, NG_FFMPEG_SO_PATH, 0,
                              NG_FFMPEG_SO_SIZE, NG_FFMPEG_SO_SHA256) < 0) {
        LOGE("[BOOT] Failed to load/verify %s!", NG_FFMPEG_SO_PATH);
        goto fail;
    }
    if (so_relocate(&g_mod_ffmpeg) < 0) {
        LOGE("[BOOT] so_relocate(libffmpeg.so) failed!");
        goto fail;
    }
    if (dynlib_resolve_module(&g_mod_ffmpeg, 1) != 0) {
        LOGE("[BOOT] dynlib_resolve_module(libffmpeg.so) has unresolved symbols!");
        goto fail;
    }
    if (so_apply_kuser_patches_ffmpeg(&g_mod_ffmpeg) != 0) {
        LOGE("[BOOT] so_apply_kuser_patches_ffmpeg failed preimage check!");
        goto fail;
    }
    so_flush_caches(&g_mod_ffmpeg);
    so_initialize(&g_mod_ffmpeg);
    log_free_mem("after_libffmpeg");

    /* 4. Load libcocos2dcpp.so SECOND (resolves 26 FFmpeg syms + 343 platform UND) */
    vita_overlay_loading_set_stage("VERIFYING LIBCOCOS2DCPP.SO...", 30, 1);
    LOGI("[BOOT] Loading %s (expected size=%u)...", NG_COCOS_SO_PATH, (unsigned)NG_COCOS_SO_SIZE);
    if (so_file_load_verified(&g_mod_cocos, NG_COCOS_SO_PATH, 0,
                              NG_COCOS_SO_SIZE, NG_COCOS_SO_SHA256) < 0) {
        LOGE("[BOOT] Failed to load/verify %s!", NG_COCOS_SO_PATH);
        goto fail;
    }
    if (so_relocate(&g_mod_cocos) < 0) {
        LOGE("[BOOT] so_relocate(libcocos2dcpp.so) failed!");
        goto fail;
    }
    if (dynlib_resolve_module(&g_mod_cocos, 0) != 0) {
        LOGE("[BOOT] dynlib_resolve_module(libcocos2dcpp.so) has unresolved symbols!");
        goto fail;
    }
    if (so_apply_kuser_patches_cocos(&g_mod_cocos) != 0) {
        LOGE("[BOOT] so_apply_kuser_patches_cocos failed preimage check!");
        goto fail;
    }
    (void)so_apply_perf_patches_cocos(&g_mod_cocos);
    so_flush_caches(&g_mod_cocos);

    vita_overlay_loading_set_stage("RUNNING C++ CONSTRUCTORS...", 50, 1);
    so_initialize(&g_mod_cocos);
    log_free_mem("after_libcocos2dcpp");

    /* 5. Initialize FalsoJNI and wire guest native callbacks */
    vita_overlay_loading_set_stage("INITIALIZING JNI...", 65, 1);
    ng_jni_init();

    ng_init_bitmap_dc_fn fn_init_bitmap_dc = (ng_init_bitmap_dc_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC");
    if (fn_init_bitmap_dc) {
        cocos_bitmap_set_init_dc_cb(fn_init_bitmap_dc);
        LOGI("[BOOT] Wired nativeInitBitmapDC @ %p", (void *)fn_init_bitmap_dc);
    }

    ng_send_info_fn fn_send_info = (ng_send_info_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo");
    if (fn_send_info) {
        video_vita_set_done_cb(fn_send_info);
        LOGI("[BOOT] Wired Cocos2dxHelper_SendInfo @ %p", (void *)fn_send_info);
    }

    ng_edittext_result_fn fn_edittext_res = (ng_edittext_result_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetEditTextDialogResult");
    if (fn_edittext_res) {
        ng_jni_set_edittext_cb(fn_edittext_res);
    }

    /* 6. Exact Cocos2d-x Android boot call sequence */
    typedef jint (*jni_onload_fn)(JavaVM *, void *);
    typedef void (*set_apk_path_fn)(JNIEnv *, jclass, jstring);
    typedef void (*native_init_fn)(JNIEnv *, jobject, jint, jint);
    typedef void (*native_render_fn)(JNIEnv *, jclass);
    typedef void (*native_lifecycle_fn)(JNIEnv *, jclass);

    jni_onload_fn fn_onload = (jni_onload_fn)so_symbol(&g_mod_cocos, "JNI_OnLoad");
    set_apk_path_fn fn_set_apk = (set_apk_path_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath");
    native_init_fn fn_native_init = (native_init_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeInit");
    native_render_fn fn_native_render = (native_render_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeRender");
    native_lifecycle_fn fn_on_pause = (native_lifecycle_fn)so_symbol(
        &g_mod_cocos, "Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeOnPause");

    if (!fn_onload || !fn_set_apk || !fn_native_init || !fn_native_render) {
        LOGE("[BOOT] Missing required Cocos2d-x JNI exports (onload=%p apk=%p init=%p render=%p)!",
             (void *)fn_onload, (void *)fn_set_apk, (void *)fn_native_init, (void *)fn_native_render);
        goto fail;
    }

    LOGI("[BOOT] Calling JNI_OnLoad(&jvm, NULL) @ %p...", (void *)fn_onload);
    jint jni_ver = fn_onload(&jvm, NULL);
    LOGI("[BOOT] JNI_OnLoad returned 0x%08x", (unsigned)jni_ver);
    if (jni_ver < 0) {
        LOGE("[BOOT] JNI_OnLoad failed!");
        goto fail;
    }

    jstring j_obb_path = jni->NewStringUTF(&jni, NG_OBB_PATH);
    LOGI("[BOOT] Calling nativeSetApkPath(\"%s\") @ %p...", NG_OBB_PATH, (void *)fn_set_apk);
    fn_set_apk(&jni, NULL, j_obb_path);
    LOGI("[BOOT] nativeSetApkPath returned.");

    vita_overlay_loading_set_stage("STARTING COCOS2D-X & LUA...", 85, 1);
    LOGI("[BOOT] Calling Cocos2dxRenderer_nativeInit(960, 544) @ %p...", (void *)fn_native_init);
    ng_log_flush();
    fn_native_init(&jni, NULL, 960, 544);
    LOGI("[BOOT] Cocos2dxRenderer_nativeInit returned (AppDelegate & StartLua.lua initialized)!");
    log_free_mem("after_nativeInit");
    bionic_io_log_obb_stats("after_nativeInit");

    /* 7. Initialize PS Vita input and enter main render loop */
    input_vita_init(&g_mod_cocos, &jni);

    LOGI("[BOOT] Main thread SceUID=0x%x; entering nativeRender loop (SELECT+START to exit)",
         (unsigned)sceKernelGetThreadId());
    ng_log_flush();

    uint32_t frame = 0;
    for (;;) {
        input_vita_poll();
        if ((input_vita_get_buttons() & (SCE_CTRL_SELECT | SCE_CTRL_START)) ==
            (SCE_CTRL_SELECT | SCE_CTRL_START)) {
            LOGI("[LOOP] Exit requested by user (SELECT+START) at frame %u.", (unsigned)frame);
            break;
        }

        video_vita_tick();
        fn_native_render(&jni, NULL);

        if (vita_overlay_loading_is_active()) {
            vita_overlay_loading_on_frame(frame);
        }
        egl_shim_swap_buffers();

        frame++;
#ifdef NG_TEST_HARNESS
        if (frame <= 5 || (frame % 120) == 0) {
            LOGI("[LOOP] frame=%u", (unsigned)frame);
        }
        if (frame == 1 || frame == 10 || frame == 60 || frame == 300) {
            char tag[32];
            snprintf(tag, sizeof(tag), "frame_%u", (unsigned)frame);
            log_free_mem(tag);
        }
        if (frame == 120 || frame == 360 || (frame > 0 && (frame % 600) == 0)) {
            char tag[32];
            snprintf(tag, sizeof(tag), "frame_%u", (unsigned)frame);
            bionic_io_log_obb_stats(tag);
        }
#else
        if (frame <= 5 || (frame % 1200) == 0) {
            LOGI("[LOOP] frame=%u", (unsigned)frame);
        }
        if (frame == 1 || frame == 300) {
            char tag[32];
            snprintf(tag, sizeof(tag), "frame_%u", (unsigned)frame);
            log_free_mem(tag);
        }
        if (frame > 0 && (frame % 3600) == 0) {
            char tag[32];
            snprintf(tag, sizeof(tag), "frame_%u", (unsigned)frame);
            bionic_io_log_obb_stats(tag);
        }
#endif
    }

    if (fn_on_pause) {
        LOGI("[EXIT] Calling Cocos2dxRenderer_nativeOnPause...");
        fn_on_pause(&jni, NULL);
    }

fail:
    LOGI("=== Never Gone loader exiting ===");
    ng_prefs_flush();
    local_storage_destroy();
    audio_vita_end();
    bionic_io_shutdown();
    ng_log_close();
    sceKernelExitProcess(0);
    return 0;
}
