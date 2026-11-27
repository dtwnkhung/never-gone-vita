# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | DONE (`m2-done`) | `vitaGL` + tiền xử lý GLSL ES 1.00 (5 bước, `32/32` shader ok, `0 GL_INVALID_*`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`, `(a,a,a,a)` cho `ror #24`) + `vita_overlay` (`glClear` GXM fix) + 3 ảnh PNG sắc nét (`logo`, `title` `"Tap to start"`, `after_tap`), `0 [invalid_access]`. Review `c610063` **APPROVE**. |
| M3 | IN_PROGRESS | Audio `sceAudioOut` (`dr_mp3`/`dr_wav` cho 21 hàm `Cocos2dxHelper` + OpenSL stub, xác minh `peak > 0, rms > 0`), OBB I/O cache/stats, `Cocos2dxLocalStorage`, video `TJ_P_01.playVideo` → `SendInfo` |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M3 (Audio `sceAudioOut`, OBB I/O cache, `Cocos2dxLocalStorage`, video callback).
- **Bước tiếp theo cụ thể**: Triển khai `audio_vita.c` (`sceAudioOut` + `dr_mp3`/`dr_wav`), hoàn thiện `android_ndk.c` OpenSL stub, `video_vita.c`, `local_storage.c`, xác minh trên Vita3K `NVGN00001` (`peak > 0, rms > 0`, ảnh PNG + log).
- **Commit xanh cuối cùng**: `m2-done` (`ng(M2): finalize`).
