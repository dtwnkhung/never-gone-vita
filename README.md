# Never Gone — PS Vita Port (`NVGN00001`)

Bản port **Never Gone** (Android v1.0.9, `com.hippiegame.nevergone` — Cocos2d-x 2.x + Lua 5.2.3 + FFmpeg) lên máy **PlayStation Vita** theo kiến trúc native Android SO loader (`kubridge` + `vitaGL` + `FalsoJNI`).

> **1.0.0-alpha:** Đã được tác giả kiểm thử trên PS Vita thật; chưa xác minh toàn bộ trò chơi và có thể còn lỗi. Xem các giới hạn và danh sách kiểm thử bên dưới.

> **Miễn trừ trách nhiệm**: Kho mã này không chứa APK, thư viện nhị phân hoặc dữ liệu trò chơi trích xuất từ APK gốc. Ảnh chụp trò chơi không được phân phối trong repo công khai. Người dùng cần tự cung cấp tệp APK hợp pháp của **Never Gone v1.0.9** để trích xuất và chuẩn bị dữ liệu.

---

## 1. Tổng quan dự án

- **Title ID / Phiên bản**: `NVGN00001` / `01.00` (bản port `1.0.0-alpha`) (`Never Gone`, chế độ bộ nhớ mở rộng `ATTRIBUTE2=12`).
- **Thư mục dữ liệu trên PS Vita**: `ux0:data/nevergone/`.
- **Chế độ hoạt động**: Bản gốc `NG_Single_Korea` là bản chơi đơn **offline hoàn toàn** (không yêu cầu quyền `INTERNET`). Các lệnh gọi mạng / Google Play IAB được trả về thất bại nhanh an toàn (không treo game).
- **An toàn & sạch mã nguồn gốc**:
  - Tuyệt đối **không** trích xuất, không sao chép và không nạp `libRMS.so` hoặc `classes2.dex` (thành phần mod wrapper bên thứ ba).
  - Không viết lại logic game hay Lua; chỉ giữ nguyên nhị phân gốc `libffmpeg.so` và `libcocos2dcpp.so` (khóa SHA-256) cùng 66 bản vá con trỏ helper nhân Linux ARM (`__kuser_memory_barrier` / `__kuser_cmpxchg`, kiểm tra exact 4-byte preimage trước khi ghi — xem [PATCHES.md](PATCHES.md)).
  - Toàn bộ tài nguyên trong `assets/obb0` được đóng gói lại thành tệp OBB **100% `STORED` (không nén), căn lề 4 KB** (`main.9.com.hippiegame.nevergone.obb`), phục vụ trực tiếp qua hệ thống tệp ảo trong bộ nhớ mà không cần giải nén 8.141 tệp rời lên thẻ nhớ FAT32.

---

## 2. Yêu cầu trên PS Vita & Plugin bắt buộc

Để chạy trên **PS Vita / PS TV thật** (HENkaku / Ensō FW 3.60 / 3.65+), cần cài đủ các thành phần sau:

| Thành phần | Vị trí cài đặt | Mục đích |
|---|---|---|
| **HENkaku / Ensō** | Hệ thống | Môi trường homebrew & taiHEN |
| **`kubridge.skprx`** | `ur0:tai/kubridge.skprx` | Cấp phát bộ nhớ RWX & xả cache (`kuKernelFlushCaches`) để nạp `libffmpeg.so` và `libcocos2dcpp.so` |
| **`libshacccg.suprx`** | `ur0:data/libshacccg.suprx` | Trình biên dịch shader runtime (`SceShaccCg`) cho `vitaGL` / `vitaShaRK` |
| **`fd_fix.skprx`** | `ur0:tai/fd_fix.skprx` | Giữ mở file descriptor (tệp OBB / save) khi máy sleep/resume *(bỏ qua nếu bạn đã cài `rePatch`)* |

Ví dụ mục `*KERNEL` trong `ur0:tai/config.txt`:

```ini
*KERNEL
ur0:tai/kubridge.skprx
ur0:tai/fd_fix.skprx
```

> Khi khởi động, loader tự động kiểm tra và ghi log `[CHK]` vào `ux0:data/nevergone/nevergone.log` cho cả 3 plugin (`ur0:` hoặc `ux0:`). Dung lượng trống cần thiết trên `ux0:` tối thiểu khoảng **720 MiB**.

---

## 3. Chuẩn bị dữ liệu từ APK gốc

### 3.1. Phiên bản APK được hỗ trợ (khóa SHA-256)

`tools/prepare_data.py` kiểm tra nghiêm ngặt kích thước và SHA-256 của đúng bản **Never Gone v1.0.9**:

| Tệp nguồn trong APK | Kích thước (bytes) | SHA-256 | Hành động |
|---|---:|---|---|
| `lib/armeabi-v7a/libcocos2dcpp.so` | `9,684,428` | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e` | Sao chép & xác minh |
| `lib/armeabi-v7a/libffmpeg.so` | `14,712,492` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde` | Sao chép & xác minh |
| `assets/obb0` | `624,836,157` | `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51` | Repack thành `STORED` 4 KB-aligned (`8,644` mục) |
| `lib/armeabi-v7a/libRMS.so`, `classes2.dex` | — | — | **Từ chối & loại bỏ hoàn toàn** |

> **Lưu ý mã hóa tài nguyên**: Các tệp `.png`, `.lua`, `.csv`, `.hpc` bên trong `obb0` vốn được mã hóa và giải mã trực tiếp lúc chạy bởi `cocos2d::Decode` trong `libcocos2dcpp.so`. `tools/prepare_data.py` giữ nguyên từng byte payload (không giải mã trước) và kiểm tra 5 tệp sentinel + toàn bộ CRC-32 của `8,644` mục.

### 3.2. Chạy `tools/prepare_data.py`

Trước khi chạy, nên tải phông chữ nguồn mở (`third_party/fonts/font.ttf`) qua `bash tools/setup_deps.sh` (hoặc truyền `--font <duong_dan.ttf>`).

**Chuẩn bị thư mục dữ liệu để chép sang PS Vita thật (`ux0:data/nevergone/`):**

```bash
python3 tools/prepare_data.py \
  --apk /duong/dan/toi/never-gone-1.0.9.apk \
  --dst ./build_data/nevergone

# Xác minh lại toàn bộ thư mục dữ liệu đã tạo (SHA-256, 100% STORED, 4KB-aligned, CRC-32)
python3 tools/prepare_data.py --dst ./build_data/nevergone --verify-only
```

Sau đó chép toàn bộ thư mục `build_data/nevergone/` lên máy PS Vita tại `ux0:data/nevergone/` (qua VitaShell USB/FTP).

**Hoặc chuẩn bị trực tiếp cho Vita3K trên macOS** (thư mục mặc định của `--dst`):

```bash
python3 tools/prepare_data.py --apk /duong/dan/toi/never-gone-1.0.9.apk
python3 tools/prepare_data.py --verify-only
```

*(Có thể thay `--apk ...` bằng `--extracted <thu_muc_da_giai_nen>` nếu đã giải nén APK trước; dùng `--force` để ghi đè khi `manifest.json` đã khớp.)*

### 3.3. Cấu trúc `ux0:data/nevergone/` sau khi hoàn tất

```text
ux0:data/nevergone/
├── libcocos2dcpp.so                     # 9,684,428 B (SHA-256 94b1ef6a...)
├── libffmpeg.so                         # 14,712,492 B (SHA-256 f5e8392d...)
├── main.9.com.hippiegame.nevergone.obb  # 700,729,892 B (~668.27 MiB, 8,644 mục, 100% STORED, 4KB-aligned)
├── font.ttf                             # Phông TTF mở (NotoSans-Regular.ttf, ~556 KiB) cho Cocos2dxBitmap
├── manifest.json                        # Bản ghi nguồn & hash xác minh
├── save/                                # Lưu DMG_01.sData, device_id.txt, prefs.kv, localstorage.kv
├── shader_cache/                        # Bộ nhớ đệm shader GXP đã biên dịch bởi vitaGL/SceShaccCg
└── proc/                                # Thư mục giả lập /proc và /dev/urandom
```

---

## 4. Build từ mã nguồn

### 4.1. Công cụ cần có

- **VitaSDK** (`export VITASDK=~/vitasdk`, `export PATH="$VITASDK/bin:$PATH"`) với các thư viện liên kết được liệt kê trong `CMakeLists.txt` (bao gồm vitaShaRK và SceShaccCgExt). Quy trình đã được thử với VitaSDK hiện có, chưa kiểm chứng trên bản cài VitaSDK hoàn toàn mới.
- **CMake** `>= 3.16`, `make`, **Python 3** (chỉ dùng stdlib), `curl`, `git`

### 4.2. Dựng phụ thuộc cục bộ (`tools/setup_deps.sh`)

Script tải các phiên bản phụ thuộc đã ghim, áp dụng bản vá trong `patches/` và dựng cục bộ trong `third_party/` và `build_third_party/`; không chạy `make install` vào `~/vitasdk`. Cần kết nối Internet cho lần chạy đầu. Nếu đã có thư mục phụ thuộc từ script cũ, hãy đổi tên hoặc di chuyển các thư mục `third_party/kubridge`, `third_party/vitaGL` và `third_party/falso_jni` trước khi chạy:

- Dựng `build_third_party/kubridge/stubs/libkubridge_stub.a`.
- Dựng `libvitaGL.a` với shader cache, vertex layout cache và các bản vá cục bộ; `NG_VGL_SAFE_DRAW=1` bật chế độ safe draw, `NG_VGL_DEBUG=1` bật log debug.
- Tải 3 header C (`third_party/stb/stb_truetype.h`, `third_party/dr_libs/dr_mp3.h`, `third_party/dr_libs/dr_wav.h`) và phông chữ mở `third_party/fonts/font.ttf` (`NotoSans-Regular.ttf`, xác minh magic TTF `\x00\x01\x00\x00`).

```bash
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"

# 1) Cho Vita3K (bật HAVE_VITA3K_SUPPORT=1 -> build_third_party/vitaGL/libvitaGL.a)
bash tools/setup_deps.sh

# 2) Cho máy PS Vita thật (bỏ HAVE_VITA3K_SUPPORT=1 -> build_third_party/vitaGL_real/libvitaGL.a)
NG_REAL_VITA=1 bash tools/setup_deps.sh
```

### 4.3. Build VPK Release & Test

| Cấu hình | Thư mục build | Cờ CMake | Ghi chú |
|---|---|---|---|
| **Release (PS Vita thật)** | `build_vita_real/` | `-DNG_TEST_HARNESS=OFF -DNG_REAL_VITA=ON` | Dùng `vitaGL_real/libvitaGL.a`, **0** symbol `test_harness`, bỏ `NG_VITA3K_BUILD`, lọc log debug guest |
| **Release (Vita3K)** | `build_vita/` | `-DNG_TEST_HARNESS=OFF` | Dùng `vitaGL/libvitaGL.a`, **0** symbol `test_harness` |
| **Test Harness (Vita3K)** | `build_vita_test/` | `-DNG_TEST_HARNESS=ON` | Biên dịch thêm `src/reimpl/test_harness.c` để chạy `replay.txt` & chụp ảnh tự động qua `tools/vita3k_bg_run.sh` |

**Lệnh build bản Release cho PS Vita thật:**

```bash
cmake -B build_vita_real \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=OFF \
  -DNG_REAL_VITA=ON
cmake --build build_vita_real -j8
# Kết quả: build_vita_real/never_gone_vita.vpk
```

**Lệnh build bản Release cho Vita3K:**

```bash
cmake -B build_vita \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=OFF
cmake --build build_vita -j8
# Kết quả: build_vita/never_gone_vita.vpk
```

**Lệnh build bản Test (chỉ dùng cho kiểm thử tự động trên Vita3K):**

```bash
cmake -B build_vita_test \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DNG_TEST_HARNESS=ON
cmake --build build_vita_test -j8
```

### 4.4. Xác minh tài sản LiveArea 8-bit & khóa bộ nhớ

`CMakeLists.txt` tự động gọi `tools/make_livearea.py` để tạo và kiểm tra toàn bộ 4 ảnh PNG LiveArea (`icon0.png` 128×128, `pic0.png` 960×544, `bg.png` 840×500, `startup.png` 280×158) ở chuẩn **8-bit indexed colormap** (`bit_depth=8`, `color_type=3`, `PLTE <= 256` — bắt buộc để tránh lỗi VitaShell `0x8010113D`) cùng `template.xml`, đồng thời đóng gói sẵn `assets/font.ttf` vào `.vpk`:

```bash
python3 tools/make_livearea.py --out-dir sce_sys
python3 tools/make_livearea.py --verify-only --out-dir sce_sys
```

Kiểm tra nhanh tệp ELF bản Release (bảo đảm 0 symbol `test_harness` và giữ nguyên cấu hình stack/heap đã khóa bằng `-Wl,-u,...`):

```bash
arm-vita-eabi-gcc-nm build_vita/never_gone_vita | grep -E "test_harness|sceUserMainThreadStackSize|_newlib_heap_size_user"
```

---

## 5. Điều khiển PS Vita

Hệ thống điều khiển (`src/reimpl/input_vita.c`) kết hợp **cảm ứng mặt trước (Front Touch, ID `0..5`)** và **cảm ứng HUD ảo ánh xạ từ tay cầm vật lý (ID `100..107`)** trong cùng bảng 16 điểm đa chạm hiệu chuẩn trực tiếp theo bố cục `960×544` của game — cho phép di chuyển, tấn công, nhảy, đỡ và chạm menu hoàn toàn đồng thời.

| Nút PS Vita | Hành động trong Never Gone | Chi tiết ánh xạ (`input_vita.c`) |
|---|---|---|
| **Left Stick** / **D-Pad** | Di chuyển 8 hướng | Chạm ảo vào `CCJoyStick` tại `(173.4, 397.0)`, bán kính lệch `102 px` (deadzone analog `±40`) |
| **`□` (Square)** | Tấn công (**A**) | Chạm nút Attack (`ab.png`) tại `(757.7, 467.5)` |
| **`○` (Circle)** | Đỡ đòn / Parry (**B**) | Chạm nút Defend (`db.png`) tại `(878.4, 467.5)` |
| **`×` (Cross)** | Nhảy (**C**) | Chạm nút Jump (`jb.png`) tại `(844.4, 353.6)` |
| **`△` (Triangle)** | Tuyệt chiêu / Special (**A + C**) | Chạm đồng thời Attack + Jump bằng 2 ID riêng biệt |
| **`L`** *(khi không giữ `SELECT`)* | Vật phẩm nhanh 1 (**Item 1**) | Chạm ô Quick-Use 1 tại `(650.6, 489.6)` |
| **`R`** | Vật phẩm nhanh 2 (**Item 2**) | Chạm ô Quick-Use 2 tại `(679.5, 397.0)` |
| **`START`** *(khi không giữ `SELECT`)* | Menu | Gửi Android `KEYCODE_MENU` (`82`) |
| **`SELECT`** *(nhấn thả đơn)* | Quay lại / Hủy | Gửi Android `KEYCODE_BACK` (`4`) |
| **`SELECT + L`** | Bật / tắt HUD hiệu năng | Hiện/ẩn `[PERF]` & `[MEM]` overlay (không kích hoạt Item 1 hay `BACK`) |
| **`SELECT + START`** | Thoát trò chơi an toàn | Xả bộ đệm save/log và thoát sạch về LiveArea (không gửi nút chiến đấu) |
| **Màn hình cảm ứng trước** | Chọn menu, hội thoại, chọn màn, chạm trực tiếp | Hoạt động song song mọi lúc (tối đa 6 ngón tay) |

---

## 6. Kiến trúc kỹ thuật, giới hạn hiện biết & Checklist kiểm thử M6

### 6.1. Tóm tắt kiến trúc & ngân sách bộ nhớ (`ATTRIBUTE2=12`)

- **Nạp đa `.so` & cầu nối ABI**: Nạp `libffmpeg.so` (`21.37 MiB` VA) trước, sau đó `libcocos2dcpp.so` (`9.41 MiB` VA), phân giải toàn bộ `398` platform UND symbol và `26` FFmpeg cross-SO symbol, bọc `68` hàm float/double bằng `__attribute__((pcs("aapcs")))` để nối `softfp` Android sang `hardfp` VitaSDK, cùng `65` hàm static JNI (`FalsoJNI`).
- **Đồ họa & Shader**: `vitaGL` (`960×544`, RAM `36 MiB`, CDRAM `80 MiB`, Phycont `16 MiB`) + bộ tiền xử lý GLSL ES 1.00 (`src/reimpl/egl_shim.c`) + bộ nhớ đệm shader trên đĩa `ux0:data/nevergone/shader_cache/` + `Cocos2dxBitmap` dựng chữ bằng `stb_truetype.h` (`NotoSans-Regular.ttf`, RGBA premultiplied `(a,a,a,a)` tương thích phép xoay `ror #24` của engine).
- **I/O & Lưu trữ**: Hệ thống tệp ảo đọc trực tiếp OBB `STORED` 4 KB-aligned qua bảng Central Directory trong RAM + bộ đệm LRU `32 × 64 KiB` (`2 MiB`); toàn bộ dữ liệu lưu (`DMG_*.sData`, `device_id.txt`, `prefs.kv`, `localstorage.kv` có escape không mất dữ liệu & ghi nguyên tử `.tmp`) nằm gọn trong `ux0:data/nevergone/save/`.
- **Âm thanh**: Bộ trộn đa kênh `sceAudioOut` 44.1 kHz stereo S16LE chạy trên luồng riêng (`dr_mp3.h` + `dr_wav.h`, resampling tuyến tính cho nhạc nền 24 kHz → 44.1 kHz, hỗ trợ đầy đủ `.mp3`, `.wav` PCM, IMA-ADPCM `fmt=17`, MP3-in-WAV `fmt=85`, và chunk `JUNK`).
- **Ngân sách LPDDR2 (~332 MiB khả dụng)**: `_newlib_heap_size_user = 192 MiB`, `sceUserMainThreadStackSize = 4 MiB`, hai `.so` `30.8 MiB`, `vitaGL` RAM + pool `46 MiB`, giữ lại khoảng **~41 MiB LPDDR2 hệ điều hành** cho trình biên dịch `libshacccg.suprx` lúc khởi chạy lần đầu.

### 6.2. Giới hạn hiện biết

1. **Video giới thiệu boss (`enemy10_01.mp4`)**: Tệp video duy nhất trong game dùng codec MPEG-4 Part 2 (`mp4v`, `1280×576`), không thuộc định dạng H.264/AVC mà phần cứng `SceAvPlayer` hỗ trợ. Hiện tại `TJ_P_01.playVideo` ghi log và tự động gọi lại `Cocos2dxHelper_SendInfo` (`GameSceneUI::playVideoDone`) để qua cảnh sạch mà không gây kẹt game.
2. **Tệp âm thanh `.wma` (`eatOver.wma`)**: Trả về im lặng an toàn có ghi cảnh báo thay vì crash.
3. **Tính năng trực tuyến / cửa hàng IAB**: Bị vô hiệu hóa sạch theo đúng bản offline `NG_Single_Korea`.
4. **Phông chữ mặc định**: `NotoSans-Regular.ttf` hỗ trợ đầy đủ tiếng Anh / Latin. Nếu cần hiển thị ngôn ngữ CJK (Trung/Nhật/Hàn), có thể thay `ux0:data/nevergone/font.ttf` bằng phông TTF hỗ trợ bộ ký tự tương ứng.

### 6.3. Danh sách kiểm thử M6 trên máy PS Vita thật

Bản port đã được tác giả thử trên Vita thật. Các mục dưới đây vẫn cần được xác minh đầy đủ trước bản ổn định; trạng thái của từng mục chưa được ghi nhận:

- [ ] Build bản **Release máy thật**: `NG_REAL_VITA=1 bash tools/setup_deps.sh` và `cmake -B build_vita_real -DNG_TEST_HARNESS=OFF -DNG_REAL_VITA=ON` (xác nhận **không** biên dịch `HAVE_VITA3K_SUPPORT=1` và **0** symbol `test_harness`).
- [ ] Cài đủ `kubridge.skprx`, `libshacccg.suprx`, `fd_fix.skprx` (hoặc `rePatch`), chép `ux0:data/nevergone/` đã qua `prepare_data.py --verify-only`.
- [ ] Cài `never_gone_vita.vpk` bằng VitaShell — xác nhận cài thành công (không báo lỗi `0x8010113D`) và bong bóng LiveArea (`icon0`, `bg`, `startup`, `pic0`) hiển thị đúng.
- [ ] **Boot lạnh (shader cache rỗng)**: Vào tới màn `Tap to start`, chọn nhân vật, vào Town và Stage 1 (`Snowfel`) — kiểm tra `ux0:data/nevergone/nevergone.log` có `0` lỗi shader, `[MEM]` còn đủ headroom khi `libshacccg.suprx` biên dịch, và `ux0:data/nevergone/shader_cache/` được tạo đầy đủ.
- [ ] **Boot ấm (có shader cache)**: Thoát bằng `SELECT+START` rồi mở lại — xác nhận thời gian vào game nhanh hơn rõ rệt và giữ nguyên dữ liệu lưu (`DMG_01.sData`, `prefs.kv`, `localstorage.kv`).
- [ ] **Âm thanh & điều khiển**: Kiểm tra nhạc nền + hiệu ứng âm thanh qua loa/tai nghe không rè/đứt tiếng; kiểm tra đủ cụm nút chiến đấu (`Left Stick`/D-pad, `□`/`○`/`×`/`△`, `L`/`R`, `START`/`SELECT`, `SELECT+L` HUD, Front Touch).
- [ ] **Sleep / Resume & độ ổn định dài hạn**: Đưa máy vào chế độ ngủ giữa màn chơi rồi bật lại (xác nhận `fd_fix.skprx` giữ đọc OBB bình thường không crash); chơi liên tục qua nhiều màn/boss theo dõi FPS và VRAM/RAM qua HUD `SELECT+L`.

## Ghi chú lịch sử

Lịch sử Git đã được viết lại để loại ảnh kiểm thử và thông tin đường dẫn cá nhân. Các mã commit cũ được ghi trong tài liệu kiểm thử chỉ mang tính lịch sử và không còn trỏ tới commit hiện tại.

## Giấy phép

Mã của dự án được phát hành theo [MIT License](LICENSE), với các thành phần bên thứ ba và điều kiện riêng liệt kê tại [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Trò chơi gốc và dữ liệu của trò chơi không thuộc giấy phép này.
