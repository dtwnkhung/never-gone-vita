# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | DONE (`m2-done`) | `vitaGL` + tiền xử lý GLSL ES 1.00 (5 bước, `32/32` shader ok, `0 GL_INVALID_*`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`, `(a,a,a,a)` cho `ror #24`) + `vita_overlay` (`glClear` GXM fix) + 3 ảnh PNG sắc nét (`logo`, `title` `"Tap to start"`, `after_tap`), `0 [invalid_access]`. Review `c610063` **APPROVE**. |
| M3 | IN_REVIEW | `audio_vita.c` (`sceAudioOut` 44.1 kHz stereo, `dr_mp3`+`dr_wav`, resampling 24 kHz→44.1 kHz, `fmt=17`/`fmt=85`/`JUNK`/`.wma`, `peak=32768 rms=6425.1`), `android_ndk.c` OpenSL COM pool, `bionic_io.c` (`MAP_FIXED`, `[OBB-STATS]` hit_rate 100%), `local_storage.c` escaping 2048 B, `video_vita.c` (`SendInfo`), 3 ảnh PNG (`m3_audio_logo.png`, `m3_audio_title.png`, `m3_audio_select_hero.png`). Chờ `reviewer`. |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M3 (đã xác minh `sceAudioOut` BGM+SFX thật `peak=32768, rms=6425.1`, OBB cache 100%, `LocalStorage`, video callback; đang chờ review độc lập).
- **Bước tiếp theo cụ thể**: Hoàn tất review M3 (`analysis/reviews/<sha>.md`), gắn tag `m3-done`, chuyển sang M4 (map tay cầm PS Vita `SceCtrlData` + Front Touch `SceTouchData`, chơi offline qua chọn nhân vật vào màn đầu tiên + kiểm chứng lưu/đọc `DMG_01.sData`).
- **Commit xanh cuối cùng**: `ba6bc2e` (`m2-done`).
