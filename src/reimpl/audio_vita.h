#ifndef NG_AUDIO_VITA_H
#define NG_AUDIO_VITA_H

#ifdef __cplusplus
extern "C" {
#endif

/* Complete 21-method CocosDenshion::SimpleAudioEngine backend interface (M1 stubs, M3 sceAudioOut) */
void  audio_vita_init(void);
void  audio_vita_end(void);

void  audio_vita_preload_bgm(const char *path);
void  audio_vita_play_bgm(const char *path, int loop);
void  audio_vita_stop_bgm(void);
void  audio_vita_pause_bgm(void);
void  audio_vita_resume_bgm(void);
void  audio_vita_rewind_bgm(void);
int   audio_vita_is_bgm_playing(void);
float audio_vita_get_bgm_volume(void);
void  audio_vita_set_bgm_volume(float vol);

int   audio_vita_play_effect(const char *path, int loop);
void  audio_vita_stop_effect(int stream_id);
float audio_vita_get_effects_volume(void);
void  audio_vita_set_effects_volume(float vol);
void  audio_vita_preload_effect(const char *path);
void  audio_vita_unload_effect(const char *path);
void  audio_vita_pause_effect(int stream_id);
void  audio_vita_pause_all_effects(void);
void  audio_vita_resume_effect(int stream_id);
void  audio_vita_resume_all_effects(void);
void  audio_vita_stop_all_effects(void);

#ifdef __cplusplus
}
#endif

#endif /* NG_AUDIO_VITA_H */
