#ifndef NG_ANDROID_NDK_H
#define NG_ANDROID_NDK_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* libandroid.so AAssetManager dlsym stubs (defense-in-depth for dormant OpenSLEngine) */
void *ndk_AAssetManager_fromJava(void *env, void *assetManager);
void *ndk_AAssetManager_open(void *mgr, const char *filename, int mode);
int   ndk_AAsset_openFileDescriptor(void *asset, off_t *outStart, off_t *outLength);
void  ndk_AAsset_close(void *asset);

/* libOpenSLES.so dlsym stubs (defense-in-depth for dormant OpenSLEngine).
 * getInterfaceID() in libcocos2dcpp.so dereferences *(const void**)dlsym(h, "SL_IID_*"),
 * so each SL_IID_* symbol MUST be a valid pointer to a GUID struct. */
typedef struct {
    uint32_t time_low;
    uint16_t time_mid;
    uint16_t time_hi_and_version;
    uint16_t clock_seq;
    uint8_t  node[6];
} ng_sl_iid_t;

extern const ng_sl_iid_t *g_ng_sl_iid_engine;
extern const ng_sl_iid_t *g_ng_sl_iid_envreverb;
extern const ng_sl_iid_t *g_ng_sl_iid_play;
extern const ng_sl_iid_t *g_ng_sl_iid_seek;
extern const ng_sl_iid_t *g_ng_sl_iid_mutesolo;
extern const ng_sl_iid_t *g_ng_sl_iid_volume;

uint32_t ng_slCreateEngine(void **pEngine, uint32_t numOptions, const void *pEngineOptions,
                           uint32_t numInterfaces, const void *pInterfaceIds,
                           const uint32_t *pInterfaceRequired);

#ifdef __cplusplus
}
#endif

#endif /* NG_ANDROID_NDK_H */
