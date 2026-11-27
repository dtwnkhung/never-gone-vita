# BUGS — Never Gone PS Vita (`NVGN00001`)

Quy tắc:
- Chỉ đánh dấu `FIXED` khi có bằng chứng ảnh dump framebuffer (`glReadPixels` trước `vglSwapBuffers` hoặc `screencapture -x -o -l <CGWindowID>` → PNG trong `analysis/verify/`, khác MD5, không đơn sắc) + log Vita3K khớp `HEAD`.
- Reviewer `REJECT` → ghi `REOPENED` tại đây; không gắn tag mốc khi còn lỗi mở/reopened.

| ID | Mốc | Trạng thái | Mô tả | Commit / Bằng chứng |
|----|-----|------------|-------|---------------------|
| — | M0 | CLOSED | Cổng khảo sát khả thi M0 hoàn tất với kết luận **GO** (`analysis/M0_FEASIBILITY.md`), không phát hiện blocker không giải quyết được. | `analysis/M0_FEASIBILITY.md` |
