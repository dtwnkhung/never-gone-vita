# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | DONE (`m2-done`) | `vitaGL` + tiền xử lý GLSL ES 1.00 (`32/32` shader ok, `0 GL_INVALID_*`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`) + `vita_overlay` + 3 ảnh PNG sắc nét (`logo`, `title` `"Tap to start"`, `after_tap`). Review `c610063` **APPROVE**. |
| M3 | DONE (`m3-done`) | `sceAudioOut` 44.1 kHz stereo mixer (`dr_mp3`+`dr_wav`, `peak=32768 rms=6425.1`), OpenSL stub, OBB LRU cache `100.0%`, `MAP_FIXED`, `local_storage.c` escaping 2048 B, `video_vita.c` `SendInfo`, 3 PNG verified. Review `fee63de` **APPROVE**. |
| M4 | DONE (`m4-done`) | `input_vita.{c,h}` 16-slot multi-touch + map tay cầm PS Vita hiệu chuẩn `0 px` theo HUD `960×544` (Left Stick/D-pad, `□` A, `○` B, `×` C, `△` A+C, `L`/`R` Item, `START`/`SELECT`, `SELECT+L` HUD, Front Touch); sửa KV buffer `2048 B` (`ng_jni.c`) + refcount `audio_vita.c`. Xác minh 2 lượt Vita3K (`m4_fresh` + `m4_play` qua `Snowfel` Stage 1 @ 60.1 FPS, `0 [invalid_access]`, `0 GL_INVALID_*`, 11 PNG). Review `caa9d57` **APPROVE**. |
| M5 | IN_REVIEW | Sửa triệt để `B001` (`SceShaccCg` USSE2 `VTEST` trong `adjObjColor.glsl`/`Grey.glsl` qua `glsl_replace_func_def()` trong `egl_shim.c`, áo choàng Dawn hiển thị đỏ thẫm chuẩn trong Town & Stage 1); lọc spam `ANDROID_LOG_VERBOSE`/`DEBUG` (`prio <= 3`) ở bản release (`!NG_TEST_HARNESS`, log release 20s chỉ còn `119` dòng, `0` spam); dời `vita_overlay_draw_hud` sang top-center không che avatar/HP; `shader_cache` ấm `28` `.gxp` (`shdr=254/0`, `glerr=0`, `59.9–60.8 FPS`); viết `README.md` tiếng Việt; VPK release (`build_vita`, `0` `test_harness` symbol, LiveArea 8-bit OK) & VPK test đã kiểm chứng Vita3K. Chờ `reviewer`. |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M5 (đã hoàn tất sửa `B001`, dọn log release, dời HUD, viết `README.md` và xác minh cả bản Test lẫn Release trên Vita3K; đang chờ review độc lập).
- **Bước tiếp theo cụ thể**: Hoàn tất review M5 (`analysis/reviews/<sha>.md`), gắn tag `m5-done`, sẵn sàng sang M6 kiểm thử máy PS Vita thật với `build_vita_real` / `README.md`.
- **Commit xanh cuối cùng**: `dee1a7d` (`m4-done`).
