/*
 * audio_vita.c — M1 SimpleAudioEngine state-tracking interface (fleshed out with
 * sceAudioOut + MP3/WAV decoders in M3).
 */
#include "reimpl/audio_vita.h"
#include "reimpl/logger.h"

#include <stdint.h>

static float    g_bgm_volume     = 1.0f;
static float    g_sfx_volume     = 1.0f;
static int      g_bgm_playing    = 0;
static uint32_t g_next_stream_id = 1;

static float clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

void audio_vita_init(void) {
    g_bgm_volume  = 1.0f;
    g_sfx_volume  = 1.0f;
    g_bgm_playing = 0;
}

void audio_vita_end(void) {
    g_bgm_playing = 0;
}

void audio_vita_preload_bgm(const char *path) {
    static int logged = 0;
    if (++logged <= 3) LOGI("[AUDIO] preloadBackgroundMusic(\"%s\") [M1 stub]", path ? path : "");
}

void audio_vita_play_bgm(const char *path, int loop) {
    static int logged = 0;
    g_bgm_playing = 1;
    if (++logged <= 5) LOGI("[AUDIO] playBackgroundMusic(\"%s\", loop=%d) [M1 stub]", path ? path : "", loop);
}

void audio_vita_stop_bgm(void) { g_bgm_playing = 0; }
void audio_vita_pause_bgm(void) { g_bgm_playing = 0; }
void audio_vita_resume_bgm(void) { g_bgm_playing = 1; }
void audio_vita_rewind_bgm(void) {}
int  audio_vita_is_bgm_playing(void) { return g_bgm_playing; }
float audio_vita_get_bgm_volume(void) { return g_bgm_volume; }
void  audio_vita_set_bgm_volume(float vol) { g_bgm_volume = clamp01(vol); }

int audio_vita_play_effect(const char *path, int loop) {
    static int logged = 0;
    int id = (int)(__atomic_fetch_add(&g_next_stream_id, 1u, __ATOMIC_RELAXED) & 0x7fffffffu);
    if (id <= 0) id = 1;
    if (++logged <= 5) LOGI("[AUDIO] playEffect(\"%s\", loop=%d) -> id=%d [M1 stub]", path ? path : "", loop, id);
    return id;
}

void  audio_vita_stop_effect(int stream_id) { (void)stream_id; }
float audio_vita_get_effects_volume(void) { return g_sfx_volume; }
void  audio_vita_set_effects_volume(float vol) { g_sfx_volume = clamp01(vol); }

void audio_vita_preload_effect(const char *path) {
    static int logged = 0;
    if (++logged <= 3) LOGD("[AUDIO] preloadEffect(\"%s\") [M1 stub]", path ? path : "");
}

void audio_vita_unload_effect(const char *path) { (void)path; }
void audio_vita_pause_effect(int stream_id) { (void)stream_id; }
void audio_vita_pause_all_effects(void) {}
void audio_vita_resume_effect(int stream_id) { (void)stream_id; }
void audio_vita_resume_all_effects(void) {}
void audio_vita_stop_all_effects(void) {}
