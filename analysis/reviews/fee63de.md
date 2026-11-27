# Independent Review: `fee63de` (`ng(M3): sceAudioOut mixer, OBB I/O cache, LocalStorage, and video callback`)

- **Commit:** `fee63de4d45caeba1764dbe19cbaf1a58f2da24f` (`HEAD -> main`)
- **Scope:** Milestone 3 — real 44.1 kHz stereo S16LE `sceAudioOut` multi-channel mixer (`dr_mp3.h` + `dr_wav.h`, 21 `Cocos2dxHelper` audio methods, direct-OBB BGM streaming + 24 kHz->44.1 kHz resampling + SFX LRU cache + WAV `fmt=17`/`fmt=85`/`JUNK`/`.wma` handling), `android_ndk.c` OpenSL ES COM pool + `AAsset*` stubs, `bionic_io.c` `MAP_FIXED` hardening + `[OBB-STATS]`, `local_storage.c` lossless KV escaping & 2048 B values, `video_vita.c` OBB check + `SendInfo` callback, and Vita3K M3 runtime/visual verification.
- **Reviewer:** `@reviewer` (read-only audit; zero production source/build/data edits)
- **Verdict:** **`APPROVE`**

---

## 1. Repository Cleanliness & Project Isolation

- `git status`: clean working tree on `fee63de`.
- `git show --stat fee63de`: 17 files changed (`+4049 / -198`).
- Tracked forbidden artifact audit (`git ls-files | grep -E '\.(so|apk|obb|dex|ttf|otf)$|^third_party/|^extracted/|^build'`): **0 matches**. `dr_mp3.h` and `dr_wav.h` remain untracked in `third_party/dr_libs/`.
- Isolation audit (`git show fee63de | grep -nE 'CHLG|MMX8|WBLD|IMPL'`): **0** forbidden project Title IDs or data paths (only `#define DR_MP3_IMPLEMENTATION` and `#define DR_WAV_IMPLEMENTATION`). Strictly scoped to `never_gone_vita` / `NVGN00001` / `ux0:data/nevergone/`.

---

## 2. Checklist Verification (`REVIEW_CHECKLIST.md`)

### Rule 1 — No Fabricated Game Logic & Preimage-Checked Patches
- **PASS.** Zero fabricated or rewritten game/Lua logic. All code changes are clean platform shims (`audio_vita.{c,h}`, `android_ndk.c`, `bionic_io.{c,h}`, `local_storage.{c,h}`, `video_vita.c`, `main.c`).
- Existing `66/66` `__kuser_*` patches apply cleanly at runtime (`failed=0` in `analysis/verify/m3_nevergone.log`).

### Rule 2 — Audio Mixer (`src/reimpl/audio_vita.{c,h}`) & OpenSL ES / NDK (`src/reimpl/android_ndk.c`)
- **PASS.** Audited full `src/reimpl/audio_vita.c` (1,433 lines), `src/reimpl/android_ndk.c` (398 lines), and JNI bindings in `src/jni/ng_jni.c`:
  - **Dedicated `sceAudioOut` mixer:** `ng_audio_mixer` worker thread outputs 44100 Hz stereo S16LE 1024-frame grains (`g_mix_out` 64-byte aligned for DMA) to `SCE_AUDIO_OUT_PORT_TYPE_BGM` with automatic `SCE_AUDIO_OUT_PORT_TYPE_MAIN` fallback.
  - **Direct-OBB streaming & path resolution:** `AudioStreamIo` uses an 8 KB read-ahead buffer over `bionic_io_obb_lookup` / `bionic_io_obb_read_at` (with `bionic_fopen` fallback), resolving `/nevergone/assets/...`, `assets/...`, and relative paths (`sound/...`, `gamescene_ui/...`, `UI_Sound/...`, `Load/...`).
  - **Format & edge-case coverage (`DR_MP3_NO_STDIO` + `DR_WAV_NO_STDIO`):**
    - `.mp3` BGM streaming (`drmp3_init`) and SFX decoding (`drmp3_open_memory_and_read_pcm_frames_s16`).
    - `.wav` PCM (`fmt=1`), IMA-ADPCM (`fmt=17`), and `JUNK` chunks via `dr_wav` + custom RIFF chunk scanner `wav_inspect_riff()`.
    - MP3-in-WAV (`fmt=85`, e.g. `Heart_Fast.wav`) explicitly detected by `wav_inspect_riff()` and decoded from the RIFF `data` payload via `dr_mp3` (with fallback for other exotic compressed WAVs).
    - `.wma` (`eatOver.wma`) detected by both case-insensitive `.wma` suffix and ASF magic header (`30 26 B2 75 8E 66 CF 11`) -> bounded warning + clean silent no-op.
    - 32.32 fixed-point linear resampling both on SFX decode (`resample_s16_to_44100`) and on-the-fly BGM streaming (`mix_bgm_locked`) — proven live on 24 kHz `SingleSelectHero_bj.mp3` -> 44.1 kHz output.
    - Ref-counted 64-entry / 6 MiB LRU SFX PCM cache (`sfx_ensure_cached` performs OBB I/O and decoding outside `g_audio_mtx` so the mixer thread never stalls) + 16 simultaneous voices.
  - **All 21 `Cocos2dxHelper` audio methods:** Verified 21/21 implemented in `audio_vita.{c,h}` and wired in `ng_jni.c` (`preloadBackgroundMusic`, `playBackgroundMusic`, `stopBackgroundMusic`, `pauseBackgroundMusic`, `resumeBackgroundMusic`, `rewindBackgroundMusic`, `isBackgroundMusicPlaying`, `getBackgroundMusicVolume`, `setBackgroundMusicVolume`, `playEffect`, `stopEffect`, `end`, `getEffectsVolume`, `setEffectsVolume`, `preloadEffect`, `unloadEffect`, `pauseEffect`, `pauseAllEffects`, `resumeEffect`, `resumeAllEffects`, `stopAllEffects`).
  - **`android_ndk.c`:** Safe `libandroid.so` `AAsset*` stubs (zero NULL deref), 6 valid `SL_IID_*` GUIDs, and a 32-slot `NgSlPlayer` COM pool parsing `SL_DATALOCATOR_URI` / `SL_DATALOCATOR_ANDROIDFD` and forwarding `SLPlayItf::SetPlayState`/`GetPlayState`, `SLSeekItf::SetLoop`, `SLVolumeItf::SetVolumeLevel` (mB -> linear), and `SLObjectItf::Destroy` to `audio_vita`. Zero float/double parameters cross the guest COM ABI boundary (`int16_t`/`uint32_t` only), preserving softfp/hardfp safety.

### Rule 3 — OBB I/O (`bionic_io.{c,h}`), LocalStorage (`local_storage.{c,h}`), Video (`video_vita.c`) & ABI
- **PASS.**
  - **`src/reimpl/bionic_io.c`:** `bionic_mmap` validates `length == 0` (`EINVAL`), handles `BIONIC_MAP_FIXED` safely (allows page-aligned in-place remapping within already-tracked `g_mmap_regions`; rejects outside regions with `EINVAL` + warning), and respects `BIONIC_MAP_ANON` vs file-backed population. Save isolation (`/nevergone/<other>` -> `ux0:data/nevergone/save/<other>`) verified in code and live in `m3_audio.log` (`DMG_01.sData`, `DMG_02.sData` probed under `ux0:data/nevergone/save/`). Added `bionic_io_log_obb_stats()` called at `after_nativeInit`, `frame_120`, `frame_360`, every 600 frames, and `shutdown`.
  - **`src/reimpl/local_storage.{c,h}`:** Lossless `kv_write_escaped()` / `kv_unescape()` (`\\`, `\n`, `\r`, `\t`), `NG_KV_VAL_MAX` raised from `512` to `2048`, lazy heap allocation for the 512-entry table, over-long line draining, duplicate-key deduplication, redundant-write suppression, atomic `.tmp` + `fflush`/`ferror`/`fclose` + `sceIoRemove` + `sceIoRename` (with direct-copy fallback), and clean diagnostics matching `ng_jni.c`'s exact `destory` typo (`MID_LS_DESTORY -> local_storage_destroy()`).
  - **`src/reimpl/video_vita.c`:** Checks OBB presence via `bionic_io_obb_lookup`, logs asset size/status, and atomically queues non-blocking `Cocos2dxHelper_SendInfo("send info seccesfully!")` so `GameSceneUI::playVideoDone()` clears `m_bIsPlayingVideo` without soft-locking.
  - **Softfp `pcs("aapcs")`:** All **68/68** `sfp_*` symbols verified present in `build_vita/never_gone_vita` (`missing=[]`).

### Rule 4 — Build, Stack/Heap, LiveArea, Release Cleanliness & `eboot.bin` MD5 Parity
All commands executed directly against HEAD `fee63de`:

| Check | Result | Evidence |
|---|---|---|
| Build freshness vs `fee63de` | **PASS** | `build_vita/never_gone_vita{.self,.vpk}` (+32.5s / +110.9s / +111.0s) and `build_vita_test/never_gone_vita{.self}` (+41.7s / +111.6s) newer than `src/reimpl/audio_vita.c` |
| Release `test_harness` strip | **PASS** | `arm-vita-eabi-nm build_vita/never_gone_vita \| grep -i test_harness` -> **0 matches** (`build_vita_test` has 5 symbols) |
| Stack & heap symbols (`nm` + `objdump -s`) | **PASS** | `_newlib_heap_size_user` (`0x81130024`) = `0x0c000000` (`192 MiB`); `sceUserMainThreadStackSize` (`0x81130028`) = `0x00400000` (`4 MiB`) |
| `pcs("aapcs")` softfp imports | **PASS** | **68/68** `sfp_*` symbols present in `build_vita/never_gone_vita` (`missing=[]`) |
| `tools/make_livearea.py --verify-only` | **PASS** | `icon0.png` (128x128), `pic0.png` (960x544), `bg.png` (840x500), `startup.png` (280x158) all 8-bit 256-color colormap PNG + `template.xml` (249 B) |
| `tools/prepare_data.py --verify-only` on Vita3K `ux0:data/nevergone` | **PASS** | `libcocos2dcpp.so`, `libffmpeg.so`, `font.ttf`, `main.9.com.hippiegame.nevergone.obb` (668.27 MiB, 8,644 entries, 100% STORED, 100% 4KB-aligned, CRC-32 PASS) |
| `eboot.bin` MD5 parity | **PASS** | `build_vita_test/never_gone_vita.self` = `0c9e9d69db9efce34b6c6be24e2ffb80` **==** Vita3K `ux0/app/NVGN00001/eboot.bin` (`0c9e9d69db9efce34b6c6be24e2ffb80`); release `build_vita/never_gone_vita.self` = `00176e439ea652d61c97d11e42d16122` |

### Rule 5 — Visual PNG & Runtime Log Verification (`analysis/verify/m3_*`)
- **Visual inspection (all 3 PNGs opened and visually verified):**
  1. `analysis/verify/m3_audio_logo.png` (`1920x1152`, MD5 `2258105e503191b59d634a1554b3eb09`, `uniq(4x4)=1231`, `nonblack=21.1%`): Crisp carved stone **HIPPIE GAME** emblem + reflected stone lettering (captured during `Logo_finVer.mp3` SFX playback).
  2. `analysis/verify/m3_audio_title.png` (`1920x1152`, MD5 `7a4abda749eda2758de3edff25b638c4`, `uniq(4x4)=4592`, `nonblack=98.4%`): Gothic **NeverGone** clock-tower title screen + anti-aliased `stb_truetype` **"Tap to start"** (captured during `SingleLogin_Bgm.mp3` BGM + `L_thunder08-r.mp3` SFX playback).
  3. `analysis/verify/m3_audio_select_hero.png` (`1920x1152`, MD5 `c7dfd7b0e92c5a1e6c07e8334a149a85`, `uniq(4x4)=2053`, `nonblack=97.6%`): Gothic stone crypt character-select screen (`SingleSelectHero`) with crimson crescent rune and opening crypt door after simulated touch `(480, 350)` (captured during 24 kHz->44.1 kHz resampled `SingleSelectHero_bj.mp3` BGM + `StoneMoving.mp3`/`OpenTheDoor.mp3` SFX).
- **Distinctness:** All 3 PNG MD5 hashes are unique and non-monochrome.
- **Runtime logs (`analysis/verify/m3_audio.log`, 1,434 lines; `analysis/verify/m3_nevergone.log`, 495 lines):**
  - `0 |E| [invalid_access]`
  - `0 GL_INVALID_*` (`glerr=0`)
  - `0 FATAL`
  - `0 UNMAPPED` JNI calls
  - `0` unresolved ELF symbols, `66/66` `__kuser_*` patches (`failed=0`)
  - `[AUDIO] sceAudioOut mixer ready: port=1 sr=44100 stereo S16LE grain=1024 voices=16 cache=6MB`
  - Live mixed audio proof (`peak > 0`, `rms > 0`):
    - `[AUDIO-STATS] grains=602 bgm_samples=759808 sfx_samples=761088 peak=32768 rms=9205.4 voices=2 bgm=1`
    - `[AUDIO-STATS] grains=688 bgm_samples=935936 sfx_samples=1039802 peak=32768 rms=6425.1 voices=1 bgm=1`
  - Live OBB cache telemetry:
    - `[OBB-STATS] stage=frame_600 entries=8644 asset_hits=20 asset_misses=0 cache_hits=406580 cache_misses=20 hit_rate=100.0% direct_reads=2 read=5.75MB`
  - Live KV persistence init:
    - `[KV] prefs: loaded 1 entries from ux0:data/nevergone/save/prefs.kv (skipped=0)`
  - Shaders & performance: `shdr=32/0 glerr=0`, steady ~59–60 FPS (`swap=1034 fps=59.4 avg=16.8ms`), clean `[REPLAY] Reached quit frame=1040, exiting cleanly`.
  - All `|E|` lines in `m3_audio.log` (13 lines) are benign Vita3K missing-file stats (`nevergone.log`, Vita-only plugins, optional loose `assets/`, initial absent save slots `DMG_01.sData`/`DMG_02.sData`) plus the expected Vita3K HLE omission `NID 0x38B70744` (`kuKernelFlushCaches`).

---

## 3. Non-Blocking Notes for M4–M5

1. **JNI `getStringForKey` / `localStorage.getItem` caller buffer size:** `local_storage.c` now supports `NG_KV_VAL_MAX = 2048` bytes, while `src/jni/ng_jni.c` still declares `char out[512];` in `MID_HELPER_GET_STRING` (line 656) and `MID_LS_GET_ITEM` (line 677). Increasing those buffers to `NG_KV_VAL_MAX` (or heap-allocating them) in M4/M5 will let JNI callers retrieve values >511 bytes without truncation.
2. **Minor comment nit in `android_ndk.c`:** `g_sl_play_vtbl` comments list `+0x08 RegisterCallback` whereas in Android OpenSL ES `SLPlayItf`, `+0x08` is `GetDuration`, `+0x0c` is `GetPosition`, and `+0x10` is `RegisterCallback` — harmless because all slots `+0x08..+0x3c` safely point to `sl_ret_ok`.
3. **TOCTOU note in `audio_vita_play_effect_ex`:** `sfx_ensure_cached()` returns a cache slot index before `audio_vita_play_effect_ex` re-acquires `g_audio_mtx` to increment `refcount` (guarded by checking `in_use && pcm`). Safe today since Cocos2d-x calls `playEffect` from the single main GL/Lua thread; worth keeping single-threaded or returning with `refcount` pre-incremented if multithreaded SFX triggers are ever added.

---

## Verdict

**`APPROVE`** — Commit `fee63de` satisfies all Milestone 3 requirements and `REVIEW_CHECKLIST.md` rules with independently verified real `sceAudioOut` BGM+SFX synthesis (`peak=32768`, `rms=6425.1`), 100.0% OBB LRU cache hit rate, hardened `MAP_FIXED` + save isolation, lossless 2048 B KV storage, non-blocking video callback, clean release/test builds with exact `eboot.bin` MD5 parity, `0 |E| [invalid_access]`, `0 GL_INVALID_*`, and 3 verified distinct PNGs.
