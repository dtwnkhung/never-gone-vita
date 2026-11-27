# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M1 (Loader, ABI `pcs("aapcs")`, `kubridge`, dữ liệu `obb0` `STORED` & boot `StartLua.lua`)
- **Việc đang làm**:
  - Đã hoàn tất & review độc lập M0 (`analysis/reviews/e6f7215.md` = `APPROVE`), gắn tag `m0-done`.
  - Khởi chạy các worker M1: `infra-data` (CMake, LiveArea 8-bit indexed, `setup_deps.sh`, `prepare_data.py`, `vita3k_bg_run.sh`) và `loader-abi` (`main.c`, `so_util`, `dynlib` 398 UND + 68 `pcs("aapcs")`, 66 `__kuser_*` patches, `bionic_io` OBB virtual FS, `FalsoJNI`).
- **Review gần nhất**: `e6f7215` — **APPROVE** (`analysis/reviews/e6f7215.md`).
- **Blocker**: Không có.
