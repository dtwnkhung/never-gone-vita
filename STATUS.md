# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M1 (Boot xanh `StartLua.lua` trên Vita3K `NVGN00001`, đang chờ review độc lập)
- **Việc đang làm**:
  - Build sạch cả `build_vita` (`NG_TEST_HARNESS=OFF`, `0` symbol `test_harness`) và `build_vita_test` (`NG_TEST_HARNESS=ON`); `arm-vita-eabi-gcc-nm` xác nhận giữ `sceUserMainThreadStackSize` (`4 MiB`) và `_newlib_heap_size_user` (`192 MiB`); `make_livearea.py --verify-only` PASS.
  - Vita3K `NVGN00001` (`--strict-null`, MD5 `eboot.bin` khớp `3a4b5c2af178960f299d9e07fffd17fb`) nạp `libffmpeg.so` + `libcocos2dcpp.so`, patch `66/66` `__kuser_*`, giải quyết `0` symbol thiếu, qua `JNI_OnLoad`, `nativeInit`, `StartLua.lua`, chạy 2520 frame @ 60 FPS với `0 |E| [invalid_access]`.
  - Gửi commit M1 cho `reviewer` kiểm tra.
- **Review gần nhất**: `e6f7215` (M0) — **APPROVE**.
- **Blocker**: Không có.
