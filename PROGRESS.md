# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | DONE (`m2-done`) | `vitaGL` + tiền xử lý GLSL ES 1.00 (`32/32` shader ok, `0 GL_INVALID_*`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`) + `vita_overlay` + 3 ảnh PNG sắc nét (`logo`, `title` `"Tap to start"`, `after_tap`). Review `c610063` **APPROVE**. |
| M3 | DONE (`m3-done`) | `sceAudioOut` 44.1 kHz stereo mixer (`dr_mp3`+`dr_wav`, `peak=32768 rms=6425.1`), OpenSL stub, OBB LRU cache `100.0%`, `MAP_FIXED`, `local_storage.c` escaping 2048 B, `video_vita.c` `SendInfo`, 3 PNG verified. Review `fee63de` **APPROVE**. |
| M4 | IN_PROGRESS | Map tay cầm PS Vita (`SceCtrlData` + Front Touch `SceTouchData`) theo tọa độ HUD thực tế, luồng offline chọn nhân vật → vào màn đầu tiên → lưu & nạp lại `DMG_01.sData`. |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M4 (Map tay cầm PS Vita, luồng offline vào màn chơi đầu tiên & lưu/nạp `DMG_*.sData`).
- **Bước tiếp theo cụ thể**: Hiệu chuẩn tọa độ nút HUD chiến đấu trên `960×544`, triển khai map tay cầm PS Vita trong `input_vita.c`, vá buffer `NG_KV_VAL_MAX` trong `ng_jni.c`, kiểm chứng chơi offline & save/reload trên Vita3K `NVGN00001`.
- **Commit xanh cuối cùng**: `m3-done` (`ng(M3): finalize`).
