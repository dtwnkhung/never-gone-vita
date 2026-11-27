# Never Gone (Android v1.0.9 → PS Vita `NVGN00001`) — M0 Assets, OBB I/O, RAM/CDRAM Budget & `prepare_data.py` Specification

Date: 2026-11-27  
Analyzed artifacts (read-only):
- `extracted/assets/obb0` (`624,836,157 B`, SHA-256 `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51`)
- `extracted/lib/armeabi-v7a/libcocos2dcpp.so` (`9,684,428 B`, SHA-256 `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e`)
- `extracted/lib/armeabi-v7a/libffmpeg.so` (`14,712,492 B`, SHA-256 `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde`)
- Cross-checked against `../Never_gone/never-gone-1.0.9.apk` (`653,819,390 B`), `../implosion_vita/tools/repack_obb.py`, and `../implosion_vita/src/reimpl/bionic_io.c`. (`libRMS.so` and `classes2.dex` ignored.)

---

## 1. Full Inventory of `extracted/assets/obb0`

### 1.1 ZIP Container Structure & Integrity

Every single entry in `extracted/assets/obb0` was decompressed and CRC-32 verified in memory (zero loose files unpacked into the repository).

| Property | Value |
|---|---|
| Source file size | `624,836,157 B` (`595.89 MiB`) |
| SHA-256 | `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51` |
| ZIP format | Standard 32-bit ZIP (`ZIP64 = False`, `comment_len = 0`) |
| EOCD offset | `624,836,135` (`0x253E5C57`) |
| Central Directory offset / size | `623,719,597` / `1,116,538 B` (`1,090.4 KiB`) |
| Total ZIP entries | **`8,644`** (`8,141` files + `503` directory entries) |
| General purpose bit flags | `encrypted = 0`, `data_descriptor = 0`, `UTF-8 = 0` |
| Local header extra field lengths | `0` bytes on all `8,644` entries |
| 4 KB payload alignment | `2` aligned, **`8,642` unaligned** |
| Full archive integrity check | **`bad_local_header = 0`, `bad_crc = 0`, `bad_decompress = 0`** (100% clean) |
| Top-level path prefix | All `8,644` entries reside under `assets/` |
| Superset check vs APK `assets/` | APK has `270` files under `assets/` (excluding `assets/obb0`). **All `270/270` (100%) are byte-for-byte identical (exact size + CRC-32) inside `obb0`**, plus `7,871` expansion files unique to `obb0`. |

### 1.2 Compression Method Breakdown

| Method | Entries | Compressed Size | Uncompressed Size | Ratio |
|---|---:|---:|---:|---:|
| `STORED` (`0`) | `3,538` (`3,035` files + `503` dirs) | `266,276,228 B` (`253.94 MiB`) | `266,276,228 B` (`253.94 MiB`) | `100.0%` |
| `DEFLATED` (`8`) | `5,106` files | `356,776,319 B` (`340.25 MiB`) | `412,408,798 B` (`393.30 MiB`) | `86.5%` |
| **Total payload** | **`8,644`** | **`623,052,547 B` (`594.19 MiB`)** | **`678,685,026 B` (`647.24 MiB`)** | **`91.8%`** |
| **Repacked 100% `STORED`, 4 KB-aligned** | **`8,644`** | — | **`700,729,892 B` (`668.27 MiB`)** | `+72.38 MiB` vs source |

> **Why repacking to 100% `STORED` 4 KB-aligned is high-value on PS Vita**: `5,106` entries (`393.30 MiB` uncompressed — including `994` PNGs, all `1,066` MP3s, all `970` plists, all `74` WAVs, all `1,111` `.actData`, and `enemy10_01.mp4`) are currently `DEFLATED` with average savings of only `53 MiB` (`86.5%`) because PNG/MP3/MP4 are already compressed. Repacking eliminates CPU zlib decompression inside MiniZip (`unzReadCurrentFile`) on the Vita's 444 MHz Cortex-A9 and aligns every payload to 4 KB FAT32 / cache boundaries for only `+72.38 MiB` total storage overhead (`668.27 MiB` vs `595.89 MiB`), staying well below the 4 GiB ZIP32 limit.

### 1.3 Complete Size Breakdown by File Extension

| Extension | Count | Stored | Deflated | Compressed (B) | Uncompressed (B) | Uncompressed (MiB) |
|---|---:|---:|---:|---:|---:|---:|
| `.png` | 3,749 | 2,755 | 994 | 519,565,607 | 525,186,210 | 500.86 |
| `.mp3` | 1,066 | 0 | 1,066 | 79,081,630 | 83,427,936 | 79.56 |
| `.plist` | 970 | 0 | 970 | 1,768,225 | 29,520,168 | 28.15 |
| `.wav` | 74 | 0 | 74 | 12,896,887 | 16,709,310 | 15.94 |
| `.actData` | 1,111 | 0 | 1,111 | 804,003 | 7,417,877 | 7.07 |
| `.actionsData` | 2 | 0 | 2 | 374,622 | 4,570,538 | 4.36 |
| `.mp4` | 1 | 0 | 1 | 3,154,912 | 3,243,990 | 3.09 |
| `.glData` | 156 | 0 | 156 | 696,824 | 3,211,090 | 3.06 |
| `.db` (`Thumbs.db`) | 3 | 0 | 3 | 2,070,919 | 2,121,728 | 2.02 |
| `.csv` | 276 | 244 | 32 | 1,603,702 | 1,825,612 | 1.74 |
| `.lua` | 149 | 19 | 130 | 744,068 | 833,189 | 0.79 |
| `.hpc` | 38 | 16 | 22 | 220,473 | 459,076 | 0.44 |
| `.sceneData` | 5 | 0 | 5 | 16,991 | 51,278 | 0.05 |
| `.txt` | 6 | 1 | 5 | 14,451 | 29,746 | 0.03 |
| `.glsl` | 8 | 0 | 8 | 6,899 | 25,653 | 0.02 |
| `.wma` | 1 | 0 | 1 | 12,238 | 17,389 | 0.02 |
| `.wa` | 184 | 0 | 184 | 9,644 | 14,720 | 0.01 |
| `.fsh` | 7 | 0 | 7 | 3,041 | 7,712 | 0.01 |
| `.wa_mat` | 92 | 0 | 92 | 2,494 | 4,104 | <0.01 |
| `.ebd` | 50 | 0 | 50 | 1,367 | 1,600 | <0.01 |
| `.wa_q_flag` | 87 | 0 | 87 | 1,064 | 1,432 | <0.01 |
| `.pl` | 1 | 0 | 1 | 370 | 1,204 | <0.01 |
| `.mat` | 76 | 0 | 76 | 751 | 912 | <0.01 |
| `.lData` | 1 | 0 | 1 | 303 | 844 | <0.01 |
| `.xml` | 1 | 0 | 1 | 229 | 473 | <0.01 |
| `.vsh` | 1 | 0 | 1 | 150 | 275 | <0.01 |
| `.wsem_mat` | 10 | 0 | 10 | 190 | 272 | <0.01 |
| `.ebr` | 1 | 0 | 1 | 116 | 244 | <0.01 |
| `.sd` | 5 | 0 | 5 | 190 | 244 | <0.01 |
| `.ws` | 10 | 0 | 10 | 187 | 200 | <0.01 |
| `<dir>` | 503 | 503 | 0 | 0 | 0 | 0.00 |
| **Total** | **8,644** | **3,538** | **5,106** | **623,052,547** | **678,685,026** | **647.24** |

### 1.4 Top-Level Subdirectory Distribution (`assets/`)

| Subdirectory | Entries | Uncompressed (MiB) | Primary Content |
|---|---:|---:|---|
| `assets/enemy` | 1,580 | 184.70 | Enemy sprite atlases, `.actData`, AI `.lua`, `enemy10_01.mp4` |
| `assets/gamescene` | 361 | 145.35 | Stage backgrounds/props (`gs_res_image_file`), `.glData`, `.sceneData` |
| `assets/player` | 606 | 126.99 | Playable heroes (`Player01_Res`, `Player02_Res`), weapons, `.actionsData` |
| `assets/sound` | 1,180 | 90.13 | BGM & SFX (`.mp3`, `.wav`) |
| `assets/gamescene_ui` | 3,791 | 81.82 | UI sprites/icons/plists/CSVs/SFX |
| `assets/NPC` | 151 | 8.45 | Town NPC atlases & animations |
| `assets/lansquenet` | 162 | 4.64 | Mercenary atlases & weapon tables |
| `assets/Login` | 53 | 2.88 | Login / ChooseHero screens |
| `assets/assets` | 122 | 0.62 | Lua script tree (`assets/assets/Script/Game/StartLua.lua`, etc.) |
| `assets/` (root files) | 23 | 0.52 | Logos (`HIPPIEGOLO01..06.png`, `logo_a_1..3.png`), progress bar |
| `assets/config` | 32 | 0.39 | Game config `.csv` & `.hpc` JSON |
| Other (`controls_ui`, `DialogueConfig`, `equips`, `Guide`, `weapons`, `androidSdkRes`, `shader`, `pets`, `mat`, `other`) | 583 | 0.75 | Shaders, dialogue plists, weapon/equip binary tables |

---

## 2. Asset Formats & Internal Encryption Audit

### 2.1 Reverse-Engineered In-Engine Asset Encryption (`cocos2d::Decode`)

Disassembly of `CCFileUtilsAndroid::getFileData(const char*, const char*, unsigned long*)` (`0x00534a60`) and `cocos2d::Decode(unsigned char*, int, unsigned char*, unsigned int)` (`0x00534a40`, identical copy `_Z6DecodePhiS_j` at `0x0053267c`) confirms that **Never Gone applies a single byte-stream cipher to exactly four extensions** (matched case-insensitively after lowercasing the filename):
- **Encrypted extensions (4)**: `.png` (`0x78a526`), `.hpc` (`0x78a52b`), `.csv` (`0x78a530`), `.lua` (`0x76e749`).
- **Cipher (key = `1` hardcoded at `0x00534bd4: movs r3, #1`)**:
  ```c
  // Exact ARM Thumb-2 logic at 0x00534a40 (_ZN7cocos2d6DecodeEPhiS0_j)
  void cocos2d_Decode(const uint8_t *src, int len, uint8_t *dst, uint32_t key /* = 1 */) {
      int k = 0;
      for (int i = 0; i < len; i++) {
          dst[i] = (uint8_t)((src[i] ^ key) - k);
          if (++k == 127) k = 0;
      }
  }
  ```
- **Crucial port rule**: Because `libcocos2dcpp.so` automatically runs `cocos2d::Decode(..., 1)` on every `.png`, `.hpc`, `.csv`, and `.lua` loaded through `CCFileUtilsAndroid::getFileData` (both from ZIP and from disk), **`tools/prepare_data.py` MUST preserve all asset payloads verbatim (encrypted)** — do NOT decrypt them during repacking, or the game will corrupt them by decrypting a second time!

### 2.2 Per-Format Inspection Results

#### `.png` (`3,749` files, `500.86 MiB` file size)
- **Encryption**: **3,749 / 3,749 (100%)** start with encrypted magic `88 50 51 4b 10 0e 21 10` (`\x88PQK\x10\x0e!\x10`). Applying `Decode(key=1)` yields valid `\x89PNG\r\n\x1a\n` + `IHDR` on **3,749 / 3,749 (`0` failures)**.
- **Other GPU texture formats**: **`0`** `.pvr`, `.pvr.ccz`, `.pkm`, `.ktx`, `.dds`, `.etc1`, `.astc`, `.webp`, `.jpg`, `.tga`, or `.bmp` files exist anywhere in `obb0`. All textures are PNGs decoded via `libpng` inside `libcocos2dcpp.so`.
- **Color types & bit depths** (from decrypted `IHDR`):
  - Color types: `1,918` indexed palette (`ct=3`), `1,692` RGBA (`ct=6`), `138` RGB (`ct=2`), `1` GrayA (`ct=4`).
  - Bit depths: `3,637` 8-bit, `58` 1-bit, `36` 4-bit, `16` 2-bit, `2` 16-bit.
- **Dimensions & hardware limits**:
  - **Maximum dimension**: **`2048 × 2048`** (`0` textures exceed `2048px` — 100% natively supported by PS Vita PowerVR SGX543MP4+ `GL_MAX_TEXTURE_SIZE = 4096` without downscaling!).
  - Distribution by `max(width, height)`:
    - `1025..2048`: `282` PNGs (`247` are exactly `2048` on at least one axis)
    - `513..1024`: `325` PNGs
    - `257..512`: `989` PNGs
    - `129..256`: `436` PNGs
    - `65..128`: `843` PNGs
    - `<=64`: `874` PNGs
- **VRAM footprint**:
  - Largest individual PNGs: `2048×2048` RGBA (`16.00 MiB` uncompressed in `RGBA8888`, or `8.00 MiB` in `RGBA4444`/`RGB565`). Largest on-disk PNG is `assets/gamescene/gs_res_image_file/maintown_scene_res.png` (`5,144.7 KiB`, `2048×2048`, `16.00 MiB` RGBA8888).
  - Aggregate RGBA8888 sum across all 3,749 PNGs (never loaded simultaneously): `4,500.3 MiB` (`enemy`: `1,921.89 MiB`, `player`: `997.38 MiB`, `gamescene_ui`: `733.43 MiB`, `gamescene`: `646.42 MiB`, `NPC`: `116.49 MiB`, `lansquenet`: `47.25 MiB`, `Login`: `14.40 MiB`).
  - **Built-in game VRAM optimization**: Disassembly confirms `libcocos2dcpp.so` has **38 call sites** to `CCTexture2D::setDefaultAlphaPixelFormat(CCTexture2DPixelFormat)` (`0x00543de0`), actively toggling between `kCCTexture2DPixelFormat_RGBA4444` (`6`, 16 bpp = `8 MiB` per `2048×2048`) and `kCCTexture2DPixelFormat_RGBA8888` (`0`, 32 bpp = `16 MiB` per `2048×2048`) around heavy sprite/scene loads!

#### `.lua` (`149` files, `0.79 MiB`)
- **Encryption & format**: **149 / 149 (100%)** decrypt cleanly with `Decode(key=1)` into **plain-text Lua 5.2.3 source code** (UTF-8 / GBK comments, **`0` precompiled Lua bytecode** files!). Architecture-independent — zero endianness/32-bit-bytecode compatibility risk.
- **Entry script**: `assets/assets/Script/Game/StartLua.lua` (`7,407 B`, referenced by `libcocos2dcpp.so` at `0x0076f1b8` as `"assets/Script/Game/StartLua.lua"`, resolved via `m_strDefaultResRootPath = "assets/"` + `"assets/Script/Game/StartLua.lua"`).
  - Calls `CAddDoString("ShareLogic.require")` and `CAddDoString("Game.ClientRequire")`, then initializes `g_UIGameRPCManager:InitRpc()`, `g_UILoginRPCManager:InitRpc()`, `G_ConfigManager:Init()`, and `g_MainUI:InitUI()`.
  - Other key scripts: `assets/assets/Script/Game/ClientRequire.lua` (`2,993 B`), `assets/assets/Script/Game/Logic/HpGame.lua` (`26,373 B`), `assets/assets/Script/Game/UI/UILogin.lua` (`12,798 B`), `assets/enemy/enemy_ai/enemy_ai_*.lua`.

#### `.csv` (`276` files, `1.74 MiB`) & `.hpc` (`38` files, `0.44 MiB`)
- **`.csv`**: **276 / 276 (100%)** decrypt with `Decode(key=1)` into plain-text UTF-8/GBK CSV tables (e.g., `backPackLimit.csv`, `chaperGate.csv`, `checkP_address.csv`, drop tables, store tables).
- **`.hpc`**: **38 / 38 (100%)** decrypt with `Decode(key=1)` into plain-text UTF-8 **JSON** configuration files (e.g., `ItemConfig.hpc`, `GameAchievementConfig.hpc`, `GameChapterConfig.hpc`, `GameEndlessConfig.hpc`, `enemy_*_ColorData.hpc`).

#### Unencrypted Structured & Text Assets
- **`.plist`** (`970` files, `28.15 MiB`): **970 / 970** unencrypted standard UTF-8 XML Apple Property Lists (`<?xml version="1.0" encoding="UTF-8"?>`) — Cocos2d-x sprite frame sheets, animations, localized string tables, dialogues.
- **`.actData`** (`1,111` files, `7.07 MiB`) & **`.actionsData`** (`2` files, `4.36 MiB`): Unencrypted custom binary animation keyframe structs (`p01`/`p02` `.actionsData` are concatenated text-indexed archives of `.actData` blobs, e.g., `p01_a01a.actData\n24252\n<binary>`).
- **`.glData`** (`156` files, `3.06 MiB`) & **`.sceneData`** (`5` files, `0.05 MiB`): Unencrypted little-endian binary stage/layout definitions containing GUIDs and float coordinates.
- **`.wa`, `.wa_mat`, `.wa_q_flag`, `.mat`, `.ebd`, `.ebr`, `.sd`, `.ws`, `.wsem_mat`, `.pl`, `.lData`**: Unencrypted small little-endian binary gameplay parameter tables (12 B – 1.2 KiB each).
- **Shaders — `.glsl` (`8`), `.fsh` (`7`), `.vsh` (`1`) = `16` files (`33.6 KiB`)**: Unencrypted plain-text GLSL ES 1.00 source (`14` in `assets/shader/`, `2` in `assets/gamescene_ui/WS_Soul/lightningBolt.{vsh,fsh}`). Detailed SceShaccCg audit is owned by `analysis/M0_SYSTEMS.md`.
- **`.txt` (`6`), `.xml` (`1`), `.db` (`3`)**: Unencrypted developer notes (UTF-8/GBK), 1 small XML (`XMLFile1.xml`), and 3 leftover Windows `Thumbs.db` files (`2.02 MiB`, OLE2 magic `d0cf11e0...` — unused by engine, preserved verbatim to keep archive 1:1).

#### Audio Assets (`.mp3`, `.wav`, `.wma`)
- **`.mp3`** (`1,066` files, `79.56 MiB`): Unencrypted standard MP3 files (`482` with `ID3v2.3` tag headers + `584` raw MPEG sync frames `0xFFF2`/`0xFFFB`). `26` files exceed `512 KiB` (BGM tracks up to `4,132.7 KiB` for `assets/sound/Ship_of_Luna_End.mp3`); the remaining `1,040` are short SFX clips.
- **`.wav`** (`74` files, `15.94 MiB`, max `1,084.0 KiB`): Unencrypted RIFF `WAVE` files (some with `JUNK` chunks before `fmt ` — audio parser MUST scan chunks rather than assuming `fmt ` at offset 12!):
  - `72` standard PCM (`wFormatTag=1`, 16-bit): `43` stereo 44.1 kHz, `13` mono 44.1 kHz, `9` mono 22.05 kHz, `3` stereo 24 kHz, `3` stereo 22.05 kHz, `1` stereo 16 kHz.
  - **`2` non-PCM WAV edge cases** (important for M3 audio decoder!):
    - `1` file with `wFormatTag = 85` (`0x0055`, MP3-in-WAV, mono 11,025 Hz)
    - `1` file with `wFormatTag = 17` (`0x0011`, IMA ADPCM, mono 22,050 Hz, 4-bit)
  - Using `dr_wav` (handles PCM + IMA ADPCM + `JUNK` chunks) + `dr_mp3` (handles MP3 + MP3-in-WAV payload) or `libffmpeg.so` covers 100% of `.wav` & `.mp3`.
- **`.wma`** (`1` file, `17,389 B`): `assets/gamescene_ui/SinglePhysicalPower/eatOver.wma` (unencrypted ASF/WMA header `30 26 b2 75 8e 66 cf 11`). Rarely triggered UI sound; `audio_vita.c` should fail gracefully (log warning, return silent/no-op) or decode via `libffmpeg.so` if ever requested.

#### Video Asset (`.mp4`) — `ffprobe` Inspection
Only **1** video file exists in the entire game: `assets/enemy/enemy_video/enemy10_01.mp4` (`3,243,990 B` uncompressed, `3,154,912 B` deflated in source `obb0`), invoked via JNI `com/hippiegame/nevergone/TJ_P_01.playVideo("enemy/enemy_video/enemy10_01.mp4")`:

| Stream / Container Field | Value (`ffprobe`) |
|---|---|
| Container | QuickTime / MP4 (`mp42` / `isommp423gp5`), `5.944 s`, `4,365.8 kbps` total |
| Video stream (#0) | **`mpeg4`** (MPEG-4 Part 2 Simple Profile, tag `mp4v`, level 1), **`1280 × 576`** (DAR `20:9`), `yuv420p`, **`30.00 fps`** (`178` frames), `has_b_frames = 0`, `4,244.1 kbps` |
| Audio stream (#1) | **`aac`** (AAC-LC, tag `mp4a`), **`44,100 Hz`**, **stereo (2 ch)**, `fltp`, `123.9 kbps` (`256` frames) |
| Data streams (#2, #3) | GPAC MPEG-4 OD (`mp4s`) + Scene Description (`mp4s`), 1 packet each |
| **PS Vita implication** | PS Vita hardware `SceAvPlayer` ONLY decodes **H.264/AVC (`avc1`, max 1280×720 or 960×544)**, NOT MPEG-4 Part 2 (`mp4v`)! In M3, either: (a) decode `enemy10_01.mp4` in software via the bundled `libffmpeg.so` (`HPVideoSprite` already links it, 5.9 s short boss intro), or (b) optionally transcode `enemy10_01.mp4` to H.264 Baseline `960×432` + AAC-LC in `prepare_data.py` if using `SceAvPlayer`, or (c) auto-complete callback cleanly on skip/M2. |

#### Fonts — Confirmed `0` Font Files
- **Confirmed**: **`0`** `.ttf`, `.otf`, `.ttc`, `.fnt`, `.woff`, or any file with `"font"` in its path exists inside `obb0`.
- **Consequence**: All text rendering in Never Gone uses Cocos2d-x `CCLabelTTF` → JNI `org/cocos2dx/lib/Cocos2dxBitmap.{createTextBitmap,getFontSizeAccordingHeight,getStringWithEllipsis}` → `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC`. On PS Vita, the port **MUST bundle a free TTF font** (e.g., Noto Sans / Liberation Sans or a compact CJK-capable TTF if Chinese text is shown) and rasterize glyphs via `stb_truetype.h`.

---

## 3. How `libcocos2dcpp.so` Reads OBB & Assets (Disassembly-Verified)

Disassembly of `libcocos2dcpp.so` reveals a **two-layer asset system** inherited from Android Google Play APK+OBB expansion, and an **architectural fast path** that avoids unpacking 8,141 files on PS Vita:

### 3.1 Exact Runtime Call Chain in `libcocos2dcpp.so`

1. **Boot APK/ZIP registration**:
   - Host calls `Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath(env, cls, jApkPath)` (`0x00535bdc`), storing the path string in `g_apkPath` (returned by `getApkPath()` at `0x00535c88`).
2. **`CCFileUtils` singleton & `ZipFile` mount**:
   - First call to `CCFileUtils::sharedFileUtils()` (`0x00534c30`) instantiates `CCFileUtilsAndroid` (`0x00534c14`), calls `CCFileUtilsAndroid::init()` (`0x00534ca8`, setting `m_strDefaultResRootPath = "assets/"`), and constructs the global singleton:
     ```cpp
     s_pZipFile = new cocos2d::ZipFile(getApkPath(), "assets/"); // 0x00534c80 -> 0x005410e4
     ```
   - `ZipFile::ZipFile` (`0x005410e4`) calls `cocos2d::unzOpen(path)` (`0x005420fc`, statically linked MiniZip using `fopen`/`fseek`/`ftell`/`fread`/`fclose`) and `ZipFile::setFilter("assets/")` (`0x00540f68`), which scans the Central Directory **once** and builds `std::map<std::string, ZipEntryInfo>` mapping every `"assets/..."` entry to its `unz_file_pos` + `uncompressed_size`.
3. **Search path setup (`AppDelegate::AddAllSearchPath` at `0x002915d8`)**:
   - Pushes 4 relative bootstrap directories (`Login/ChooseHero`, `Login/LoginScreenUI`, `gamescene_ui`, `gamescene_ui/SingleLogin_UI/actions`).
   - Calls `base = CCFileUtils::sharedFileUtils()->getExternalFilesDir()` (`vtable + 0x64` at `0x00291a20`), appends `"assets"` (`0x00291abc`), and pushes `base + "assets"` plus `sprintf("%s/%s", (base + "assets").c_str(), subdirs[i])` for all **59** game asset subdirectories (`player`, `player/Player01_Res`, `player/Player01_Res/Weapons_Res`, etc.), then calls `setSearchPaths(...)`.
4. **First-boot OBB extraction (`TapToStart::init` at `0x002fca18` & `TapToStart::uncompressZip` at `0x002fc4e4`)**:
   - `TapToStart::init()` checks `CCUserDefault::sharedUserDefault()->getBoolForKey("main.9.com.hippiegame.nevergone.obb")` (`0x002fcaf8`–`0x002fcb0c`).
   - If **`false`**: spawns a `pthread` (`TapToStart::uncompressRes` → `TapToStart::uncompressZip`), opens `<getExternalStorageDirectory()>/Android/obb/com.hippiegame.nevergone/main.9.com.hippiegame.nevergone.obb` via `unzOpen` (`0x002fc558`), extracts all 8,141 files to `getExternalFilesDir()` on disk with a progress bar, and sets `CCUserDefault::setBoolForKey("main.9.com.hippiegame.nevergone.obb", true)` (`0x002fc82a`).
   - If **`true`**: **skips extraction entirely** and transitions directly to the TapToStart ready state!
5. **File existence & reading (`CCFileUtilsAndroid::isFileExist` at `0x005347dc`, `getFileData` at `0x00534a60`)**:
   - **If `path[0] == '/'` (absolute path)**: uses `fopen` / `fseek` / `ftell` / `fread` / `fclose` directly on the filesystem.
   - **If `path[0] != '/'` (relative path)**:
     - `isFileExist`: if `path` does not already begin with `"assets/"`, prepends `"assets/"`; then queries `s_pZipFile->fileExists(path)` (`O(log N)` in RAM!).
     - `getFileData`: calls `fullPathForFilename(path)` and reads directly via `s_pZipFile->getFileData(...)` (`0x00540d5e`: `unzGoToFilePos` → `unzOpenCurrentFile` → `unzReadCurrentFile` → `unzCloseCurrentFile`).
   - In **both** branches, `getFileData` automatically decrypts `.png`, `.hpc`, `.csv`, and `.lua` via `cocos2d::Decode(buf, size, out, 1)`.
6. **Audio & Video file access**:
   - `SimpleAudioEngine` (BGM/SFX via `Cocos2dxHelper` JNI) passes relative asset paths (e.g. `sound/Ship_of_Luna_End.mp3`) to our Java/Vita audio shim.
   - `OpenSLEngine::preloadEffect` (`0x0054b2fc`) → `initAudioPlayer` (`0x0054aac4`) first calls `getFileDescriptor(path, &start, &length)` (`0x0054a834`, using `AAssetManager_open` / `AAsset_openFileDescriptor` -> `SL_DATALOCATOR_ANDROIDFD`), falling back to `fopen(path, "rb")` (`SL_DATALOCATOR_URI`).
   - `TJ_P_01.playVideo` receives relative path `"enemy/enemy_video/enemy10_01.mp4"` via JNI.

### 3.2 Recommended PS Vita Zero-Extraction Direct-OBB Architecture

Because `obb0` contains **100% (270/270)** of the APK's `assets/` files PLUS all 7,871 expansion files, PS Vita can avoid unpacking 8,141 loose files onto slow FAT32 SD storage (~650 MiB wasted + minutes of first-boot I/O) cleanly with zero game-logic changes:

1. **Pass the repacked OBB to `nativeSetApkPath`**:
   - Call `Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath(&jni, NULL, "ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb")`.
   - `s_pZipFile` mounts all `8,141` assets directly from the single 100% `STORED` 4 KB-aligned archive.
2. **Return `""` (empty string) from `Cocos2dxHelper.getCocos2dxsExternalFilesDir()`**:
   - `CCFileUtilsAndroid::getExternalFilesDir()` (`0x00534840`) returns `""` (no leading `/`).
   - `AppDelegate::AddAllSearchPath()` builds `"assets"` and `"assets/<subdir>"` for all 59 subdirectories — **relative paths** that do not start with `'/'` and already start with `"assets/"`!
   - `CCFileUtilsAndroid::isFileExist()` and `getFileData()` therefore resolve **every single game asset** in `O(log N)` directly inside `s_pZipFile` with zero SD stat storms!
3. **Return `true` for `Cocos2dxHelper.getBoolForKey("main.9.com.hippiegame.nevergone.obb", false)`**:
   - `TapToStart::init()` skips `uncompressZip()` completely and enters the title/login screen immediately.
   - *(Note for M1/M4 verification: confirm no runtime code writes to `getExternalFilesDir()`; all save data uses `getWritablePath()` and `Cocos2dxLocalStorage`.)*
4. **Return a leading-slash POSIX path from `Cocos2dxHelper.getCocos2dxWritablePath()`**:
   - Return `"/data/data/com.hippiegame.nevergone/files"` (so `CCFileUtilsAndroid::getWritablePath()` appends `"/"` → `"/data/data/com.hippiegame.nevergone/files/"`), and map `/data/data/com.hippiegame.nevergone/files/...` → `ux0:data/nevergone/save/...` in `bionic_io.c`!
   - Why leading `/` matters: `CCFileUtilsAndroid::isFileExist()` and `getFileData()` check `path[0] == '/'` to choose filesystem `fopen()` over `s_pZipFile`. Returning `"ux0:..."` directly would fail the `path[0] == '/'` check and mistakenly search `s_pZipFile` for save files!
5. **Reference comparison with `../implosion_vita/`**:
   - `../implosion_vita/tools/repack_obb.py`: Proven 32-bit ZIP writer producing 100% `STORED`, 4 KB-aligned payloads (`pad_len = (4096 - (cur_off + 30 + len(name)) % 4096) % 4096` placed in local header extra field, zero CD extra fields, atomic `.tmp` rename). Never Gone's `obb0` has `0` corrupt entries, so no donor recovery or broken-shard fast-fail logic is needed.
   - `../implosion_vita/src/reimpl/bionic_io.c`: Virtual `FILE*` wrapper (`VirtualObbFile`) routes `fopen`/`fread`/`fseek`/`ftell`/`fclose` on `.obb` files through a persistent shared read-only `SceUID` + aligned 64 KB LRU block cache (`32 × 64 KB = 2 MiB` is plenty for Never Gone's `668 MiB` OBB; `128 × 64 KB = 8 MiB` is optional if RAM allows) + 256 KB sequential prefetch. Because MiniZip (`s_pZipFile`) reads the Central Directory once at boot and keeps its own `std::map` of `unz_file_pos` in RAM, a 32×64 KB block cache + persistent CD buffer (`~1.09 MiB`) eliminates redundant SD seeks during sequential texture/atlas bursts. Furthermore, our `audio_vita.c` and `AAssetManager_open` shim can query the same in-memory Central Directory table to obtain `(fd, data_offset, file_size)` for any `STORED` `.mp3`/`.wav`/`.mp4` in `O(log N)` with zero decompression!

---

## 4. Concrete PS Vita RAM & CDRAM Budget (`ATTRIBUTE2=12`)

Under `SceProcessParam` extended memory mode (`ATTRIBUTE2 = 12` / `0xC` in `CMakeLists.txt` + `--defsym=__sce_headroom=0x10000`), a PS Vita retail unit provides approximately:
- **User LPDDR2 RAM**: **`~332 MiB`** (`~348 MB` decimal) available to the application process
- **User CDRAM (GPU VRAM)**: **`~108 MiB`**
- **Phycont (contiguous physical RAM)**: **`~26–32 MiB`**

### 4.1 Exact Guest `.so` `PT_LOAD` Footprints (Verified from ELF Program Headers)

| Binary | Segment | File Offset | Virt Addr | `p_filesz` | `p_memsz` | Flags | Page-Aligned Span |
|---|---|---:|---:|---:|---:|---|---:|
| `libcocos2dcpp.so` | `PT_LOAD[2]` | `0x00000000` | `0x00000000` | `0x008d2618` (`9,250,328 B`) | `0x008d2618` (`9,250,328 B`) | `R-X` | `9,252,864 B` |
| `libcocos2dcpp.so` | `PT_LOAD[3]` | `0x008d32a8` | `0x008d42a8` | `0x00068788` (`427,912 B`) | `0x000935ec` (`603,628 B`) | `RW-` | `606,208 B` |
| **`libcocos2dcpp.so` subtotal** | — | — | `VA span 0x968000` | `9,678,240 B` | **`9,853,956 B` (`9.40 MiB`)** | — | **`9,863,168 B` (`9.41 MiB`)** |
| `libffmpeg.so` | `PT_LOAD[1]` | `0x00000000` | `0x00000000` | `0x00dac380` (`14,336,896 B`) | `0x00dac380` (`14,336,896 B`) | `R-X` | `14,340,096 B` |
| `libffmpeg.so` | `PT_LOAD[2]` | `0x00dacd90` | `0x00dadd90` | `0x0005ac38` (`371,768 B`) | `0x007b10c8` (`8,065,224 B`) | `RW-` | `8,069,120 B` |
| **`libffmpeg.so` subtotal** | — | — | `VA span 0x155f000` | `14,708,664 B` | **`22,402,120 B` (`21.36 MiB`)** | — | **`22,409,216 B` (`21.37 MiB`)** |
| **Combined `.so` kubridge RWX** | — | — | — | `24,386,904 B` | **`32,256,076 B` (`30.76 MiB`)** | — | **`32,272,384 B` (`30.78 MiB` / `~32.3 MB` dec)** |

*(Note: `libffmpeg.so`'s RW segment has `7.34 MiB` of `.bss` — `0x7b10c8 - 0x5ac38` — which is why its RAM footprint is `21.37 MiB` vs `14.03 MiB` on disk.)*

### 4.2 LPDDR2 User RAM Budget (`~332 MiB` Total Available)

| Component | Allocation Source | Size (MiB) | Notes |
|---|---|---:|---|
| Host `eboot.bin` (`.text`/`.rodata`/`.data`/`.bss` + VitaSDK + `stb_truetype` + bundled TTF) | Static ELF | `4.0` | Includes ~0.5–1.5 MiB bundled TTF font if embedded or cached |
| `libcocos2dcpp.so` + `libffmpeg.so` `PT_LOAD` (`kubridge` RWX memblocks) | OS LPDDR2 | `30.8` | Exact page-aligned VA span: `9.41 + 21.37 = 30.78 MiB` |
| `vitaGL` RAM pool (`vglInitWithCustomSizes`) | OS LPDDR2 | `36.0` | Matches proven `implosion_vita` M7-L3 anti-GC-stall sizing (`SINGLE_THREADED_GC=1`) |
| `vitaGL` circular pool (`vglSetCircularPoolSize`) + legacy pool + GXM driver overhead | OS LPDDR2 | `10.0` | `8 MiB` circular + `1 MiB` legacy + `~1 MiB` GXM/shader cache structs |
| Main thread stack (`sceUserMainThreadStackSize`) | OS LPDDR2 | `4.0` | Locked with `__attribute__((used))` + `-Wl,-u,sceUserMainThreadStackSize` |
| Pthread stacks (audio mixer thread + Cocos2d-x async loader / OpenSL / HTTP worker threads) | OS LPDDR2 | `6.0` | Up to 6 threads × `1 MiB` (or `512 KiB` default stack) |
| `bionic_io.c` OBB I/O block cache (`32 × 64 KiB`) + persistent CD (`1.09 MiB`) + prefetch (`256 KiB`) | OS LPDDR2 / heap | `3.4` | `2.0 MiB` LRU slab (`sceKernelAllocMemBlock`) + `1.09 MiB` CD + `0.25 MiB` prefetch |
| Audio mixer (`audio_vita.c` `sceAudioOut` ring buffers + BGM stream + decoded SFX cache) | Heap / OS LPDDR2 | `4.0` | `sceAudioOut` double buffers + 1 streaming BGM decoder + hot SFX PCM pool |
| Loader / `FalsoJNI` / `vita_overlay` / 32 KiB log ring buffer | Static / Heap | `1.0` | Lightweight C tables & overlay quad/font |
| **`_newlib_heap_size_user` (Recommended)** | **Fixed Newlib Heap** | **`192.0`** | **Locked with `__attribute__((used))` + `-Wl,-u,_newlib_heap_size_user`** |
| **Subtotal Committed** | — | **`291.2`** | |
| **Unallocated OS LPDDR2 Headroom** | OS LPDDR2 Free | **`~40.8`** | Safety margin for `SceSysmodule` (`libshacccg.suprx` runtime compiler spikes up to ~16–20 MiB during cold shader compile!), `bionic_mmap`, transient `kubridge`/GXM allocations, and Vita OS fragmentation |
| **Total User LPDDR2 (`ATTRIBUTE2=12`)** | — | **`~332.0`** | **Comfortably fits with `~41 MiB` OS headroom!** |

> **Why `_newlib_heap_size_user = 192 MiB` (not `224 MiB`)**:
> - `libshacccg.suprx` (PS Vita's runtime CG shader compiler invoked by `vitaGL` on first boot / cold shader cache) allocates transient OS LPDDR2 memblocks directly from the OS pool (outside newlib heap). Keeping **`~41 MiB` OS LPDDR2 free** prevents `SceShaccCg` OOM crashes on real hardware while still giving Cocos2d-x + Lua 5.2 + transient `libpng` decode buffers (`16 MiB` peak for one `2048×2048` RGBA decode + `5 MiB` raw encrypted PNG + `5 MiB` decrypted PNG = `~26 MiB` transient) + MiniZip `std::map` (`~1.5 MiB` for 8,141 entries) **`192 MiB`** of heap — more than 3× expected steady-state CPU heap usage (`~40–70 MiB`).
> - If M5 `[MEM]` telemetry on real hardware shows OS LPDDR2 free > `45 MiB` even during cold shader compilation AND newlib heap peak > `150 MiB`, `_newlib_heap_size_user` can be raised safely to `200 MiB` (`200 * 1024 * 1024`).

### 4.3 CDRAM (GPU VRAM) & Phycont Budget (`~108 MiB` CDRAM + `~26–32 MiB` Phycont)

| Pool | Size (MiB) | Purpose & Notes |
|---|---:|---|
| `vitaGL` CDRAM pool (`vglInitWithCustomSizes`) | **`80.0`** | Textures, VBOs/IBOs, FBOs (`PostProcessingOrg` / `Blur` / `Glow` render targets), framebuffers |
| Unallocated OS CDRAM Headroom | **`~28.0`** | Reserved for `SceDisplay` scanout, GXM internal scene/parameter buffers, `SceAvPlayer` (if used), and Vita OS overlay |
| `vitaGL` Phycont pool | **`16.0`** | GXM driver / vertex/fragment USSE / display buffers (leaves `~10–16 MiB` OS phycont free) |

#### Active-Scene Texture VRAM Analysis Inside `80 MiB` CDRAM

Inside the `80 MiB` `vitaGL` CDRAM pool:
- **Fixed display & FBO overhead**:
  - Backbuffers (`960×544 × 4 B × 3` triple-buffered) = `~6.0 MiB` + Depth24/Stencil8 (`960×544 × 4 B`) = `~2.0 MiB`
  - Post-processing FBOs (`CCRenderTexture` / `Blur` / `Glow` — typically 1–2 full or half-res RGBA8888 FBOs) = `~4.0–6.0 MiB`
  - VBOs / IBOs / `vita_overlay` = `~2.0 MiB`
  - **Net CDRAM available for live textures**: **`~66 MiB`** (plus spill into the `36 MiB` `vitaGL` RAM pool if CDRAM fills up, since `vitaGL` seamlessly falls back to `VGL_MEM_RAM` for textures when CDRAM is full!).
- **Typical active combat scene texture working set** (verified from decrypted PNG IHDRs + `setDefaultAlphaPixelFormat` calls):
  - **1 Stage background atlas** (`gamescene/gs_res_image_file/cpXX_scene_res.png`, 1× `2048×2048`): `8.0 MiB` (`RGBA4444`) or `16.0 MiB` (`RGBA8888`)
  - **1 Playable hero** (1 active costume/armor set + 1 equipped weapon + hit effects; note `Player01_Res`'s `513 MiB` total spans ~30+ outfits & 40 weapons — only 1 outfit + 1 weapon is loaded at once, typically 2–3 atlases): `~12–24 MiB` (`RGBA4444`/`RGBA8888`)
  - **2–4 Active enemies in a stage** (most enemies use 1–3 atlases of `1024×1024`–`2048×2048`; heaviest bosses like `enemy10` have 13 PNGs across phases): `~16–32 MiB` (with `RGBA4444` = half)
  - **Active HUD / Battle UI + `CCLabelTTF` glyph textures**: `~8–14 MiB`
  - **Estimated active-scene texture working set**: **`~44–78 MiB`** (average `~55 MiB`, worst-case boss scene `~75–86 MiB`).
- **VRAM Headroom & M5 Contingency**:
  - Combined `vitaGL` texture capacity (`66 MiB` net CDRAM + `~28 MiB` spillover in `36 MiB` RAM pool = **`~94 MiB`**) comfortably accommodates normal stages AND heavy boss scenes **provided Cocos2d-x purges unused textures between scenes** (`CCTextureCache::removeUnusedTextures()` is already compiled into `libcocos2dcpp.so` at `0x00544b36`).
  - **Watchpoint for M2–M5 `[MEM]` telemetry**: Monitor `vglMemFree(VGL_MEM_VRAM)` and `vglMemFree(VGL_MEM_RAM)` across scene transitions (MainTown → Stage 1 → Boss `enemy10`). If any heavy boss scene pushes total live textures past `~85 MiB` (or leaks across scene changes), two zero-logic-change platform mitigations are available in `egl_shim.c`:
    1. Auto-convert `2048×2048` `GL_RGBA / GL_UNSIGNED_BYTE` uploads to `GL_RGBA / GL_UNSIGNED_SHORT_4_4_4_4` (or `GL_RGB / GL_UNSIGNED_SHORT_5_6_5` when alpha is opaque) when CDRAM free drops below `16 MiB` — cutting `16 MiB` atlases in half to `8 MiB` with negligible visual loss on 960×544.
    2. Optional `max_tex_dim=1024` downscale fallback in `config.ini` (4× VRAM reduction, only if ever needed).

---

## 5. Design Specification: `tools/prepare_data.py`

### 5.1 Goals & Non-Negotiable Constraints

1. Produce a ready-to-deploy `ux0:data/nevergone/` directory (for both Vita3K `~/Library/Application Support/Vita3K/Vita3K/fs/ux0/data/nevergone/` and real PS Vita `/Volumes/VITA/data/nevergone/`).
2. Repack `assets/obb0` into a **100% `STORED` (uncompressed), 4 KB-aligned, standard 32-bit ZIP** named **`main.9.com.hippiegame.nevergone.obb`** — preserving all `8,644` entries (`8,141` files + `503` dirs) and **all encrypted payloads verbatim** (no decryption!).
3. Extract/copy and SHA-256 verify ONLY the two legitimate native libraries: `libcocos2dcpp.so` and `libffmpeg.so`. **Explicitly NEVER copy `libRMS.so` or `classes2.dex`**.
4. Never modify `extracted/` or the source `.apk`; never leave temporary unpacked asset trees inside the git repo; write output files atomically via `.tmp` + `os.replace()`.
5. Support `--verify-only` mode so CI / M1–M5 scripts can validate an existing `ux0:data/nevergone/` deployment in seconds.

### 5.2 CLI Interface

```text
python3 tools/prepare_data.py \
    --apk ../Never_gone/never-gone-1.0.9.apk \          # OR --extracted extracted/
    --dst <output_dir> \                                # default: build_data/nevergone
    [--align 4096] \                                    # payload alignment in bytes (default 4096)
    [--font <path/to/free.ttf>] \                       # optional free TTF copied to <dst>/font.ttf
    [--extract-video] \                                 # optional: also extract enemy10_01.mp4 to <dst>/video/
    [--verify-only] \                                   # verify existing <dst> without rewriting
    [--force]                                           # overwrite even if manifest/hashes already match
```

### 5.3 Exact Processing Pipeline

1. **Input Resolution & Source Integrity Check**:
   - Accept either `--apk <never-gone-1.0.9.apk>` (reads `assets/obb0`, `lib/armeabi-v7a/libcocos2dcpp.so`, `lib/armeabi-v7a/libffmpeg.so` directly via `zipfile.ZipFile`; streams `assets/obb0` from the APK or temp file in system `$TMPDIR` without dumping into repo) OR `--extracted <extracted/>` (reads `extracted/assets/obb0` and `extracted/lib/armeabi-v7a/lib{cocos2dcpp,ffmpeg}.so` directly).
   - Verify expected constants (warn or fail with clear diagnostic on mismatch unless overridden):
     - `libcocos2dcpp.so`: `9,684,428 B`, SHA-256 `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e`
     - `libffmpeg.so`: `14,712,492 B`, SHA-256 `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde`
     - `assets/obb0`: `624,836,157 B`, SHA-256 `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51`, `8,644` entries.
   - Skip idempotently if `<dst>/manifest.json` already matches output sizes + SHA-256s and `--force` is not set.

2. **Repack `assets/obb0` → `<dst>/main.9.com.hippiegame.nevergone.obb`** (modeled cleanly on `../implosion_vita/tools/repack_obb.py`):
   - Open output `<dst>/main.9.com.hippiegame.nevergone.obb.tmp` with 4 MiB buffer.
   - Iterate all `8,644` `ZipInfo` records in original order:
     - Read raw local header at `info.header_offset`; assert signature `0x04034B50`.
     - If `ZIP_STORED`: stream payload in 4 MiB chunks, compute CRC-32, assert `actual_crc == info.CRC` and `len == info.file_size`.
     - If `ZIP_DEFLATED`: inflate with `zlib.decompress(comp, -15)`, compute CRC-32, assert `actual_crc == info.CRC` and `len == info.file_size`.
     - Compute 4 KB alignment padding for the new local file header (for non-empty files; optionally all entries):
       ```python
       base_hdr_len = 30 + len(name_bytes)
       pad_len = (align - ((cur_off + base_hdr_len) % align)) % align if align > 1 else 0
       ```
     - Write standard 32-bit Local File Header (`version=20`, `flag_bits = info.flag_bits & 0x0800`, `method=0`, `crc`, `size`, `size`, `len(name)`, `pad_len`) + `name_bytes` + `b"\x00" * pad_len` + payload.
     - Record Central Directory tuple `(flag_bits, dos_t, dos_d, crc, size, name_bytes, iattr, eattr, lh_pos)`.
     - Assert running offset `< 0xFFFFFFFF` (ZIP32 limit; expected final size `700,729,892 B ≈ 668.27 MiB`).
   - Write standard 32-bit Central Directory (zero extra fields in CD, `~1,116,538 B`) + 22-byte EOCD (`0x06054B50`).
   - Atomically rename `.tmp` → `main.9.com.hippiegame.nevergone.obb`.

3. **Copy & Verify Native Libraries + Directory Skeleton**:
   - Copy `libcocos2dcpp.so` → `<dst>/libcocos2dcpp.so` (atomic `.tmp` + verify size & SHA-256).
   - Copy `libffmpeg.so` → `<dst>/libffmpeg.so` (atomic `.tmp` + verify size & SHA-256).
   - Assert neither `libRMS.so` nor `classes2.dex` exists in `<dst>/`.
   - Create runtime directories: `<dst>/save/`, `<dst>/shader_cache/`, `<dst>/proc/`.
   - If `--font <ttf>` is supplied (or auto-detected at `assets_vita/font.ttf` in repo): copy to `<dst>/font.ttf` and verify TrueType/OpenType magic (`\x00\x01\x00\x00` or `OTTO`).
   - If `--extract-video` is supplied: also write `assets/enemy/enemy_video/enemy10_01.mp4` (`3,243,990 B`) to `<dst>/video/enemy10_01.mp4` (useful if M3 video player opens a standalone file).

4. **Post-Write Self-Verification (`--verify-only` runs this directly)**:
   - Verify `<dst>/libcocos2dcpp.so` and `<dst>/libffmpeg.so` exact sizes & SHA-256s.
   - Open `<dst>/main.9.com.hippiegame.nevergone.obb` with `zipfile.ZipFile`:
     - Assert `len(infolist()) == 8644`.
     - Assert **100%** of entries have `compress_type == ZIP_STORED (0)`.
     - Assert **100%** of file payloads start on a `4096`-byte boundary (`data_off % 4096 == 0`).
     - Assert key sentinel assets exist and match expected encrypted magic + size:
       - `assets/assets/Script/Game/StartLua.lua` (`7,407 B`, CRC-32 `0x60e1c5f9`)
       - `assets/gamescene/gs_res_image_file/maintown_scene_res.png` (`5,268,172 B`, CRC-32 `0xa5b418d2`, raw magic `8850514b100e2110`)
       - `assets/shader/water.fsh` (`1,489 B`, CRC-32 `0x98d025d8`)
       - `assets/sound/Ship_of_Luna_End.mp3` (`4,231,870 B`, CRC-32 `0x56442fd9`)
       - `assets/enemy/enemy_video/enemy10_01.mp4` (`3,243,990 B`, CRC-32 `0xb85bb635`)
     - Run full CRC-32 verification (`zf.testzip() is None` or chunked CRC scan) and print elapsed time + output summary.
   - Write `<dst>/manifest.json` recording source hashes, output sizes, alignment, entry count (`8,644`), and timestamp.

### 5.4 Expected Deployed Layout (`ux0:data/nevergone/`)

```text
ux0:data/nevergone/
├── libcocos2dcpp.so                     (9,684,428 B, SHA-256 94b1ef6a...)
├── libffmpeg.so                         (14,712,492 B, SHA-256 f5e8392d...)
├── main.9.com.hippiegame.nevergone.obb  (700,729,892 B, 100% STORED, 4KB-aligned, 8,644 entries)
├── font.ttf                             (bundled free TTF for Cocos2dxBitmap / stb_truetype)
├── manifest.json                        (prepare_data.py provenance & verification record)
├── save/                                (mapped from /data/data/com.hippiegame.nevergone/files/ & Cocos2dxLocalStorage)
├── shader_cache/                        (vitaGL SceShaccCg compiled shader disk cache)
└── proc/                                (synthetic /proc/cpuinfo, /proc/meminfo, /dev/urandom)
```

Total disk footprint on PS Vita memory card / SD2Vita: **`~693 MiB`** (`668.3 MiB` OBB + `23.3 MiB` `.so`s + `~1–2 MiB` font/cache), saving `~650 MiB` compared to Android's unpack-on-first-boot layout.

---

## 6. M0 Assets & RAM Feasibility Verdict

- **Status: GO (Zero Blockers)**.
- **Key strengths**: 100% intact OBB (`0` corrupt entries), 100% APK `assets/` superset inside `obb0` enabling zero-extraction direct-OBB mounting, 100% plain-text Lua 5.2 source (after in-engine `Decode`), `0` textures > `2048×2048`, built-in `RGBA4444` toggling at 38 call sites, and comfortable RAM/CDRAM headroom (`192 MiB` newlib heap + `~41 MiB` OS LPDDR2 headroom + `80 MiB` vitaGL CDRAM / `28 MiB` OS CDRAM headroom).
- **Mandatory action items carried into M1–M3**:
  1. **M1**: Pass `ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb` to `nativeSetApkPath`, return `""` from `getCocos2dxsExternalFilesDir()`, return `"/data/data/com.hippiegame.nevergone/files"` from `getCocos2dxWritablePath()` (remapped to `ux0:data/nevergone/save/`), and return `true` for `getBoolForKey("main.9.com.hippiegame.nevergone.obb")`.
  2. **M1**: Lock `_newlib_heap_size_user = 192 * 1024 * 1024` and `sceUserMainThreadStackSize = 4 * 1024 * 1024` with `__attribute__((used))` + `-Wl,-u,...` and `ATTRIBUTE2=12`.
  3. **M1**: Implement `tools/prepare_data.py` per Section 5 (keeping encrypted payloads untouched!).
  4. **M2**: Bundle a free TTF font at `ux0:data/nevergone/font.ttf` (`0` fonts in OBB) for `Cocos2dxBitmap` (`stb_truetype.h`).
  5. **M3**: Handle non-PCM WAVs (`fmt=85` MP3-in-WAV, `fmt=17` IMA-ADPCM, `JUNK` chunks), single `.wma` (`eatOver.wma`), and `mpeg4` (`mp4v`) `1280×576` video (`enemy10_01.mp4`) without relying on H.264-only `SceAvPlayer` on raw `mp4v`.
