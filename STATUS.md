# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M5 (Hiệu năng, sửa `adjObjColor.glsl`, dọn log release, HUD, LiveArea & `README.md`)
- **Việc đang làm**:
  - Đã finalize M4 (`m4-done`) sau khi `reviewer` chấm **APPROVE** cho commit `caa9d57` (`analysis/reviews/caa9d57.md`).
  - Đã ghi nhận lỗi `B001` (OPEN) vào `BUGS.md`: áo choàng Dawn xanh lá thay vì đỏ thẫm trong Town/Stage 1 do `adjObjColor.glsl` qua `vitaGL`.
  - Đang giao `loader-abi` sửa `B001` trong `egl_shim.c`, lọc `ANDROID_LOG_DEBUG` ở bản release (`!NG_TEST_HARNESS`), căn giữa HUD `vita_overlay`, kiểm tra `shader_cache` & `[PERF]`/`[MEM]`.
  - Đang giao `infra-data` viết `README.md` (tiếng Việt) hướng dẫn cài đặt, dữ liệu, điều khiển và kiểm thử M6 trên máy thật.
- **Review gần nhất**: `caa9d57` (M4) — **APPROVE** (`analysis/reviews/caa9d57.md`).
- **Blocker**: Không có (`B001` là lỗi thẩm mỹ shader M5 đã khoanh vùng tại `ng_preprocess_glsl()`).
