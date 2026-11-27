# Checklist reviewer (bắt buộc cho mọi commit trong `never_gone_vita`)

1. **Không viết lại / bịa logic game**: Chỉ shim nền tảng (`bionic`, `pthread`, `dlfcn`, `OpenSL`/`audio`, `Cocos2dx*`/`FalsoJNI`, `EGL`/`GLES2`→`vitaGL`, `input`, `I/O`, `LocalStorage`). Mọi patch byte/hook vào `libcocos2dcpp.so` hoặc `libffmpeg.so` phải kiểm tra byte gốc (`preimage`) trước khi ghi và ghi đủ offset, preimage, hành vi gốc, lý do vào `PATCHES.md`.
2. **Stub JNI & API**: Trả giá trị khớp chữ ký và hành vi Android thật; log lần gọi đầu; không bịa giá trị làm sai lệch gameplay; `Cocos2dxBitmap` render chữ thật (không stub rỗng).
3. **ABI `softfp` (`pcs("aapcs")`)**: Đúng 100% cho mọi hàm bridge/import/JNI/hook nhận hoặc trả `float`/`double`.
4. **Build Vita & bảo vệ stack/heap**:
   - Build Vita xanh (`VITASDK=~/vitasdk`); `build_vita` release có **`0` symbol `test_harness`**;
   - `arm-vita-eabi-nm` xác nhận giữ nguyên `sceUserMainThreadStackSize` và `_newlib_heap_size_user` (không bị `--gc-sections` xóa);
   - `tools/make_livearea.py --verify-only` PASS (PNG 8-bit indexed `color_type=3`);
   - `eboot.bin` cài vào Vita3K `NVGN00001` khớp MD5 với bản build từ `HEAD`.
5. **Bằng chứng `FIXED` / hoàn thành mốc**: Bắt buộc có ảnh PNG dump framebuffer (`glReadPixels` trước `vglSwapBuffers` hoặc `screencapture -x -o -l <CGWindowID>`, khác MD5, không đơn sắc) + log Vita3K (`0` `[invalid_access]` khi kiểm strict, `0 GL_INVALID_*` từ M2) lưu trong `analysis/verify/`.
6. **Cô lập tuyệt đối**: Chỉ chạm `never_gone_vita/`, title `NVGN00001`, dữ liệu `ux0:data/nevergone/`. Không đụng `CHLG*`, `MMX800001`, `IMPL*`, `WBLD00001`; không commit dữ liệu game, `.so`, `.apk`, `.obb`, `extracted/`, `build*/`.
7. **Kết luận**: Ghi rõ `APPROVE` hoặc `REJECT` kèm lý do cụ thể vào `analysis/reviews/<sha>.md`. Nếu `REJECT` → mở mục `REOPENED` trong `BUGS.md`.
