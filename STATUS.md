# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M4 (Input tay cầm PS Vita, luồng offline & Save/Load)
- **Việc đang làm**:
  - Đã hoàn tất & review độc lập M3 (`analysis/reviews/fee63de.md` = `APPROVE`), gắn tag `m3-done`.
  - Bắt đầu M4: giao `loader-abi` khảo sát tọa độ HUD chiến đấu `960×544`, map đầy đủ tay cầm PS Vita (`SceCtrlData` D-pad/Left Stick + `□`/`×`/`△`/`○`/`L`/`R`/`START`/`SELECT` + Front Touch `SceTouchData`) trong `input_vita.c`, nâng buffer `ng_jni.c` lên `NG_KV_VAL_MAX` (`2048`), và gia cố refcount `audio_vita.c`.
- **Review gần nhất**: `fee63de` (M3) — **APPROVE** (`analysis/reviews/fee63de.md`).
- **Blocker**: Không có.
