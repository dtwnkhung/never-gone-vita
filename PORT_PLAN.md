# Never Gone (Android v1.0.9, Cocos2d-x + Lua 5.2 + FFmpeg) → PS Vita (`NVGN00001`) — Kế hoạch port

Ngày lập: 2026-11-27.
Thư mục dự án: `never_gone_vita/` (tách biệt hoàn toàn với mọi dự án port khác).
Title ID PS Vita: **`NVGN00001`** | Thư mục dữ liệu: **`ux0:data/nevergone/`**.

---

## 1. Hiện trạng nguồn (`../Never_gone/never-gone-1.0.9.apk`)

Đã kiểm tra trực tiếp tệp `../Never_gone/never-gone-1.0.9.apk` (`653,819,390` bytes, SHA-256 `aa696923a2f1cbdffcaff11e11b292d4055ba13df9950e1ccb5d71c50a03125d`, package `com.hippiegame.nevergone`, version `1.0.9`):

| Thành phần | Kích thước / Số lượng | SHA-256 / Chi tiết kỹ thuật | Ghi chú port |
|---|---:|---|---|
| `lib/armeabi-v7a/libcocos2dcpp.so` | `9,684,428 B` | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e`. ARMv7-A, Thumb-2, VFPv3, NEONv1, **softfp (`aapcs`)**, không pack/mã hóa, còn nguyên `.dynsym` C++. `PT_LOAD`: `0x8d2618` R-X + `0x935ec` RW (`~9.8 MB` RAM) | Engine **Cocos2d-x 2.x** + **Lua 5.2.3** + **OpenSSL 1.0.2g** + **OpenSLEngine** (`dlopen("libOpenSLES.so")`) + `HPVideoSprite`. `DT_NEEDED` chứa chuỗi `./obj/local/armeabi-v7a/libffmpeg.so` |
| `lib/armeabi-v7a/libffmpeg.so` | `14,712,492 B` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde`. ARMv5TE, **softfp (`aapcs`)**. `PT_LOAD`: `0xdac380` R-X + `0x7b10c8` RW (`~21.6 MB` RAM) | Cung cấp 26 hàm `av_*`/`avcodec_*`/`avformat_*`/`sws_*`/`swr_*` cho `libcocos2dcpp.so` |
| `lib/armeabi-v7a/libRMS.so` + `classes2.dex` | `546,268 B` | `c012e078...`, mod wrapper `com.fiveplay.mod.RMS.{Boot,Recovery}` (`e_phentsize=17` corrupted) | **KHÔNG nạp, KHÔNG dùng**: `libcocos2dcpp.so` hoàn toàn độc lập với RMS |
| `assets/obb0` | `624,836,157 B` | `f92a3a28...`. ZIP `8,644` entries (`678,685,026 B` giải nén; **5,106 Deflate + 3,538 Stored**) | Chứa **toàn bộ 100%** 270 file `assets/` của APK + 7,871 file mở rộng (`main.9.com.hippiegame.nevergone.obb`) |
| Tài nguyên bên trong `obb0` | 8,141 files | `3,749 .png` (`500.86 MB`, 0 PVR/ETC1/KTX), `1,111 .actData`, `1,066 .mp3`, `74 .wav`, `970 .plist`, `276 .csv`, `149 .lua`, `38 .hpc`, `16` shader (`.glsl`/`.fsh`/`.vsh`), `1 .mp4` (`enemy10_01.mp4`), **`0 .ttf`/`.fnt`** | `.lua`/`.png`/`.csv`/`.hpc` mã hóa nội bộ và tự giải mã bên trong `libcocos2dcpp.so` lúc nạp; text UI dùng `CCLabelTTF` → `Cocos2dxBitmap` JNI |

### Các điểm đã xác minh sơ bộ trên binary:
1. **Import nền tảng**: `libcocos2dcpp.so` có 370 UND (26 từ `libffmpeg.so`), `libffmpeg.so` có 182 UND → hợp nhất cần **398** platform UND symbol (bionic/libc, pthread/sem, math, OpenGL ES 2.0, zlib, POSIX socket/I/O, `dlopen/dlsym` cho `libOpenSLES.so`). Không phụ thuộc `libEGL.so`/`libandroid.so` trực tiếp từ `.so`!
2. **`__kuser_*` high vector Linux kernel (NGUY HIỂM TRÊN MÁY THẬT)**: Quét binary thấy `libcocos2dcpp.so` có **9 chỗ `0xffff0fa0`** (`__kuser_memory_barrier`) + **9 chỗ `0xffff0fc0`** (`__kuser_cmpxchg`) tại `0x931004..0x9316c8`; `libffmpeg.so` có **5 chỗ `0xffff0fa0`** + **43 chỗ `0xffff0fc0`** tại `0xb48dc8..0xb49ca8` (7 hit `0xffff0fe0` nằm ở offset lẻ không căn 4 byte, cần kiểm tra xác nhận ở M0).
3. **Bề mặt JNI Java**:
   - `org/cocos2dx/lib/Cocos2dxHelper` (`nativeSetApkPath`, `getCocos2dxPackageName`, `getCocos2dxWritablePath`, `getCocos2dxsExternalFilesDir`, `getCocos2dxExternalStorageDirectory`, `getCocos2dxUUID`, `getUDID`, `getCocos2dxPackageVersion`, `getCurrentLanguage`, `getAssetManager`, `deletePath`, `showDialog`, `showEditTextDialog`, `terminateProcess`, `preloadBackgroundMusic`/`playBackgroundMusic`/`stopBackgroundMusic`/`pauseBackgroundMusic`/`resumeBackgroundMusic`/`rewindBackgroundMusic`/`isBackgroundMusicPlaying`/`getBackgroundMusicVolume`/`setBackgroundMusicVolume`, `playEffect`/`preloadEffect`/`unloadEffect`…, `getBoolForKey`/`setBoolForKey`/`getIntegerForKey`/`setIntegerForKey`/`getFloatForKey`/`setFloatForKey`/`getDoubleForKey`/`setDoubleForKey`/`getStringForKey`/`setStringForKey`, `enableAccelerometer`/`disableAccelerometer`/`setAccelerometerInterval`).
   - `org/cocos2dx/lib/Cocos2dxBitmap` (`createTextBitmap`, `getFontSizeAccordingHeight`, `getStringWithEllipsis` → gọi lại `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC`). **Bắt buộc hiện thực rasterizer chữ (vd `stb_truetype` + font TTF tự do), nếu stub rỗng sẽ mất toàn bộ chữ `CCLabelTTF`!**
   - `org/cocos2dx/lib/Cocos2dxLocalStorage` (`init`, `destory`, `setItem`, `getItem`, `removeItem` → lưu KV local tại `ux0:data/nevergone/save/`).
   - `org/cocos2dx/lib/Cocos2dxGLSurfaceView` (`openIMEKeyboard`, `closeIMEKeyboard`, `getDPI`), `org/cocos2dx/lib/Cocos2dxRenderer` (`setAnimationInterval`).
   - `com/hippiegame/nevergone/GooglePlayIABPlugin` (stub offline), `com/hippiegame/nevergone/TJ_P_01` (`playVideo`).
4. **Chế độ Offline / Single Player**: `libcocos2dcpp.so` có sẵn `SingleLoginLayer`, `LogicManager::Single_*`, `TapToStart::OnTapScreen → AndroidSdkMgr::platformAutoLogin → TapToStart::OnLogin`. Cần xác minh đầy đủ ở M0/M4 để đảm bảo game chạy offline không bị kẹt bởi `HttpRequest`/IAB/login.

---

## 2. Hướng kỹ thuật tổng thể

Dùng kiến trúc **`so_loader` + `FalsoJNI` + `vitaGL` (GLES2 + `SceShaccCg`) + `kubridge`** (tham khảo cấu trúc đã kiểm chứng ở `../implosion_vita/` và `../wild_blood_vita/`):
- **Loader**: Nạp đồng thời **`libffmpeg.so`** trước rồi **`libcocos2dcpp.so`** vào memblock `kubridge` RWX + **`kuKernelFlushCaches()`** ngay từ M1. Chuẩn hóa tên phụ thuộc `./obj/local/armeabi-v7a/libffmpeg.so` → `libffmpeg.so` trong `so_util`. Kiểm tra kích thước + SHA-256 của cả 2 `.so` lúc khởi động.
- **ABI Bridge (`softfp` guest → `hardfp` VitaSDK)**: Dùng toolchain `~/vitasdk` (hardfp) với **`__attribute__((pcs("aapcs")))`** cho **100%** hàm import nhận/trả `float`/`double` (math `libm`, GL `glClearColor`/`glUniform*f`/`glLineWidth`, `strtod`, v.v.), **100%** hàm JNI float/double, và mọi hàm bridge gọi từ host vào guest hoặc hook có float/double. Đăng ký wrapper `pcs("aapcs")` **trước** fallback `vglGetProcAddress`.
- **Render**: `vitaGL` build cục bộ trong `build_third_party/vitaGL/` (KHÔNG đè `~/vitasdk` chung!). Dùng `VGL_MODE_POSTPONED`, `HAVE_SHADER_CACHE=1`, `SINGLE_THREADED_GC=1`, `CIRCULAR_POOL_SPEEDHACK=1`, `MATH_SPEEDHACK=1`, `SAFE_DRAW=1`, `SAFE_UNIFORMS=1`. Thêm bộ tiền xử lý GLSL ES 1.00 trong `egl_shim.c` cho 16 shader riêng (`water.fsh` sửa `/ 500` và `vec2(500,500)`, `efx_stream.fsh` đổi biến `sample`, kiểm tra `PostProcessingOrg.glsl`/`Blur.glsl`/`Glow.glsl`). Không quảng bá extension không hỗ trợ.
- **Tài nguyên & OBB I/O**: Script `tools/prepare_data.py` trích `assets/obb0` từ APK và đóng gói lại thành ZIP **100% `STORED` căn lề 4 KB** (`ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb`), giữ `bionic_io.c` với persistent 64-bit `SceUID` + LRU `32×64 KB` block cache + persistent ZIP Central Directory nếu cần. Tách hoàn toàn thư mục `save/` (`ux0:data/nevergone/save/`) khỏi đường dẫn asset.
- **Audio**: Implement mixer `sceAudioOut` (hỗ trợ đa kênh SFX + BGM stream từ `mp3`/`wav` giải nén từ OBB bằng `libffmpeg` hoặc `dr_mp3`/`dr_wav`), phục vụ **cả** JNI `Cocos2dxHelper` (`playBackgroundMusic`/`playEffect`) **lẫn** `dlopen("libOpenSLES.so")` (`OpenSLEngine`)!
- **Text (`Cocos2dxBitmap`) & LocalStorage**: Rasterizer TTF (`stb_truetype.h`) vẽ glyph vào RGBA bitmap truyền cho `nativeInitBitmapDC`; `Cocos2dxLocalStorage` lưu bền vững vào `ux0:data/nevergone/save/localstorage.kv`.
- **Video**: `HPVideoSprite` tự giải mã bằng `libffmpeg.so` (nhớ tắt/giới hạn thread hoặc kiểm tra chi phí CPU); `TJ_P_01.playVideo` dùng `SceAvPlayer` (hoặc transcode H.264 / auto-callback an toàn ở M3 để không treo chuyển cảnh).
- **Input**: Map điều khiển PS Vita (Left Stick + D-pad di chuyển, `□`/`×`/`△`/`○`/`L`/`R` tấn công/nhảy/kỹ năng/đỡ/item, `START` pause, Front Touch thật + con trỏ/chạm trực tiếp UI/menu) → `Cocos2dxRenderer_nativeTouchesBegin/Move/End` & `nativeKeyDown`.

---

## 3. Bài học rút ra từ 4 dự án đang port (BẮT BUỘC ÁP DỤNG NGAY TỪ M0–M1)

### A. Từ `chaos_legion_vita` & `megaman_x8_vita`
1. **Không bịa / viết lại logic game**: Chaos Legion từng phải vứt bỏ toàn bộ phần tự viết lại (222 state bị chế) sau 1 tuần. Với Never Gone: giữ 100% logic game/Lua/combat trong `libcocos2dcpp.so`; mọi shim chỉ nằm ở tầng nền tảng. Mọi hook/patch vào `.so` (nếu buộc phải có, ví dụ patch `0xffff0fa0`/`0xffff0fc0` hoặc bypass kiểm tra mạng/billing) phải ghi vào `PATCHES.md` kèm offset, byte preimage, lý do, và kiểm tra byte gốc trước khi ghi.
2. **Reviewer độc lập cho mọi commit (`REVIEW_CHECKLIST.md`)**: Không tự duyệt code mình viết. Mỗi commit phải được worker `reviewer` riêng kiểm tra và xuất `analysis/reviews/<sha>.md`; `REJECT` → ghi `REOPENED` vào `BUGS.md`, cấm merge/tag khi còn `REJECT`.
3. **Tiêu chí `FIXED` khắt khe**: Không đánh dấu `FIXED` chỉ vì biên dịch xanh hoặc test host. `FIXED` bắt buộc kèm bằng chứng ảnh PNG dump framebuffer (`glReadPixels` trước `vglSwapBuffers` hoặc `screencapture -x -o -l <CGWindowID>`, khác MD5, không đơn sắc) + log Vita3K khớp đúng `HEAD` (`eboot.bin` == `build_vita*/...self`).

### B. Từ `implosion_vita` & `implosion_vita_1512`
4. **`kubridge.skprx` + RWX + `kuKernelFlushCaches` từ M1**: Vita3K che lỗi D-cache/I-cache nên bỏ qua flush cache sẽ chạy được trên giả lập nhưng Prefetch Abort ngay trên máy Vita thật. Kiểm tra plugin (`kubridge.skprx`, `libshacccg.suprx`, `fd_fix.skprx`) lúc boot.
5. **Repack OBB `STORED` 4 KB-aligned + cache ZIP/I/O**: Tránh thảm họa load chậm & `Unknown compression method` (Implosion M7-L1) do 5,106 entry `Deflate` trong `obb0`. Đóng gói lại `STORED` căn lề 4 KB ngay khi chuẩn bị dữ liệu và dùng persistent 64-bit `sceIo` + block cache.
6. **Chống đứng hình bội số 1 giây (`SINGLE_THREADED_GC=1`) & `vita_overlay`**: Implosion M7-L3 mất nhiều ngày tìm lỗi boss đứng hình đúng `1000/2000/3000 ms` do `vitaGL` không bật `SINGLE_THREADED_GC=1` và cấp pool quá nhỏ. Bật sẵn `SINGLE_THREADED_GC=1`, nâng pool `ram=36MB / cdram=80MB`, tách `VGL` local trong `build_third_party/` (không đè `~/vitasdk`), và hiển thị `vita_overlay` tiến độ nạp dữ liệu / biên dịch shader ngay từ M2 (không để màn đen dài).
7. **Triệt tiêu `GL_INVALID_ENUM` và tắt log đường nóng**: Implosion từng chậm máy thật vì 307 `GL_INVALID_ENUM` và 8,411 dòng log JNI mỗi lần chạy. Lọc/sửa triệt để mọi lệnh GL gây `GL_INVALID_*`, dùng log buffer RAM 32 KB flush định kỳ 2 giây, chỉ giữ `[PERF]`/`[SHADER]`/`[MEM]`/lỗi quan trọng trên bản release.
8. **Boehm/Heap/mmap an toàn + Zero-init**: `bionic_mmap` tôn trọng `MAP_FIXED`, `bionic_munmap` giải phóng đúng toàn vùng; stub POSIX socket/fork/exec trả lỗi sạch để OpenSSL/HttpRequest không treo khi offline.

### C. Từ `wild_blood_vita` & `wild_blood_vita_hw`
9. **ABI `softfp` (`pcs("aapcs")`) & Patch `__kuser_*` (`0xffff0fa0`/`0xffff0fc0`)**: Wild Blood M1 chứng minh quên `pcs("aapcs")` ở 1 hàm float cũng gây crash/sai dữ liệu, và quên patch `0xffff0fa0`/`0xffff0fc0` gây crash ngay trên phần cứng. Never Gone có **9+9** vị trí trong `libcocos2dcpp.so` và **5+43** vị trí trong `libffmpeg.so` — phải patch ngay M1 và kiểm preimage 100%.
10. **Giữ `sceUserMainThreadStackSize` & `_newlib_heap_size_user` khỏi `--gc-sections` (Wild Blood B011)**: GCC 15.2.0 với `-fdata-sections -Wl,--gc-sections` xóa mất biến stack size (làm stack rơi về 256 KB và Data Abort trên máy thật!). Bắt buộc gắn `__attribute__((used))` VÀ thêm `-Wl,-u,sceUserMainThreadStackSize -Wl,-u,_newlib_heap_size_user` trong `CMakeLists.txt`, verify bằng `arm-vita-eabi-nm` trên ELF.
11. **LiveArea PNG 8-bit indexed (`color_type=3`) (Wild Blood B010)**: `VitaShell` báo lỗi `0x8010113D` nếu PNG là RGB 8-bit (`color_type=2`). Bắt buộc tích hợp `tools/make_livearea.py --verify-only` kiểm tra `bit_depth=8, color_type=3, PLTE<=256` vào `CMakeLists.txt`.
12. **Tách `build_vita` (release sạch `0` symbol `test_harness`) vs `build_vita_test` + cô lập `Vita3K`**:
    - Release build (`NG_TEST_HARNESS=OFF`) KHÔNG được chứa code replay/dump framebuffer; VPK cài máy thật dùng bản release (và cờ `NG_REAL_VITA=ON` khi cần).
    - Vita3K chạy nền tuyệt đối (`open -g -j -n`, fallback `open -g -n`), cấm `activate`/click/phím thật/`screencapture` toàn màn hình. Title ID riêng **`NVGN00001`**, dữ liệu **`ux0:data/nevergone/`**.
    - macOS không có `timeout` → luôn bọc `perl -e 'alarm N; exec @ARGV' ...`, chỉ kill PID của chính `NVGN00001`.
    - **Chống treo Coordinator**: Coordinator chạy trực tiếp build/test/Vita3K ở foreground (bọc `perl alarm`), không đẩy các tác vụ đó ra background rồi `wait`.

---

## 4. Ngân sách RAM dự kiến (PS Vita `ATTRIBUTE2=12`: ~332 MB LPDDR2 + ~108 MB CDRAM)

- `libcocos2dcpp.so` + `libffmpeg.so` `PT_LOAD`: **`~31.4 MB`** LPDDR2 (`kubridge` RWX)
- `vitaGL` pools (`ram=36 MB`, `cdram=80 MB`) + Shader cache + FBOs: **`~36 MB` LPDDR2 + `~80 MB` CDRAM**
- Stack main thread (`4 MB`) + pthread stacks (`1 MB`/luồng) + loader/FalsoJNI/audio mixer: **`~12–16 MB`** LPDDR2
- Còn lại cho heap Cocos2d-x / Lua 5.2 / decoded PNGs / scene hiện tại (`_newlib_heap_size_user` dự kiến **`192–224 MB`**): rất rộng rãi nếu không giữ quá nhiều texture cùng lúc (`CCTextureCache` của Cocos2d-x). Theo dõi `[PERF]` và `[MEM]` (LPDDR2, CDRAM, `heap_used/free`) từ M2!

---

## 5. Các mốc thực hiện (Milestones)

- **M0 – Khảo sát khả thi & bề mặt kỹ thuật (CỔNG DỪNG)**:
  - Giải nén `lib/`, `AndroidManifest.xml`, `classes.dex`, `obb0` vào `extracted/` (gitignored, không commit).
  - Kiểm kê chính xác **398** platform UND imports của `libcocos2dcpp.so` + `libffmpeg.so` → `analysis/M0_ELF_IMPORTS.md` (phân loại: bionic/stdio/pthread/dlfcn/GLES2/sockets/math `pcs("aapcs")`, cộng toàn bộ vị trí `0xffff0fa0`/`0xffff0fc0`/`0xffff0fe0`).
  - Lập bản đồ toàn bộ bề mặt JNI (`Cocos2dxHelper`, `Cocos2dxBitmap`, `Cocos2dxLocalStorage`, `Cocos2dxGLSurfaceView`, `Cocos2dxRenderer`, `GooglePlayIABPlugin`, `TJ_P_01`, `Java_*` exports) → `analysis/JNI_SURFACE.md`.
  - Kiểm tra `SceShaccCg` / GLSL ES compatibility của toàn bộ 16 file shader trong `obb0` + các shader nhúng trong `libcocos2dcpp.so`; kiểm tra luồng `TapToStart` / `SingleLoginLayer` / `HttpRequest` xem có rào cản mạng/DRM/bản quyền cứng nào không → `analysis/M0_SYSTEMS.md` & `analysis/M0_ASSETS_RAM.md`.
  - Kết quả tổng hợp: `analysis/M0_FEASIBILITY.md` với quyết định **GO / NO-GO** (NO-GO → DỪNG, ghi `PROGRESS.md` và báo cáo).

- **M1 – Loader, ABI, `kubridge` & Boot `libcocos2dcpp.so` + `libffmpeg.so`**:
  - Dựng `tools/setup_deps.sh` (build cục bộ `kubridge` + `vitaGL` trong `build_third_party/`), `CMakeLists.txt` (khóa `-Wl,-u,sceUserMainThreadStackSize -Wl,-u,_newlib_heap_size_user`, `--defsym=__sce_headroom=0x10000`, `ATTRIBUTE2=12`), `tools/make_livearea.py` (8-bit indexed PNG verify), `tools/vita3k_bg_run.sh` (`NVGN00001`).
  - `so_util` nạp `libffmpeg.so` và `libcocos2dcpp.so` (map `./obj/local/armeabi-v7a/libffmpeg.so`), kiểm size+SHA-256, `kuKernelFlushCaches`, patch `0xffff0fa0`/`0xffff0fc0` có kiểm preimage (`PATCHES.md`).
  - Bảng `dynlib` đủ 398 symbol + `pcs("aapcs")` wrappers + `dlopen/dlsym` (`libOpenSLES.so`), `FalsoJNI` tối thiểu (`JNI_OnLoad`, `nativeSetApkPath`, `Cocos2dxRenderer_nativeInit`), `tools/prepare_data.py` đóng gói `obb0` thành ZIP `STORED` 4 KB-aligned ở `ux0:data/nevergone/`.
  - **Tiêu chí thoát M1**: Chạy trên Vita3K `NVGN00001` nạp sạch `libffmpeg.so` + `libcocos2dcpp.so`, chạy qua `JNI_OnLoad`, `AppDelegate::applicationDidFinishLaunching()`, nạp script Lua `StartLua.lua` không crash (`0` `[invalid_access]`, `0` missing critical symbol).

- **M2 – Render `vitaGL`, `Cocos2dxBitmap` & Menu/Title (`TapToStart`)**:
  - Kết nối vòng lặp `Cocos2dxRenderer_nativeRender` + `vglSwapBuffers`, tiền xử lý GLSL ES 1.00 cho 16 shader riêng (`water.fsh`, `efx_stream.fsh`, v.v.), `vita_overlay` tiến độ boot/shader, cache shader trên `ux0:data/nevergone/shader_cache/`, triệt tiêu `GL_INVALID_ENUM`.
  - Hiện thực `Cocos2dxBitmap.createTextBitmap` (`stb_truetype.h` + font TTF tự do) → `nativeInitBitmapDC` để mọi `CCLabelTTF` hiển thị sắc nét.
  - **Tiêu chí thoát M2**: Hiển thị đúng logo, màn hình `TapToStart` / `SingleLogin`, văn bản đọc được, `0 GL_INVALID_*`, có bằng chứng ảnh PNG dump framebuffer + log `[PERF]`/`[SHADER]`.

- **M3 – Dữ liệu hoàn chỉnh, Audio (`sceAudioOut`), Video & `Cocos2dxLocalStorage`**:
  - Tối ưu OBB I/O (`bionic_io.c`: persistent 64-bit `SceUID`, LRU `32×64 KB` block cache, fast path đọc `STORED`), tách `ux0:data/nevergone/save/`.
  - Hiện thực Audio (`audio_vita.c` → `sceAudioOut`): nối cả `Cocos2dxHelper` Music/Sound JNI lẫn `libOpenSLES.so` shim; log xác minh `peak` & `rms` khác 0.
  - Hiện thực `Cocos2dxLocalStorage` lưu bền vững; xử lý `TJ_P_01.playVideo` & `HPVideoSprite` (`libffmpeg.so` / `SceAvPlayer` hoặc fallback an toàn không treo).
  - **Tiêu chí thoát M3**: Âm thanh BGM + SFX phát thật (`peak > 0, rms > 0`), load màn mượt, không kẹt video/storage, ảnh + log Vita3K xác nhận.

- **M4 – Input đầy đủ, Offline/Single Flow & Save/Load**:
  - Map chuẩn tay cầm PS Vita (Left Stick/D-pad, các nút chiến đấu/nhảy/kỹ năng/parry/item, `START`/`SELECT`, Front Touch menu/UI) qua `Cocos2dxRenderer_nativeTouches*` & `nativeKeyDown`.
  - Xác minh toàn bộ luồng offline (`SingleLogin` / `GooglePlayIABPlugin` stub / socket offline fail-fast) từ mở game → chọn nhân vật → vào màn chơi đầu tiên → lưu & đọc lại save sau khi khởi động lại.
  - **Tiêu chí thoát M4**: Chơi & lưu được qua màn đầu tiên bằng tay cầm Vita trên Vita3K, ảnh + log kiểm chứng.

- **M5 – Ổn định, Tối ưu hiệu năng & Đóng gói VPK Release**:
  - Đo `[PERF]` & `[MEM]` qua nhiều màn chiến đấu, tối ưu nếu FPS < 30–60 hoặc áp lực VRAM/LPDDR2 cao; dọn log đường nóng; kiểm tra `0` symbol `test_harness` trong `build_vita/never_gone_vita.self`.
  - Đóng gói `never_gone_vita.vpk` kèm LiveArea 8-bit colormap hợp lệ (`--verify-only`) và `README.md` hướng dẫn cài plugin (`kubridge.skprx`, `libshacccg.suprx`, `fd_fix.skprx`) + chạy `tools/prepare_data.py`.

- **M6 – Kiểm thử máy PS Vita thật**:
  - Chờ người dùng test trên máy thật qua `/Volumes/VITA` (chỉ ghi `app/NVGN00001` và `data/nevergone`), phân tích `boot.log` / `.psp2dmp` nếu có sự cố đặc thù phần cứng.

Hết mỗi mốc M0–M5: commit `ng(Mx): finalize`, tạo tag `mx-done` (chỉ khi `REVIEW_CHECKLIST.md` đạt và không còn `REJECT`), rồi chuyển ngay sang mốc kế tiếp (trừ khi M0 kết luận `NO-GO`).
