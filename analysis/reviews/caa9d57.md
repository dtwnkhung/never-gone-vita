# Independent Review: `caa9d57` (`ng(M4): Vita controller mapping, offline gameplay flow, and save/load verification`)

- **Commit:** `caa9d57832f3556e9313f818477fb4fd2bda0022` (`HEAD -> main`)
- **Scope:** Milestone 4 — unified 16-slot Front Touch + PS Vita hardware controller input bridge (`src/reimpl/input_vita.{c,h}`), M3 follow-ups (`NG_KV_VAL_MAX` 2048 B JNI buffer in `src/jni/ng_jni.c`, atomic `pin_ref` cache refcount in `src/reimpl/audio_vita.c`), offline fresh-save creation (`UNSEAL` -> `DMG_01.sData`) + cold-reload -> Town -> Chapter I (`LevelUI`) -> Stage 1 (`Snowfel`) live combat verification with 11 distinct PNGs and 4 Vita3K/loader logs.
- **Reviewer:** `@reviewer` (read-only audit; zero production source/build/data edits)
- **Verdict:** **`APPROVE`** *(with 1 non-M4-regression visual shader bug discovered in `adjObjColor.glsl` flagged for M5 `BUGS.md` — see §3)*

---

## 1. Repository Cleanliness & Project Isolation

- `git status`: clean working tree on `caa9d57`.
- `git show --stat caa9d57`: 23 files changed (`+18980 / -41`; 4 C/H source files + 2 docs + 17 `analysis/verify/m4_*` files).
- Tracked forbidden artifact audit (`git ls-files | grep -E '\.(so|apk|obb|dex|ttf|otf)$|^third_party/|^extracted/|^build|^analysis/tmp/'`): **0 matches**.
- Isolation audit (`git show caa9d57 | grep -nE 'CHLG|MMX8|WBLD|IMPL'`): **0 matches**. Strictly scoped to `never_gone_vita` / `NVGN00001` / `ux0:data/nevergone/`.

---

## 2. Checklist Verification (`REVIEW_CHECKLIST.md`)

### Rule 1 — No Fabricated Game Logic & Preimage-Checked Patches
- **PASS.** Zero game/Lua logic fabricated or rewritten; zero new `.so` byte patches. Existing `66/66` `__kuser_*` patches apply cleanly at runtime (`failed=0`).

### Rule 2 — PS Vita Controls (`src/reimpl/input_vita.{c,h}`) & M3 Review Follow-Ups
- **PASS.** Audited full `src/reimpl/input_vita.c` (337 lines) and diffs of `input_vita.h`, `src/jni/ng_jni.c`, and `src/reimpl/audio_vita.c`:
  - **16-slot unified multi-touch table:** Physical Front Touch (`id = 0..5`) and controller-synthesized virtual HUD touches (`id = 100..107`) coexist cleanly through `nativeTouchesBegin` / `nativeTouchesMove` / `nativeTouchesEnd`.
  - **Softfp ABI:** `ng_touches_single_fn` (`nativeTouchesBegin` / `nativeTouchesEnd`) and `ng_sensor_changed_fn` retain `NG_JNI_SOFTFP` (`__attribute__((pcs("aapcs")))`).
  - **Calibrated 960x544 HUD mapping:** `CCJoyStick` center `(173.4, 397.0)` deflection `r = 102 px` (8-way D-pad + Left Analog Stick with `±40` deadzone), `SQUARE` -> Attack `(757.7, 467.5)` (`ID 101`), `CIRCLE` -> Defend/Parry `(878.4, 467.5)` (`ID 102`), `CROSS` -> Jump `(844.4, 353.6)` (`ID 103`), `TRIANGLE` -> Special Skill simultaneous Attack+Jump (`ID 104` + `ID 105`, disjoint from `101`/`103` so releasing `SQUARE` cannot cancel `TRIANGLE`), `L` -> Item 1 `(650.6, 489.6)` (`ID 106`, gated by `!select_held && !hud_chord`), `R` -> Item 2 `(679.5, 397.0)` (`ID 107`).
  - **System chords:** `START` (without `SELECT`) -> `KEYCODE_MENU (82)`; clean `SELECT` tap release -> `KEYCODE_BACK (4)`; `SELECT+L` (HUD toggle) and `SELECT+START` (exit chord) set `g_select_combo` / `exit_chord` and properly suppress `BACK`/`MENU` and combat touches.
  - **M3 follow-ups resolved cleanly:**
    - `src/jni/ng_jni.c`: `char out[512]` bumped to `char out[NG_KV_VAL_MAX]` (`2048` B) in both `MID_HELPER_GET_STRING` (line 656) and `MID_LS_GET_ITEM` (line 677).
    - `src/reimpl/audio_vita.c`: `sfx_ensure_cached(path, pin_ref)` atomically increments `refcount++` under `g_audio_mtx` before unlocking (zero TOCTOU window), with proper rollback if the slot is unavailable and `pin_ref=0` for `audio_vita_preload_effect()`.

### Rule 3 — Builds, Stack/Heap, `pcs("aapcs")`, LiveArea, Release Cleanliness & `eboot.bin` MD5 Parity
All commands executed directly against HEAD `caa9d57`:

| Check | Result | Evidence |
|---|---|---|
| Build freshness vs `caa9d57` | **PASS** | `build_vita/never_gone_vita{.self,.vpk}` (+82.0s / +82.5s / +82.7s) and `build_vita_test/never_gone_vita{.self}` (+91.0s / +3836.3s) newer than `src/reimpl/input_vita.c` |
| Release `test_harness` strip | **PASS** | `arm-vita-eabi-nm build_vita/never_gone_vita \| grep -i test_harness` -> **0 matches** (`build_vita_test`: 5 symbols) |
| Stack & heap symbols (`nm` + `objdump -s`) | **PASS** | `_newlib_heap_size_user` (`0x81130024`) = `0x0c000000` (`192 MiB`); `sceUserMainThreadStackSize` (`0x81130028`) = `0x00400000` (`4 MiB`) |
| `pcs("aapcs")` softfp imports | **PASS** | **68/68** `sfp_*` symbols present in `build_vita/never_gone_vita` (`missing=[]`) |
| `tools/make_livearea.py --verify-only` | **PASS** | All 4 LiveArea PNGs 8-bit 256-color colormap + `template.xml` (249 B) |
| `tools/prepare_data.py --verify-only` | **PASS** | `libcocos2dcpp.so`, `libffmpeg.so`, `font.ttf`, 668.27 MiB 100% STORED 4KB-aligned OBB verified |
| `eboot.bin` MD5 parity | **PASS** | `build_vita_test/never_gone_vita.self` = `760e7b55c833032d44fcd3c54ac4dd73` **==** Vita3K `ux0/app/NVGN00001/eboot.bin` (`760e7b55c833032d44fcd3c54ac4dd73`); release `build_vita/never_gone_vita.self` = `ee36d8b21a3feb8f2138f42e9b90cc60` |

### Rule 4 — Save/Load Persistence, Runtime Logs & All 11 Visual PNGs
- **Save persistence on disk (`ux0/data/nevergone/save/`):** Verified live files created by Run 1 (`UNSEAL`) and reloaded by Run 2: `DMG_01.sData` (`656 B`, decrypted with Never Gone's `((b^1)-(i%127))` cipher confirming embedded persistent UDID `e48e42db-39a1-4e5f-9e9f-e69c753f6300`, `500` gold, `100` gems, hero `1`, clothes `1`, colorId `3`), `DMG_01.sData.back` (`656 B`), `ahList01.hData` (`1,890 B`), `ahRList01.hData` (`1,866 B`), `guideList01.gData` (`51 B`), `device_id.txt` (`37 B`), `prefs.kv` (`127 B`).
- **Runtime logs (`m4_fresh.log`, `m4_fresh_nevergone.log`, `m4_play.log`, `m4_play_nevergone.log`):**
  - **`0 |E| [invalid_access]`**, **`0 GL_INVALID_*`** (`glerr=0`), **`0 FATAL`**, **`0 UNMAPPED`** JNI across all 4 logs.
  - `shdr=254/0 glerr=0` (254 shaders compiled cleanly in `m4_play_nevergone.log`, `252/0` in `m4_fresh_nevergone.log`).
  - Performance: steady **60.0–61.2 FPS** in Town and Stage 1 combat (`swap=3960 fps=60.1 avg=16.6ms max=36.0ms lpddr=103MB cdram=32MB heap=114MB`).
  - OBB LRU cache: `stage=frame_3600 entries=8644 asset_hits=1097 cache_hits=427895 cache_misses=464 hit_rate=99.9% direct_reads=24 read=55.39MB`.
  - Live mixed audio during combat: `[AUDIO-STATS] grains=2924 bgm_samples=5492736 sfx_samples=3455448 peak=32768 rms=7659.6 voices=2 bgm=1`.
  - Clean exit: `[REPLAY] Reached quit frame=2140, exiting cleanly` (Run 1) and `[REPLAY] Reached quit frame=4080, exiting cleanly` (Run 2).
  - All `|E|` lines in Vita3K logs are benign missing-file stats (optional plugins/loose assets/initial saves) plus expected Vita3K HLE omission `NID 0x38B70744` (`kuKernelFlushCaches`).
- **Visual verification of ALL 11 distinct `1920x1152` PNGs (`11/11` unique MD5s, non-monochrome):**
  1. `m4_fresh_title.png` (`md5=bc63855c...`, `uniq=5508`, `nb=98.7%`): Crisp **NeverGone** title screen + `"Tap to start"`.
  2. `m4_fresh_unseal_screen.png` (`md5=728b55ff...`, `uniq=5797`, `nb=99.4%`): Dawn in crypt coffin (crimson coat) + gothic lore poem + `UNSEAL` button.
  3. `m4_fresh_after_unseal.png` (`md5=c21384ac...`, `uniq=1196`, `nb=10.3%`): Controls tutorial overlay (`Direction`, `Item`, `A` Attack, `B` Block, `C` Jump, `Option (Pause)`, `Continue`).
  4. `m4_play_reload_hero.png` (`md5=7705daba...`, `uniq=6410`, `nb=35.5%`): Cold-reloaded Choose Hero screen (`DAWN Lv.1`, `Time 00:00`, `Delete`, `Play`, crimson coat) proving `DMG_01.sData` survived cold reboot.
  5. `m4_play_town_entry.png` (`md5=2dda2ad8...`, `uniq=23293`, `nb=99.0%`): Town hub with Dawn, HP/MP HUD, joystick, quest icon.
  6. `m4_play_at_gate.png` (`md5=a0785fd5...`, `uniq=25731`, `nb=98.4%`): Dawn walked via D-pad `RIGHT` + `DOWN` to east gate courtyard with NPCs and glowing map icon.
  7. `m4_play_level_ui.png` (`md5=0e4009fa...`, `uniq=2043`, `nb=94.8%`): Chapter I map screen showing `Snowfel`, `500` gold, `100` gems.
  8. `m4_play_stage_start.png` (`md5=148ce006...`, `uniq=13514`, `nb=98.9%`): Stage 1 (`Snowfel`) forest scene with full combat HUD (`A`, `B`, `C`, 2 item slots, joystick, Pause).
  9. `m4_play_combat_attack.png` (`md5=f6d85580...`, `uniq=14248`, `nb=98.8%`): Simultaneous Left Stick right (red directional cone visibly active) + `SQUARE` sword slash mid-swing.
  10. `m4_play_combat_skill.png` (`md5=752a80a0...`, `uniq=16850`, `nb=99.2%`): `TRIANGLE` special skill visibly lighting both `A` and `C` crimson glow rings simultaneously.
  11. `m4_play_combat_hud.png` (`md5=79eb65b8...`, `uniq=12988`, `nb=99.2%`): `SELECT+L` `[PERF]/[MEM]` overlay (`FPS:60.1 AVG:16.6MS MAX:36.0MS LPDDR:103MB CDRAM:32MB HEAP:114MB`) toggled cleanly without firing `BACK` or `ITEM1`.

---

## 3. High-Priority M5 Visual Bug Discovered During Review (Non-M4 Regression)

1. **`adjObjColor.glsl` Hue Shift Bug — Dawn's Coat Renders Bright Green Instead of Crimson Red in Town & Stage 1 (`BUGS.md` candidate for M5):**
   - **Observation:** In `m4_fresh_unseal_screen.png`, `m4_play_reload_hero.png`, and Dawn's top-left HUD portrait, Dawn's coat is **crimson red**. In `m4_play_town_entry.png`, `m4_play_at_gate.png`, and `m4_play_stage_start/combat_*.png`, Dawn's coat/trim renders **bright green** (measured `mean RGB = (57.9, 122.9, 50.5)`, `max G = 153`, `H ≈ 113.9°`).
   - **Root-cause verification (from OBB & `DMG_01.sData`):**
     - Dawn's decrypted in-game sprite `assets/player/Player01_Res/p01_01_01_default.png` is blue-masked (`Red=0.0%, Green=0.0%, Blue=16.0%`, mean blue pixel `H = 238.24°, S = 0.928, V = 0.638`).
     - Decrypted `DMG_01.sData` stores `colorId = 3`. Decrypted `assets/player/color_data/player_01_01_ColorData.hpc` index `3` specifies `{"CastType":3, "BaseColorRange":0.18, "H":127.602, "S":1, "V":0.606817}`.
     - Mathematically, `adjObjColor.glsl` should compute `H = (238.24° + 127.602°) mod 360° = 5.84°` (**crimson red**, RGB `~(99, 16, 7)`) with `V` scaled by `0.606817` (`255 * 0.6068 = 154.7`, matching the observed `max G = 153`!).
     - Because `VNumber` took effect accurately while output hue landed near `~114–127°` (`0° + 127.6°` instead of `238.2° + 127.6°`), `RGBtoHSV()` / `HSVtoRGB()` inside `assets/shader/adjObjColor.glsl` (e.g., `rgba.z == Max` comparison under `mediump`/Cg, `vgl_mod()`, or `int i = int(H)` under `vitaGL`'s GLSL->Cg translator) is miscomputing hue!
   - **Scope note:** Not caused by M4 (`caa9d57` did not touch `egl_shim.c` or shaders; M4 simply reached Town/Stage 1 where `ShaderPostProcessing` / `adjObjColor.glsl` ran for the first time). Strongly recommended to log in `BUGS.md` and fix in M5 (`egl_shim.c` GLSL preprocessor rewrite for `adjObjColor.glsl`).

2. **Other M5 Polish Notes:**
   - **Heap peak during Stage 1 load:** `m4_play_nevergone.log` reached `heap=156MB` briefly during Chapter I -> Stage 1 transition (`114MB` steady in combat; `lpddr=103MB` free) — healthy inside the 192 MiB heap, worth monitoring in M5 memory optimization.
   - **Scene load hitches (`2.39s` Town / `1.61s` Stage 1 / `254` shader compiles):** Good target for M5 shader cache (`vglUseCachedMem` / disk shader cache in `ux0:data/nevergone/shader_cache/`) and release log throttling (`ANDROID_LOG_DEBUG` suppression).
   - **HUD placement:** `SELECT+L` overlay currently draws at top-left over Dawn's HP/portrait; moving it to bottom-center or top-center in M5 would keep the HP bar unobstructed when toggled on.

---

## Verdict

**`APPROVE`** — Commit `caa9d57` satisfies every Milestone 4 acceptance criterion and `REVIEW_CHECKLIST.md` requirement with independently verified clean repo/isolation, fresh release (`0` `test_harness` symbols) & test builds matching deployed `eboot.bin` MD5 (`760e7b55c833032d44fcd3c54ac4dd73`), 68/68 `pcs("aapcs")` symbols, working multi-touch Vita controller mapping (D-pad, Left Stick + Sword Attack, Special Skill `A+C`, `SELECT+L` HUD toggle), persistent `DMG_01.sData` save + cold reload, `0 |E| [invalid_access]`, `shdr=254/0 glerr=0`, 60 FPS gameplay, and all 11 visually verified PNGs. Log the newly uncovered `adjObjColor.glsl` Dawn green-coat hue bug in `BUGS.md` for M5.
