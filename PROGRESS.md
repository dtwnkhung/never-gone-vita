# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | IN_REVIEW | `vitaGL` + tiền xử lý GLSL ES 1.00 (5 bước + `water.fsh`) + `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`, `(a,a,a,a)` cho `ror #24`) + `vita_overlay` (`glClear` trước khi đổi state GXM) + 3 ảnh PNG sắc nét (`m2_title_logo.png`, `m2_title_title.png`, `m2_title_after_tap.png`), `0 GL_INVALID_*`, `0 [invalid_access]`. Chờ `reviewer`. |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (`Cocos2dxHelper` + OpenSL stub) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M2 (đã hiển thị logo, `NeverGone` + `"Tap to start"`, và màn chọn nhân vật; đang chờ review độc lập).
- **Bước tiếp theo cụ thể**: Hoàn tất review M2 (`analysis/reviews/<sha>.md`), gắn tag `m2-done`, chuyển sang M3 (Audio `sceAudioOut` + `dr_mp3`/`dr_wav` cho 21 hàm `Cocos2dxHelper` + OpenSL stub, `Cocos2dxLocalStorage`, `TJ_P_01.playVideo` → `SendInfo`).
- **Commit xanh cuối cùng**: `2a60c65` (`m1-done`).
