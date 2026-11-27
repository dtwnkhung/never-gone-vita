# PROGRESS — Never Gone → PS Vita (`NVGN00001`)

| Mốc | Trạng thái | Ghi chú |
|---|---|---|
| M0 | DONE (`m0-done`) | Khảo sát ELF (`398` UND, `68` `pcs("aapcs")`, `66` `__kuser_*`), JNI (`65` static + `22` exports), `16+22` shaders, offline `NG_Single_Korea`, `obb0` & RAM (`192 MiB` heap). Review `e6f7215` **APPROVE**. |
| M1 | DONE (`m1-done`) | Dual-SO loader (`libffmpeg.so` → `libcocos2dcpp.so`), `66/66` `__kuser_*` patches, `398/398` UND + `68/68` `pcs("aapcs")`, OBB VFS `STORED` 4KB-aligned, `65` JNI. Vita3K `NVGN00001` boot qua `StartLua.lua`, 2520 frame @ 60 FPS, `0 [invalid_access]`. Review `5309794` **APPROVE**. |
| M2 | IN_PROGRESS | `vitaGL` + tiền xử lý GLSL ES 1.00 + `Cocos2dxBitmap` (`stb_truetype` + TTF) + `vita_overlay` + kiểm chứng ảnh chụp màn `TapToStart` |
| M3 | PENDING | OBB I/O cache + `sceAudioOut` (`Cocos2dxHelper` + OpenSL stub) + `LocalStorage` + video |
| M4 | PENDING | Input tay cầm Vita + Touch UI + Offline/SinglePlayer flow + Save/Load |
| M5 | PENDING | Hiệu năng, dọn log, LiveArea 8-bit colormap, VPK release + README |
| M6 | PENDING | Kiểm thử phần cứng PS Vita thật |

## Trạng thái tạm dừng
- **Mốc hiện tại**: M2 (`vitaGL` render, GLSL ES shaders, `Cocos2dxBitmap` text rasterizer, `TapToStart` PNG capture).
- **Bước tiếp theo cụ thể**: Triển khai `Cocos2dxBitmap` với `stb_truetype.h` + font TTF tự do, hoàn thiện bộ tiền xử lý GLSL ES 1.00 (`egl_shim.c`) + `vita_overlay`, chụp & kiểm tra PNG `TapToStart` / `SingleLogin` trên Vita3K `NVGN00001`.
- **Commit xanh cuối cùng**: `m1-done` (`ng(M1): finalize`).
