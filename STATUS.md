# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M2 (Đã render logo, `TapToStart` + `"Tap to start"` & chuyển vào màn chọn nhân vật, chờ review độc lập)
- **Việc đang làm**:
  - Sửa triệt để lỗi màn hình đen M2 (`vita_overlay.c`: gọi `glClear` trước khi chạm GXM state, bỏ `glFinish()` sau `vglSwapBuffers`), hoàn thiện `Cocos2dxBitmap` (`stb_truetype` + `NotoSans-Regular.ttf`), hoàn thiện 5-pass GLSL preprocessor (`egl_shim.c`), nhúng `stb_truetype`/`dr_mp3`/`dr_wav`/`font.ttf`.
  - Xác minh Vita3K `NVGN00001` (`--strict-null`, MD5 `eboot.bin` = `c75f753bba02405c9e3ba1e26b7759c2`): 3 ảnh PNG riêng biệt (`logo`, `title` có chữ `"Tap to start"` rõ nét, `after_tap`), `0 |E| [invalid_access]`, `0 GL_INVALID_*`, `build_vita` release `0` symbol `test_harness`.
  - Đang gửi commit M2 cho `reviewer`.
- **Review gần nhất**: `5309794` (M1) — **APPROVE**.
- **Blocker**: Không có.
