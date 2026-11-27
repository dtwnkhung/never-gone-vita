/*
 * vita_overlay.c — M1 boot-stage telemetry & overlay interface (GXM HUD fleshed out in M2).
 */
#include "reimpl/vita_overlay.h"
#include "reimpl/logger.h"

static int g_overlay_inited  = 0;
static int g_overlay_enabled = 0;
static int g_loading_active  = 0;

void vita_overlay_init(void) {
    if (g_overlay_inited) return;
    g_overlay_inited = 1;
    LOGI("[OVERLAY] vita_overlay initialized (M1 minimal)");
}

void vita_overlay_toggle(void) {
    g_overlay_enabled = !g_overlay_enabled;
    LOGI("[OVERLAY] HUD %s", g_overlay_enabled ? "enabled" : "disabled");
}

int vita_overlay_is_enabled(void) {
    return g_overlay_enabled;
}

void vita_overlay_draw_hud(float fps, float avg_ms, float max_ms,
                           uint32_t free_lpddr_mb, uint32_t free_cdram_mb,
                           uint32_t heap_used_mb) {
    (void)fps; (void)avg_ms; (void)max_ms;
    (void)free_lpddr_mb; (void)free_cdram_mb; (void)heap_used_mb;
}

void vita_overlay_loading_begin(void) {
    g_loading_active = 1;
}

void vita_overlay_loading_set_stage(const char *stage, int pct, int present_now) {
    (void)present_now;
    LOGI("[BOOT-STAGE] %3d%% %s", pct, stage ? stage : "");
}

void vita_overlay_loading_on_frame(uint32_t frame_idx) {
    if (g_loading_active && frame_idx >= 1) {
        vita_overlay_loading_end(frame_idx, "first_game_frame");
    }
}

void vita_overlay_loading_end(uint32_t frame_idx, const char *reason) {
    if (!g_loading_active) return;
    g_loading_active = 0;
    LOGI("[BOOT-STAGE] Loading overlay ended at frame=%u (%s)",
         (unsigned)frame_idx, reason ? reason : "done");
}

int vita_overlay_loading_is_active(void) {
    return g_loading_active;
}
