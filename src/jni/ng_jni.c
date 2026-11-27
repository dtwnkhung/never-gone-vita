/*
 * ng_jni.c — Complete FalsoJNI implementation for Never Gone (Android v1.0.9).
 *
 * Registers ALL 65 static JNI methods across ALL 7 Java classes audited in
 * analysis/JNI_SURFACE.md:
 *   1. org/cocos2dx/lib/Cocos2dxHelper       (50 methods, incl. getCocos2dxsExternalFilesDir
 *                                             typo and setAccelerometerInterval as (I)V)
 *   2. org/cocos2dx/lib/Cocos2dxBitmap       (3 methods)
 *   3. org/cocos2dx/lib/Cocos2dxLocalStorage (5 methods, incl. exact typo destory)
 *   4. org/cocos2dx/lib/Cocos2dxGLSurfaceView(2 methods)
 *   5. org/cocos2dx/lib/Cocos2dxRenderer     (1 method)
 *   6. com/hippiegame/nevergone/GooglePlayIABPlugin (3 methods)
 *   7. com/hippiegame/nevergone/TJ_P_01      (1 method)
 *
 * ARM SOFTFP / HARDFP ABI CONTRACT WITH FALSOJNI:
 *   - All float/double JNIEnv entry points in third_party/falso_jni/FalsoJNI.c
 *     (CallStaticFloatMethod{,V,A}, CallStaticDoubleMethod{,V,A}) carry FJNI_AAPCS
 *     (__attribute__((pcs("aapcs")))) at the softfp guest boundary.
 *   - Variadic CallStatic*Method(...) passes promoted doubles via base AAPCS in va_list
 *     under both softfp and hardfp, so va_arg(args, double) reads jfloat/jdouble accurately.
 *   - Internal FalsoJNI_ImplBridge callbacks (m_float_dispatch / m_double_dispatch) MUST
 *     match FalsoJNI_ImplBridge.h's hardfp signature so FalsoJNI's FJNI_AAPCS wrapper
 *     bridges s0/d0 -> r0/r0:r1 cleanly for the softfp guest.
 */
#include "jni/ng_jni.h"
#include "reimpl/audio_vita.h"
#include "reimpl/bionic_io.h"
#include "reimpl/cocos_bitmap.h"
#include "reimpl/local_storage.h"
#include "reimpl/logger.h"
#include "reimpl/video_vita.h"

#include <FalsoJNI_Impl.h>
#include <FalsoJNI_ImplBridge.h>

#include <dirent.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <psp2/apputil.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/system_param.h>

#ifndef DATA_PATH
#define DATA_PATH "ux0:data/nevergone/"
#endif

#define NG_WRITABLE_PATH "/nevergone"
#define NG_OBB_KEY       "main.9.com.hippiegame.nevergone.obb"
#define NG_UDID_FILE     DATA_PATH "save/device_id.txt"

static int                   g_dummy_asset_manager = 0x4E470001;
static ng_edittext_result_fn g_edittext_cb         = NULL;
static volatile uint64_t     g_target_frame_us     = 16667ULL;

/* Persistent device UUID (embedded by GameSaveData::write() into DMG_%02d.sData) */
static char g_device_udid[64] = "";

/* Interned class name table for FindClass (thread-safe, never freed) */
#define MAX_INTERNED_CLASSES 32
#define MAX_CLASS_NAME_LEN   160
static pthread_mutex_t g_class_mtx = PTHREAD_MUTEX_INITIALIZER;
static char g_class_pool[MAX_INTERNED_CLASSES][MAX_CLASS_NAME_LEN];
static int  g_num_classes = 0;

static jmethodID (*orig_GetStaticMethodID)(JNIEnv *, jclass, const char *, const char *) = NULL;
static jmethodID (*orig_GetMethodID)(JNIEnv *, jclass, const char *, const char *)       = NULL;

static int is_interned_class_ptr(jclass cls) {
    uintptr_t a = (uintptr_t)cls;
    return a >= (uintptr_t)&g_class_pool[0] &&
           a <  (uintptr_t)&g_class_pool[MAX_INTERNED_CLASSES];
}

static const char *safe_class_name(jclass cls) {
    if (!cls) return "(null)";
    if (is_interned_class_ptr(cls)) return (const char *)cls;
    return "(sentinel)";
}

static jclass intern_class(const char *name) {
    if (!name || !name[0]) name = "java/lang/Object";
    pthread_mutex_lock(&g_class_mtx);
    for (int i = 0; i < g_num_classes; i++) {
        if (strcmp(g_class_pool[i], name) == 0) {
            jclass res = (jclass)g_class_pool[i];
            pthread_mutex_unlock(&g_class_mtx);
            return res;
        }
    }
    jclass res = (jclass)g_class_pool[0];
    if (g_num_classes < MAX_INTERNED_CLASSES) {
        snprintf(g_class_pool[g_num_classes], MAX_CLASS_NAME_LEN, "%s", name);
        res = (jclass)g_class_pool[g_num_classes];
        g_num_classes++;
        LOGI("[JNI] FindClass(\"%s\") -> %p", name, (void *)res);
    }
    pthread_mutex_unlock(&g_class_mtx);
    return res;
}

static jstring make_jstr(const char *s) {
    return jni->NewStringUTF(&jni, s ? s : "");
}

static void generate_uuid_string(char out[40]) {
    uint64_t t = sceKernelGetProcessTimeWide();
    uint32_t s = (uint32_t)(t ^ (t >> 32) ^ 0x5A17C0DEu);
    uint8_t b[16];
    for (int i = 0; i < 16; i++) {
        s = s * 1664525u + 1013904223u;
        b[i] = (uint8_t)(s >> 24);
    }
    b[6] = (uint8_t)((b[6] & 0x0fu) | 0x40u); /* RFC 4122 v4 */
    b[8] = (uint8_t)((b[8] & 0x3fu) | 0x80u);
    snprintf(out, 40,
             "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
             b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

static const char *get_or_create_persistent_udid(void) {
    if (g_device_udid[0]) return g_device_udid;

    FILE *f = fopen(NG_UDID_FILE, "rb");
    if (f) {
        char buf[64];
        if (fgets(buf, sizeof(buf), f)) {
            size_t len = strlen(buf);
            while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r' || buf[len - 1] == ' ')) {
                buf[--len] = '\0';
            }
            if (len >= 8) {
                snprintf(g_device_udid, sizeof(g_device_udid), "%s", buf);
            }
        }
        fclose(f);
    }

    if (!g_device_udid[0]) {
        char uuid[40];
        generate_uuid_string(uuid);
        snprintf(g_device_udid, sizeof(g_device_udid), "%s", uuid);
        sceIoMkdir("ux0:data", 0777);
        sceIoMkdir("ux0:data/nevergone", 0777);
        sceIoMkdir(DATA_PATH "save", 0777);
        f = fopen(NG_UDID_FILE, "wb");
        if (f) {
            fprintf(f, "%s\n", g_device_udid);
            fclose(f);
        }
        LOGI("[JNI] Generated persistent UDID: %s", g_device_udid);
    }
    return g_device_udid;
}

static const char *get_vita_language_code(void) {
    int lang = -1;
    if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang) >= 0) {
        switch (lang) {
            case SCE_SYSTEM_PARAM_LANG_JAPANESE:     return "ja";
            case SCE_SYSTEM_PARAM_LANG_ENGLISH_US:
            case SCE_SYSTEM_PARAM_LANG_ENGLISH_GB:   return "en";
            case SCE_SYSTEM_PARAM_LANG_FRENCH:       return "fr";
            case SCE_SYSTEM_PARAM_LANG_SPANISH:      return "es";
            case SCE_SYSTEM_PARAM_LANG_GERMAN:       return "de";
            case SCE_SYSTEM_PARAM_LANG_ITALIAN:      return "it";
            case SCE_SYSTEM_PARAM_LANG_RUSSIAN:      return "ru";
            case SCE_SYSTEM_PARAM_LANG_KOREAN:       return "ko";
            case SCE_SYSTEM_PARAM_LANG_CHINESE_T:
            case SCE_SYSTEM_PARAM_LANG_CHINESE_S:    return "zh";
            default:                                 return "en";
        }
    }
    return "en";
}

static int delete_path_recursive(const char *path) {
    if (!path || !path[0]) return 0;
    char mapped[512];
    bionic_io_remap_path(path, mapped, sizeof(mapped));

    SceIoStat st;
    if (sceIoGetstat(mapped, &st) < 0) return 1;
    if (!SCE_S_ISDIR(st.st_mode)) {
        return (sceIoRemove(mapped) >= 0) ? 1 : 0;
    }

    DIR *d = opendir(mapped);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            char child[800];
            snprintf(child, sizeof(child), "%s/%s", mapped, ent->d_name);
            delete_path_recursive(child);
        }
        closedir(d);
    }
    return (sceIoRmdir(mapped) >= 0) ? 1 : 0;
}

void ng_jni_set_edittext_cb(ng_edittext_result_fn fn) {
    __atomic_store_n(&g_edittext_cb, fn, __ATOMIC_RELEASE);
}

uint64_t ng_jni_get_target_frame_us(void) {
    return __atomic_load_n(&g_target_frame_us, __ATOMIC_RELAXED);
}

/* ============================================================================
 * Complete 65-Method Table (7 Classes, All Static, Zero Name Collisions)
 * ============================================================================ */

#define NG_JNI_VOID_METHODS(X) \
    /* Cocos2dxHelper: lifecycle/dialog/accel/prefs/audio */ \
    X(MID_HELPER_SHOW_DIALOG,             "showDialog",                METHOD_TYPE_VOID) \
    X(MID_HELPER_SHOW_EDITTEXT_DIALOG,    "showEditTextDialog",        METHOD_TYPE_VOID) \
    X(MID_HELPER_SHOW_UMENG_FEEDBACK,     "showUmengFeedback",         METHOD_TYPE_VOID) \
    X(MID_HELPER_TERMINATE_PROCESS,       "terminateProcess",          METHOD_TYPE_VOID) \
    X(MID_HELPER_ENABLE_ACCEL,            "enableAccelerometer",       METHOD_TYPE_VOID) \
    X(MID_HELPER_DISABLE_ACCEL,           "disableAccelerometer",      METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_ACCEL_INTERVAL,      "setAccelerometerInterval",  METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_BOOL,                "setBoolForKey",             METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_INT,                 "setIntegerForKey",          METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_FLOAT,               "setFloatForKey",            METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_DOUBLE,              "setDoubleForKey",           METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_STRING,              "setStringForKey",           METHOD_TYPE_VOID) \
    X(MID_HELPER_PRELOAD_BGM,             "preloadBackgroundMusic",    METHOD_TYPE_VOID) \
    X(MID_HELPER_PLAY_BGM,                "playBackgroundMusic",       METHOD_TYPE_VOID) \
    X(MID_HELPER_STOP_BGM,                "stopBackgroundMusic",       METHOD_TYPE_VOID) \
    X(MID_HELPER_PAUSE_BGM,               "pauseBackgroundMusic",      METHOD_TYPE_VOID) \
    X(MID_HELPER_RESUME_BGM,              "resumeBackgroundMusic",     METHOD_TYPE_VOID) \
    X(MID_HELPER_REWIND_BGM,              "rewindBackgroundMusic",     METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_BGM_VOL,             "setBackgroundMusicVolume",  METHOD_TYPE_VOID) \
    X(MID_HELPER_STOP_EFFECT,             "stopEffect",                METHOD_TYPE_VOID) \
    X(MID_HELPER_AUDIO_END,               "end",                       METHOD_TYPE_VOID) \
    X(MID_HELPER_SET_EFFECTS_VOL,         "setEffectsVolume",          METHOD_TYPE_VOID) \
    X(MID_HELPER_PRELOAD_EFFECT,          "preloadEffect",             METHOD_TYPE_VOID) \
    X(MID_HELPER_UNLOAD_EFFECT,           "unloadEffect",              METHOD_TYPE_VOID) \
    X(MID_HELPER_PAUSE_EFFECT,            "pauseEffect",               METHOD_TYPE_VOID) \
    X(MID_HELPER_PAUSE_ALL_EFFECTS,       "pauseAllEffects",           METHOD_TYPE_VOID) \
    X(MID_HELPER_RESUME_EFFECT,           "resumeEffect",              METHOD_TYPE_VOID) \
    X(MID_HELPER_RESUME_ALL_EFFECTS,      "resumeAllEffects",          METHOD_TYPE_VOID) \
    X(MID_HELPER_STOP_ALL_EFFECTS,        "stopAllEffects",            METHOD_TYPE_VOID) \
    /* Cocos2dxBitmap */ \
    X(MID_BITMAP_CREATE_TEXT,             "createTextBitmap",          METHOD_TYPE_VOID) \
    /* Cocos2dxLocalStorage (exact typo: destory) */ \
    X(MID_LS_DESTORY,                     "destory",                   METHOD_TYPE_VOID) \
    X(MID_LS_SET_ITEM,                    "setItem",                   METHOD_TYPE_VOID) \
    X(MID_LS_REMOVE_ITEM,                 "removeItem",                METHOD_TYPE_VOID) \
    /* Cocos2dxGLSurfaceView */ \
    X(MID_GLSV_OPEN_IME,                  "openIMEKeyboard",           METHOD_TYPE_VOID) \
    X(MID_GLSV_CLOSE_IME,                 "closeIMEKeyboard",          METHOD_TYPE_VOID) \
    /* Cocos2dxRenderer */ \
    X(MID_RENDERER_SET_ANIM_INTERVAL,     "setAnimationInterval",      METHOD_TYPE_VOID) \
    /* GooglePlayIABPlugin */ \
    X(MID_IAB_REQ_ITEM_INFO,              "ReqItemInfo",               METHOD_TYPE_VOID) \
    X(MID_IAB_PAY_START,                  "PayStart",                  METHOD_TYPE_VOID) \
    X(MID_IAB_PAY_END,                    "PayEnd",                    METHOD_TYPE_VOID) \
    /* TJ_P_01 */ \
    X(MID_TJP01_PLAY_VIDEO,               "playVideo",                 METHOD_TYPE_VOID)

#define NG_JNI_OBJECT_METHODS(X) \
    X(MID_HELPER_GET_PKG_NAME,            "getCocos2dxPackageName",            METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_WRITABLE_PATH,       "getCocos2dxWritablePath",           METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_EXT_FILES_DIR,       "getCocos2dxsExternalFilesDir",      METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_EXT_STORAGE_DIR,     "getCocos2dxExternalStorageDirectory", METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_UUID,                "getCocos2dxUUID",                   METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_UDID,                "getUDID",                           METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_PKG_VER,             "getCocos2dxPackageVersion",         METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_CUR_LANG,            "getCurrentLanguage",                METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_DEVICE_MODEL,        "getDeviceModel",                    METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_ASSET_MGR,           "getAssetManager",                   METHOD_TYPE_OBJECT) \
    X(MID_HELPER_GET_STRING,              "getStringForKey",                   METHOD_TYPE_OBJECT) \
    X(MID_BITMAP_GET_ELLIPSIS,            "getStringWithEllipsis",             METHOD_TYPE_OBJECT) \
    X(MID_LS_GET_ITEM,                    "getItem",                           METHOD_TYPE_OBJECT)

#define NG_JNI_BOOL_METHODS(X) \
    X(MID_HELPER_DELETE_PATH,             "deletePath",                METHOD_TYPE_BOOLEAN) \
    X(MID_HELPER_GET_BOOL,                "getBoolForKey",             METHOD_TYPE_BOOLEAN) \
    X(MID_HELPER_IS_BGM_PLAYING,          "isBackgroundMusicPlaying",  METHOD_TYPE_BOOLEAN) \
    X(MID_LS_INIT,                        "init",                      METHOD_TYPE_BOOLEAN)

#define NG_JNI_INT_METHODS(X) \
    X(MID_HELPER_GET_DPI,                 "getDPI",                    METHOD_TYPE_INT) \
    X(MID_HELPER_GET_INT,                 "getIntegerForKey",          METHOD_TYPE_INT) \
    X(MID_HELPER_PLAY_EFFECT,             "playEffect",                METHOD_TYPE_INT) \
    X(MID_BITMAP_GET_FONT_SIZE_HEIGHT,    "getFontSizeAccordingHeight",METHOD_TYPE_INT)

#define NG_JNI_FLOAT_METHODS(X) \
    X(MID_HELPER_GET_FLOAT,               "getFloatForKey",            METHOD_TYPE_FLOAT) \
    X(MID_HELPER_GET_BGM_VOL,             "getBackgroundMusicVolume",  METHOD_TYPE_FLOAT) \
    X(MID_HELPER_GET_EFFECTS_VOL,         "getEffectsVolume",          METHOD_TYPE_FLOAT)

#define NG_JNI_DOUBLE_METHODS(X) \
    X(MID_HELPER_GET_DOUBLE,              "getDoubleForKey",           METHOD_TYPE_DOUBLE)

#define GEN_MID_ENUM(id, name, type) id,
enum {
    MID_NONE = 0,
    NG_JNI_VOID_METHODS(GEN_MID_ENUM)
    NG_JNI_OBJECT_METHODS(GEN_MID_ENUM)
    NG_JNI_BOOL_METHODS(GEN_MID_ENUM)
    NG_JNI_INT_METHODS(GEN_MID_ENUM)
    NG_JNI_FLOAT_METHODS(GEN_MID_ENUM)
    NG_JNI_DOUBLE_METHODS(GEN_MID_ENUM)
    MID_COUNT
};
#undef GEN_MID_ENUM

_Static_assert(MID_COUNT - 1 == 65, "Never Gone JNI surface must register all 65 static methods");

static uint8_t g_mid_logged[MID_COUNT];

static const char *ng_mid_name(int id);

static void log_jni_first_call(jmethodID id, const char *desc) {
    unsigned idx = (unsigned)(uintptr_t)id;
    if (idx > 0 && idx < (unsigned)MID_COUNT &&
        __sync_bool_compare_and_swap(&g_mid_logged[idx], 0, 1)) {
        LOGI("[JNI] %s -> %s", ng_mid_name((int)idx), desc);
    }
}

/* ============================================================================
 * Method Dispatchers
 * ============================================================================ */

static void m_void_dispatch(jmethodID id, va_list args) {
    switch ((int)(intptr_t)id) {
        case MID_HELPER_SHOW_DIALOG: {
            jstring jtitle = va_arg(args, jstring);
            jstring jmsg   = va_arg(args, jstring);
            const char *t = jtitle ? jni->GetStringUTFChars(&jni, jtitle, NULL) : "";
            const char *m = jmsg   ? jni->GetStringUTFChars(&jni, jmsg, NULL)   : "";
            LOGI("[JNI] showDialog(title=\"%s\", msg=\"%s\")", t ? t : "", m ? m : "");
            if (jtitle && t) jni->ReleaseStringUTFChars(&jni, jtitle, (char *)t);
            if (jmsg   && m) jni->ReleaseStringUTFChars(&jni, jmsg,   (char *)m);
            break;
        }
        case MID_HELPER_SHOW_EDITTEXT_DIALOG: {
            jstring jtitle = va_arg(args, jstring);
            jstring jmsg   = va_arg(args, jstring);
            int mode = va_arg(args, int);
            int flag = va_arg(args, int);
            int ret  = va_arg(args, int);
            int mlen = va_arg(args, int);
            (void)mode; (void)flag; (void)ret; (void)mlen;
            const char *t = jtitle ? jni->GetStringUTFChars(&jni, jtitle, NULL) : "";
            const char *m = jmsg   ? jni->GetStringUTFChars(&jni, jmsg, NULL)   : "";
            LOGI("[JNI] showEditTextDialog(title=\"%s\", msg=\"%s\") -> returning default \"Player\"",
                 t ? t : "", m ? m : "");
            const char *def_txt = (m && m[0]) ? m : "Player";
            ng_edittext_result_fn cb = __atomic_load_n(&g_edittext_cb, __ATOMIC_ACQUIRE);
            if (cb) {
                jsize n = (jsize)strlen(def_txt);
                jbyteArray arr = jni->NewByteArray(&jni, n);
                if (arr) {
                    jni->SetByteArrayRegion(&jni, arr, 0, n, (const jbyte *)def_txt);
                    cb(&jni, NULL, arr);
                    jni->DeleteGlobalRef(&jni, (jobject)arr);
                }
            }
            if (jtitle && t) jni->ReleaseStringUTFChars(&jni, jtitle, (char *)t);
            if (jmsg   && m) jni->ReleaseStringUTFChars(&jni, jmsg,   (char *)m);
            break;
        }
        case MID_HELPER_SHOW_UMENG_FEEDBACK:
            log_jni_first_call(id, "void (no-op)");
            break;
        case MID_HELPER_TERMINATE_PROCESS:
            LOGI("[JNI] terminateProcess() -> clean exit");
            ng_prefs_flush();
            local_storage_destroy();
            audio_vita_end();
            bionic_io_shutdown();
            ng_log_close();
            sceKernelExitProcess(0);
            break;
        case MID_HELPER_ENABLE_ACCEL:
        case MID_HELPER_DISABLE_ACCEL:
            log_jni_first_call(id, "void (accel no-op)");
            break;
        case MID_HELPER_SET_ACCEL_INTERVAL: {
            /* C++ queries "(I)V" while passing promoted float/double; consume & no-op */
            double interval = va_arg(args, double);
            (void)interval;
            log_jni_first_call(id, "void (accel interval no-op)");
            break;
        }
        case MID_HELPER_SET_BOOL: {
            jstring jkey = va_arg(args, jstring);
            int val      = va_arg(args, int);
            const char *key = jkey ? jni->GetStringUTFChars(&jni, jkey, NULL) : NULL;
            if (key) {
                ng_prefs_set_bool(key, val);
                jni->ReleaseStringUTFChars(&jni, jkey, (char *)key);
            }
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_SET_INT: {
            jstring jkey = va_arg(args, jstring);
            jint val     = va_arg(args, jint);
            const char *key = jkey ? jni->GetStringUTFChars(&jni, jkey, NULL) : NULL;
            if (key) {
                ng_prefs_set_int(key, (int)val);
                jni->ReleaseStringUTFChars(&jni, jkey, (char *)key);
            }
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_SET_FLOAT: {
            jstring jkey = va_arg(args, jstring);
            float val    = (float)va_arg(args, double);
            const char *key = jkey ? jni->GetStringUTFChars(&jni, jkey, NULL) : NULL;
            if (key) {
                ng_prefs_set_float(key, val);
                jni->ReleaseStringUTFChars(&jni, jkey, (char *)key);
            }
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_SET_DOUBLE: {
            jstring jkey = va_arg(args, jstring);
            double val   = va_arg(args, double);
            const char *key = jkey ? jni->GetStringUTFChars(&jni, jkey, NULL) : NULL;
            if (key) {
                ng_prefs_set_double(key, val);
                jni->ReleaseStringUTFChars(&jni, jkey, (char *)key);
            }
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_SET_STRING: {
            jstring jkey = va_arg(args, jstring);
            jstring jval = va_arg(args, jstring);
            const char *key = jkey ? jni->GetStringUTFChars(&jni, jkey, NULL) : NULL;
            const char *val = jval ? jni->GetStringUTFChars(&jni, jval, NULL) : NULL;
            if (key) {
                ng_prefs_set_string(key, val ? val : "");
            }
            if (jkey && key) jni->ReleaseStringUTFChars(&jni, jkey, (char *)key);
            if (jval && val) jni->ReleaseStringUTFChars(&jni, jval, (char *)val);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_PRELOAD_BGM: {
            jstring jp = va_arg(args, jstring);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            audio_vita_preload_bgm(p);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_PLAY_BGM: {
            jstring jp = va_arg(args, jstring);
            int loop   = va_arg(args, int);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            audio_vita_play_bgm(p, loop);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_STOP_BGM:
            audio_vita_stop_bgm();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_PAUSE_BGM:
            audio_vita_pause_bgm();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_RESUME_BGM:
            audio_vita_resume_bgm();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_REWIND_BGM:
            audio_vita_rewind_bgm();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_SET_BGM_VOL: {
            float vol = (float)va_arg(args, double);
            audio_vita_set_bgm_volume(vol);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_STOP_EFFECT: {
            jint sid = va_arg(args, jint);
            audio_vita_stop_effect((int)sid);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_AUDIO_END:
            audio_vita_end();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_SET_EFFECTS_VOL: {
            float vol = (float)va_arg(args, double);
            audio_vita_set_effects_volume(vol);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_PRELOAD_EFFECT: {
            jstring jp = va_arg(args, jstring);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            audio_vita_preload_effect(p);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_UNLOAD_EFFECT: {
            jstring jp = va_arg(args, jstring);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            audio_vita_unload_effect(p);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_HELPER_PAUSE_EFFECT:
            audio_vita_pause_effect((int)va_arg(args, jint));
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_PAUSE_ALL_EFFECTS:
            audio_vita_pause_all_effects();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_RESUME_EFFECT:
            audio_vita_resume_effect((int)va_arg(args, jint));
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_RESUME_ALL_EFFECTS:
            audio_vita_resume_all_effects();
            log_jni_first_call(id, "void");
            break;
        case MID_HELPER_STOP_ALL_EFFECTS:
            audio_vita_stop_all_effects();
            log_jni_first_call(id, "void");
            break;
        case MID_BITMAP_CREATE_TEXT: {
            jstring jtext = va_arg(args, jstring);
            jstring jfont = va_arg(args, jstring);
            jint font_sz  = va_arg(args, jint);
            jint align    = va_arg(args, jint);
            jint width    = va_arg(args, jint);
            jint height   = va_arg(args, jint);
            const char *text = jtext ? jni->GetStringUTFChars(&jni, jtext, NULL) : "";
            const char *font = jfont ? jni->GetStringUTFChars(&jni, jfont, NULL) : "";
            cocos_bitmap_create_text(text, font, (int)font_sz, (int)align, (int)width, (int)height);
            if (jtext && text) jni->ReleaseStringUTFChars(&jni, jtext, (char *)text);
            if (jfont && font) jni->ReleaseStringUTFChars(&jni, jfont, (char *)font);
            log_jni_first_call(id, "void (nativeInitBitmapDC)");
            break;
        }
        case MID_LS_DESTORY:
            local_storage_destroy();
            log_jni_first_call(id, "void");
            break;
        case MID_LS_SET_ITEM: {
            jstring jk = va_arg(args, jstring);
            jstring jv = va_arg(args, jstring);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            const char *v = jv ? jni->GetStringUTFChars(&jni, jv, NULL) : NULL;
            if (k) local_storage_set_item(k, v ? v : "");
            if (jk && k) jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            if (jv && v) jni->ReleaseStringUTFChars(&jni, jv, (char *)v);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_LS_REMOVE_ITEM: {
            jstring jk = va_arg(args, jstring);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            if (k) local_storage_remove_item(k);
            if (jk && k) jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            log_jni_first_call(id, "void");
            break;
        }
        case MID_GLSV_OPEN_IME:
        case MID_GLSV_CLOSE_IME:
            log_jni_first_call(id, "void (IME stub)");
            break;
        case MID_RENDERER_SET_ANIM_INTERVAL: {
            double sec = va_arg(args, double);
            uint64_t us = (sec > 0.0) ? (uint64_t)(sec * 1000000.0) : 16667ULL;
            if (us < 16667ULL)  us = 16667ULL;
            if (us > 100000ULL) us = 100000ULL;
            __atomic_store_n(&g_target_frame_us, us, __ATOMIC_RELAXED);
            log_jni_first_call(id, "stored target_frame_us");
            break;
        }
        case MID_IAB_REQ_ITEM_INFO:
        case MID_IAB_PAY_START:
        case MID_IAB_PAY_END:
            log_jni_first_call(id, "void (offline IAB no-op)");
            break;
        case MID_TJP01_PLAY_VIDEO: {
            jstring jp = va_arg(args, jstring);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            video_vita_play(p);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "void (video_vita_play)");
            break;
        }
        default:
            log_jni_first_call(id, "void (no-op)");
            break;
    }
}

static jobject m_object_dispatch(jmethodID id, va_list args) {
    switch ((int)(intptr_t)id) {
        case MID_HELPER_GET_PKG_NAME:
            log_jni_first_call(id, "\"com.hippiegame.nevergone\"");
            return (jobject)make_jstr("com.hippiegame.nevergone");
        case MID_HELPER_GET_WRITABLE_PATH:
            log_jni_first_call(id, "\"" NG_WRITABLE_PATH "\"");
            return (jobject)make_jstr(NG_WRITABLE_PATH);
        case MID_HELPER_GET_EXT_FILES_DIR:
        case MID_HELPER_GET_EXT_STORAGE_DIR:
            log_jni_first_call(id, "\"" NG_WRITABLE_PATH "\"");
            return (jobject)make_jstr(NG_WRITABLE_PATH);
        case MID_HELPER_GET_UUID: {
            char uuid[40];
            generate_uuid_string(uuid);
            log_jni_first_call(id, "uuid");
            return (jobject)make_jstr(uuid);
        }
        case MID_HELPER_GET_UDID:
            log_jni_first_call(id, "persistent UDID");
            return (jobject)make_jstr(get_or_create_persistent_udid());
        case MID_HELPER_GET_PKG_VER:
            log_jni_first_call(id, "\"1.0.9\"");
            return (jobject)make_jstr("1.0.9");
        case MID_HELPER_GET_CUR_LANG: {
            const char *lang = get_vita_language_code();
            log_jni_first_call(id, lang);
            return (jobject)make_jstr(lang);
        }
        case MID_HELPER_GET_DEVICE_MODEL:
            log_jni_first_call(id, "\"PSVita\"");
            return (jobject)make_jstr("PSVita");
        case MID_HELPER_GET_ASSET_MGR:
            log_jni_first_call(id, "dummy AssetManager");
            return (jobject)&g_dummy_asset_manager;
        case MID_HELPER_GET_STRING: {
            jstring jk = va_arg(args, jstring);
            jstring jd = va_arg(args, jstring);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            const char *d = jd ? jni->GetStringUTFChars(&jni, jd, NULL) : "";
            char out[NG_KV_VAL_MAX];
            ng_prefs_get_string(k, d ? d : "", out, sizeof(out));
            if (jk && k) jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            if (jd && d) jni->ReleaseStringUTFChars(&jni, jd, (char *)d);
            log_jni_first_call(id, "prefs string");
            return (jobject)make_jstr(out);
        }
        case MID_BITMAP_GET_ELLIPSIS: {
            jstring jstr   = va_arg(args, jstring);
            float max_w    = (float)va_arg(args, double);
            float font_sz  = (float)va_arg(args, double);
            const char *s  = jstr ? jni->GetStringUTFChars(&jni, jstr, NULL) : "";
            char out[512];
            cocos_bitmap_get_string_with_ellipsis(s, max_w, font_sz, out, sizeof(out));
            if (jstr && s) jni->ReleaseStringUTFChars(&jni, jstr, (char *)s);
            log_jni_first_call(id, "ellipsis string");
            return (jobject)make_jstr(out);
        }
        case MID_LS_GET_ITEM: {
            jstring jk = va_arg(args, jstring);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            char out[NG_KV_VAL_MAX];
            int found = k ? local_storage_get_item(k, out, sizeof(out)) : 0;
            if (jk && k) jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            log_jni_first_call(id, found ? "value" : "\"\"");
            return (jobject)make_jstr(found ? out : "");
        }
        default:
            log_jni_first_call(id, "\"\"");
            return (jobject)make_jstr("");
    }
}

static jboolean m_bool_dispatch(jmethodID id, va_list args) {
    switch ((int)(intptr_t)id) {
        case MID_HELPER_DELETE_PATH: {
            jstring jp = va_arg(args, jstring);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            int ok = p ? delete_path_recursive(p) : 0;
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, ok ? "JNI_TRUE" : "JNI_FALSE");
            return ok ? JNI_TRUE : JNI_FALSE;
        }
        case MID_HELPER_GET_BOOL: {
            jstring jk = va_arg(args, jstring);
            int def_v  = va_arg(args, int);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            jboolean res = def_v ? JNI_TRUE : JNI_FALSE;
            if (k) {
                /* CRITICAL: Skip TapToStart::uncompressZip() — OBB is mounted directly! */
                if (strcmp(k, NG_OBB_KEY) == 0) {
                    res = JNI_TRUE;
                    LOGI("[JNI] getBoolForKey(\"%s\") -> JNI_TRUE (direct-OBB active, skip unpack)", k);
                } else {
                    res = ng_prefs_get_bool(k, def_v) ? JNI_TRUE : JNI_FALSE;
                }
                jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            }
            log_jni_first_call(id, res ? "JNI_TRUE" : "JNI_FALSE");
            return res;
        }
        case MID_HELPER_IS_BGM_PLAYING:
            log_jni_first_call(id, "audio_vita_is_bgm_playing");
            return audio_vita_is_bgm_playing() ? JNI_TRUE : JNI_FALSE;
        case MID_LS_INIT: {
            jstring jdb  = va_arg(args, jstring);
            jstring jtbl = va_arg(args, jstring);
            const char *db  = jdb  ? jni->GetStringUTFChars(&jni, jdb,  NULL) : "";
            const char *tbl = jtbl ? jni->GetStringUTFChars(&jni, jtbl, NULL) : "";
            int ok = local_storage_init(db, tbl);
            if (jdb  && db)  jni->ReleaseStringUTFChars(&jni, jdb,  (char *)db);
            if (jtbl && tbl) jni->ReleaseStringUTFChars(&jni, jtbl, (char *)tbl);
            log_jni_first_call(id, ok ? "JNI_TRUE" : "JNI_FALSE");
            return ok ? JNI_TRUE : JNI_FALSE;
        }
        default:
            log_jni_first_call(id, "JNI_FALSE");
            return JNI_FALSE;
    }
}

static jint m_int_dispatch(jmethodID id, va_list args) {
    switch ((int)(intptr_t)id) {
        case MID_HELPER_GET_DPI:
            log_jni_first_call(id, "220");
            return 220;
        case MID_HELPER_GET_INT: {
            jstring jk = va_arg(args, jstring);
            jint def_v = va_arg(args, jint);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            jint res = def_v;
            if (k) {
                res = (jint)ng_prefs_get_int(k, (int)def_v);
                jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            }
            log_jni_first_call(id, "prefs int");
            return res;
        }
        case MID_HELPER_PLAY_EFFECT: {
            jstring jp = va_arg(args, jstring);
            int loop   = va_arg(args, int);
            const char *p = jp ? jni->GetStringUTFChars(&jni, jp, NULL) : NULL;
            jint sid = (jint)audio_vita_play_effect(p, loop);
            if (jp && p) jni->ReleaseStringUTFChars(&jni, jp, (char *)p);
            log_jni_first_call(id, "streamId");
            return sid;
        }
        case MID_BITMAP_GET_FONT_SIZE_HEIGHT: {
            jint h = va_arg(args, jint);
            log_jni_first_call(id, "fontSize");
            return (jint)cocos_bitmap_get_font_size_for_height((int)h);
        }
        default:
            log_jni_first_call(id, "0");
            return 0;
    }
}

static jfloat m_float_dispatch(jmethodID id, va_list args) {
    switch ((int)(intptr_t)id) {
        case MID_HELPER_GET_FLOAT: {
            jstring jk = va_arg(args, jstring);
            float def  = (float)va_arg(args, double);
            const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
            float res = def;
            if (k) {
                res = ng_prefs_get_float(k, def);
                jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
            }
            log_jni_first_call(id, "prefs float");
            return res;
        }
        case MID_HELPER_GET_BGM_VOL:
            log_jni_first_call(id, "bgmVolume");
            return audio_vita_get_bgm_volume();
        case MID_HELPER_GET_EFFECTS_VOL:
            log_jni_first_call(id, "effectsVolume");
            return audio_vita_get_effects_volume();
        default:
            log_jni_first_call(id, "0.0f");
            return 0.0f;
    }
}

static jdouble m_double_dispatch(jmethodID id, va_list args) {
    if ((int)(intptr_t)id == MID_HELPER_GET_DOUBLE) {
        jstring jk = va_arg(args, jstring);
        double def = va_arg(args, double);
        const char *k = jk ? jni->GetStringUTFChars(&jni, jk, NULL) : NULL;
        double res = def;
        if (k) {
            res = ng_prefs_get_double(k, def);
            jni->ReleaseStringUTFChars(&jni, jk, (char *)k);
        }
        log_jni_first_call(id, "prefs double");
        return res;
    }
    log_jni_first_call(id, "0.0");
    return 0.0;
}

/* ============================================================================
 * FalsoJNI Registration Tables
 * ============================================================================ */
#define GEN_NAME_TO_MID(id, name, type) { id, name, type },
#define GEN_VOID_METHOD(id, name, type)   { id, m_void_dispatch },
#define GEN_OBJECT_METHOD(id, name, type) { id, m_object_dispatch },
#define GEN_BOOL_METHOD(id, name, type)   { id, m_bool_dispatch },
#define GEN_INT_METHOD(id, name, type)    { id, m_int_dispatch },
#define GEN_FLOAT_METHOD(id, name, type)  { id, m_float_dispatch },
#define GEN_DOUBLE_METHOD(id, name, type) { id, m_double_dispatch },

NameToMethodID nameToMethodId[] = {
    NG_JNI_VOID_METHODS(GEN_NAME_TO_MID)
    NG_JNI_OBJECT_METHODS(GEN_NAME_TO_MID)
    NG_JNI_BOOL_METHODS(GEN_NAME_TO_MID)
    NG_JNI_INT_METHODS(GEN_NAME_TO_MID)
    NG_JNI_FLOAT_METHODS(GEN_NAME_TO_MID)
    NG_JNI_DOUBLE_METHODS(GEN_NAME_TO_MID)
};

MethodsVoid    methodsVoid[]    = { NG_JNI_VOID_METHODS(GEN_VOID_METHOD) };
MethodsObject  methodsObject[]  = { NG_JNI_OBJECT_METHODS(GEN_OBJECT_METHOD) };
MethodsBoolean methodsBoolean[] = { NG_JNI_BOOL_METHODS(GEN_BOOL_METHOD) };
MethodsInt     methodsInt[]     = { NG_JNI_INT_METHODS(GEN_INT_METHOD) };
MethodsFloat   methodsFloat[]   = { NG_JNI_FLOAT_METHODS(GEN_FLOAT_METHOD) };
MethodsDouble  methodsDouble[]  = { NG_JNI_DOUBLE_METHODS(GEN_DOUBLE_METHOD) };
MethodsByte    methodsByte[]    = {};
MethodsChar    methodsChar[]    = {};
MethodsShort   methodsShort[]   = {};
MethodsLong    methodsLong[]    = {};

NameToFieldID nameToFieldId[] = {};
FieldsBoolean fieldsBoolean[] = {};
FieldsByte    fieldsByte[]    = {};
FieldsChar    fieldsChar[]    = {};
FieldsDouble  fieldsDouble[]  = {};
FieldsFloat   fieldsFloat[]   = {};
FieldsInt     fieldsInt[]     = {};
FieldsObject  fieldsObject[]  = {};
FieldsLong    fieldsLong[]    = {};
FieldsShort   fieldsShort[]   = {};

#undef GEN_NAME_TO_MID
#undef GEN_VOID_METHOD
#undef GEN_OBJECT_METHOD
#undef GEN_BOOL_METHOD
#undef GEN_INT_METHOD
#undef GEN_FLOAT_METHOD
#undef GEN_DOUBLE_METHOD

__FALSOJNI_IMPL_CONTAINER_SIZES

static const char *ng_mid_name(int id) {
    size_t n = sizeof(nameToMethodId) / sizeof(nameToMethodId[0]);
    for (size_t i = 0; i < n; i++) {
        if (nameToMethodId[i].id == id) return nameToMethodId[i].name;
    }
    return "?";
}

/* ============================================================================
 * JNIEnv Overrides (FindClass, DeleteGlobalRef, GetStaticMethodID logging)
 * ============================================================================ */
static jclass ng_FindClass(JNIEnv *env, const char *name) {
    (void)env;
    return intern_class(name);
}

static void ng_DeleteGlobalRef(JNIEnv *env, jobject obj) {
    (void)env;
    if (!obj || is_interned_class_ptr((jclass)obj) || obj == (jobject)&g_dummy_asset_manager) {
        return;
    }
    if ((uintptr_t)obj != 0x42424242u && (uintptr_t)obj != 0x69696969u) {
        if (jda_free((JavaDynArray *)obj) == JNI_FALSE) {
            /* Do not blindly free arbitrary static pointers; FalsoJNI strings are heap-allocated
             * JavaString structs whose utf8/utf16 are JavaDynArrays */
        }
    }
}

static jmethodID ng_GetStaticMethodID(JNIEnv *env, jclass clazz, const char *name, const char *sig) {
    /* Explicitly accept setAccelerometerInterval with either "(I)V" (.so query) or "(F)V" */
    if (name && strcmp(name, "setAccelerometerInterval") == 0 &&
        sig && (strcmp(sig, "(I)V") == 0 || strcmp(sig, "(F)V") == 0)) {
        return (jmethodID)(intptr_t)MID_HELPER_SET_ACCEL_INTERVAL;
    }
    jmethodID mid = orig_GetStaticMethodID(env, clazz, name, sig);
    if (!mid) {
        LOGW("[JNI] GetStaticMethodID UNMAPPED: class=%s method=%s sig=%s",
             safe_class_name(clazz), name ? name : "?", sig ? sig : "?");
    }
    return mid;
}

static jmethodID ng_GetMethodID(JNIEnv *env, jclass clazz, const char *name, const char *sig) {
    jmethodID mid = orig_GetMethodID(env, clazz, name, sig);
    if (!mid) {
        LOGW("[JNI] GetMethodID UNMAPPED: class=%s method=%s sig=%s",
             safe_class_name(clazz), name ? name : "?", sig ? sig : "?");
    }
    return mid;
}

void ng_jni_init(void) {
    ng_prefs_init();
    audio_vita_init();
    jni_init();

    struct JNINativeInterface *iface = (struct JNINativeInterface *)jni;
    iface->FindClass         = ng_FindClass;
    iface->DeleteGlobalRef   = ng_DeleteGlobalRef;

    orig_GetStaticMethodID   = iface->GetStaticMethodID;
    iface->GetStaticMethodID = ng_GetStaticMethodID;
    orig_GetMethodID         = iface->GetMethodID;
    iface->GetMethodID       = ng_GetMethodID;

    LOGI("[JNI] ng_jni_init complete (registered=%u static methods across 7 classes)",
         (unsigned)(sizeof(nameToMethodId) / sizeof(nameToMethodId[0])));
}
