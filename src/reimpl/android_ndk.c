/*
 * android_ndk.c — Safe libandroid.so AAsset* stubs & libOpenSLES.so COM backend wired
 * to audio_vita.
 *
 * Disassembly confirms SimpleAudioEngineOpenSL::sharedEngine has 0 callers in
 * libcocos2dcpp.so (all runtime audio routes through Cocos2dxHelper JNI -> audio_vita.c).
 * As defense-in-depth (and in case any OpenSL ES audio player is ever created via
 * slCreateEngine), all 6 SL_IID_* symbols expose valid GUID pointers, AAsset* stubs never
 * crash on NULL, and CreateAudioPlayer / SLPlayItf / SLSeekItf / SLVolumeItf / Destroy
 * forward cleanly into audio_vita.
 */
#include "reimpl/android_ndk.h"
#include "reimpl/audio_vita.h"
#include "reimpl/logger.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
    LOGD("[NDK] AAssetManager_open(\"%s\") -> NULL (OBB/URI fallback handles assets)",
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
 * libOpenSLES.so COM interface implementation (7 exported dlsym symbols)
 * -------------------------------------------------------------------------- */
#define NG_SL_RESULT_SUCCESS         0u
#define NG_SL_PLAYSTATE_STOPPED      1u
#define NG_SL_PLAYSTATE_PAUSED       2u
#define NG_SL_PLAYSTATE_PLAYING      3u
#define NG_SL_DATALOCATOR_URI        0x00000001u
#define NG_SL_DATALOCATOR_ANDROIDFD  0x800007BCu

typedef struct {
    void *pLocator;
    void *pFormat;
} NgSlDataSource;

typedef struct {
    uint32_t locatorType;
    uint8_t *URI;
} NgSlDataLocatorURI;

typedef struct {
    uint32_t locatorType;
    int32_t  fd;
    int64_t  offset;
    int64_t  length;
} NgSlDataLocatorAndroidFD;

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

static int sl_iid_eq(const ng_sl_iid_t *a, const ng_sl_iid_t *b) {
    if (!a || !b) return 0;
    return (a == b) || (memcmp(a, b, sizeof(*a)) == 0);
}

#define NG_SL_MAX_PLAYERS 32
typedef struct {
    const void * const *obj_vtbl;
    const void * const *play_vtbl;
    const void * const *seek_vtbl;
    const void * const *vol_vtbl;
    const void * const *generic_vtbl;

    int      in_use;
    int      stream_id;
    uint32_t play_state;
    int      loop;
    float    vol_scale;
    int32_t  src_fd;
    int64_t  src_off;
    int64_t  src_len;
    char     uri[512];
} NgSlPlayer;

static NgSlPlayer g_sl_players[NG_SL_MAX_PLAYERS];

static NgSlPlayer *player_from_obj(void *self) {
    uintptr_t a = (uintptr_t)self;
    if (a >= (uintptr_t)&g_sl_players[0] && a < (uintptr_t)&g_sl_players[NG_SL_MAX_PLAYERS]) {
        return (NgSlPlayer *)self;
    }
    return NULL;
}

static NgSlPlayer *player_from_sub(void *self, size_t field_off) {
    if (!self) return NULL;
    uintptr_t base = (uintptr_t)self - field_off;
    if (base >= (uintptr_t)&g_sl_players[0] && base < (uintptr_t)&g_sl_players[NG_SL_MAX_PLAYERS]) {
        return (NgSlPlayer *)base;
    }
    return NULL;
}

static uint32_t sl_ret_ok(void) { return NG_SL_RESULT_SUCCESS; }
static void     sl_void_noop(void *self) { (void)self; }

/* SLPlayItf methods */
static uint32_t sl_play_set_state(void *self, uint32_t state) {
    NgSlPlayer *p = player_from_sub(self, offsetof(NgSlPlayer, play_vtbl));
    if (!p) return NG_SL_RESULT_SUCCESS;

    if (state == NG_SL_PLAYSTATE_PLAYING) {
        if (p->play_state == NG_SL_PLAYSTATE_PAUSED && p->stream_id > 0) {
            audio_vita_resume_effect(p->stream_id);
        } else {
            if (p->stream_id > 0) {
                audio_vita_stop_effect(p->stream_id);
                p->stream_id = 0;
            }
            if (p->uri[0]) {
                p->stream_id = audio_vita_play_effect_ex(p->uri, p->loop, p->vol_scale);
            }
        }
        p->play_state = NG_SL_PLAYSTATE_PLAYING;
    } else if (state == NG_SL_PLAYSTATE_PAUSED) {
        if (p->stream_id > 0) audio_vita_pause_effect(p->stream_id);
        p->play_state = NG_SL_PLAYSTATE_PAUSED;
    } else {
        if (p->stream_id > 0) {
            audio_vita_stop_effect(p->stream_id);
            p->stream_id = 0;
        }
        p->play_state = NG_SL_PLAYSTATE_STOPPED;
    }
    return NG_SL_RESULT_SUCCESS;
}

static uint32_t sl_play_get_state(void *self, uint32_t *pState) {
    NgSlPlayer *p = player_from_sub(self, offsetof(NgSlPlayer, play_vtbl));
    if (pState) *pState = p ? p->play_state : NG_SL_PLAYSTATE_STOPPED;
    return NG_SL_RESULT_SUCCESS;
}

/* SLSeekItf methods */
static uint32_t sl_seek_set_loop(void *self, uint32_t startPos, uint32_t endPos, uint32_t enable) {
    (void)startPos;
    (void)endPos;
    NgSlPlayer *p = player_from_sub(self, offsetof(NgSlPlayer, seek_vtbl));
    if (p) p->loop = (enable != 0) ? 1 : 0;
    return NG_SL_RESULT_SUCCESS;
}

/* SLVolumeItf methods */
static uint32_t sl_vol_set_level(void *self, int16_t level_mb) {
    NgSlPlayer *p = player_from_sub(self, offsetof(NgSlPlayer, vol_vtbl));
    if (!p) return NG_SL_RESULT_SUCCESS;
    float linear;
    if (level_mb >= 0) {
        linear = 1.0f;
    } else if (level_mb <= -9600) {
        linear = 0.0f;
    } else {
        linear = powf(10.0f, (float)level_mb / 2000.0f);
    }
    p->vol_scale = linear;
    if (p->stream_id > 0) {
        audio_vita_set_effect_volume(p->stream_id, linear);
    }
    return NG_SL_RESULT_SUCCESS;
}

static const void * const g_sl_play_vtbl[16] = {
    (const void *)&sl_play_set_state,  /* +0x00 SetPlayState */
    (const void *)&sl_play_get_state,  /* +0x04 GetPlayState */
    (const void *)&sl_ret_ok,          /* +0x08 RegisterCallback */
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok,          /* +0x14 SetCallbackEventsMask */
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const g_sl_seek_vtbl[8] = {
    (const void *)&sl_ret_ok,          /* +0x00 SetPosition */
    (const void *)&sl_seek_set_loop,   /* +0x04 SetLoop */
    (const void *)&sl_ret_ok,          /* +0x08 GetLoop */
    (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const g_sl_vol_vtbl[16] = {
    (const void *)&sl_vol_set_level,   /* +0x00 SetVolumeLevel */
    (const void *)&sl_ret_ok,          /* +0x04 GetVolumeLevel */
    (const void *)&sl_ret_ok,          /* +0x08 GetMaxVolumeLevel */
    (const void *)&sl_ret_ok,          /* +0x0c SetMute */
    (const void *)&sl_ret_ok,          /* +0x10 GetMute */
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const g_sl_generic_vtbl[16] = {
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok,
    (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok, (const void *)&sl_ret_ok
};

static const void * const *g_sl_play_obj    = g_sl_play_vtbl;
static const void * const *g_sl_seek_obj    = g_sl_seek_vtbl;
static const void * const *g_sl_vol_obj     = g_sl_vol_vtbl;
static const void * const *g_sl_generic_obj = g_sl_generic_vtbl;

static uint32_t sl_object_get_interface(void *self, const ng_sl_iid_t *iid, void **pInterface);
static void     sl_object_destroy(void *self);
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
    (const void *)&sl_object_destroy,       /* +0x18 Destroy */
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
    if (!pInterface) return NG_SL_RESULT_SUCCESS;
    NgSlPlayer *p = player_from_obj(self);
    if (p) {
        if (sl_iid_eq(iid, &k_guid_play)) {
            *pInterface = (void *)&p->play_vtbl;
        } else if (sl_iid_eq(iid, &k_guid_seek)) {
            *pInterface = (void *)&p->seek_vtbl;
        } else if (sl_iid_eq(iid, &k_guid_volume)) {
            *pInterface = (void *)&p->vol_vtbl;
        } else {
            *pInterface = (void *)&p->generic_vtbl;
        }
        return NG_SL_RESULT_SUCCESS;
    }

    if (sl_iid_eq(iid, &k_guid_engine)) {
        *pInterface = (void *)&g_sl_engine_inst;
    } else if (sl_iid_eq(iid, &k_guid_play)) {
        *pInterface = (void *)&g_sl_play_obj;
    } else if (sl_iid_eq(iid, &k_guid_seek)) {
        *pInterface = (void *)&g_sl_seek_obj;
    } else if (sl_iid_eq(iid, &k_guid_volume)) {
        *pInterface = (void *)&g_sl_vol_obj;
    } else {
        *pInterface = (void *)&g_sl_generic_obj;
    }
    return NG_SL_RESULT_SUCCESS;
}

static void sl_object_destroy(void *self) {
    NgSlPlayer *p = player_from_obj(self);
    if (!p) return;
    if (p->stream_id > 0) {
        audio_vita_stop_effect(p->stream_id);
    }
    memset(p, 0, sizeof(*p));
}

static uint32_t sl_engine_create_player(void *self, void **pPlayer, const void *src, const void *snk,
                                        uint32_t nIf, const void *iids, const uint32_t *req) {
    (void)self; (void)snk; (void)nIf; (void)iids; (void)req;
    if (!pPlayer) return NG_SL_RESULT_SUCCESS;

    NgSlPlayer *slot = NULL;
    for (int i = 0; i < NG_SL_MAX_PLAYERS; i++) {
        if (!g_sl_players[i].in_use) {
            slot = &g_sl_players[i];
            break;
        }
    }
    if (!slot) {
        *pPlayer = (void *)&g_sl_object_inst;
        return NG_SL_RESULT_SUCCESS;
    }

    memset(slot, 0, sizeof(*slot));
    slot->obj_vtbl     = g_sl_object_vtbl;
    slot->play_vtbl    = g_sl_play_vtbl;
    slot->seek_vtbl    = g_sl_seek_vtbl;
    slot->vol_vtbl     = g_sl_vol_vtbl;
    slot->generic_vtbl = g_sl_generic_vtbl;
    slot->in_use       = 1;
    slot->play_state   = NG_SL_PLAYSTATE_STOPPED;
    slot->vol_scale    = 1.0f;
    slot->src_fd       = -1;

    const NgSlDataSource *ds = (const NgSlDataSource *)src;
    if (ds && ds->pLocator) {
        uint32_t ltype = *(const uint32_t *)ds->pLocator;
        if (ltype == NG_SL_DATALOCATOR_URI) {
            const NgSlDataLocatorURI *lu = (const NgSlDataLocatorURI *)ds->pLocator;
            if (lu->URI) {
                const char *u = (const char *)lu->URI;
                if (strncmp(u, "file://", 7) == 0) u += 7;
                snprintf(slot->uri, sizeof(slot->uri), "%s", u);
                LOGI("[OpenSLES] CreateAudioPlayer(URI=\"%s\")", slot->uri);
            }
        } else if (ltype == NG_SL_DATALOCATOR_ANDROIDFD) {
            const NgSlDataLocatorAndroidFD *lf = (const NgSlDataLocatorAndroidFD *)ds->pLocator;
            slot->src_fd  = lf->fd;
            slot->src_off = lf->offset;
            slot->src_len = lf->length;
            LOGI("[OpenSLES] CreateAudioPlayer(AndroidFD fd=%d off=%lld len=%lld)",
                 (int)lf->fd, (long long)lf->offset, (long long)lf->length);
        }
    }

    *pPlayer = (void *)&slot->obj_vtbl;
    return NG_SL_RESULT_SUCCESS;
}

static uint32_t sl_engine_create_mix(void *self, void **pMix, uint32_t nIf,
                                     const void *iids, const uint32_t *req) {
    (void)self; (void)nIf; (void)iids; (void)req;
    if (pMix) *pMix = (void *)&g_sl_object_inst;
    return NG_SL_RESULT_SUCCESS;
}

uint32_t ng_slCreateEngine(void **pEngine, uint32_t numOptions, const void *pEngineOptions,
                           uint32_t numInterfaces, const void *pInterfaceIds,
                           const uint32_t *pInterfaceRequired) {
    (void)numOptions; (void)pEngineOptions;
    (void)numInterfaces; (void)pInterfaceIds; (void)pInterfaceRequired;
    LOGI("[OpenSLES] slCreateEngine() -> audio_vita-wired engine object");
    if (pEngine) *pEngine = (void *)&g_sl_object_inst;
    return NG_SL_RESULT_SUCCESS;
}
