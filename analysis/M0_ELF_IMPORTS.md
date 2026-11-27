# M0 — ELF Structure, Dynamic Imports, SoftFP/AAPCS ABI & `__kuser_*` Audit (`never_gone_vita`)

- **Target APK**: `../Never_gone/never-gone-1.0.9.apk` (Android v1.0.9, `com.hippiegame.nevergone`)
- **Analyzed Binaries** (read-only):
  - `extracted/lib/armeabi-v7a/libcocos2dcpp.so` — **`9,684,428` bytes** | SHA-256: `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e`
  - `extracted/lib/armeabi-v7a/libffmpeg.so` — **`14,712,492` bytes** | SHA-256: `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde`
- **Excluded Binary**: `libRMS.so` (5play mod wrapper) — **NOT touched, NOT loaded**.
- **Reference Compared (read-only)**: `../implosion_vita/src/reimpl/dynlib.c` (396 entries) and `../implosion_vita/src/reimpl/egl_shim.c` (131 GL strings).
- **Toolchain**: `arm-vita-eabi-readelf`, `arm-vita-eabi-objdump`, `arm-vita-eabi-c++filt` (`~/vitasdk/bin`, GCC 15.2.0 / binutils).

---

## Executive Summary

| Metric | `libcocos2dcpp.so` | `libffmpeg.so` | Combined / Port Impact |
|---|---:|---:|---|
| Exact File Size | `9,684,428` B (`9.236 MiB`) | `14,712,492` B (`14.031 MiB`) | `24,396,920` B on disk |
| SHA-256 (verified) | `94b1ef6a...20828eb5e` | `f5e8392d...516eacdde` | Pin both at M1 boot |
| ISA / Float ABI | ARMv7-A, Thumb-2, VFPv3, NEONv1, **softfp (`aapcs`)** | ARMv5TE, Thumb-1, VFPv3-D16, **softfp (`aapcs`)** | Both **softfp** → hardfp VitaSDK needs `pcs("aapcs")` |
| `PT_LOAD` RAM (raw / page-aligned VA span) | `9,853,956` B / `0x968000` (`9.406 MiB`) | `22,402,120` B / `0x155f000` (`21.371 MiB`) | **`0x1ec7000`** (`32,272,384` B = **`30.777 MiB`** LPDDR2) |
| `DT_INIT` / `DT_FINI` | Absent / Absent | Absent / Absent | Only `INIT_ARRAY` / `FINI_ARRAY` used |
| `DT_INIT_ARRAY` / `DT_FINI_ARRAY` | `538` slots (`537` valid + 1 null) / `2` slots (`1` valid) | `1` slot (`0` valid, 1 null) / `2` slots (`1` valid) | Run `libffmpeg.so` init (no-op) before `libcocos2dcpp.so` (537 ctors) |
| Total `SHN_UNDEF` (non-null / incl. index-0 `STN_UNDEF`) | `369` (`370`) | `181` (`182`) | `26` resolved `libffmpeg.so → libcocos2dcpp.so` |
| Platform UND symbols | `343` (`369 - 26`) | `181` (loaded first, standalone) | **`398` merged unique platform UND** (`126` overlap) |
| C++ mangled (`_Z*`) UND symbols | `0` | `0` | `0` (GNU STL statically linked into `libcocos2dcpp.so`) |
| By-value `float`/`double` UND requiring `pcs("aapcs")` | `34` | `46` | **`68` unique platform UND** (`2` libc + `59` libm + `7` GLES2) |
| Runtime `dlopen` / `dlsym` | `3` libs (`libOpenSLES.so`, `libandroid.so`, `libc.so`), `12` symbols | `0` (`libdl.so` unused) | Must shim `libOpenSLES.so` (7 syms) **AND `libandroid.so` (4 AssetManager syms)** |
| Real `__kuser_*` patches needed | **`18`** (`9` × `0xffff0fa0` + `9` × `0xffff0fc0` in `.data`) | **`48`** (`5` × `0xffff0fa0` + `43` × `0xffff0fc0` in `.text`) | **`66` total patches** (`14` barrier + `52` cmpxchg; `0` `0xffff0fe0`) |
| Misaligned / false-positive `__kuser_*` hits | `0` (`1` unaligned `0xffff0ffc` in `.rodata`) | `7` unaligned `0xffff0fe0` (`mod4=3` in `.text`) | **DO NOT PATCH** (all 7 proven ARM opcode boundary coincidences) |

---

## 1. ELF Headers, `PT_LOAD` Segments, Dynamic Section & ARM EABI Attributes

### 1.1 Exact File Sizes, SHA-256 & ELF Headers

| Field | `extracted/lib/armeabi-v7a/libcocos2dcpp.so` | `extracted/lib/armeabi-v7a/libffmpeg.so` |
|---|---|---|
| Exact Size (bytes) | `9,684,428` | `14,712,492` |
| SHA-256 | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde` |
| ELF Class / Data / OS-ABI | `ELF32`, Little-Endian, `UNIX - System V` (ABI 0) | `ELF32`, Little-Endian, `UNIX - System V` (ABI 0) |
| Type / Machine | `ET_DYN` (Shared object), `EM_ARM` | `ET_DYN` (Shared object), `EM_ARM` |
| Entry Point (`e_entry`) | `0x0` | `0x0` |
| ELF Flags (`e_flags`) | `0x05000000` (`Version5 EABI`; **no** `EF_ARM_ABI_FLOAT_HARD`) | `0x05000000` (`Version5 EABI`; **no** `EF_ARM_ABI_FLOAT_HARD`) |
| Program Headers (`e_phnum`) | `8` (at file offset `0x34`) | `7` (at file offset `0x34`) |
| Section Headers (`e_shnum`) | `24` (at file offset `0x93c20c`) | `23` (at file offset `0xe07b14`) |
| Linker / Compiler (`.note.gnu.gold-version`, `.comment`) | GNU `gold 1.11`; GCC 4.4.3 / 4.6 / 4.8 / 4.9 (Android NDK mixed static libs) | GNU `gold 1.10`; GCC 4.6 20120106 (prerelease) |

### 1.2 `PT_LOAD` Segments & Exact RAM Footprint

#### `libcocos2dcpp.so` Program Headers

| Type | File Offset | VirtAddr (`p_vaddr`) | FileSiz (`p_filesz`) | MemSiz (`p_memsz`) | Flags | Align | Sections Mapped |
|---|---:|---:|---:|---:|---|---:|---|
| `PHDR` | `0x000034` | `0x00000034` | `0x000100` | `0x000100` | `R` | `0x4` | — |
| `INTERP` | `0x000134` | `0x00000134` | `0x000013` | `0x000013` | `R` | `0x1` | `.interp` (`/system/bin/linker`) |
| **`LOAD #0`** | **`0x000000`** | **`0x00000000`** | **`0x8d2618`** (`9,250,328` B) | **`0x8d2618`** (`9,250,328` B) | **`R E`** | `0x1000` | `.interp .dynsym .dynstr .hash .rel.dyn .rel.plt .plt .text .ARM.extab .ARM.exidx .rodata` |
| **`LOAD #1`** | **`0x8d32a8`** | **`0x008d42a8`** | **`0x068788`** (`427,912` B) | **`0x0935ec`** (`603,628` B) | **`RW`** | `0x1000` | `.data.rel.ro.local .fini_array .init_array .data.rel.ro .dynamic .got .data .bss` |
| `DYNAMIC` | `0x92db70` | `0x0092eb70` | `0x000118` | `0x000118` | `RW` | `0x4` | `.dynamic` |
| `GNU_STACK` | `0x000000` | `0x00000000` | `0x000000` | `0x000000` | `RW` | `0x0` | Non-executable stack |
| `ARM_EXIDX` | `0x7430dc` | `0x007430dc` | `0x024e98` | `0x024e98` | `R` | `0x4` | `.ARM.exidx` (`18,899` entries) |
| `GNU_RELRO` | `0x8d32a8` | `0x008d42a8` | `0x05dd58` | `0x05dd58` | `RW` | `0x8` | `.data.rel.ro.local` .. `.got` |

> [!IMPORTANT]
> In `libcocos2dcpp.so`, **`LOAD #1` has a `+0x1000` VA-to-file-offset shift** (`p_vaddr = 0x8d42a8` vs `p_offset = 0x8d32a8`). Therefore, `.data` starts at file offset `0x931000` but maps to ELF virtual address **`0x932000`**. All 18 `__kuser_*` slots in `libcocos2dcpp.so` reside in `.data` (`file off 0x931004..0x9316c8` = **`VA 0x932004..0x9326c8`**); in-memory patching via `so_base + vaddr` **MUST** use the ELF VA (`0x932xxx`), never the file offset!

#### `libffmpeg.so` Program Headers

| Type | File Offset | VirtAddr (`p_vaddr`) | FileSiz (`p_filesz`) | MemSiz (`p_memsz`) | Flags | Align | Sections Mapped |
|---|---:|---:|---:|---:|---|---:|---|
| `PHDR` | `0x000034` | `0x00000034` | `0x0000e0` | `0x0000e0` | `R` | `0x4` | — |
| **`LOAD #0`** | **`0x000000`** | **`0x00000000`** | **`0xdac380`** (`14,336,896` B) | **`0xdac380`** (`14,336,896` B) | **`R E`** | `0x1000` | `.dynsym .dynstr .hash .rel.dyn .rel.plt .plt .text .rodata .ARM.extab .ARM.exidx` |
| **`LOAD #1`** | **`0xdacd90`** | **`0x00dadd90`** | **`0x05ac38`** (`371,768` B) | **`0x7b10c8`** (`8,065,224` B) | **`RW`** | `0x1000` | `.data.rel.ro.local .fini_array .data.rel.ro .init_array .dynamic .got .data .bss` |
| `DYNAMIC` | `0xde7284` | `0x00de8284` | `0x0000f0` | `0x0000f0` | `RW` | `0x4` | `.dynamic` |
| `GNU_STACK` | `0x000000` | `0x00000000` | `0x000000` | `0x000000` | `RW` | `0x0` | Non-executable stack |
| `ARM_EXIDX` | `0xdac218` | `0x00dac218` | `0x000168` | `0x000168` | `R` | `0x4` | `.ARM.exidx` (`45` entries) |
| `GNU_RELRO` | `0xdacd90` | `0x00dadd90` | `0x03d270` | `0x03d270` | `RW` | `0x8` | `.data.rel.ro.local` .. `.got` |

#### Total `PT_LOAD` RAM Summary (kubridge RWX Memblocks)

| Binary | `LOAD #0` (`R E`) | `LOAD #1` (`RW`) | Contiguous VA Range | Contiguous Page-Aligned Size |
|---|---:|---:|---|---:|
| `libcocos2dcpp.so` | `0x8d2618` (`8.822 MiB`) | `0x0935ec` (`0.576 MiB`, `.bss` `0x2ae64`) | `0x00000000 .. 0x00967894` | **`0x00968000`** (`9,863,168` B = **`9.406 MiB`**) |
| `libffmpeg.so` | `0xdac380` (`13.673 MiB`) | `0x7b10c8` (`7.692 MiB`, `.bss` `0x756478`) | `0x00000000 .. 0x0155ee58` | **`0x0155f000`** (`22,409,216` B = **`21.371 MiB`**) |
| **Combined Total** | **`22.495 MiB`** | **`8.267 MiB`** | — | **`0x01ec7000`** (`32,272,384` B = **`30.777 MiB`** / `32.27 MB`) |

*(Note: In `libcocos2dcpp.so`, page `0x8d3000..0x8d3fff` is an unallocated 4 KB gap between `LOAD #0` end `0x8d2618` and `LOAD #1` page base `0x8d4000`, which is included in the contiguous `0x968000` allocation; raw sum of all four `p_memsz` values is `32,256,076` B = `30.762 MiB`. Notice `libffmpeg.so`'s `.bss` alone is `0x756478` = `7,693,432` B = `7.337 MiB` — `so_util` MUST zero the full `[p_vaddr + p_filesz, p_vaddr + p_memsz)` range!)*

### 1.3 Dynamic Section (`DT_NEEDED`, `DT_INIT*`, `DT_FINI*`, Relocations)

| Dynamic Tag | `libcocos2dcpp.so` | `libffmpeg.so` |
|---|---|---|
| `DT_SONAME` | `libcocos2dcpp.so` | *(absent)* |
| `DT_NEEDED` | **8 libraries**:<br>1. **`./obj/local/armeabi-v7a/libffmpeg.so`** *(confirmed!)*<br>2. `liblog.so`<br>3. `libz.so`<br>4. `libGLESv2.so`<br>5. `libdl.so`<br>6. `libstdc++.so`<br>7. `libm.so`<br>8. `libc.so` | **4 libraries**:<br>1. `libm.so`<br>2. `libz.so`<br>3. `libc.so`<br>4. `libdl.so` *(no `dl*` imports actually used)* |
| `DT_INIT` / `DT_FINI` | Absent / Absent | Absent / Absent |
| `DT_INIT_ARRAY` / `DT_INIT_ARRAYSZ` | `0x8e2870` / `2152` B (`0x868`) → **`538` slots** (`537` valid Thumb ctors `0x279749..0x28460d` + 1 trailing `0x0` sentinel at `[537]`) | `0xde8280` / `4` B (`0x4`) → **`1` slot** (`0` valid ctors; single `0x0` sentinel at `[0]`) |
| `DT_FINI_ARRAY` / `DT_FINI_ARRAYSZ` | `0x8e2868` / `8` B (`0x8`) → **`2` slots** (`1` valid dtor `0x279738` + 1 trailing `0x0`) | `0xde2214` / `8` B (`0x8`) → **`2` slots** (`1` valid dtor `0x653d4` + 1 trailing `0x0`) |
| `DT_FLAGS` / `DT_FLAGS_1` | `SYMBOLIC BIND_NOW` / `NOW` | `SYMBOLIC BIND_NOW` / `NOW` |
| `DT_REL` (`.rel.dyn`) | `0x1d2868`, `675,384` B (`84,423` relocs):<br>• `R_ARM_RELATIVE`: **`84,392`**<br>• `R_ARM_GLOB_DAT`: **`21`**<br>• `R_ARM_ABS32`: **`10`** | `0x398e4`, `175,416` B (`21,927` relocs):<br>• `R_ARM_RELATIVE`: **`21,912`**<br>• `R_ARM_GLOB_DAT`: **`15`**<br>• `R_ARM_ABS32`: **`0`** |
| `DT_JMPREL` (`.rel.plt`) | `0x2776a0`, `2,872` B → `R_ARM_JUMP_SLOT`: **`359`** | `0x6461c`, `1,384` B → `R_ARM_JUMP_SLOT`: **`173`** |
| `DT_PLTGOT` | `0x931a58` | `0xdead40` |
| `DT_SYMTAB` / Defined Exports | `0x148` (`30,948` defined symbols + `369` non-null UND) | `0x114` (`5,222` defined symbols + `181` non-null UND) |

> [!NOTE]
> **Loader notes for M1 `so_util`**:
> 1. Normalize `DT_NEEDED` basename: `./obj/local/armeabi-v7a/libffmpeg.so` → `libffmpeg.so`, and load/relocate/patch `libffmpeg.so` **before** `libcocos2dcpp.so`.
> 2. Only 4 ARM relocation types occur across both libraries (`R_ARM_RELATIVE`, `R_ARM_GLOB_DAT`, `R_ARM_ABS32`, `R_ARM_JUMP_SLOT`); no `R_ARM_COPY`, `R_ARM_TLS_*`, or `DT_TEXTREL`.
> 3. Skip `0x0` and `0xffffffff` sentinels when iterating `DT_INIT_ARRAY` / `DT_FINI_ARRAY` (both binaries end their arrays with `0x0`).
> 4. Notice `libffmpeg.so` has `12` `R_ARM_GLOB_DAT` relocations for `libm` functions (`acos`, `asin`, `atan`, `cos`, `cosh`, `exp`, `fabs`, `log`, `sin`, `sinh`, `tan`, `tanh` — used as function pointers by FFmpeg's `libavutil/eval.c`), plus `__sF`, `__gnu_Unwind_Find_exidx`, and `__cxa_call_unexpected`. Because `R_ARM_GLOB_DAT` resolves through the same `dynlib` table, wrapping those 12 `libm` functions with `pcs("aapcs")` protects indirect function-pointer calls automatically.

### 1.4 ARM EABI Attributes (`readelf -A`) — SoftFP (`aapcs`) Verification

| Attribute | `libcocos2dcpp.so` | `libffmpeg.so` | Significance for PS Vita (`arm-vita-eabi`) |
|---|---|---|---|
| `Tag_CPU_name` / `Tag_CPU_arch` | `"ARM v7"` / `v7` (`Application`) | `"5TE"` / `v5TE` | Vita Cortex-A9 runs ARMv7-A + ARMv5TE natively. `libffmpeg.so` being compiled for ARMv5TE explains why GCC 4.6 emitted `linux-atomic.c` `__kuser_*` helpers instead of `ldrex`/`strex`/`dmb`. |
| `Tag_ARM_ISA_use` / `Tag_THUMB_ISA_use` | `Yes` / `Thumb-2` | `Yes` / `Thumb-1` | Both fully supported on Cortex-A9. |
| `Tag_FP_arch` / `Tag_Advanced_SIMD_arch` | `VFPv3` / `NEONv1` | `VFPv3-D16` / *(absent)* | Cortex-A9 on PS Vita has VFPv3-D32 + NEONv1 (strict superset of both). |
| `Tag_ABI_HardFP_use` | `Deprecated` | `Deprecated` | Legacy EABI attribute; does **not** select VFP calling convention. |
| **`Tag_ABI_VFP_args`** | **Absent (= `0`, AAPCS base variant)** | **Absent (= `0`, AAPCS base variant)** | **CONFIRMS BOTH BINARIES USE `softfp` (`aapcs`)**: floating-point arguments and return values are passed in core registers (`r0`–`r3`) and stack, **NOT** in `s0`–`s15`/`d0`–`d7`. VitaSDK (`-mfloat-abi=hard`) emits `Tag_ABI_VFP_args: VFP registers` (= 1) and `EF_ARM_ABI_FLOAT_HARD` (`0x400`), so **every** host-to-guest or guest-to-host boundary function with by-value `float`/`double` MUST use `__attribute__((pcs("aapcs")))`! |
| `Tag_ABI_PCS_wchar_t` / `Tag_ABI_enum_size` | `4` / `int` | `4` / `int` | Matches VitaSDK newlib (`sizeof(wchar_t) == 4`, `sizeof(enum) == 4`). |
| `Tag_ABI_align_needed` | `8-byte` | `8-byte` | Standard AAPCS 8-byte stack alignment. |
| `Tag_CPU_unaligned_access` | `v6` | *(absent)* | Supported on Cortex-A9 (`SCTLR.A = 0`). |
| `Tag_DIV_use` | `Not allowed` | `Not allowed` | Neither binary emits `sdiv`/`udiv` (Cortex-A9 lacks hardware integer divide anyway — safe!). |

---

## 2. Complete Inventory of Dynamic UND Imports (`SHN_UNDEF`)

### 2.1 Exact Symbol Count Reconciliation

| Category | Exact Count | Notes |
|---|---:|---|
| `libcocos2dcpp.so` non-null `SHN_UNDEF` imports | **`369`** | (`370` lines in `readelf --dyn-syms` including empty index-0 `STN_UNDEF`) |
| `libffmpeg.so` non-null `SHN_UNDEF` imports | **`181`** | (`182` lines in `readelf --dyn-syms` including empty index-0 `STN_UNDEF`) |
| Resolved from `libffmpeg.so` exports → `libcocos2dcpp.so` UND | **`26`** | All `GLOBAL FUNC` (`av_*`, `avcodec_*`, `avformat_*`, `avio_*`, `avpicture_*`, `swr_free`, `sws_*`) |
| `libcocos2dcpp.so` remaining platform UND (`369 - 26`) | **`343`** | `342` `GLOBAL` + `1` `WEAK` (`__gnu_Unwind_Find_exidx`) |
| `libffmpeg.so` platform UND (loaded first, standalone) | **`181`** | `177` `GLOBAL` + `4` `WEAK` (`__gnu_Unwind_Find_exidx`, `__cxa_begin_cleanup`, `__cxa_call_unexpected`, `__cxa_type_match`) |
| Overlap (platform UND imported by **BOTH** `.so` files) | **`126`** | Shared libc / libm / pthread / POSIX / unwind symbols |
| `libcocos2dcpp.so`-only platform UND (`343 - 126`) | **`217`** | Includes all `85` GLES2, `4` `dlfcn`, `1` `liblog`, wchar/locale, etc. |
| `libffmpeg.so`-only platform UND (`181 - 126`) | **`55`** | Includes all `16` zlib, `18` FFmpeg-specific `libm`, `3` weak `__cxa_*`, etc. |
| **Merged Unique Platform UND (`343 + 181 - 126`)** | **`398`** | **Exact total platform symbols required in M1 `dynlib` + GLES2 shim** |

> [!NOTE]
> **Cross-resolution nuance (20 symbols)**: `20` of `libffmpeg.so`'s `181` UND symbols (`16` zlib functions: `compress`, `compress2`, `deflate`, `deflateBound`, `deflateEnd`, `deflateInit2_`, `deflateInit_`, `deflateReset`, `inflate`, `inflateEnd`, `inflateInit2_`, `inflateInit_`, `inflateReset`, `inflateSync`, `uncompress`, `zlibCompileFlags`; `1` math function: `round`; and `3` weak C++ unwind helpers: `__cxa_begin_cleanup`, `__cxa_call_unexpected`, `__cxa_type_match`) also happen to be statically linked and exported inside `libcocos2dcpp.so` (which is why `libcocos2dcpp.so` itself has `0` zlib UND imports despite listing `libz.so` in `DT_NEEDED`). Because `libffmpeg.so` is loaded **first** as a dependency of `libcocos2dcpp.so` and does **not** depend on `libcocos2dcpp.so`, all `20` MUST be supplied by the Vita platform `dynlib` (giving the exact **`398`** unique platform UND count; ignoring those 20 would drop the naive set-difference to `378` and fail to resolve `libffmpeg.so` at load time!).

### 2.2 The 26 Symbols Resolved from `libffmpeg.so` → `libcocos2dcpp.so`

Both `libcocos2dcpp.so` and `libffmpeg.so` are compiled with `softfp` (`aapcs`), so calls across these 26 symbols stay entirely inside `softfp` guest code and **do not** require `pcs("aapcs")` host trampolines. (None of the 26 take or return `float`/`double` by value regardless.)

| # | Symbol | `libffmpeg.so` Export VA | Size (B) | Subsystem |
|---:|---|---:|---:|---|

| 1 | `av_frame_alloc` | `0x00a9b8f0` | `160` | libavutil |
| 2 | `av_free` | `0x00aa37b0` | `4` | libavutil |
| 3 | `av_free_packet` | `0x002b17ec` | `52` | libavcodec |
| 4 | `av_init_packet` | `0x002b14cc` | `100` | libavcodec |
| 5 | `av_malloc` | `0x00aa36f0` | `80` | libavutil |
| 6 | `av_read_frame` | `0x001d3020` | `1084` | libavformat |
| 7 | `av_register_all` | `0x0006a740` | `6700` | libavformat |
| 8 | `av_strerror` | `0x00a96d7c` | `204` | libavutil |
| 9 | `avcodec_close` | `0x00882f40` | `444` | libavcodec |
| 10 | `avcodec_decode_video2` | `0x0087c1dc` | `2768` | libavcodec |
| 11 | `avcodec_find_decoder` | `0x0087e450` | `128` | libavcodec |
| 12 | `avcodec_flush_buffers` | `0x0087e9cc` | `152` | libavcodec |
| 13 | `avcodec_open2` | `0x00881584` | `4240` | libavcodec |
| 14 | `avformat_alloc_context` | `0x00173f70` | `172` | libavformat |
| 15 | `avformat_close_input` | `0x001d7dc8` | `396` | libavformat |
| 16 | `avformat_find_stream_info` | `0x001d3b58` | `14584` | libavformat |
| 17 | `avformat_network_init` | `0x001d957c` | `48` | libavformat |
| 18 | `avformat_open_input` | `0x001d83f8` | `1532` | libavformat |
| 19 | `avformat_seek_file` | `0x001d38b0` | `680` | libavformat |
| 20 | `avio_alloc_context` | `0x00089528` | `96` | libavformat |
| 21 | `avpicture_alloc` | `0x002b2b78` | `76` | libavcodec |
| 22 | `avpicture_free` | `0x002b2bc4` | `4` | libavcodec |
| 23 | `swr_free` | `0x00adda4c` | `76` | libswresample |
| 24 | `sws_freeContext` | `0x00b354d0` | `268` | libswscale |
| 25 | `sws_getContext` | `0x00b355dc` | `100` | libswscale |
| 26 | `sws_scale` | `0x00b21c94` | `6196` | libswscale |

### 2.3 Complete Inventory of All 398 Platform UND Symbols by Subsystem

Summary by subsystem:

| Subsystem | Count | `pcs("aapcs")` Required | In Implosion `dynlib.c` | In Implosion `egl_shim.c` | Not in Implosion (`dynlib.c`/`egl_shim.c`) |
|---|---:|---:|---:|---:|---:|

| 1. libc / Bionic / stdio / stdlib / string / ctype / time / locale / wchar / signals / process | **149** | 2 | 116 | 0 | 33 |
| 2. pthread / semaphore | **22** | 0 | 22 | 0 | 0 |
| 3. Math (libm) | **59** | 59 | 41 | 0 | 18 |
| 4. OpenGL ES 2.0 (libGLESv2.so) | **85** | 7 | 0 | 42 | 43 |
| 5. zlib (libz.so) | **16** | 0 | 3 | 0 | 13 |
| 6. POSIX Sockets / Network / File Descriptor I/O / Filesystem / mmap | **56** | 0 | 53 | 0 | 3 |
| 7. dlfcn (libdl.so) | **4** | 0 | 4 | 0 | 0 |
| 8. C++ Runtime / Unwind / ABI | **6** | 0 | 6 | 0 | 0 |
| 9. Android Logging (liblog.so) | **1** | 0 | 1 | 0 | 0 |
| **TOTAL** | **398** | **68** | **246** | **42** | **110** (`43` GLES2 via `vglGetProcAddress` + **`67` non-GL Never Gone-specific**) |

#### 1. libc / Bionic / stdio / stdlib / string / ctype / time / locale / wchar / signals / process (149 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `__assert2` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 2 | `__errno` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 3 | `__sF` | BOTH | `OBJECT` / `GLOBAL` | No | `dynlib.c` | Data object (`R_ARM_GLOB_DAT`) |
| 4 | `__stack_chk_fail` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 5 | `__stack_chk_guard` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | `dynlib.c` | Data object (`R_ARM_GLOB_DAT`) |
| 6 | `_ctype_` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | `dynlib.c` | Bionic pointer global (`const short *` / `const char *` double-indirection via GOT; indexed at `[c + 1]`) |
| 7 | `_tolower_tab_` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | **MISSING** (Never Gone) | Bionic pointer global (`const short *` / `const char *` double-indirection via GOT; indexed at `[c + 1]`) |
| 8 | `_toupper_tab_` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | **MISSING** (Never Gone) | Bionic pointer global (`const short *` / `const char *` double-indirection via GOT; indexed at `[c + 1]`) |
| 9 | `abort` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 10 | `alarm` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 11 | `arc4random` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 12 | `atoi` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 13 | `atol` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 14 | `basename` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 15 | `bsd_signal` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 16 | `bsearch` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 17 | `btowc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 18 | `bzero` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 19 | `calloc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 20 | `clock` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 21 | `clock_gettime` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 22 | `difftime` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double difftime(time_t time1, time_t time0)` |
| 23 | `execl` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 24 | `exit` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 25 | `fclose` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 26 | `fdopen` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 27 | `fflush` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 28 | `fgets` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 29 | `fopen` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 30 | `fork` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 31 | `fprintf` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 32 | `fputc` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 33 | `fputs` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 34 | `fread` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 35 | `free` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 36 | `freopen` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 37 | `fscanf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 38 | `fseek` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 39 | `ftell` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 40 | `fwrite` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 41 | `getc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 42 | `getegid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 43 | `getenv` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 44 | `geteuid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 45 | `getgid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 46 | `getopt` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 47 | `getpid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 48 | `getpwuid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 49 | `gettimeofday` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 50 | `getuid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 51 | `getwc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 52 | `gmtime` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 53 | `gmtime_r` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 54 | `iswctype` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 55 | `kill` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 56 | `localtime` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 57 | `localtime_r` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 58 | `longjmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 59 | `lrand48` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 60 | `malloc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 61 | `mbrtowc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 62 | `memalign` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 63 | `memchr` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 64 | `memcmp` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 65 | `memcpy` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 66 | `memmem` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 67 | `memmove` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 68 | `memrchr` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 69 | `memset` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 70 | `mktime` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 71 | `nanosleep` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 72 | `optarg` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | **MISSING** (Never Gone) | Data object (`R_ARM_GLOB_DAT`) |
| 73 | `optind` | `libcocos2dcpp.so` | `OBJECT` / `GLOBAL` | No | **MISSING** (Never Gone) | Data object (`R_ARM_GLOB_DAT`) |
| 74 | `perror` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 75 | `printf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 76 | `putc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 77 | `puts` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 78 | `putwc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 79 | `qsort` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 80 | `raise` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 81 | `realloc` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 82 | `sched_yield` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 83 | `setjmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 84 | `setlocale` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 85 | `setvbuf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 86 | `sigaction` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 87 | `siglongjmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 88 | `sigsetjmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 89 | `snprintf` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 90 | `sprintf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 91 | `srand48` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 92 | `sscanf` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 93 | `strcasecmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 94 | `strcat` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 95 | `strchr` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 96 | `strcmp` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 97 | `strcoll` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 98 | `strcpy` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 99 | `strcspn` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 100 | `strdup` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 101 | `strerror` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 102 | `strerror_r` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 103 | `strftime` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 104 | `strlcpy` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 105 | `strlen` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 106 | `strncasecmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 107 | `strncmp` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 108 | `strncpy` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 109 | `strpbrk` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 110 | `strrchr` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 111 | `strspn` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 112 | `strstr` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 113 | `strtod` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double strtod(const char *nptr, char **endptr)` |
| 114 | `strtok_r` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 115 | `strtol` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 116 | `strtoll` | BOTH | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 117 | `strtoul` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 118 | `strtoull` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 119 | `strtoumax` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 120 | `strxfrm` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 121 | `syscall` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 122 | `sysconf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 123 | `system` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 124 | `time` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 125 | `tmpfile` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 126 | `tmpnam` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 127 | `towlower` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 128 | `towupper` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 129 | `umask` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 130 | `ungetc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 131 | `ungetwc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 132 | `usleep` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 133 | `vfprintf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 134 | `vprintf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 135 | `vsnprintf` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 136 | `vsprintf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |
| 137 | `waitpid` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 138 | `wcrtomb` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 139 | `wcscoll` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 140 | `wcsftime` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 141 | `wcslen` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 142 | `wcsxfrm` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 143 | `wctob` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 144 | `wctype` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 145 | `wmemchr` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 146 | `wmemcmp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 147 | `wmemcpy` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 148 | `wmemmove` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 149 | `wmemset` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |

#### 2. pthread / semaphore (22 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `pthread_cond_broadcast` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 2 | `pthread_cond_destroy` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 3 | `pthread_cond_init` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 4 | `pthread_cond_signal` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 5 | `pthread_cond_wait` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 6 | `pthread_create` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 7 | `pthread_detach` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 8 | `pthread_exit` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 9 | `pthread_getspecific` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 10 | `pthread_join` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 11 | `pthread_key_create` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 12 | `pthread_key_delete` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 13 | `pthread_mutex_destroy` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 14 | `pthread_mutex_init` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 15 | `pthread_mutex_lock` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 16 | `pthread_mutex_unlock` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 17 | `pthread_once` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 18 | `pthread_setspecific` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 19 | `sem_destroy` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 20 | `sem_init` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 21 | `sem_post` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 22 | `sem_wait` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |

#### 3. Math (libm) (59 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `__isfinite` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `int __isfinite(double x)` |
| 2 | `__isfinitef` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `int __isfinitef(float x)` |
| 3 | `__isinf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `int __isinf(double x)` |
| 4 | `__isinff` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `int __isinff(float x)` |
| 5 | `acos` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double acos(double x)` |
| 6 | `acosf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float acosf(float x)` |
| 7 | `asin` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double asin(double x)` |
| 8 | `asinf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float asinf(float x)` |
| 9 | `atan` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double atan(double x)` |
| 10 | `atan2` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double atan2(double y, double x)` |
| 11 | `atan2f` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float atan2f(float y, float x)` |
| 12 | `atanf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float atanf(float x)` |
| 13 | `cbrt` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double cbrt(double x)` |
| 14 | `cbrtf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `float cbrtf(float x)` |
| 15 | `ceil` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double ceil(double x)` |
| 16 | `ceilf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float ceilf(float x)` |
| 17 | `cos` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double cos(double x)` |
| 18 | `cosf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float cosf(float x)` |
| 19 | `cosh` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double cosh(double x)` |
| 20 | `exp` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double exp(double x)` |
| 21 | `exp2` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double exp2(double x)` |
| 22 | `exp2f` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float exp2f(float x)` |
| 23 | `expf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float expf(float x)` |
| 24 | `fabs` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double fabs(double x)` |
| 25 | `floor` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double floor(double x)` |
| 26 | `floorf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float floorf(float x)` |
| 27 | `fmax` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double fmax(double x, double y)` |
| 28 | `fmin` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double fmin(double x, double y)` |
| 29 | `fmod` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double fmod(double x, double y)` |
| 30 | `fmodf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float fmodf(float x, float y)` |
| 31 | `frexp` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double frexp(double x, int *exp)` |
| 32 | `hypot` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double hypot(double x, double y)` |
| 33 | `isnanf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `int isnanf(float x)` |
| 34 | `ldexp` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double ldexp(double x, int exp)` |
| 35 | `ldexpf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float ldexpf(float x, int exp)` |
| 36 | `llrint` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `long long llrint(double x)` |
| 37 | `llrintf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `long long llrintf(float x)` |
| 38 | `log` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double log(double x)` |
| 39 | `log10` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double log10(double x)` |
| 40 | `log10f` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float log10f(float x)` |
| 41 | `logf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float logf(float x)` |
| 42 | `lrint` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `long lrint(double x)` |
| 43 | `lrintf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `long lrintf(float x)` |
| 44 | `modf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double modf(double x, double *iptr)` |
| 45 | `pow` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double pow(double x, double y)` |
| 46 | `powf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float powf(float x, float y)` |
| 47 | `rint` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double rint(double x)` |
| 48 | `round` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double round(double x)`; Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 49 | `roundf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float roundf(float x)` |
| 50 | `sin` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double sin(double x)` |
| 51 | `sinf` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float sinf(float x)` |
| 52 | `sinh` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double sinh(double x)` |
| 53 | `sqrt` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double sqrt(double x)` |
| 54 | `sqrtf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float sqrtf(float x)` |
| 55 | `tan` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double tan(double x)` |
| 56 | `tanf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float tanf(float x)` |
| 57 | `tanh` | BOTH | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `double tanh(double x)` |
| 58 | `trunc` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | **MISSING** (Never Gone) | `double trunc(double x)` |
| 59 | `truncf` | `libffmpeg.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `dynlib.c` | `float truncf(float x)` |

#### 4. OpenGL ES 2.0 (libGLESv2.so) (85 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `glActiveTexture` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 2 | `glAttachShader` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 3 | `glBindAttribLocation` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 4 | `glBindBuffer` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 5 | `glBindFramebuffer` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 6 | `glBindRenderbuffer` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 7 | `glBindTexture` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 8 | `glBlendEquation` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 9 | `glBlendFunc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 10 | `glBufferData` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 11 | `glBufferSubData` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 12 | `glCheckFramebufferStatus` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 13 | `glClear` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 14 | `glClearColor` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)` |
| 15 | `glClearDepthf` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glClearDepthf(GLclampf depth)` |
| 16 | `glClearStencil` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 17 | `glCompileShader` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 18 | `glCompressedTexImage2D` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 19 | `glCreateProgram` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 20 | `glCreateShader` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 21 | `glDeleteBuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 22 | `glDeleteFramebuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 23 | `glDeleteProgram` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 24 | `glDeleteRenderbuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 25 | `glDeleteShader` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 26 | `glDeleteTextures` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 27 | `glDepthFunc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 28 | `glDepthMask` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 29 | `glDisable` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 30 | `glDisableVertexAttribArray` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 31 | `glDrawArrays` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 32 | `glDrawElements` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 33 | `glEnable` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 34 | `glEnableVertexAttribArray` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 35 | `glFramebufferRenderbuffer` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 36 | `glFramebufferTexture2D` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 37 | `glGenBuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 38 | `glGenFramebuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 39 | `glGenRenderbuffers` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 40 | `glGenTextures` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 41 | `glGenerateMipmap` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 42 | `glGetBooleanv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 43 | `glGetError` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 44 | `glGetFloatv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 45 | `glGetIntegerv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 46 | `glGetProgramInfoLog` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 47 | `glGetProgramiv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 48 | `glGetShaderInfoLog` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 49 | `glGetShaderSource` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 50 | `glGetShaderiv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 51 | `glGetString` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 52 | `glGetUniformLocation` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 53 | `glGetVertexAttribiv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 54 | `glIsEnabled` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 55 | `glLineWidth` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glLineWidth(GLfloat width)` |
| 56 | `glLinkProgram` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 57 | `glPixelStorei` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 58 | `glReadPixels` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 59 | `glRenderbufferStorage` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 60 | `glScissor` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 61 | `glShaderSource` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 62 | `glStencilFunc` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 63 | `glStencilMask` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 64 | `glStencilOp` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 65 | `glTexImage2D` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 66 | `glTexParameteri` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 67 | `glUniform1f` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glUniform1f(GLint location, GLfloat x)` |
| 68 | `glUniform1fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 69 | `glUniform1i` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 70 | `glUniform1iv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 71 | `glUniform2f` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glUniform2f(GLint location, GLfloat x, GLfloat y)` |
| 72 | `glUniform2fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 73 | `glUniform2iv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 74 | `glUniform3f` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glUniform3f(GLint location, GLfloat x, GLfloat y, GLfloat z)` |
| 75 | `glUniform3fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 76 | `glUniform3iv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 77 | `glUniform4f` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | **YES** (`pcs("aapcs")`) | `egl_shim.c` | `void glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w)` |
| 78 | `glUniform4fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 79 | `glUniform4iv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | — |
| 80 | `glUniformMatrix2fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 81 | `glUniformMatrix3fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 82 | `glUniformMatrix4fv` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `vglGetProcAddress` | Pointer-only `GLfloat*` (passed in `r`-regs; no `pcs("aapcs")` needed) |
| 83 | `glUseProgram` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 84 | `glVertexAttribPointer` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |
| 85 | `glViewport` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `egl_shim.c` | — |

#### 5. zlib (libz.so) (16 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `compress` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 2 | `compress2` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 3 | `deflate` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 4 | `deflateBound` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 5 | `deflateEnd` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 6 | `deflateInit2_` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 7 | `deflateInit_` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 8 | `deflateReset` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 9 | `inflate` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 10 | `inflateEnd` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 11 | `inflateInit2_` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 12 | `inflateInit_` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 13 | `inflateReset` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 14 | `inflateSync` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 15 | `uncompress` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |
| 16 | `zlibCompileFlags` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so` |

#### 6. POSIX Sockets / Network / File Descriptor I/O / Filesystem / mmap (56 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `accept` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 2 | `access` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 3 | `bind` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 4 | `chmod` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 5 | `close` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 6 | `closedir` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 7 | `connect` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 8 | `dup2` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 9 | `fcntl` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 10 | `freeaddrinfo` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 11 | `fstat` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 12 | `gai_strerror` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 13 | `getaddrinfo` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 14 | `gethostbyname` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 15 | `gethostname` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 16 | `getnameinfo` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 17 | `getpeername` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 18 | `getsockname` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 19 | `getsockopt` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 20 | `if_nametoindex` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 21 | `inet_addr` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 22 | `inet_aton` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 23 | `inet_ntoa` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 24 | `inet_ntop` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 25 | `inet_pton` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 26 | `ioctl` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 27 | `isatty` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 28 | `listen` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 29 | `lseek` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 30 | `lseek64` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 31 | `lstat` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 32 | `mkdir` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 33 | `mkstemp` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 34 | `mmap` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 35 | `munmap` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 36 | `open` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 37 | `opendir` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 38 | `poll` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 39 | `read` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 40 | `readdir` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 41 | `recv` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 42 | `recvfrom` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 43 | `remove` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 44 | `rename` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 45 | `rmdir` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 46 | `select` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 47 | `send` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 48 | `sendto` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 49 | `setsockopt` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 50 | `shutdown` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 51 | `socket` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 52 | `socketpair` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | **MISSING** (Never Gone) | — |
| 53 | `stat` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 54 | `unlink` | `libffmpeg.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 55 | `write` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 56 | `writev` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |

#### 7. dlfcn (libdl.so) (4 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `dlclose` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 2 | `dlerror` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 3 | `dlopen` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 4 | `dlsym` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |

#### 8. C++ Runtime / Unwind / ABI (6 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `__cxa_atexit` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 2 | `__cxa_begin_cleanup` | `libffmpeg.so` | `NOTYPE` / `WEAK` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so`; WEAK in `libffmpeg.so` |
| 3 | `__cxa_call_unexpected` | `libffmpeg.so` | `NOTYPE` / `WEAK` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so`; WEAK in `libffmpeg.so` |
| 4 | `__cxa_finalize` | BOTH | `FUNC` / `GLOBAL` | No | `dynlib.c` | — |
| 5 | `__cxa_type_match` | `libffmpeg.so` | `NOTYPE` / `WEAK` | No | `dynlib.c` | Also statically exported by `libcocos2dcpp.so`; must still resolve in `dynlib` for `libffmpeg.so`; WEAK in `libffmpeg.so` |
| 6 | `__gnu_Unwind_Find_exidx` | BOTH | `FUNC` / `WEAK` | No | `dynlib.c` | WEAK; `R_ARM_GLOB_DAT` in both `.so` |

#### 9. Android Logging (liblog.so) (1 symbols)

| # | Symbol | Imported By | Type / Bind | `pcs("aapcs")`? | Implosion Coverage | Signature / Port Notes |
|---:|---|---|---|---|---|---|
| 1 | `__android_log_print` | `libcocos2dcpp.so` | `FUNC` / `GLOBAL` | No | `dynlib.c` | Variadic / `va_list` (base AAPCS even under hardfp; rewrite `%zu` -> `%lu` for newlib) |

### 2.4 `dlopen` / `dlsym` Runtime Dynamic Lookup Audit (`libOpenSLES.so`, `libandroid.so`, `libc.so`)

Binary disassembly of **all** PLT callsites to `dlopen@plt` (`0x278ef4`, 3 sites), `dlsym@plt` (`0x278ee8`, 7 sites), `dlclose@plt` (`0x278f00`, 2 sites), and `dlerror@plt` (`0x278edc`, 9 sites) in `libcocos2dcpp.so` (and confirming `0` `dl*` imports in `libffmpeg.so` despite `DT_NEEDED: libdl.so`) reveals **3 dynamically loaded libraries** and **12 looked-up symbols**:

| # | `dlopen` Library String (`.rodata` VA) | `dlopen` Callsite & Function | `dlsym` Symbol String (`.rodata` VA) | `dlsym` Callsite / Helper | Vita Implementation Notes |
|---:|---|---|---|---|---|
| 1 | `"libOpenSLES.so"` (`0x78d603`) | `0x54b4b4` in `SimpleAudioEngineOpenSL::initEngine()` (`0x54b4a0`) | `"slCreateEngine"` (`0x78d5a9`) | `0x54abe0` → `_Z10getFuncPtrPKc` (`0x54a7f4`) | Returns function pointer `SLresult (*)(SLObjectItf*, SLuint32, const SLEngineOption*, SLuint32, const SLInterfaceID*, const SLboolean*)`. |
| 2 | `"libOpenSLES.so"` | *(same handle, stored in `s_pOpenSLESHandle` @ `0x9422d4`)* | `"SL_IID_ENGINE"` (`0x78d5b8`) | `0x54ac0a` → `_Z14getInterfaceIDPKc` (`0x54a7b4`) | **MUST return `&SL_IID_ENGINE`** (pointer to `SLInterfaceID`) — `_Z14getInterfaceIDPKc` dereferences `ldr r0, [r4, #0]` at `0x54a7e4`! |
| 3 | `"libOpenSLES.so"` | *(same)* | `"SL_IID_ENVIRONMENTALREVERB"` (`0x78d5c6`) | `0x54ac1c` → `_Z14getInterfaceIDPKc` | Used in `OpenSLEngine::createEngine()` to create OutputMix (`CreateOutputMix` with 1 optional interface). |
| 4 | `"libOpenSLES.so"` | *(same)* | `"SL_IID_SEEK"` (`0x78d53f`) | `0x54aa04`, `0x54aa92` in `_Z25createAudioPlayerBySourceP11AudioPlayer` (`0x54a9dc`) | Used when creating AudioPlayer and querying `SLSeekItf` (`GetInterface`). |
| 5 | `"libOpenSLES.so"` | *(same)* | `"SL_IID_MUTESOLO"` (`0x78d54b`) | `0x54aa10` in `_Z25createAudioPlayerBySourceP11AudioPlayer` | Requested in `CreateAudioPlayer` interface list (3 interfaces: SEEK, MUTESOLO, VOLUME). |
| 6 | `"libOpenSLES.so"` | *(same)* | `"SL_IID_VOLUME"` (`0x78d55b`) | `0x54aa18`, `0x54aa7c` in `_Z25createAudioPlayerBySourceP11AudioPlayer` | Used when creating AudioPlayer and querying `SLVolumeItf`. |
| 7 | `"libOpenSLES.so"` | *(same)* | `"SL_IID_PLAY"` (`0x78d569`) | `0x54aa64` in `_Z25createAudioPlayerBySourceP11AudioPlayer` | Used to query `SLPlayItf` on realized AudioPlayer. |
| 8 | **`"libandroid.so"`** (`0x78d59b`) | **`0x54abb2`** in `OpenSLEngine::createEngine(void*)` (`0x54ab9c`) | **`"AAssetManager_fromJava"`** (`0x78d4ee`) | `0x54a924` in `_Z17getFileDescriptorPKcRlS1_` (`0x54a834`) | **CRITICAL FINDING**: `OpenSLEngine` also `dlopen`s `libandroid.so`! Calls `Cocos2dxHelper.getAssetManager()` via JNI, then calls these 4 `dlsym` pointers **without NULL checks**. |
| 9 | `"libandroid.so"` | *(same)* | **`"AAssetManager_open"`** (`0x78d505`) | `0x54a938` in `_Z17getFileDescriptorPKcRlS1_` | Opens audio asset path from OBB/APK (`mode = 0`, `AASSET_MODE_UNKNOWN`). |
| 10 | `"libandroid.so"` | *(same)* | **`"AAsset_openFileDescriptor"`** (`0x78d518`) | `0x54a950` in `_Z17getFileDescriptorPKcRlS1_` | Returns `(fd, start, length)` for `SLDataLocator_AndroidFD`! |
| 11 | `"libandroid.so"` | *(same)* | **`"AAsset_close"`** (`0x78d532`) | `0x54a966` in `_Z17getFileDescriptorPKcRlS1_` | Closes temporary `AAsset*` handle. |
| 12 | `"libc.so"` (`0x78f29d`) | `0x635bc6` in `cpu-features` helper (`0x635bb8`, after `VP8DspInitNEON`) | `"getauxval"` (`0x78f2a5`) | `0x635bd2` (NULL-checked at `0x635bd8`) | Safely handles `NULL` return; returning `NULL` (or stub returning `HWCAP_NEON \| HWCAP_VFPv3`) is safe. |

> [!WARNING]
> **Two critical `dlfcn` pitfalls proved by disassembly**:
> 1. `_Z14getInterfaceIDPKc` (`0x54a7b4`) checks `dlerror()` **before** (`0x54a7b8`) and **after** (`0x54a7cc`) `dlsym`. If `dlerror()` returns non-NULL, it clears `r4 = 0`, logs `"Get interface id: %s from OpenSL failed"`, and then **unconditionally executes `ldr r0, [r4, #0]` (`0x54a7e4`) → NULL dereference crash**! Therefore: (a) `bionic_dlerror()` MUST return `NULL` after any successful `dlopen`/`dlsym`, and (b) all 6 `SL_IID_*` symbols MUST resolve to valid pointers to `SLInterfaceID` objects.
> 2. None of the 12 `dlsym`-resolved functions take or return `float`/`double` by value (OpenSL ES 1.0.1 uses fixed-point `SLmillibel`/`SLuint32`, and `AAsset*`/`getauxval` use pointers/integers), so **0** `dlsym` symbols require `pcs("aapcs")`. (Note: if M3 hooks `SimpleAudioEngineOpenSL::setEffectsVolume(float)` or `getEffectsVolume()` directly in C++, those hooks **will** need `pcs("aapcs")`.)

---

## 3. Mandatory `__attribute__((pcs("aapcs")))` Audit (SoftFP Guest → HardFP VitaSDK)

Because both `libcocos2dcpp.so` and `libffmpeg.so` are compiled with **softfp (`aapcs`)** while VitaSDK compiles host code with **hardfp (`aapcs-vfp`)**, **every single platform UND symbol that passes or returns `float` or `double` by value MUST be wrapped with `__attribute__((pcs("aapcs")))`** — and **MUST be registered BEFORE any `vglGetProcAddress` fallback**!

- **Exact count of platform UND symbols requiring `pcs("aapcs")`**: **`68`** (`2` libc + `59` libm + `7` OpenGL ES 2.0).
- **C++ mangled (`_Z*`) UND symbols**: **`0`**.
- **Pointer-only float GL functions** (`glGetFloatv`, `glUniform1fv`, `glUniform2fv`, `glUniform3fv`, `glUniform4fv`, `glUniformMatrix2fv`, `glUniformMatrix3fv`, `glUniformMatrix4fv`): pass `const GLfloat*` / `GLfloat*` in core register `r1`/`r2`/`r3` under both ABIs — **do not** require `pcs("aapcs")`.
- **Variadic functions** (`printf`, `fprintf`, `sprintf`, `snprintf`, `fscanf`, `sscanf`, `vprintf`, `vfprintf`, `vsprintf`, `vsnprintf`, `__android_log_print`): under ARM AAPCS-VFP (§6.1.2.1), variadic functions always revert to base AAPCS (passing `double` in core register pairs / stack), matching `softfp` callers. (Still wrap `printf`/`snprintf`/`sprintf`/`vsprintf`/`vsnprintf` to rewrite C99 `%zu` → `%lu` for VitaSDK newlib, as in `implosion_vita`.)
- **26 `libffmpeg.so` exports**: called guest-to-guest (`softfp` → `softfp`), so no ABI boundary is crossed.

### Complete Checklist of All 68 Mandatory `pcs("aapcs")` Platform UND Symbols

| # | Symbol | Group | Imported By | Exact C Signature | In Implosion `dynlib.c` / `egl_shim.c`? |
|---:|---|---|---|---|---|

| 1 | `difftime` | libc | `libcocos2dcpp.so` | `double difftime(time_t time1, time_t time0)` | `dynlib.c` (`sfp_`) |
| 2 | `strtod` | libc | BOTH | `double strtod(const char *nptr, char **endptr)` | `dynlib.c` (`sfp_`) |
| 3 | `__isfinite` | libm | `libffmpeg.so` | `int __isfinite(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 4 | `__isfinitef` | libm | `libffmpeg.so` | `int __isfinitef(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 5 | `__isinf` | libm | `libffmpeg.so` | `int __isinf(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 6 | `__isinff` | libm | `libffmpeg.so` | `int __isinff(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 7 | `acos` | libm | BOTH | `double acos(double x)` | `dynlib.c` (`sfp_`) |
| 8 | `acosf` | libm | `libcocos2dcpp.so` | `float acosf(float x)` | `dynlib.c` (`sfp_`) |
| 9 | `asin` | libm | BOTH | `double asin(double x)` | `dynlib.c` (`sfp_`) |
| 10 | `asinf` | libm | `libcocos2dcpp.so` | `float asinf(float x)` | `dynlib.c` (`sfp_`) |
| 11 | `atan` | libm | BOTH | `double atan(double x)` | `dynlib.c` (`sfp_`) |
| 12 | `atan2` | libm | BOTH | `double atan2(double y, double x)` | `dynlib.c` (`sfp_`) |
| 13 | `atan2f` | libm | BOTH | `float atan2f(float y, float x)` | `dynlib.c` (`sfp_`) |
| 14 | `atanf` | libm | BOTH | `float atanf(float x)` | `dynlib.c` (`sfp_`) |
| 15 | `cbrt` | libm | `libffmpeg.so` | `double cbrt(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 16 | `cbrtf` | libm | `libffmpeg.so` | `float cbrtf(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 17 | `ceil` | libm | BOTH | `double ceil(double x)` | `dynlib.c` (`sfp_`) |
| 18 | `ceilf` | libm | BOTH | `float ceilf(float x)` | `dynlib.c` (`sfp_`) |
| 19 | `cos` | libm | BOTH | `double cos(double x)` | `dynlib.c` (`sfp_`) |
| 20 | `cosf` | libm | BOTH | `float cosf(float x)` | `dynlib.c` (`sfp_`) |
| 21 | `cosh` | libm | BOTH | `double cosh(double x)` | `dynlib.c` (`sfp_`) |
| 22 | `exp` | libm | BOTH | `double exp(double x)` | `dynlib.c` (`sfp_`) |
| 23 | `exp2` | libm | `libffmpeg.so` | `double exp2(double x)` | `dynlib.c` (`sfp_`) |
| 24 | `exp2f` | libm | `libffmpeg.so` | `float exp2f(float x)` | `dynlib.c` (`sfp_`) |
| 25 | `expf` | libm | BOTH | `float expf(float x)` | `dynlib.c` (`sfp_`) |
| 26 | `fabs` | libm | `libffmpeg.so` | `double fabs(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 27 | `floor` | libm | BOTH | `double floor(double x)` | `dynlib.c` (`sfp_`) |
| 28 | `floorf` | libm | `libcocos2dcpp.so` | `float floorf(float x)` | `dynlib.c` (`sfp_`) |
| 29 | `fmax` | libm | `libcocos2dcpp.so` | `double fmax(double x, double y)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 30 | `fmin` | libm | `libcocos2dcpp.so` | `double fmin(double x, double y)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 31 | `fmod` | libm | BOTH | `double fmod(double x, double y)` | `dynlib.c` (`sfp_`) |
| 32 | `fmodf` | libm | `libcocos2dcpp.so` | `float fmodf(float x, float y)` | `dynlib.c` (`sfp_`) |
| 33 | `frexp` | libm | BOTH | `double frexp(double x, int *exp)` | `dynlib.c` (`sfp_`) |
| 34 | `hypot` | libm | `libffmpeg.so` | `double hypot(double x, double y)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 35 | `isnanf` | libm | `libcocos2dcpp.so` | `int isnanf(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 36 | `ldexp` | libm | BOTH | `double ldexp(double x, int exp)` | `dynlib.c` (`sfp_`) |
| 37 | `ldexpf` | libm | `libffmpeg.so` | `float ldexpf(float x, int exp)` | `dynlib.c` (`sfp_`) |
| 38 | `llrint` | libm | `libffmpeg.so` | `long long llrint(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 39 | `llrintf` | libm | `libffmpeg.so` | `long long llrintf(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 40 | `log` | libm | BOTH | `double log(double x)` | `dynlib.c` (`sfp_`) |
| 41 | `log10` | libm | BOTH | `double log10(double x)` | `dynlib.c` (`sfp_`) |
| 42 | `log10f` | libm | `libffmpeg.so` | `float log10f(float x)` | `dynlib.c` (`sfp_`) |
| 43 | `logf` | libm | BOTH | `float logf(float x)` | `dynlib.c` (`sfp_`) |
| 44 | `lrint` | libm | `libffmpeg.so` | `long lrint(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 45 | `lrintf` | libm | `libffmpeg.so` | `long lrintf(float x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 46 | `modf` | libm | `libcocos2dcpp.so` | `double modf(double x, double *iptr)` | `dynlib.c` (`sfp_`) |
| 47 | `pow` | libm | BOTH | `double pow(double x, double y)` | `dynlib.c` (`sfp_`) |
| 48 | `powf` | libm | BOTH | `float powf(float x, float y)` | `dynlib.c` (`sfp_`) |
| 49 | `rint` | libm | `libffmpeg.so` | `double rint(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 50 | `round` | libm | `libffmpeg.so` | `double round(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 51 | `roundf` | libm | `libffmpeg.so` | `float roundf(float x)` | `dynlib.c` (`sfp_`) |
| 52 | `sin` | libm | BOTH | `double sin(double x)` | `dynlib.c` (`sfp_`) |
| 53 | `sinf` | libm | BOTH | `float sinf(float x)` | `dynlib.c` (`sfp_`) |
| 54 | `sinh` | libm | BOTH | `double sinh(double x)` | `dynlib.c` (`sfp_`) |
| 55 | `sqrt` | libm | `libcocos2dcpp.so` | `double sqrt(double x)` | `dynlib.c` (`sfp_`) |
| 56 | `sqrtf` | libm | `libcocos2dcpp.so` | `float sqrtf(float x)` | `dynlib.c` (`sfp_`) |
| 57 | `tan` | libm | BOTH | `double tan(double x)` | `dynlib.c` (`sfp_`) |
| 58 | `tanf` | libm | `libcocos2dcpp.so` | `float tanf(float x)` | `dynlib.c` (`sfp_`) |
| 59 | `tanh` | libm | BOTH | `double tanh(double x)` | `dynlib.c` (`sfp_`) |
| 60 | `trunc` | libm | `libffmpeg.so` | `double trunc(double x)` | **MISSING — ADD `pcs("aapcs")` WRAPPER** |
| 61 | `truncf` | libm | `libffmpeg.so` | `float truncf(float x)` | `dynlib.c` (`sfp_`) |
| 62 | `glClearColor` | GLES2 | `libcocos2dcpp.so` | `void glClearColor(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha)` | `egl_shim.c` |
| 63 | `glClearDepthf` | GLES2 | `libcocos2dcpp.so` | `void glClearDepthf(GLclampf depth)` | `egl_shim.c` |
| 64 | `glLineWidth` | GLES2 | `libcocos2dcpp.so` | `void glLineWidth(GLfloat width)` | `egl_shim.c` |
| 65 | `glUniform1f` | GLES2 | `libcocos2dcpp.so` | `void glUniform1f(GLint location, GLfloat x)` | `egl_shim.c` |
| 66 | `glUniform2f` | GLES2 | `libcocos2dcpp.so` | `void glUniform2f(GLint location, GLfloat x, GLfloat y)` | `egl_shim.c` |
| 67 | `glUniform3f` | GLES2 | `libcocos2dcpp.so` | `void glUniform3f(GLint location, GLfloat x, GLfloat y, GLfloat z)` | `egl_shim.c` |
| 68 | `glUniform4f` | GLES2 | `libcocos2dcpp.so` | `void glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w)` | `egl_shim.c` |

> [!CAUTION]
> **18 of the 68 `pcs("aapcs")` symbols are MISSING from `../implosion_vita/src/reimpl/dynlib.c`** (all 18 are `libm`: `__isfinite`, `__isfinitef`, `__isinf`, `__isinff`, `cbrt`, `cbrtf`, `fabs`, `fmax`, `fmin`, `hypot`, `isnanf`, `llrint`, `llrintf`, `lrint`, `lrintf`, `rint`, `round`, `trunc`). Every single one **MUST** have a `static __attribute__((pcs("aapcs")))` trampoline in Never Gone's `dynlib.c`. The 7 GLES2 by-value float functions (`glClearColor`, `glClearDepthf`, `glLineWidth`, `glUniform1f`, `glUniform2f`, `glUniform3f`, `glUniform4f`) are wrapped in Implosion's `egl_shim.c` and MUST also carry `__attribute__((pcs("aapcs")))` in Never Gone's `egl_shim.c` **before** any `vglGetProcAddress` fallback!


---

## 4. Comparison vs `../implosion_vita/src/reimpl/dynlib.c` (Never Gone-Specific Symbols)

Comparing all **398** merged platform UND symbols against `../implosion_vita/src/reimpl/dynlib.c` (`396` entries) and `../implosion_vita/src/reimpl/egl_shim.c` (`131` GL wrappers):

- **Covered directly in `implosion_vita/src/reimpl/dynlib.c`**: **`246`** symbols.
- **Covered in `implosion_vita/src/reimpl/egl_shim.c`**: **`42`** GLES2 symbols.
- **GLES2 symbols resolved via `vglGetProcAddress` in Implosion** (not wrapped in `egl_shim.c`): **`43`** symbols (`glAttachShader`, `glBindRenderbuffer`, `glBlendEquation`, `glCheckFramebufferStatus`, `glClear`, `glClearStencil`, `glCreateProgram`, `glDeleteFramebuffers`, `glDeleteRenderbuffers`, `glDeleteShader`, `glDepthFunc`, `glGenBuffers`, `glGenFramebuffers`, `glGenRenderbuffers`, `glGenTextures`, `glGenerateMipmap`, `glGetBooleanv`, `glGetError`, `glGetFloatv`, `glGetProgramInfoLog`, `glGetShaderInfoLog`, `glGetShaderSource`, `glGetShaderiv`, `glGetUniformLocation`, `glGetVertexAttribiv`, `glIsEnabled`, `glReadPixels`, `glRenderbufferStorage`, `glStencilFunc`, `glStencilMask`, `glStencilOp`, `glUniform1fv`, `glUniform1i`, `glUniform1iv`, `glUniform2fv`, `glUniform2iv`, `glUniform3fv`, `glUniform3iv`, `glUniform4fv`, `glUniform4iv`, `glUniformMatrix2fv`, `glUniformMatrix3fv`, `glUniformMatrix4fv`). None of these 43 take/return `float` by value, though M2 should verify `vitaGL` exports all 43 (especially `glGetShaderSource`, `glGetVertexAttribiv`, `glUniformMatrix2fv`, `glUniformMatrix3fv`, `glStencilFunc`/`Mask`/`Op`).
- **Non-GL Never Gone-specific symbols NOT in `implosion_vita/src/reimpl/dynlib.c`**: **`67`** symbols:

| Category | Count | Never Gone-Specific Symbols (Not in Implosion `dynlib.c`) | M1 Action |
|---|---:|---|---|
| **Math (`libm`, ALL need `pcs("aapcs")`)** | **18** | `__isfinite`, `__isfinitef`, `__isinf`, `__isinff`, `cbrt`, `cbrtf`, `fabs`, `fmax`, `fmin`, `hypot`, `isnanf`, `llrint`, `llrintf`, `lrint`, `lrintf`, `rint`, `round`, `trunc` | Add `SFP` (`pcs("aapcs")`) trampolines wrapping VitaSDK `<math.h>` (`__isfinite`/`__isinf`/`isnanf` → `isfinite`/`isinf`/`isnan`). |
| **zlib (`libz.so`, required by `libffmpeg.so`)** | **13** | `compress`, `compress2`, `deflate`, `deflateBound`, `deflateEnd`, `deflateInit2_`, `deflateInit_`, `deflateReset`, `inflateInit_`, `inflateReset`, `inflateSync`, `uncompress`, `zlibCompileFlags` | Link VitaSDK `-lz` and register directly in `dynlib.c` (Implosion only registered `inflate`, `inflateEnd`, `inflateInit2_`). |
| **Bionic ctype tables (CRITICAL data globals)** | **2** | `_tolower_tab_`, `_toupper_tab_` | **Must be `const short *` pointer variables** pointing to 257-entry `int16_t` tables (`table[0] = EOF`, `table[c + 1] = lower/upper(c)`), matching double-indirection verified in `CCBReader::toLowerCase` @ `0x49e656..0x49e65e`! |
| **libc assert / stdio / wchar** | **9** | `__assert2`, `freopen`, `getwc`, `putc`, `putwc`, `tmpfile`, `tmpnam`, `ungetc`, `ungetwc` | Log & abort/return for `__assert2`; bind newlib `putc`/`ungetc`/`getwc`/`putwc`/`ungetwc`; route `freopen`/`tmpfile`/`tmpnam` through `bionic_io` (`ux0:data/nevergone/cache/`). |
| **libc string / stdlib / time (reentrant)** | **13** | `arc4random`, `basename`, `bzero`, `gmtime_r`, `localtime_r`, `memrchr`, `srand48`, `strcspn`, `strerror_r`, `strspn`, `strtok_r`, `strtoll`, `strtoumax` | Bind VitaSDK newlib (`gmtime_r`, `localtime_r`, `strcspn`, `strspn`, `strtok_r`, `strtoll`, `strtoumax`, `bzero`→`memset(p,0,n)`); provide small helpers for `arc4random` (`sceKernelGetRandomNumber`), `basename`, `memrchr`, `srand48`→`srand`, `strerror_r`. |
| **POSIX process / uid / getopt / misc** | **9** | `alarm`, `getegid`, `geteuid`, `getgid`, `getopt`, `optarg`, `optind`, `system`, `umask` | Safe stubs (`ret0` for `alarm`/`getegid`/`geteuid`/`getgid`/`umask`, `retm1_enosys` for `system`, newlib `getopt`/`optarg`/`optind`). |
| **POSIX sockets / temp file** | **3** | `if_nametoindex`, `mkstemp`, `socketpair` | Offline stubs (`ret0` for `if_nametoindex`, `retm1_enet` for `socketpair`, `bionic_mkstemp` in `cache/` or `retm1_enosys`). |


---

## 5. Exact Byte-Level Audit of Linux ARM `__kuser_*` High-Vector Helpers

Linux ARM user-space helpers live at fixed high-vector addresses (`0xffff0fa0` = `__kuser_memory_barrier`, `0xffff0fc0` = `__kuser_cmpxchg`, `0xffff0fe0` = `__kuser_get_tls`, `0xffff0f60` = `__kuser_cmpxchg64`, `0xffff0ffc` = `__kuser_helper_version`). On PlayStation Vita (LV2/SceKernel, not Linux), `0xffff0fxx` is unmapped kernel space — any `blx` to these addresses causes an immediate **Prefetch Abort** on real hardware (and `[invalid_access]` on Vita3K).

### 5.1 Exhaustive Byte-Scan Summary (ALL Offsets, Aligned & Unaligned)

| Target Pattern (Little-Endian) | `libcocos2dcpp.so` Aligned | `libcocos2dcpp.so` Unaligned | `libffmpeg.so` Aligned | `libffmpeg.so` Unaligned | Verdict |
|---|---:|---:|---:|---:|---|
| `0xffff0fa0` (`a0 0f ff ff`, `__kuser_memory_barrier`) | **`9`** (`.data`) | `0` | **`5`** (`.text`) | `0` | **PATCH ALL 14** (`9` + `5`) |
| `0xffff0fc0` (`c0 0f ff ff`, `__kuser_cmpxchg`) | **`9`** (`.data`) | `0` | **`43`** (`.text`) | `0` | **PATCH ALL 52** (`9` + `43`) |
| `0xffff0fe0` (`e0 0f ff ff`, `__kuser_get_tls`) | `0` | `0` | `0` | **`7`** (`.text`, `mod4=3`) | **0 PATCHES** (all 7 proven false positives) |
| `0xffff0f60` (`60 0f ff ff`, `__kuser_cmpxchg64`) *(bonus)* | `0` | `0` | `0` | `0` | Clean |
| `0xffff0ffc` (`fc 0f ff ff`, `__kuser_helper_version`) *(bonus)* | `0` | `1` (`.rodata` `0x7cbde2`, `mod4=2`) | `0` | `0` | Clean (misaligned `.rodata` table bytes `ff ff fb 0f fc 0f ff ff`) |
| Direct `movw`/`movt` constructing `0xffff0f{60,a0,c0,e0,fc}` | `0` | — | `0` | — | Confirmed via instruction scan (`0` Thumb-2 `movw #0x0fa0/c0/e0` in `.text`; all 11 ARM `movt #0xffff` in `libcocos2dcpp.so` pair with `0xff80`/`0xfbc6` in `TIFFYCbCrToRGBInit` / libwebp) |

---

### 5.2 `libcocos2dcpp.so` — All 18 Hits (`9` × `0xffff0fa0` + `9` × `0xffff0fc0`, ALL in `.data`)

**Root cause**: Statically linked Google Protobuf 2.x (`google/protobuf/stubs/atomicops_internals_arm_gcc.h`) defines function pointers `pLinuxKernelMemoryBarrier = (LinuxKernelMemoryBarrierFunc)0xffff0fa0` and `pLinuxKernelCmpxchg = (LinuxKernelCmpxchgFunc)0xffff0fc0` in writable `.data`. Pair #1 (`VA 0x932004 / 0x932008`) is exported as weak `.dynsym` globals and actively invoked via `.got`; Pairs #2–#9 (`VA 0x932680..0x9326c8`) are 8 non-exported per-translation-unit static copies emitted in `.data`. None of the 18 addresses carry `.rel.dyn` relocations.

#### Disassembly Proof of Active Runtime Invocation (`libcocos2dcpp.so`)

1. **`google::protobuf::internal::MemoryBarrier()`** (`0x4f3f04`, Thumb-2) — calls `0xffff0fa0` through GOT `0x92ecdc → VA 0x932004` (one of **8** GOT references to `0x92ecdc`, alongside `PVEDATA::BaseData::CopyFrom`, `GoogleOnceInit`, `Message::ByteSize`, `SourceCodeInfo::IsInitialized`, `ResponseHeader::IsInitialized`, `GeneratedExtensionFinder::Find`, `DescriptorPool::ErrorCollector::~ErrorCollector`):
```arm
004f3f04 <_ZN6google8protobuf8internal13MemoryBarrierEv>:
  4f3f04: b508      push  {r3, lr}
  4f3f06: 4b03      ldr   r3, [pc, #12]   @ (4f3f14) -> 0x0043add0
  4f3f08: 447b      add   r3, pc          @ 0x4f3f08 + 4 + 0x43add0 = 0x0092ecdc (GOT -> 0x932004)
  4f3f0a: 681b      ldr   r3, [r3, #0]    @ r3 = &pLinuxKernelMemoryBarrier (0x932004)
  4f3f0c: 681b      ldr   r3, [r3, #0]    @ r3 = *pLinuxKernelMemoryBarrier = 0xffff0fa0
  4f3f0e: 4798      blx   r3              @ CALLS __kuser_memory_barrier!
  4f3f10: bd08      pop   {r3, pc}
```

2. **`google::protobuf::GoogleOnceInitImpl(int*, Closure*)`** (`0x4f3f18`, Thumb-2) — calls `0xffff0fc0` through GOT `0x930830 → VA 0x932008`:
```arm
004f3f18 <_ZN6google8protobuf18GoogleOnceInitImplEPiPNS0_7ClosureE>:
  ...
  4f3f28: 4d0f      ldr   r5, [pc, #60]   @ (4f3f68) -> 0x0043c900
  4f3f2c: 447d      add   r5, pc          @ 0x4f3f2c + 4 + 0x43c900 = 0x00930830 (GOT -> 0x932008)
  4f3f2e: 682d      ldr   r5, [r5, #0]    @ r5 = &pLinuxKernelCmpxchg (0x932008)
  4f3f30: 682b      ldr   r3, [r5, #0]    @ r3 = *pLinuxKernelCmpxchg = 0xffff0fc0
  4f3f32: 2000      movs  r0, #0          @ oldval = 0
  4f3f34: 2101      movs  r1, #1          @ newval = 1
  4f3f36: 4622      mov   r2, r4          @ ptr = once_state
  4f3f38: 4798      blx   r3              @ CALLS __kuser_cmpxchg!
  4f3f3a: b158      cbz   r0, 4f3f54      @ 0 == success
```

#### Complete Table of All 18 Hits in `libcocos2dcpp.so` (ALL Require Patching)

| Patch ID | File Offset | ELF VA (`off + 0x1000`) | Section | 4B Aligned | Target | 16-Byte Hex Preimage (`[off-4 .. off+11]`) | Symbol / Context & Verdict |
|---|---:|---:|---|---|---|---|---|

| `P001` | `0x00931004` | **`0x00932004`** | `.data` | Yes | `0xffff0fa0` | `00 00 00 00 a0 0f ff ff c0 0f ff ff 1e 00 00 00` | **PATCH** — `_ZN6google8protobuf8internal25pLinuxKernelMemoryBarrierE` (exported WEAK global; referenced via GOT `0x92ecdc` by 8 sites incl. `MemoryBarrier()` @ `0x4f3f04`) |
| `P002` | `0x00931008` | **`0x00932008`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff 1e 00 00 00 00 00 00 00` | **PATCH** — `_ZN6google8protobuf8internal19pLinuxKernelCmpxchgE` (exported WEAK global; referenced via GOT `0x930830` by `GoogleOnceInitImpl()` @ `0x4f3f28`) |
| `P003` | `0x00931680` | **`0x00932680`** | `.data` | Yes | `0xffff0fa0` | `00 00 00 00 a0 0f ff ff c0 0f ff ff 64 00 00 00` | **PATCH** — Static Protobuf TU copy #2 (`pLinuxKernelMemoryBarrier`, adjacent to `CodedInputStream::default_recursion_limit_` @ `0x932688`) |
| `P004` | `0x00931684` | **`0x00932684`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff 64 00 00 00 a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #2 (`pLinuxKernelCmpxchg`) |
| `P005` | `0x0093168c` | **`0x0093268c`** | `.data` | Yes | `0xffff0fa0` | `64 00 00 00 a0 0f ff ff c0 0f ff ff 79 19 4d 00` | **PATCH** — Static Protobuf TU copy #3 (`pLinuxKernelMemoryBarrier`, between `0x932688` and `log_handler_` @ `0x932694`) |
| `P006` | `0x00931690` | **`0x00932690`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff 79 19 4d 00 a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #3 (`pLinuxKernelCmpxchg`) |
| `P007` | `0x00931698` | **`0x00932698`** | `.data` | Yes | `0xffff0fa0` | `79 19 4d 00 a0 0f ff ff c0 0f ff ff a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #4 (`pLinuxKernelMemoryBarrier`, after `log_handler_` @ `0x932694`) |
| `P008` | `0x0093169c` | **`0x0093269c`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff a0 0f ff ff c0 0f ff ff` | **PATCH** — Static Protobuf TU copy #4 (`pLinuxKernelCmpxchg`) |
| `P009` | `0x009316a0` | **`0x009326a0`** | `.data` | Yes | `0xffff0fa0` | `c0 0f ff ff a0 0f ff ff c0 0f ff ff a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #5 (`pLinuxKernelMemoryBarrier`) |
| `P010` | `0x009316a4` | **`0x009326a4`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff a0 0f ff ff c0 0f ff ff` | **PATCH** — Static Protobuf TU copy #5 (`pLinuxKernelCmpxchg`) |
| `P011` | `0x009316a8` | **`0x009326a8`** | `.data` | Yes | `0xffff0fa0` | `c0 0f ff ff a0 0f ff ff c0 0f ff ff a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #6 (`pLinuxKernelMemoryBarrier`) |
| `P012` | `0x009316ac` | **`0x009326ac`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff a0 0f ff ff c0 0f ff ff` | **PATCH** — Static Protobuf TU copy #6 (`pLinuxKernelCmpxchg`) |
| `P013` | `0x009316b0` | **`0x009326b0`** | `.data` | Yes | `0xffff0fa0` | `c0 0f ff ff a0 0f ff ff c0 0f ff ff a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #7 (`pLinuxKernelMemoryBarrier`) |
| `P014` | `0x009316b4` | **`0x009326b4`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff a0 0f ff ff c0 0f ff ff` | **PATCH** — Static Protobuf TU copy #7 (`pLinuxKernelCmpxchg`) |
| `P015` | `0x009316b8` | **`0x009326b8`** | `.data` | Yes | `0xffff0fa0` | `c0 0f ff ff a0 0f ff ff c0 0f ff ff 01 00 00 00` | **PATCH** — Static Protobuf TU copy #8 (`pLinuxKernelMemoryBarrier`, before `sngConnMgrGenID` counter @ `0x9326c0`) |
| `P016` | `0x009316bc` | **`0x009326bc`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff 01 00 00 00 a0 0f ff ff` | **PATCH** — Static Protobuf TU copy #8 (`pLinuxKernelCmpxchg`) |
| `P017` | `0x009316c4` | **`0x009326c4`** | `.data` | Yes | `0xffff0fa0` | `01 00 00 00 a0 0f ff ff c0 0f ff ff 54 99 78 00` | **PATCH** — Static Protobuf TU copy #9 (`pLinuxKernelMemoryBarrier`, before `&amp;` ptr @ `0x9326cc`) |
| `P018` | `0x009316c8` | **`0x009326c8`** | `.data` | Yes | `0xffff0fc0` | `a0 0f ff ff c0 0f ff ff 54 99 78 00 05 00 00 00` | **PATCH** — Static Protobuf TU copy #9 (`pLinuxKernelCmpxchg`) |

---

### 5.3 `libffmpeg.so` — All 48 Real Aligned Hits (`5` × `0xffff0fa0` + `43` × `0xffff0fc0`, ALL in `.text`)

**Root cause**: `libffmpeg.so` was compiled for **ARMv5TE** with GCC 4.6 (`gold 1.10`), statically linking `libgcc/config/arm/linux-atomic.c`. Every atomic helper (`__sync_*`) in `0x00b48d94 .. 0x00b49cac` (`.text`, `PT_LOAD[0]`, where **`file_offset == ELF_VA`**) loads `0xffff0fc0` or `0xffff0fa0` from its own 4-byte-aligned ARM literal pool via `ldr rN, [pc, #imm]` and branches via `blx rN`. **48/48 hits have verified PC-relative `ldr` + `blx` references.**

#### Representative Disassembly Excerpts (`libffmpeg.so`)

1. **`__sync_fetch_and_add_4`** (`0xb48d94`, ARM — representative of the 43 `__kuser_cmpxchg` helpers):
```arm
00b48d94: e92d40f8  push {r3, r4, r5, r6, r7, lr}
00b48d98: e59f6028  ldr  r6, [pc, #40]    @ 0xb48dc8 -> 0xffff0fc0 (__kuser_cmpxchg)
00b48d9c: e1a05000  mov  r5, r0           @ ptr
00b48da0: e1a07001  mov  r7, r1           @ val
00b48da4: e5954000  ldr  r4, [r5]         @ oldval
00b48da8: e1a00004  mov  r0, r4
00b48dac: e0841007  add  r1, r4, r7       @ newval = oldval + val
00b48db0: e1a02005  mov  r2, r5           @ ptr
00b48db4: e12fff36  blx  r6               @ CALLS __kuser_cmpxchg!
00b48db8: e3500000  cmp  r0, #0           @ 0 == success
00b48dbc: 1afffff8  bne  0xb48da4
00b48dc0: e1a00004  mov  r0, r4
00b48dc4: e8bd80f8  pop  {r3, r4, r5, r6, r7, pc}
00b48dc8: ffff0fc0  .word 0xffff0fc0      @ PATCH P019
```

2. **`__sync_synchronize`** (`0xb49b24`) and **`__sync_lock_release_{8,4,2,1}`** (`0xb49c28..0xb49ca8`, ARM — the 5 `__kuser_memory_barrier` helpers):
```arm
00b49b24: e92d4008  push {r3, lr}
00b49b28: e59f3004  ldr  r3, [pc, #4]     @ 0xb49b34 -> 0xffff0fa0 (__kuser_memory_barrier)
00b49b2c: e12fff33  blx  r3               @ CALLS __kuser_memory_barrier!
00b49b30: e8bd8008  pop  {r3, pc}
00b49b34: ffff0fa0  .word 0xffff0fa0      @ PATCH P059

00b49c4c: e92d4010  push {r4, lr}         @ __sync_lock_release_4
00b49c50: e59f3010  ldr  r3, [pc, #16]    @ 0xb49c68 -> 0xffff0fa0
00b49c54: e1a04000  mov  r4, r0
00b49c58: e12fff33  blx  r3               @ CALLS __kuser_memory_barrier!
00b49c5c: e3a03000  mov  r3, #0
00b49c60: e5843000  str  r3, [r4]
00b49c64: e8bd8010  pop  {r4, pc}
00b49c68: ffff0fa0  .word 0xffff0fa0      @ PATCH P064
```

#### Complete Table of All 48 Aligned Hits in `libffmpeg.so` (ALL Require Patching)

| Patch ID | File Off / ELF VA | Section | Aligned | Target | 16-Byte Hex Preimage (`[off-4 .. off+11]`) | Enclosing `linux-atomic.c` Helper (Start VA) | Referencing `ldr` & `blx` |
|---|---:|---|---|---|---|---|---|

| `P019` | `0x00b48dc8` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_fetch_and_add_4` (`0xb48d94`) | `0xb48d98: ldr	r6, [pc, #40]` → `0xb48db4: blx	r6` |
| `P020` | `0x00b48e00` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_fetch_and_sub_4` (`0xb48dcc`) | `0xb48dd0: ldr	r6, [pc, #40]` → `0xb48dec: blx	r6` |
| `P021` | `0x00b48e38` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_fetch_and_or_4` (`0xb48e04`) | `0xb48e08: ldr	r6, [pc, #40]` → `0xb48e24: blx	r6` |
| `P022` | `0x00b48e70` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_fetch_and_and_4` (`0xb48e3c`) | `0xb48e40: ldr	r6, [pc, #40]` → `0xb48e5c: blx	r6` |
| `P023` | `0x00b48ea8` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 2c 60 9f e5` | `__sync_fetch_and_xor_4` (`0xb48e74`) | `0xb48e78: ldr	r6, [pc, #40]` → `0xb48e94: blx	r6` |
| `P024` | `0x00b48ee4` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_nand_4` (`0xb48eac`) | `0xb48eb0: ldr	r6, [pc, #44]` → `0xb48ed0: blx	r6` |
| `P025` | `0x00b48f48` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_add_2` (`0xb48ee8`) | `0xb48efc: ldr	r9, [pc, #68]` → `0xb48f2c: blx	r9` |
| `P026` | `0x00b48fac` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_sub_2` (`0xb48f4c`) | `0xb48f60: ldr	r9, [pc, #68]` → `0xb48f90: blx	r9` |
| `P027` | `0x00b49010` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_or_2` (`0xb48fb0`) | `0xb48fc4: ldr	r9, [pc, #68]` → `0xb48ff4: blx	r9` |
| `P028` | `0x00b49074` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_and_2` (`0xb49014`) | `0xb49028: ldr	r9, [pc, #68]` → `0xb49058: blx	r9` |
| `P029` | `0x00b490d8` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_xor_2` (`0xb49078`) | `0xb4908c: ldr	r9, [pc, #68]` → `0xb490bc: blx	r9` |
| `P030` | `0x00b49140` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_nand_2` (`0xb490dc`) | `0xb490f0: ldr	r9, [pc, #72]` → `0xb49124: blx	r9` |
| `P031` | `0x00b4919c` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_add_1` (`0xb49144`) | `0xb49158: ldr	r9, [pc, #60]` → `0xb49188: blx	r9` |
| `P032` | `0x00b491f8` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_sub_1` (`0xb491a0`) | `0xb491b4: ldr	r9, [pc, #60]` → `0xb491e4: blx	r9` |
| `P033` | `0x00b49254` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_or_1` (`0xb491fc`) | `0xb49210: ldr	r9, [pc, #60]` → `0xb49240: blx	r9` |
| `P034` | `0x00b492b0` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_and_1` (`0xb49258`) | `0xb4926c: ldr	r9, [pc, #60]` → `0xb4929c: blx	r9` |
| `P035` | `0x00b4930c` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 50 00 e2` | `__sync_fetch_and_xor_1` (`0xb492b4`) | `0xb492c8: ldr	r9, [pc, #60]` → `0xb492f8: blx	r9` |
| `P036` | `0x00b4936c` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_fetch_and_nand_1` (`0xb49310`) | `0xb49324: ldr	r9, [pc, #64]` → `0xb49358: blx	r9` |
| `P037` | `0x00b493a4` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_add_and_fetch_4` (`0xb49370`) | `0xb49374: ldr	r6, [pc, #40]` → `0xb49390: blx	r6` |
| `P038` | `0x00b493dc` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_sub_and_fetch_4` (`0xb493a8`) | `0xb493ac: ldr	r6, [pc, #40]` → `0xb493c8: blx	r6` |
| `P039` | `0x00b49414` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_or_and_fetch_4` (`0xb493e0`) | `0xb493e4: ldr	r6, [pc, #40]` → `0xb49400: blx	r6` |
| `P040` | `0x00b4944c` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_and_and_fetch_4` (`0xb49418`) | `0xb4941c: ldr	r6, [pc, #40]` → `0xb49438: blx	r6` |
| `P041` | `0x00b49484` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f8 40 2d e9 2c 60 9f e5` | `__sync_xor_and_fetch_4` (`0xb49450`) | `0xb49454: ldr	r6, [pc, #40]` → `0xb49470: blx	r6` |
| `P042` | `0x00b494c0` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_nand_and_fetch_4` (`0xb49488`) | `0xb4948c: ldr	r6, [pc, #44]` → `0xb494ac: blx	r6` |
| `P043` | `0x00b4952c` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_add_and_fetch_2` (`0xb494c4`) | `0xb494d8: ldr	r9, [pc, #76]` → `0xb49508: blx	r9` |
| `P044` | `0x00b49598` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_sub_and_fetch_2` (`0xb49530`) | `0xb49544: ldr	r9, [pc, #76]` → `0xb49574: blx	r9` |
| `P045` | `0x00b49604` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_or_and_fetch_2` (`0xb4959c`) | `0xb495b0: ldr	r9, [pc, #76]` → `0xb495e0: blx	r9` |
| `P046` | `0x00b49670` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_and_and_fetch_2` (`0xb49608`) | `0xb4961c: ldr	r9, [pc, #76]` → `0xb4964c: blx	r9` |
| `P047` | `0x00b496dc` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_xor_and_fetch_2` (`0xb49674`) | `0xb49688: ldr	r9, [pc, #76]` → `0xb496b8: blx	r9` |
| `P048` | `0x00b4974c` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_nand_and_fetch_2` (`0xb496e0`) | `0xb496f4: ldr	r9, [pc, #80]` → `0xb49728: blx	r9` |
| `P049` | `0x00b497b0` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_add_and_fetch_1` (`0xb49750`) | `0xb49764: ldr	r9, [pc, #68]` → `0xb49794: blx	r9` |
| `P050` | `0x00b49814` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_sub_and_fetch_1` (`0xb497b4`) | `0xb497c8: ldr	r9, [pc, #68]` → `0xb497f8: blx	r9` |
| `P051` | `0x00b49878` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_or_and_fetch_1` (`0xb49818`) | `0xb4982c: ldr	r9, [pc, #68]` → `0xb4985c: blx	r9` |
| `P052` | `0x00b498dc` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_and_and_fetch_1` (`0xb4987c`) | `0xb49890: ldr	r9, [pc, #68]` → `0xb498c0: blx	r9` |
| `P053` | `0x00b49940` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_xor_and_fetch_1` (`0xb498e0`) | `0xb498f4: ldr	r9, [pc, #68]` → `0xb49924: blx	r9` |
| `P054` | `0x00b499a8` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff f0 41 2d e9 34 70 9f e5` | `__sync_nand_and_fetch_1` (`0xb49944`) | `0xb49958: ldr	r9, [pc, #72]` → `0xb4998c: blx	r9` |
| `P055` | `0x00b499ec` | `.text` | Yes | `0xffff0fc0` | `f0 81 bd e8 c0 0f ff ff f0 47 2d e9 03 60 00 e2` | `__sync_val_compare_and_swap_4` (`0xb499ac`) | `0xb499b0: ldr	r7, [pc, #52]` → `0xb499d8: blx	r7` |
| `P056` | `0x00b49a58` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 60 00 e2` | `__sync_val_compare_and_swap_2` (`0xb499f0`) | `0xb49a04: ldr	r9, [pc, #76]` → `0xb49a40: blx	r9` |
| `P057` | `0x00b49abc` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff 08 40 2d e9 00 30 a0 e1` | `__sync_val_compare_and_swap_1` (`0xb49a5c`) | `0xb49a70: ldr	r9, [pc, #68]` → `0xb49aa8: blx	r9` |
| `P058` | `0x00b49ae8` | `.text` | Yes | `0xffff0fc0` | `08 80 bd e8 c0 0f ff ff 10 40 2d e9 01 40 a0 e1` | `__sync_bool_compare_and_swap_4` (`0xb49ac0`) | `0xb49ad4: ldr	r3, [pc, #12]` → `0xb49ad8: blx	r3` |
| `P059` | `0x00b49b34` | `.text` | Yes | `0xffff0fa0` | `08 80 bd e8 a0 0f ff ff f8 40 2d e9 28 60 9f e5` | `__sync_synchronize` (`0xb49b24`) | `0xb49b28: ldr	r3, [pc, #4]` → `0xb49b2c: blx	r3` |
| `P060` | `0x00b49b6c` | `.text` | Yes | `0xffff0fc0` | `f8 80 bd e8 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_lock_test_and_set_4` (`0xb49b38`) | `0xb49b3c: ldr	r6, [pc, #40]` → `0xb49b58: blx	r6` |
| `P061` | `0x00b49bcc` | `.text` | Yes | `0xffff0fc0` | `ff ff 00 00 c0 0f ff ff f0 47 2d e9 03 40 00 e2` | `__sync_lock_test_and_set_2` (`0xb49b70`) | `0xb49b84: ldr	r9, [pc, #64]` → `0xb49ba8: blx	r9` |
| `P062` | `0x00b49c24` | `.text` | Yes | `0xffff0fc0` | `f0 87 bd e8 c0 0f ff ff 10 40 2d e9 14 30 9f e5` | `__sync_lock_test_and_set_1` (`0xb49bd0`) | `0xb49be4: ldr	r9, [pc, #56]` → `0xb49c08: blx	r9` |
| `P063` | `0x00b49c48` | `.text` | Yes | `0xffff0fa0` | `10 80 bd e8 a0 0f ff ff 10 40 2d e9 10 30 9f e5` | `__sync_lock_release_8` (`0xb49c28`) | `0xb49c2c: ldr	r3, [pc, #20]` → `0xb49c34: blx	r3` |
| `P064` | `0x00b49c68` | `.text` | Yes | `0xffff0fa0` | `10 80 bd e8 a0 0f ff ff 10 40 2d e9 10 30 9f e5` | `__sync_lock_release_4` (`0xb49c4c`) | `0xb49c50: ldr	r3, [pc, #16]` → `0xb49c58: blx	r3` |
| `P065` | `0x00b49c88` | `.text` | Yes | `0xffff0fa0` | `10 80 bd e8 a0 0f ff ff 10 40 2d e9 10 30 9f e5` | `__sync_lock_release_2` (`0xb49c6c`) | `0xb49c70: ldr	r3, [pc, #16]` → `0xb49c78: blx	r3` |
| `P066` | `0x00b49ca8` | `.text` | Yes | `0xffff0fa0` | `10 80 bd e8 a0 0f ff ff 00 30 90 e5 01 01 13 e3` | `__sync_lock_release_1` (`0xb49c8c`) | `0xb49c90: ldr	r3, [pc, #16]` → `0xb49c98: blx	r3` |

---

### 5.4 `libffmpeg.so` — All 7 Unaligned `0xffff0fe0` (`__kuser_get_tls`) Hits (ALL PROVEN FALSE POSITIVES)

Every single occurrence of `e0 0f ff ff` in `libffmpeg.so` sits at **`offset % 4 == 3`** inside `.text` (ARM-mode 4-byte instructions). In **all 7 cases**, byte `0xe0` is the most-significant byte (condition `AL` + opcode nibble `0`) of an aligned ARM ALU instruction (`add`/`sub`/`rsb`), immediately followed by bytes `0f ff ff` of an aligned ARM backward branch (`b` = `0xeaffff0f` or `bne` = `0x1affff0f`). **NONE are literal pool constants; DO NOT PATCH ANY OF THESE 7!**

| # | File Off / ELF VA | Section | Aligned (`mod4`) | 16-Byte Hex Preimage (`[off-4 .. off+11]`) | Enclosing Symbol | Disassembly Proof (Misaligned Opcode Boundary) | Verdict |
|---:|---:|---|---|---|---|---|---|

| 1 | `0x000a139b` | `.text` | **No (`mod4=3`)** | `e0 03 30 8f e0 0f ff ff ea 00 20 a0 e3 04 00 a0` | `av_dump_format+0x403` | 0xa1398: `e08f3003 add r3, pc, r3` + 0xa139c: `eaffff0f b 0xa0fe0` | **DO NOT PATCH** (false positive) |
| 2 | `0x001066a3` | `.text` | **No (`mod4=3`)** | `e5 04 40 8f e0 0f ff ff ea 88 70 8d e2 c0 00 97` | `ff_mms_asf_header_parser+0x4dbf` | 0x1066a0: `e08f4004 add r4, pc, r4` + 0x1066a4: `eaffff0f b 0x1062e8` | **DO NOT PATCH** (false positive) |
| 3 | `0x006394df` | `.text` | **No (`mod4=3`)** | `e1 01 c0 62 e0 0f ff ff ea 08 30 94 e5 0c 10 94` | `ff_jpeg2000_init_tier1_luts+0x4b7f` | 0x6394dc: `e062c001 rsb ip, r2, r1` + 0x6394e0: `eaffff0f b 0x639124` | **DO NOT PATCH** (false positive) |
| 4 | `0x0064189f` | `.text` | **No (`mod4=3`)** | `85 31 17 8c e0 0f ff ff ea 08 10 94 e5 01 00 5c` | `ff_jpegls_reset_coding_parameters+0xfe7` | 0x64189c: `e08c1731 add r1, ip, r1, lsr r7` + 0x6418a0: `eaffff0f b 0x6414e4` | **DO NOT PATCH** (false positive) |
| 5 | `0x007447f3` | `.text` | **No (`mod4=3`)** | `e0 a2 20 4c e0 0f ff ff ea 20 30 97 e5 01 20 42` | `ff_opus_parse_extradata+0x4973` | 0x7447f0: `e04c20a2 sub r2, ip, r2, lsr #1` + 0x7447f4: `eaffff0f b 0x744438` | **DO NOT PATCH** (false positive) |
| 6 | `0x00a07507` | `.text` | **No (`mod4=3`)** | `e5 01 30 83 e0 0f ff ff 1a 6e ff ff ea 80 40 87` | `ff_vp9dsp_init_12+0x24457` | 0xa07504: `e0833001 add r3, r3, r1` + 0xa07508: `1affff0f bne 0xa0714c` | **DO NOT PATCH** (false positive) |
| 7 | `0x00b1b957` | `.text` | **No (`mod4=3`)** | `e0 03 30 8f e0 0f ff ff ea 08 30 91 e5 01 00 13` | `ff_sws_init_output_funcs+0x46f` | 0xb1b954: `e08f3003 add r3, pc, r3` + 0xb1b958: `eaffff0f b 0xb1b59c` | **DO NOT PATCH** (false positive) |

---

## 6. Exact M1 Boot Patch Manifest (`kubridge` + `kuKernelFlushCaches`)

### 6.1 Patch Specification Summary

| Module | Patch IDs | Count | Target Region | VA vs File Offset | Preimage Check (Mandatory!) | Replacement Value |
|---|---|---:|---|---|---|---|
| `libcocos2dcpp.so` | `P001`–`P018` | **18** (`9` × `fa0` + `9` × `fc0`) | `.data` (`VA 0x932004..0x9326c8`) | **`VA = file_off + 0x1000`** | Verify `*(uint32_t*)(base + va) == 0xffff0fa0u` or `0xffff0fc0u` before write; abort/error on mismatch! | `(uintptr_t)&vita_kuser_memory_barrier` / `(uintptr_t)&vita_kuser_cmpxchg` |
| `libffmpeg.so` | `P019`–`P066` | **48** (`5` × `fa0` + `43` × `fc0`) | `.text` literal pools (`VA 0xb48dc8..0xb49ca8`) | `VA == file_off` | Verify `*(uint32_t*)(base + va) == 0xffff0fa0u` or `0xffff0fc0u` before write; abort/error on mismatch! | `(uintptr_t)&vita_kuser_memory_barrier` / `(uintptr_t)&vita_kuser_cmpxchg` |
| **TOTAL** | **`P001`–`P066`** | **`66`** (`14` barrier + `52` cmpxchg) | — | — | **100% preimage-verified** | Flush D-cache + I-cache via **`kuKernelFlushCaches()`**! |

### 6.2 Exact Offset Arrays for M1 Loader (`so_util` / `kuser_patch.c`)

```c
// libcocos2dcpp.so (SHA-256 94b1ef6a..., size 9,684,428 B): 9 + 9 = 18 ELF VAs in .data (file_off + 0x1000)
static const uint32_t kCocosKuserBarrierVAs[9] = {
    0x00932004, 0x00932680, 0x0093268c, 0x00932698, 0x009326a0,
    0x009326a8, 0x009326b0, 0x009326b8, 0x009326c4
};
static const uint32_t kCocosKuserCmpxchgVAs[9] = {
    0x00932008, 0x00932684, 0x00932690, 0x0093269c, 0x009326a4,
    0x009326ac, 0x009326b4, 0x009326bc, 0x009326c8
};

// libffmpeg.so (SHA-256 f5e8392d..., size 14,712,492 B): 5 + 43 = 48 ELF VAs in .text (file_off == VA)
static const uint32_t kFfmpegKuserBarrierVAs[5] = {
    0x00b49b34, 0x00b49c48, 0x00b49c68, 0x00b49c88, 0x00b49ca8
};
static const uint32_t kFfmpegKuserCmpxchgVAs[43] = {
    0x00b48dc8, 0x00b48e00, 0x00b48e38, 0x00b48e70, 0x00b48ea8, 0x00b48ee4,
    0x00b48f48, 0x00b48fac, 0x00b49010, 0x00b49074, 0x00b490d8, 0x00b49140,
    0x00b4919c, 0x00b491f8, 0x00b49254, 0x00b492b0, 0x00b4930c, 0x00b4936c,
    0x00b493a4, 0x00b493dc, 0x00b49414, 0x00b4944c, 0x00b49484, 0x00b494c0,
    0x00b4952c, 0x00b49598, 0x00b49604, 0x00b49670, 0x00b496dc, 0x00b4974c,
    0x00b497b0, 0x00b49814, 0x00b49878, 0x00b498dc, 0x00b49940, 0x00b499a8,
    0x00b499ec, 0x00b49a58, 0x00b49abc, 0x00b49ae8, 0x00b49b6c, 0x00b49bcc,
    0x00b49c24
};
```

### 6.3 Required Vita Trampoline Semantics & Cache Flush

1. **`vita_kuser_memory_barrier`** (replaces `0xffff0fa0`):
   - Per Linux ARM `kernel_user_helpers.rst`, `__kuser_memory_barrier` preserves all core registers (`r0`–`r12`). Implement as a naked ARM function (`__attribute__((naked, target("arm")))`) executing `dmb ish; bx lr` so zero caller registers are clobbered regardless of caller assumptions.
2. **`vita_kuser_cmpxchg`** (replaces `0xffff0fc0`):
   - Linux ARM ABI: `r0 = oldval`, `r1 = newval`, `r2 = volatile int32_t *ptr`; returns `r0 = 0` (and `C=1` in CPSR) if `*ptr == oldval` and store succeeded, else `r0 = 1` (and `C=0`); preserves `r1`, `r2`, `r4`–`r11`.
   - Implement in naked ARM assembly using Cortex-A9 `dmb ish` + `ldrex r3, [r2]` / `subs r3, r3, r0` / `strexeq r3, r1, [r2]` + `dmb ish`, returning `0` on success (`r3 == 0`) or `1` on mismatch/failure, with `cmp` setting `C` accurately (or standard `rsbs r0, r3, #0` / `movne r0, #1` + `msr` / `subs`).
3. **Cache Coherency (`kuKernelFlushCaches`)**:
   - Load both `.so` modules into `kubridge` RWX memblocks (`kuKernelAllocMemBlock`), apply all relocations + all 66 `__kuser_*` patches (verifying every 4-byte preimage `0xffff0fa0`/`0xffff0fc0` before writing), then call **`kuKernelFlushCaches(base, size)`** on BOTH modules **before** calling `DT_INIT_ARRAY` constructors or `JNI_OnLoad`. Failing to flush caches causes intermittent Prefetch/Data Aborts on real PS Vita hardware (masked by Vita3K).

