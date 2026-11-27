# BUGS — Never Gone PS Vita (`NVGN00001`)

Quy tắc:
- Chỉ đánh dấu `FIXED` khi có bằng chứng ảnh dump framebuffer (`glReadPixels` trước `vglSwapBuffers` hoặc `screencapture -x -o -l <CGWindowID>` → PNG trong `analysis/verify/`, khác MD5, không đơn sắc) + log Vita3K khớp `HEAD`.
- Reviewer `REJECT` → ghi `REOPENED` tại đây; không gắn tag mốc khi còn lỗi mở/reopened.

| ID | Mốc | Trạng thái | Mô tả | Commit / Bằng chứng |
|----|-----|------------|-------|---------------------|
| — | M0 | CLOSED | Cổng khảo sát khả thi M0 hoàn tất với kết luận **GO** (`analysis/M0_FEASIBILITY.md`), không phát hiện blocker không giải quyết được. | `analysis/M0_FEASIBILITY.md` |
| B001 | M4→M5 | FIXED | Áo choàng Dawn trong Town & Stage 1 `Snowfel` hiển thị màu xanh lá thay vì đỏ thẫm (`colorId=3`, `H=+127.602°` trên mask xanh dương `H=238.24°`). Nguyên nhân gốc: `SceShaccCg` gộp hai cặp nhân+so sánh trong `RGBtoHSV()` thành lệnh PowerVR SGX USSE2 `VTEST` (`H *= 60.0; if (H < 0.0)` và `S = S * S_Param; if (S == 0.0)`) làm rơi ghi thanh ghi kết quả nhân, khiến hue đầu vào tụt về `~3.97°` (+`127.6°` → xanh lá). Sửa trong `ng_preprocess_glsl()` (`src/reimpl/egl_shim.c`) bằng `glsl_replace_func_def()` thay `RGBtoHSV` & `HSVtoRGB` sang dạng branchless Sam Hocevar GLSL ES 1.00 (không sửa `.so`/OBB). | `egl_shim.c`; PNG `analysis/verify/m5_perf_{town_entry,combat_attack,combat_hud}.png` (áo đỏ thẫm rõ nét, `shdr=254/0`, `glerr=0`, `0 [invalid_access]`) + log `analysis/verify/m5_perf_nevergone.log` |
