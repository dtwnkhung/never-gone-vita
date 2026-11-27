# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M2 (`vitaGL` render, GLSL ES 1.00 shaders, `Cocos2dxBitmap` & màn `TapToStart`)
- **Việc đang làm**:
  - Đã hoàn tất & review độc lập M1 (`analysis/reviews/5309794.md` = `APPROVE`), gắn tag `m1-done`.
  - Bắt đầu M2: hiện thực `Cocos2dxBitmap` (`stb_truetype` + font TTF, RGBA premultiplied `(a,a,a,a)` cho `ror #24`), hoàn chỉnh tiền xử lý GLSL ES 1.00 trong `egl_shim.c`, `vita_overlay`, và chụp kiểm chứng ảnh PNG `TapToStart` / `SingleLogin` trên Vita3K `NVGN00001`.
- **Review gần nhất**: `5309794` (M1) — **APPROVE** (`analysis/reviews/5309794.md`).
- **Blocker**: Không có.
