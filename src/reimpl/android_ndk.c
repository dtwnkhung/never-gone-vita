/*
 * android_ndk.c — Defense-in-depth libandroid.so & libOpenSLES.so dlsym stubs.
 *
 * Disassembly confirms SimpleAudioEngineOpenSL::sharedEngine has 0 callers in
 * libcocos2dcpp.so (all runtime audio routes through Cocos2dxHelper JNI -> audio_vita.c).
 * However, OpenSLEngine's dlsym helpers dereference SL_IID_* without NULL checks and
 * invoke AAsset* pointers without NULL checks, so non-crashing stubs are provided here.
 */
#include "reimpl/android_ndk.h"
#include "reimpl/logger.h"

#include <stddef.h>
#include <stdint.h>

/* --------------------------------------------------------------------------
 * libandroid.so AAssetManager stubs (4 symbols)
 * -------------------------------------------------------------------------- */
static int g_dummy_asset_mgr = 0x4E47AA01;

void *ndk_AAssetManager_fromJava(void *env, void *assetManager) {
    (void)env;
    (void)assetManager;
    return &g_dummy_asset_mgr;
}

void *ndk_AAssetManager_open(void *mgr, const char *filename, int mode) {
    (void)mgr;
    (void)mode;
    LOGD("[NDK] AAssetManager_open(\"%s\") -> NULL (OBB/audio_vita handles assets)",
         filename ? filename : "(null)");
    return NULL;
}

int ndk_AAsset_openFileDescriptor(void *asset, off_t *outStart, off_t *outLength) {
    (void)asset;
    if (outStart)  *outStart = 0;
    if (outLength) *outLength = 0;
    return -1;
}

void ndk_AAsset_close(void *asset) {
    (void)asset;
}

/* --------------------------------------------------------------------------
 * libOpenSLES.so COM interface stubs (7 symbols: slCreateEngine + 6 SL_IID_*)
 * -------------------------------------------------------------------------- */
static const ng_sl_iid_t k_guid_engine    = { 0x8d97c260, 0x7254, 0x11db, 0x9c8e, {0x00,0x02,0xa5,0xd5,0xc5,0x1b} };
static const ng_sl_iid_t k_guid_envreverb = { 0xc2e5d5f0, 0x94bd, 0x4763, 0x9cac, {0x4e,0x23,0x4d,0x06,0x83,0x9e} };
static const ng_sl_iid_t k_guid_play      = { 0xef0bd9c0, 0x731f, 0x11db, 0xb004, {0x00,0x02,0xa5,0xd5,0xc5,0x1b} };
static const ng_sl_iid_t k_guid_seek      = { 0xd43135a0, 0x731f, 0x11db, 0x8051, {0x00,0x02,0xa5,0xd5,0xc5,0x1b} };
static const ng_sl_iid_t k_guid_mutesolo  = { 0x5a28ebe0, 0x731f, 0x11db, 0x9786, {0x00,0x02,0xa5,0xd5,0xc5,0x1b} };
static const ng_sl_iid_t k_guid_volume    = { 0x09e8ede0, 0x731f, 0x11db, 0x9206, {0x00,0x02,0xa5,0xd5,0xc5,0x1b} };

const ng_sl_iid_t *g_ng_sl_iid_engine    = &k_guid_engine;
const ng_sl_iid_t *g_ng_sl_iid_envreverb = &k_guid_envreverb;
const ng_sl_iid_t *g_ng_sl_iid_play      = &k_guid_play;
const ng_sl_iid_t *g_ng_sl_iid_seek      = &k_guid_seek;
const ng_sl_iid_t *g_ng_sl_iid_mutesolo  = &k_guid_mutesolo;
const ng_sl_iid_t *g_ng_sl_iid_volume    = &k_guid_volume;

static uint32_t sl_ret_ok(void) { return 0; }
static void     sl_void_noop(void *self) { (void)self; }

static uint32_t sl_get_play_state(void *self, uint32_t *pState) {
    (void)self;
    if (pState) *pState = 1u; /* SL_PLAYSTATE_STOPPED */
    return 0;
}

typedef const void * const *sl_itf_t;

static const void * const g_sl_play_vtbl[16] = {
    (const void *)&sl_ret_ok,         /* +0x00 SetPlayState */
    (const void *)&sl_get_play_state, /* +0x04 GetPlayState */
    (const void *)&sl_ret_ok,         /* +0x08 RegisterCallback */
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok,         /* +0x14 SetCallbackEventsMask */
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const g_sl_generic_vtbl[16] = {
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const *g_sl_play_obj    = g_sl_play_vtbl;
static const void * const *g_sl_generic_obj = g_sl_generic_vtbl;

static uint32_t sl_object_get_interface(void *self, const ng_sl_iid_t *iid, void **pInterface);
static uint32_t sl_engine_create_player(void *self, void **pPlayer, const void *src, const void *snk,
                                        uint32_t nIf, const void *iids, const uint32_t *req);
static uint32_t sl_engine_create_mix(void *self, void **pMix, uint32_t nIf,
                                     const void *iids, const uint32_t *req);

static const void * const g_sl_object_vtbl[12] = {
    (const void *)&sl_ret_ok,               /* +0x00 Realize */
    (const void *)&sl_ret_ok,               /* +0x04 Resume */
    (const void *)&sl_ret_ok,               /* +0x08 GetState */
    (const void *)&sl_object_get_interface, /* +0x0c GetInterface */
    (const void *)&sl_ret_ok,               /* +0x10 RegisterCallback */
    (const void *)&sl_void_noop,            /* +0x14 AbortAsyncOperation */
    (const void *)&sl_void_noop,            /* +0x18 Destroy */
    (const void *)&sl_ret_ok,               /* +0x1c SetPriority */
    (const void *)&sl_ret_ok,               /* +0x20 GetPriority */
    (const void *)&sl_ret_ok,               /* +0x24 SetLossOfControlInterfaces */
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok
};

static const void * const g_sl_engine_vtbl[16] = {
    (const void *)&sl_ret_ok,               /* +0x00 CreateLEDDevice */
    (const void *)&sl_ret_ok,               /* +0x04 CreateVibraDevice */
    (const void *)&sl_engine_create_player, /* +0x08 CreateAudioPlayer */
    (const void *)&sl_ret_ok,               /* +0x0c CreateAudioRecorder */
    (const void *)&sl_ret_ok,               /* +0x10 CreateMidiPlayer */
    (const void *)&sl_ret_ok,               /* +0x14 CreateListener */
    (const void *)&sl_ret_ok,               /* +0x18 Create3DGroup */
    (const void *)&sl_engine_create_mix,    /* +0x1c CreateOutputMix */
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const *g_sl_object_inst = g_sl_object_vtbl;
static const void * const *g_sl_engine_inst = g_sl_engine_vtbl;

static uint32_t sl_object_get_interface(void *self, const ng_sl_iid_t *iid, void **pInterface) {
    (void)self;
    if (!pInterface) return 0;
    if (iid == &k_guid_engine) {
        *pInterface = (void *)&g_sl_engine_inst;
    } else if (iid == &k_guid_play) {
        *pInterface = (void *)&g_sl_play_obj;
    } else {
        *pInterface = (void *)&g_sl_generic_obj;
    }
    return 0;
}

static uint32_t sl_engine_create_player(void *self, void **pPlayer, const void *src, const void *snk,
                                        uint32_t nIf, const void *iids, const uint32_t *req) {
    (void)self; (void)src; (void)snk; (void)nIf; (void)iids; (void)req;
    if (pPlayer) *pPlayer = (void *)&g_sl_object_inst;
    return 0;
}

static uint32_t sl_engine_create_mix(void *self, void **pMix, uint32_t nIf,
                                     const void *iids, const uint32_t *req) {
    (void)self; (void)nIf; (void)iids; (void)req;
    if (pMix) *pMix = (void *)&g_sl_object_inst;
    return 0;
}

uint32_t ng_slCreateEngine(void **pEngine, uint32_t numOptions, const void *pEngineOptions,
                           uint32_t numInterfaces, const void *pInterfaceIds,
                           const uint32_t *pInterfaceRequired) {
    (void)numOptions; (void)pEngineOptions;
    (void)numInterfaces; (void)pInterfaceIds; (void)pInterfaceRequired;
    LOGI("[OpenSLES] slCreateEngine() -> stub engine object");
    if (pEngine) *pEngine = (void *)&g_sl_object_inst;
    return 0;
}
