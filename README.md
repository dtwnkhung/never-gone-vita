# Never Gone — PS Vita Port (`NVGN00001`)

A PlayStation Vita port of **Never Gone** for Android v1.0.9 (`com.hippiegame.nevergone`, built with Cocos2d-x 2.x, Lua 5.2.3, and FFmpeg). It uses a native Android shared-library loader with `kubridge`, `vitaGL`, and `FalsoJNI`.

> **1.0.0-alpha:** The author has tested the port on a physical PS Vita. The entire game has not been verified, and bugs may remain. See the known limitations and hardware checklist below.

> **Game data required:** This repository does not contain the original APK, game libraries, or game data extracted from the APK. Game screenshots are not distributed in the public repository. You must supply a legally obtained **Never Gone v1.0.9** APK and prepare its data yourself.

## 1. Overview

- **Title ID / version:** `NVGN00001` / `01.00` (port release `1.0.0-alpha`); extended memory mode `ATTRIBUTE2=12`.
- **Vita data directory:** `ux0:data/nevergone/`.
- **Offline play:** The original `NG_Single_Korea` edition is an offline single-player game. Network and Google Play in-app billing calls fail safely rather than hanging the game.
- **Original game files:** The preparation tool does not extract, copy, or load the third-party mod-wrapper components `libRMS.so` and `classes2.dex`. It retains the original `libffmpeg.so` and `libcocos2dcpp.so` binaries and verifies their SHA-256 hashes. The loader checks the exact four-byte preimage before applying 66 Linux ARM kernel helper patches (`__kuser_memory_barrier` / `__kuser_cmpxchg`); see [PATCHES.md](PATCHES.md).
- **Game assets:** `assets/obb0` is repacked into `main.9.com.hippiegame.nevergone.obb` with uncompressed (`STORED`), 4 KB-aligned entries. The port reads it through a virtual filesystem instead of extracting thousands of individual files to the memory card.

## 2. Vita requirements

To run on a physical **PS Vita or PS TV** with HENkaku / Ensō on firmware 3.60 or 3.65+, install:

| Component | Location | Purpose |
|---|---|---|
| **HENkaku / Ensō** | System | Homebrew environment and taiHEN |
| **`kubridge.skprx`** | `ur0:tai/kubridge.skprx` | RWX memory allocation and cache flushing for loading the Android libraries |
| **`libshacccg.suprx`** | `ur0:data/libshacccg.suprx` | Runtime shader compiler for vitaGL / vitaShaRK |
| **`fd_fix.skprx`** | `ur0:tai/fd_fix.skprx` | Keeps file descriptors usable across sleep and resume; omit if you already use `rePatch` |

Example `*KERNEL` section in `ur0:tai/config.txt`:

```ini
*KERNEL
ur0:tai/kubridge.skprx
ur0:tai/fd_fix.skprx
```

The loader checks these components at startup and records `[CHK]` messages in `ux0:data/nevergone/nevergone.log`, checking `ur0:` and `ux0:`. Allow at least approximately **720 MiB** of free space on `ux0:`.

## 3. Prepare game data

### 3.1. Supported APK

`tools/prepare_data.py` verifies the size and SHA-256 of files from the supported **Never Gone v1.0.9** APK:

| APK file | Size (bytes) | SHA-256 | Action |
|---|---:|---|---|
| `lib/armeabi-v7a/libcocos2dcpp.so` | `9,684,428` | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e` | Copy and verify |
| `lib/armeabi-v7a/libffmpeg.so` | `14,712,492` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde` | Copy and verify |
| `assets/obb0` | `624,836,157` | `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51` | Repack 8,644 entries as uncompressed, 4 KB-aligned data |
| `lib/armeabi-v7a/libRMS.so`, `classes2.dex` | — | — | Exclude |

Files such as `.png`, `.lua`, `.csv`, and `.hpc` inside `obb0` are encrypted in the original game and decoded at runtime by `cocos2d::Decode`. The preparation tool preserves their payload bytes, verifies five sentinel files, and checks the CRC-32 of all 8,644 entries.

### 3.2. Run the preparation tool

First obtain the open-source font at `third_party/fonts/font.ttf` by running `bash tools/setup_deps.sh`, or supply a TTF file with `--font <path.ttf>`.

Prepare a data directory for a physical Vita:

```bash
python3 tools/prepare_data.py \
  --apk /path/to/never-gone-1.0.9.apk \
  --dst ./build_data/nevergone

# Verify hashes, uncompressed entries, alignment, and CRC-32 values.
python3 tools/prepare_data.py --dst ./build_data/nevergone --verify-only
```

Copy `build_data/nevergone/` to `ux0:data/nevergone/` with VitaShell over USB or FTP.

Alternatively, prepare data directly for Vita3K on macOS using the default `--dst`:

```bash
python3 tools/prepare_data.py --apk /path/to/never-gone-1.0.9.apk
python3 tools/prepare_data.py --verify-only
```

You can use `--extracted <directory>` instead of `--apk` if the APK is already extracted. Use `--force` to overwrite an existing matching `manifest.json`.

The resulting directory is:

```text
ux0:data/nevergone/
├── libcocos2dcpp.so                     # 9,684,428 B, SHA-256 94b1ef6a...
├── libffmpeg.so                         # 14,712,492 B, SHA-256 f5e8392d...
├── main.9.com.hippiegame.nevergone.obb  # ~668.27 MiB, 8,644 aligned entries
├── font.ttf                             # Open-source Noto Sans font
├── manifest.json                        # Source and verification hashes
├── save/                                # Saved games and preferences
├── shader_cache/                        # Compiled vitaGL/SceShaccCg shaders
└── proc/                                # Emulated /proc and /dev/urandom
```

## 4. Build from source

### 4.1. Requirements

- **VitaSDK**, with the libraries listed in `CMakeLists.txt`, including vitaShaRK and SceShaccCgExt. The build has been tested with an existing VitaSDK installation, not a completely fresh SDK installation.
- **CMake 3.16 or later**, `make`, **Python 3** (standard library only), `curl`, and `git`.

### 4.2. Build local dependencies

`tools/setup_deps.sh` downloads pinned dependencies, applies the patches in `patches/`, and builds them locally in `third_party/` and `build_third_party/`. It does not run `make install` into VitaSDK. Internet access is required on the first run. If dependencies from an older version of the script already exist, rename or move `third_party/kubridge`, `third_party/vitaGL`, and `third_party/falso_jni` before running it.

The script builds the kubridge stub and a patched `libvitaGL.a`, downloads `stb_truetype.h`, `dr_mp3.h`, `dr_wav.h`, and Noto Sans, and verifies the font. Set `NG_VGL_SAFE_DRAW=1` to enable safe draw or `NG_VGL_DEBUG=1` for debug logging.

```bash
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"

# Vita3K: build_third_party/vitaGL/libvitaGL.a
bash tools/setup_deps.sh

# Physical Vita: build_third_party/vitaGL_real/libvitaGL.a
NG_REAL_VITA=1 bash tools/setup_deps.sh
```

### 4.3. Build a VPK

| Configuration | Build directory | CMake options | Notes |
|---|---|---|---|
| **Release (physical Vita)** | `build_vita_real/` | `-DNG_TEST_HARNESS=OFF -DNG_REAL_VITA=ON` | Uses the hardware vitaGL build; excludes the test harness and Vita3K build flag |
| **Release (Vita3K)** | `build_vita/` | `-DNG_TEST_HARNESS=OFF` | Uses the Vita3K vitaGL build; excludes the test harness |
| **Test harness (Vita3K)** | `build_vita_test/` | `-DNG_TEST_HARNESS=ON` | Enables replay input and automated captures via `tools/vita3k_bg_run.sh` |

For a physical Vita:

```bash
cmake -B build_vita_real \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=OFF \
  -DNG_REAL_VITA=ON
cmake --build build_vita_real -j8
# Output: build_vita_real/never_gone_vita.vpk
```

For Vita3K:

```bash
cmake -B build_vita \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=OFF
cmake --build build_vita -j8
# Output: build_vita/never_gone_vita.vpk
```

For the Vita3K test harness:

```bash
cmake -B build_vita_test \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=ON
cmake --build build_vita_test -j8
```

### 4.4. Verify LiveArea assets and memory symbols

CMake invokes `tools/make_livearea.py` to generate and validate the four LiveArea PNGs and `template.xml`, and includes `assets/font.ttf` in the VPK. VitaShell requires the PNGs to use an 8-bit indexed palette (`bit_depth=8`, `color_type=3`, at most 256 colors); incompatible PNGs can cause installation error `0x8010113D`.

```bash
python3 tools/make_livearea.py --out-dir sce_sys
python3 tools/make_livearea.py --verify-only --out-dir sce_sys
```

To inspect the release ELF for test-harness and stack/heap symbols:

```bash
arm-vita-eabi-nm build_vita_real/never_gone_vita | grep -E "test_harness|sceUserMainThreadStackSize|_newlib_heap_size_user"
```

## 5. Controls

The input layer combines front touch with controller buttons mapped to virtual touches on the game's `960×544` HUD. Both input methods can be used at the same time.

| PS Vita control | Action | Mapping details |
|---|---|---|
| **Left Stick / D-Pad** | Move in eight directions | Virtual joystick at `(173.4, 397.0)`, radius `102 px`, analog deadzone `±40` |
| **Square** | Attack (**A**) | Attack button at `(757.7, 467.5)` |
| **Circle** | Defend / parry (**B**) | Defend button at `(878.4, 467.5)` |
| **Cross** | Jump (**C**) | Jump button at `(844.4, 353.6)` |
| **Triangle** | Special (**A + C**) | Simultaneous attack and jump touches |
| **L**, without `SELECT` | Quick item 1 | Quick-use slot at `(650.6, 489.6)` |
| **R** | Quick item 2 | Quick-use slot at `(679.5, 397.0)` |
| **START**, without `SELECT` | Menu | Android `KEYCODE_MENU` (`82`) |
| **SELECT**, press and release | Back / cancel | Android `KEYCODE_BACK` (`4`) |
| **SELECT + L** | Toggle performance HUD | Shows or hides `[PERF]` and `[MEM]` |
| **SELECT + START** | Exit | Flushes saves and logs, then returns to LiveArea |
| **Front touch** | Menus, dialogue, stage selection, and direct input | Works alongside controls, with up to six fingers |

## 6. Technical details and limitations

### 6.1. Architecture

- **Library loading and ABI:** Loads `libffmpeg.so` before `libcocos2dcpp.so`, resolves Android platform and cross-library symbols, and bridges Android softfp to VitaSDK hardfp. JNI support uses FalsoJNI.
- **Graphics:** vitaGL renders at `960×544` with a GLSL ES 1.00 preprocessor, an on-disk shader cache, and `stb_truetype`-based text rendering.
- **Storage:** A virtual filesystem reads the uncompressed, aligned OBB with an in-memory index and a `32 × 64 KiB` LRU cache. Saves and preferences are stored under `ux0:data/nevergone/save/`.
- **Audio:** A dedicated `sceAudioOut` mixer produces 44.1 kHz stereo audio. It handles MP3 and supported WAV formats, with resampling for 24 kHz music.
- **Memory:** The build reserves a 192 MiB newlib heap and a 4 MiB main-thread stack. The extended memory mode also leaves headroom for runtime shader compilation.

### 6.2. Known limitations

1. **Boss introduction video (`enemy10_01.mp4`):** The video uses MPEG-4 Part 2 (`mp4v`, `1280×576`), which is not the H.264/AVC format supported by the hardware `SceAvPlayer` path. The port logs the request and invokes the completion callback to skip the scene.
2. **WMA audio (`eatOver.wma`):** The port logs a warning and plays silence instead of crashing.
3. **Online features and in-app purchases:** Disabled for the offline edition.
4. **Default font:** Noto Sans supports English and Latin text. For CJK text, replace `ux0:data/nevergone/font.ttf` with a TTF font containing the required characters.

### 6.3. Physical Vita test checklist

The author has tested the port on a physical Vita. The status of each item below has not been recorded, and the full checklist should be verified before a stable release:

- [ ] Build the physical Vita release with `NG_REAL_VITA=1` and `NG_TEST_HARNESS=OFF`; confirm Vita3K support and test-harness symbols are absent.
- [ ] Install the required plugins and copy data verified with `prepare_data.py --verify-only`.
- [ ] Install the VPK with VitaShell and check the LiveArea assets.
- [ ] With an empty shader cache, reach the title screen, select a character, and enter Town and Stage 1 (`Snowfel`); check logs, memory headroom, and shader-cache creation.
- [ ] Restart with a populated shader cache and verify loading and saved data.
- [ ] Test music, effects, controller inputs, front touch, and the performance HUD.
- [ ] Test sleep and resume, then play across multiple stages and bosses while monitoring performance and memory.

## Git history

Git history was rewritten to remove test screenshots and personal filesystem paths. Old commit IDs mentioned in historical testing documents are retained for context and no longer point to the current commits.

## License

The port's own contributions are released under the [MIT License](LICENSE). Third-party components have separate licenses and conditions listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). The original game and its data are not covered by the project license.
