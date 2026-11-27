# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | IN_PROGRESS | Khởi tạo repo, `PORT_PLAN.md`, `ANTIGRAVITY_HANDOFF.md`; chờ Orchestrator Neon thực hiện cổng khảo sát M0 |
| M1 | PENDING | Loader `kubridge` + `libffmpeg.so` + `libcocos2dcpp.so` + `pcs("aapcs")` + `__kuser_*` + `obb0` STORED |
| M2 | PENDING | `vitaGL` + GLSL ES shaders + `Cocos2dxBitmap` text rasterizer + màn `TapToStart` |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (Cocos2dxHelper + OpenSL) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: Khởi tạo dự án (`M0` bắt đầu).
- **Bước tiếp theo cụ thể**: Thực hiện cổng khảo sát khả thi M0 (`analysis/M0_ELF_IMPORTS.md`, `analysis/JNI_SURFACE.md`, `analysis/M0_ASSETS_RAM.md`, `analysis/M0_SYSTEMS.md`, `analysis/M0_FEASIBILITY.md`).
- **Commit xanh cuối cùng**: Khởi tạo ban đầu (tài liệu & kế hoạch).
