# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M5 (Đánh bóng, sửa `B001`, dọn log release, HUD & `README.md` — chờ review độc lập)
- **Việc đang làm**:
  - Đã đóng `B001` (**FIXED**): thay `RGBtoHSV`/`HSVtoRGB` trong `ng_preprocess_glsl()` (`src/reimpl/egl_shim.c`) bằng bản branchless Sam Hocevar tránh hazard `VTEST` của `SceShaccCg`; áo choàng Dawn trong Town & Stage 1 `Snowfel` hiển thị đỏ thẫm đúng màu gốc (`m5_perf_{town_entry,combat_attack,combat_hud}.png`).
  - Đã lọc log debug guest (`prio <= 3`) trong bản release (`#ifndef NG_TEST_HARNESS`), dời HUD `SELECT+L` sang top-center không che thanh HP, và viết `README.md` tiếng Việt đầy đủ hướng dẫn M6.
  - Xác minh Vita3K (`--strict-null`): Test (`15ed4313...`) chạy qua Town + Stage 1 @ `59.9–60.8 FPS`, `shdr=254/0 glerr=0`, `0 [invalid_access]`, `28` `.gxp` trong `shader_cache/`; Release (`8bb4919c...`, `0` `test_harness` symbol, LiveArea 8-bit OK) boot sạch @ `60 FPS`, `0` dòng spam debug.
  - Đang gửi commit M5 cho `reviewer`.
- **Review gần nhất**: `caa9d57` (M4) — **APPROVE** (`analysis/reviews/caa9d57.md`).
- **Blocker**: Không có.
