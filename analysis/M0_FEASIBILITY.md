# M0 Feasibility Report — Never Gone (Android v1.0.9 → PS Vita `NVGN00001`)

- **Date:** 2026-11-27
- **Target APK:** `../Never_gone/never-gone-1.0.9.apk` (`653,819,390 B`, SHA-256 `aa696923a2f1cbdffcaff11e11b292d4055ba13df9950e1ccb5d71c50a03125d`, `com.hippiegame.nevergone` v1.0.9)
- **Excluded Mod Artifacts:** `libRMS.so` (`546,268 B`) and `classes2.dex` (5play mod wrapper) — verified completely independent of `libcocos2dcpp.so`; **NOT extracted, NOT loaded**.
- **Detailed M0 Sub-Reports:**
  - [M0_ELF_IMPORTS.md](file:///Users/<redacted>/Projects/P_V/game_port/never_gone_vita/analysis/M0_ELF_IMPORTS.md)
  - [JNI_SURFACE.md](file:///Users/<redacted>/Projects/P_V/game_port/never_gone_vita/analysis/JNI_SURFACE.md)
  - [M0_SYSTEMS.md](file:///Users/<redacted>/Projects/P_V/game_port/never_gone_vita/analysis/M0_SYSTEMS.md)
  - [M0_ASSETS_RAM.md](file:///Users/<redacted>/Projects/P_V/game_port/never_gone_vita/analysis/M0_ASSETS_RAM.md)

---

## 1. Gate Verdict: **GO** (Zero NO-GO Blockers)

All technical feasibility checks pass with zero hard blockers:
1. **Unpacked, intact native code & assets:** Both `libcocos2dcpp.so` (`9,684,428 B`, SHA-256 `94b1ef6a...`) and `libffmpeg.so` (`14,712,492 B`, SHA-256 `f5e8392d...`) are standard ARM ELF32 shared objects (`softfp` AAPCS) with intact `.dynsym` tables; `assets/obb0` (`624,836,157 B`, `8,644` entries) has `0` corrupt entries and already contains `100%` (`270/270`) of APK `assets/`.
2. **True offline standalone build (`NG_Single_Korea`):** `AndroidManifest.xml` does not request `INTERNET`. `AndroidSdkLogin::autoLogin()` immediately invokes `platformLoginSuccess(-1, "")`, `HPGameCenter::isJailBreak()` returns `1`, `CCHttpClient::send` has `0` callers, `PaymentMgr`/`AndroidSdkPay` bypass online verification, all 22 `LogicManager::Single_*` handlers run locally, and `StartLua.lua` has `--G_bTest = true` commented out. **Zero `.so` game-logic patches are required.**
3. **All 398 platform UND symbols + 12 `dlsym` lookups are cleanly shimmable** in `dynlib.c` / `egl_shim.c` / `bionic_io.c`, with exact identification of all **68** `pcs("aapcs")` float/double symbols and all **66** `__kuser_*` patches.
4. **All 16 OBB shaders + 22 embedded `cc*`/inline shaders** are fully audited; every `SceShaccCg` incompatibility (`sample`, `noise`, `distance`, illegal uniform initializers, `f`-suffixes, GB18030 comments, int literals, `Glow.glsl` array size/uninit path) is solvable cleanly in a 5-pass `ng_preprocess_glsl()` preprocessor in `egl_shim.c`.
5. **Memory fits comfortably under `ATTRIBUTE2=12`** (`~332 MiB` LPDDR2, `~108 MiB` CDRAM): `291.2 MiB` committed LPDDR2 (including `192 MiB` `_newlib_heap_size_user`) leaves `~40.8 MiB` OS headroom for `libshacccg.suprx`; `80 MiB` `vitaGL` CDRAM + `36 MiB` RAM spillover accommodates `~44–78 MiB` active combat textures (max PNG `2048×2048`, `0` textures > 2048 px).

---

## 2. Verified Technical Baseline & Critical Findings

### 2.1 Binaries, Relocations & `__kuser_*` Patches (66 Total)
| Metric | `libcocos2dcpp.so` | `libffmpeg.so` | Combined / Notes |
|---|---:|---:|---|
| File Size / SHA-256 | `9,684,428 B` / `94b1ef6a...` | `14,712,492 B` / `f5e8392d...` | Verified & locked at M1 boot |
| Architecture / ABI | ARMv7-A/Thumb-2/NEONv1, **softfp (`aapcs`)** | ARMv5TE/VFPv3-D16, **softfp (`aapcs`)** | Both softfp → hardfp VitaSDK needs `pcs("aapcs")` |
| `PT_LOAD` Span (LPDDR2) | `0x00968000` (`9.406 MiB`) | `0x0155f000` (`21.371 MiB`, `.bss` `7.34 MiB`) | `0x01ec7000` (`30.777 MiB`) via `kubridge` RWX + `kuKernelFlushCaches` |
| `DT_NEEDED` | `./obj/local/armeabi-v7a/libffmpeg.so` + 7 system libs | 4 system libs (`libm`, `libz`, `libc`, `libdl`) | Normalize basename → load `libffmpeg.so` first |
| `DT_INIT_ARRAY` | `537` valid ctors + `0x0` sentinel | `0` valid ctors (`0x0` sentinel) | Skip `0x0` / `0xffffffff` sentinels |
| UND Imports | `369` (`26` from `libffmpeg.so` + `343` platform) | `181` platform (`20` also exported by `libcocos2dcpp.so`, must resolve via `dynlib`!) | **`398`** unique merged platform UND symbols (`67` not in `implosion_vita` `dynlib.c`) |
| `pcs("aapcs")` UND | `34` | `46` | **`68`** unique platform UND (`2` libc + `59` libm + `7` GLES2) + **`3`** `Java_*` exports |
| `__kuser_*` Patches | **`18`** (`9` `0xffff0fa0` + `9` `0xffff0fc0` in `.data`) | **`48`** (`5` `0xffff0fa0` + `43` `0xffff0fc0` in `.text`) | **`66`** preimage-verified patches (`P001`–`P066`); `0` `0xffff0fe0` (7 unaligned hits proven ARM opcode coincidences) |

> **Critical ELF Offset Pitfall (`libcocos2dcpp.so` `LOAD #1`):** `p_vaddr = 0x8d42a8` vs `p_offset = 0x8d32a8` (`+0x1000` shift). All 18 `.data` `__kuser_*` pointers are at file offset `0x931004..0x9316c8` = **ELF VA `0x932004..0x9326c8`**. Patcher MUST use ELF VA (`base + va`), never file offset!
>
> **Critical `dlopen`/`dlsym` Pitfalls (`libcocos2dcpp.so`):**
> - `_Z14getInterfaceIDPKc` (`0x54a7b4`) checks `dlerror()` before and after `dlsym` and unconditionally dereferences `*(SLInterfaceID**)sym` (`ldr r0, [r4, #0]`) — `bionic_dlerror()` MUST return `NULL` after success and all 6 `SL_IID_*` symbols must point to valid GUIDs.
> - `OpenSLEngine` also `dlopen`s `"libandroid.so"` (`AAssetManager_fromJava`, `AAssetManager_open`, `AAsset_openFileDescriptor`, `AAsset_close`) and calls them **without NULL checks** — provide safe non-crashing stubs in `dynlib.c`.
> - `_tolower_tab_` and `_toupper_tab_` are Bionic double-indirection pointer globals (`const short *`), indexed at `[c + 1]`, matching `_ctype_`.

### 2.2 JNI Surface (7 Classes, 65 Static Methods, 22 Native Exports)
- **Active Audio:** Disassembly proves `SimpleAudioEngineOpenSL::sharedEngine` (`0x54b4f8`) has **0 callers**; 100% of runtime BGM/SFX flows through the **21 static audio methods on `Cocos2dxHelper`**. (Keep OpenSL `dlsym` stubs as defense-in-depth.)
- **Signature / Missing Method Quirks:** Register `Cocos2dxHelper.setAccelerometerInterval` as **`(I)V`** (matches `.so` query at `0x535f54`, whereas DEX had `(F)V`), `Cocos2dxHelper.getCocos2dxsExternalFilesDir` (exact `Cocos2dxs` typo), and `Cocos2dxLocalStorage.destory` (exact `destory` typo).
- **`Cocos2dxBitmap` (`ror #24` Pixel Trap):** `obb0` contains **0** fonts (`.ttf`/`.otf`/`.fnt`). Bundle a free TTF (`ux0:data/nevergone/font.ttf`) + `stb_truetype.h`. Because `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC` (`0x535a6a`) rotates every 32-bit word via `ror #24` (`[b0,b1,b2,b3] → [b3,b0,b1,b2]`) and sets `m_bPreMulti = 1`, `stb_truetype` MUST emit premultiplied white `(a, a, a, a)` (never `[255,255,255,a]`, which turns transparent background solid white!).
- **Video Callback (`TJ_P_01.playVideo`):** Only 1 video exists (`assets/enemy/enemy_video/enemy10_01.mp4`, MPEG-4 Part 2 `mp4v` 1280×576@30fps + AAC-LC — NOT H.264, so `SceAvPlayer` cannot decode raw `mp4v`). In M2/M3, `TJ_P_01.playVideo` MUST invoke `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` → `GameSceneUI::playVideoDone()` to prevent soft-locking; in M4, optionally decode via `libffmpeg.so` or transcode to H.264.

### 2.3 Zero-Extraction Direct-OBB I/O & Save Isolation (Cross-Checked `vt+0x64` Finding!)
Disassembly of `AppDelegate::AddAllSearchPath` (`0x291a20`) + `CCFileUtilsAndroid` (`0x53476e..0x534cc4`) + `GameSaveData` (`0x33ba90..0x33e71c`) established:
1. `CCFileUtilsAndroid::isFileExist` and `getFileData` branch strictly on **`path[0] == '/'`** (filesystem `fopen` vs `s_pZipFile`).
2. `AddAllSearchPath` calls `vt+0x64` = **`getWritablePath()`** (NOT `getExternalFilesDir()`) and builds 59 search paths `<writable>assets/<subdir>`.
3. `GameSaveData` reads/writes `<writable>DMG_%02d.sData` (embedding `getUDID()`) and calls `isFileExist()`, which requires `path[0] == '/'`.
4. **Unified M1–M3 Architecture:**
   - `tools/prepare_data.py` repacks `assets/obb0` verbatim (preserving encrypted `.png`/`.lua`/`.csv`/`.hpc` payloads intact for in-engine `cocos2d::Decode`) into 100% `STORED`, 4 KB-aligned `ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb` (`~668.27 MiB`).
   - `nativeSetApkPath("ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb")` mounts `s_pZipFile` for relative paths.
   - `Cocos2dxHelper.getBoolForKey("main.9.com.hippiegame.nevergone.obb", false)` returns **`JNI_TRUE`** (skips `TapToStart::uncompressZip`).
   - `Cocos2dxHelper.getCocos2dxWritablePath()` returns **`"/nevergone"`** (so `getWritablePath()` is `"/nevergone/"`).
   - `bionic_io.c` intercepts `"/nevergone/assets/..."` against the in-memory OBB Central Directory index (virtual `FILE*` / `fd` reading `STORED` 4 KB-aligned payloads via persistent 64-bit `SceUID` + LRU `32×64 KB` cache) and maps all other `"/nevergone/..."` paths (e.g. `DMG_01.sData`) to **`ux0:data/nevergone/save/`**.
   - `Cocos2dxHelper.getUDID()` persists a stable UUID in `ux0:data/nevergone/save/device_id.txt`.

### 2.4 Shaders (`16` OBB + `22` Embedded/Inline)
`CCGLProgram::compileShader` calls `abort()` on any `GL_COMPILE_STATUS == GL_FALSE`. The 5-pass `ng_preprocess_glsl()` in `egl_shim.c` resolves all blockers:
1. Strip `//` and `/* */` comments + non-ASCII bytes (fixes GB18030 `PostProcessing.glsl` & UTF-8 comments in `Glow.glsl`, `adjObjColor.glsl`, `PostProcessingOrg.glsl`).
2. Strip `f`/`F` float suffixes (`0.3f` in `efx_brightness.fsh`) and normalize trailing-dot floats (`3.` → `3.0`).
3. Rewrite illegal uniform initializers to `const` (`efx_brightness.fsh`: `intensity_offset=1.0`, `intensity_scale=2.0`; `efx_frost.fsh`: `PixelX=0.5`, `PixelY=0.5`, `Freq=0.115` — verified never queried by `glGetUniformLocation`).
4. Word-boundary rename Cg reserved/colliding identifiers (`sample` → `_ng_sample` in `efx_stream.fsh`; user `noise(` → `_ng_noise(` in `efx_frost.fsh`; local `float distance` → `_ng_dist` in `Ripple.glsl`/`efx_stream.fsh`).
5. Normalize int literals in `vec4` constructors (`lightningBolt.vsh`, `efx_blur.fsh`), replace `aryAttenuation[g_iFilterTime]` → `[9]` and initialize `gl_FragColor = vec4OrgColor;` in `Glow.glsl`, guard `/ max(dist, 0.0001)` in `Blur.glsl`/`Ripple.glsl`, and fix `water.fsh` defensively (`vec2(500.0, 500.0)`, `/ 500.0`, `(dx * dy)`).

---

## 3. Approved M1–M5 Execution Roadmap

- **M1:** Build local `kubridge` + `vitaGL` (`SINGLE_THREADED_GC=1`, `HAVE_SHADER_CACHE=1`), `CMakeLists.txt` (`ATTRIBUTE2=12`, `-Wl,-u,sceUserMainThreadStackSize -Wl,-u,_newlib_heap_size_user`, `--defsym=__sce_headroom=0x10000`, `make_livearea.py --verify-only`), `tools/prepare_data.py`, `tools/vita3k_bg_run.sh` (`NVGN00001`), dual-SO `so_util` (`libffmpeg.so` → `libcocos2dcpp.so`, 66 preimage-checked `__kuser_*` patches, `kuKernelFlushCaches`), 398 `dynlib` symbols + 68 `pcs("aapcs")` wrappers, virtual `/nevergone/assets/*` OBB I/O, FalsoJNI boot through `StartLua.lua`.
- **M2:** `vitaGL` render loop (`ram=36MB`, `cdram=80MB`, shader cache), 5-pass GLSL ES preprocessor, `vita_overlay` boot progress, `Cocos2dxBitmap` (`stb_truetype` premultiplied `(a,a,a,a)` + bundled TTF), `TapToStart` / `SingleLogin` with PNG dump + `0 GL_INVALID_*`.
- **M3:** Full `bionic_io.c` LRU `32×64 KB` cache, `audio_vita.c` (`sceAudioOut` for all 21 `Cocos2dxHelper` audio calls handling MP3, PCM/IMA-ADPCM/MP3-in-WAV, graceful `.wma`), `Cocos2dxLocalStorage`, `TJ_P_01.playVideo` → `SendInfo` callback.
- **M4:** Full PS Vita input (`SceCtrlData` → virtual HUD touches + `KEYCODE_BACK`/`MENU`, `SceTouchData` front touch), offline single-player progression → character select → first stage → persistent `DMG_*.sData` save/reload.
- **M5:** Performance & `[MEM]` profiling across combat stages, hot-path log cleanup, clean release `build_vita` (`0` `test_harness` symbols), `never_gone_vita.vpk` + `README.md`.
