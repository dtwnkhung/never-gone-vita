# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | IN_REVIEW | Hoàn tất khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & ngân sách RAM (`192 MiB` heap). Kết luận: **GO** (`analysis/M0_FEASIBILITY.md`). Đang chờ `reviewer` duyệt độc lập. |
| M1 | PENDING | Loader `kubridge` + `libffmpeg.so` + `libcocos2dcpp.so` + `pcs("aapcs")` + `__kuser_*` + `obb0` STORED |
| M2 | PENDING | `vitaGL` + GLSL ES shaders + `Cocos2dxBitmap` text rasterizer + màn `TapToStart` |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (`Cocos2dxHelper` + OpenSL stub) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M0 (đã hoàn tất tài liệu khảo sát, kết luận `GO`, đang chờ review độc lập).
- **Bước tiếp theo cụ thể**: Hoàn tất review M0 (`analysis/reviews/<sha>.md`), gắn tag `m0-done`, rồi chuyển ngay sang M1 (`tools/setup_deps.sh`, `CMakeLists.txt`, `tools/make_livearea.py`, `tools/prepare_data.py`, `tools/vita3k_bg_run.sh`, `so_util`, `dynlib`, `bionic_io`, `FalsoJNI`).
- **Commit xanh cuối cùng**: `9600228` (`ng(M0): init repo, gitignore, PORT_PLAN, and ANTIGRAVITY_HANDOFF`).
