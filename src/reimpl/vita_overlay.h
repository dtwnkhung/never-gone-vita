#ifndef NG_VITA_OVERLAY_H
#define NG_VITA_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void vita_overlay_init(void);
void vita_overlay_toggle(void);
int  vita_overlay_is_enabled(void);

void vita_overlay_draw_hud(float fps, float avg_ms, float max_ms,
                           uint32_t free_lpddr_mb, uint32_t free_cdram_mb,
                           uint32_t heap_used_mb);

void vita_overlay_loading_begin(void);
void vita_overlay_loading_set_stage(const char *stage, int pct, int present_now);
void vita_overlay_loading_on_frame(uint32_t frame_idx);
void vita_overlay_loading_end(uint32_t frame_idx, const char *reason);
int  vita_overlay_loading_is_active(void);

#ifdef __cplusplus
}
#endif

#endif /* NG_VITA_OVERLAY_H */
