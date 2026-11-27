# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | DONE (`m2-done`) | `vitaGL` + tiền xử lý GLSL ES 1.00 (`32/32` shader ok, `0 GL_INVALID_*`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`) + `vita_overlay` + 3 ảnh PNG sắc nét (`logo`, `title` `"Tap to start"`, `after_tap`). Review `c610063` **APPROVE**. |
| M3 | DONE (`m3-done`) | `sceAudioOut` 44.1 kHz stereo mixer (`dr_mp3`+`dr_wav`, `peak=32768 rms=6425.1`), OpenSL stub, OBB LRU cache `100.0%`, `MAP_FIXED`, `local_storage.c` escaping 2048 B, `video_vita.c` `SendInfo`, 3 PNG verified. Review `fee63de` **APPROVE**. |
| M4 | DONE (`m4-done`) | `input_vita.{c,h}` 16-slot multi-touch + map tay cầm PS Vita hiệu chuẩn `0 px` theo HUD `960×544` (Left Stick/D-pad, `□` A, `○` B, `×` C, `△` A+C, `L`/`R` Item, `START`/`SELECT`, `SELECT+L` HUD, Front Touch); sửa KV buffer `2048 B` (`ng_jni.c`) + refcount `audio_vita.c`. Xác minh 2 lượt Vita3K (`m4_fresh` + `m4_play` qua `Snowfel` Stage 1 @ 60.1 FPS, `0 [invalid_access]`, `0 GL_INVALID_*`, 11 PNG). Review `caa9d57` **APPROVE**. |
| M5 | IN_PROGRESS | Sửa `adjObjColor.glsl` (`B001` áo Dawn xanh lá→đỏ), dọn log release (`NG_TEST_HARNESS=OFF`), căn lại vị trí HUD `vita_overlay`, kiểm tra `shader_cache` & `[PERF]`/`[MEM]`, LiveArea 8-bit, VPK release + `README.md`. |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M5 (vừa chuyển từ M4 `m4-done`; đang triển khai sửa lỗi shader `B001`, tối ưu log release, dọn HUD và viết `README.md`).
- **Bước tiếp theo cụ thể**: `loader-abi` xử lý `B001` (`adjObjColor.glsl`), lọc log release & chỉnh HUD `vita_overlay`; `infra-data` viết `README.md`; sau đó build + verify Vita3K `m5_perf` & review độc lập.
- **Commit xanh cuối cùng**: `caa9d57` (`m4-done` sau commit finalize).
