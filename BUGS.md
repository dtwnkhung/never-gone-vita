# BUGS — Never Gone PS Vita (`NVGN00001`)

Quy tắc:
- Chỉ đánh dấu `FIXED` khi có bằng chứng ảnh dump framebuffer (`glReadPixels` trước `vglSwapBuffers` hoặc `screencapture -x -o -l <CGWindowID>` → PNG trong `analysis/verify/`, khác MD5, không đơn sắc) + log Vita3K khớp `HEAD`.
- Reviewer `REJECT` → ghi `REOPENED` tại đây; không gắn tag mốc khi còn lỗi mở/reopened.

| ID | Mốc | Trạng thái | Mô tả | Commit / Bằng chứng |
|----|-----|------------|-------|---------------------|
| — | M0 | CLOSED | Cổng khảo sát khả thi M0 hoàn tất với kết luận **GO** (`analysis/M0_FEASIBILITY.md`), không phát hiện blocker không giải quyết được. | `analysis/M0_FEASIBILITY.md` |
| B001 | M4→M5 | OPEN | Áo choàng Dawn trong Town & Stage 1 `Snowfel` hiển thị màu xanh lá (`H ~114°`) thay vì đỏ thẫm (`H ~5.8°`, `colorId=3` trong `DMG_01.sData`, sprite gốc mask xanh dương `H=238.24°`) do bản dịch `adjObjColor.glsl` (`RGBtoHSV`/`HSVtoRGB` / `mod` / `int()`) qua `vitaGL` Cg. Cần sửa trong `ng_preprocess_glsl()` (`src/reimpl/egl_shim.c`). | Phát hiện bởi `reviewer` trong `analysis/reviews/caa9d57.md`; thấy ở `analysis/verify/m4_play_{town_entry,stage_start,combat_attack}.png` |
