# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE** (`analysis/reviews/e6f7215.md`). |
| M1 | IN_PROGRESS | Loader `kubridge` + `libffmpeg.so` + `libcocos2dcpp.so` + `pcs("aapcs")` + `__kuser_*` + `obb0` STORED |
| M2 | PENDING | `vitaGL` + GLSL ES shaders + `Cocos2dxBitmap` text rasterizer + màn `TapToStart` |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (`Cocos2dxHelper` + OpenSL stub) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M1 (bắt đầu triển khai hạ tầng build/data và loader/ABI).
- **Bước tiếp theo cụ thể**: Dựng `tools/setup_deps.sh`, `CMakeLists.txt`, `tools/make_livearea.py`, `tools/prepare_data.py`, `tools/vita3k_bg_run.sh`, `src/main.c`, `src/loader/so_util.*`, `src/reimpl/{dynlib,bionic_*,logger,falso_jni_bridge}.*` và boot thử trên Vita3K `NVGN00001`.
- **Commit xanh cuối cùng**: `m0-done` (`ng(M0): finalize`).
