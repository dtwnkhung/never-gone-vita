# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M4 (Tay cầm PS Vita, luồng offline & Save/Load — chờ review độc lập)
- **Việc đang làm**:
  - Đã hoàn tất `input_vita.{c,h}` (16-slot touch, tọa độ HUD `960×544` từ `Controls::init` & `ToolsQuickUseUI`), nâng buffer KV `ng_jni.c` (`NG_KV_VAL_MAX=2048`), gia cố `pin_ref` trong `audio_vita.c`.
  - Xác minh 2 lượt Vita3K `NVGN00001` (`--strict-null`, MD5 `eboot.bin` = `760e7b55c833032d44fcd3c54ac4dd73`):
    1) `m4_fresh`: tạo mới `DMG_01.sData` (656 B) qua `TapToStart` → `UNSEAL` (`3` PNG).
    2) `m4_play`: cold reload `DAWN Lv.1` → đi bộ D-pad trong Town → vào Stage 1 `Snowfel` → chém kiếm (`Left Stick + □`), skill (`△` kích hoạt `A+C`), HUD (`SELECT+L` `60.1 FPS, LPDDR=103MB, CDRAM=32MB, HEAP=114MB`), `shdr=254/0 glerr=0`, `0 [invalid_access]` (`8` PNG).
  - Đang gửi commit M4 cho `reviewer`.
- **Review gần nhất**: `fee63de` (M3) — **APPROVE** (`analysis/reviews/fee63de.md`).
- **Blocker**: Không có.
