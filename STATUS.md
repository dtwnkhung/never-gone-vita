# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M3 (Audio `sceAudioOut`, OBB I/O cache, `Cocos2dxLocalStorage` & Video)
- **Việc đang làm**:
  - Đã hoàn tất & review độc lập M2 (`analysis/reviews/c610063.md` = `APPROVE`), gắn tag `m2-done`.
  - Bắt đầu M3: hiện thực mixer `sceAudioOut` (`dr_mp3.h` + `dr_wav.h`, MP3 + PCM/IMA-ADPCM/MP3-in-WAV, `.wma` fallback an toàn) cho cả 21 hàm `Cocos2dxHelper` và `android_ndk.c` OpenSL stub, kiểm chứng `peak > 0, rms > 0`; kiểm tra `bionic_io.c` LRU cache & `MAP_FIXED`, `local_storage.c`, và `video_vita.c` (`TJ_P_01.playVideo` → `SendInfo`).
- **Review gần nhất**: `c610063` (M2) — **APPROVE** (`analysis/reviews/c610063.md`).
- **Blocker**: Không có.
