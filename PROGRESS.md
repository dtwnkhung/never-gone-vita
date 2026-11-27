# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | IN_REVIEW | Đã dựng `setup_deps.sh`, `CMakeLists.txt`, `make_livearea.py`, `prepare_data.py`, `vita3k_bg_run.sh`, loader 2 `.so` (`libffmpeg.so` → `libcocos2dcpp.so`), 66 `__kuser_*` patches, 398 UND + 68 `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, 65 JNI. Vita3K `NVGN00001` boot qua `JNI_OnLoad`, `applicationDidFinishLaunching`, `StartLua.lua`, chạy 2520 frame @ 60 FPS, `0 [invalid_access]`. Chờ `reviewer`. |
| M2 | PENDING | `vitaGL` + GLSL ES shaders + `Cocos2dxBitmap` text rasterizer + màn `TapToStart` |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (`Cocos2dxHelper` + OpenSL stub) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M1 (đã boot xanh qua `StartLua.lua` trên Vita3K `NVGN00001`, đang chờ review độc lập).
- **Bước tiếp theo cụ thể**: Hoàn tất review M1 (`analysis/reviews/<sha>.md`), gắn tag `m1-done`, chuyển sang M2 (tiền xử lý GLSL ES 1.00 5 bước trong `egl_shim.c`, `vita_overlay`, `Cocos2dxBitmap` với `stb_truetype` + font TTF tự do, ảnh chụp `TapToStart`).
- **Commit xanh cuối cùng**: `e824e42` (`m0-done`).
