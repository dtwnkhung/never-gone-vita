# PATCHES — Nhật ký patch & hook (`never_gone_vita`)

Quy tắc bắt buộc:
- Không viết lại hoặc bịa logic game/Lua/gameplay.
- Mọi patch byte vào guest `.so` phải kiểm tra exact byte gốc (`preimage`) trước khi ghi.
- Mọi hook / JNI stub ảnh hưởng luồng hệ thống hoặc bỏ qua DRM/IAB/mạng phải ghi rõ: ID, Mốc, Loại, Offset/Symbol, Byte gốc, Byte mới/Giá trị trả về, Hành vi gốc, Lý do.

## Khóa phiên bản mục tiêu (`../Never_gone/never-gone-1.0.9.apk`)

| Tệp | Kích thước (bytes) | SHA-256 | Ghi chú |
|---|---:|---|---|
| `never-gone-1.0.9.apk` | `653,819,390` | `aa696923a2f1cbdffcaff11e11b292d4055ba13df9950e1ccb5d71c50a03125d` | APK nguồn |
| `lib/armeabi-v7a/libcocos2dcpp.so` | `9,684,428` | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e` | Nạp bắt buộc (softfp) |
| `lib/armeabi-v7a/libffmpeg.so` | `14,712,492` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde` | Nạp bắt buộc (softfp) |
| `assets/obb0` (trong APK) | `624,836,157` | `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51` | Repack thành `STORED` 4 KB-aligned |
| `lib/armeabi-v7a/libRMS.so` | `546,268` | `c012e0785bd5977476e03d181be05740ed92e2feb426a23e39eb91c0a0e7fe36` | **KHÔNG NẠP** (5play mod wrapper) |

## Bảng Patch / Hook

| ID | Mốc | Loại | Offset / Symbol | Byte gốc | Byte mới / Giá trị trả về | Hành vi gốc | Lý do |
|----|-----|------|-----------------|----------|---------------------------|-------------|-------|
| — | M0 | — | (Chờ ghi từ M1 trở đi; dự kiến `P001..` cho `__kuser_memory_barrier`/`__kuser_cmpxchg` trong `libcocos2dcpp.so` & `libffmpeg.so`) | — | — | — | — |
