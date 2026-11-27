# PATCHES — Nhật ký patch & hook (`never_gone_vita`)

Quy tắc bắt buộc:
- Không viết lại hoặc bịa logic game/Lua/gameplay.
- Mọi patch byte vào guest `.so` phải kiểm tra exact byte gốc (`preimage`) trước khi ghi (`patch_u32_checked`).
- Mọi hook / JNI stub ảnh hưởng luồng hệ thống hoặc bỏ qua DRM/IAB/mạng phải ghi rõ: ID, Mốc, Loại, Offset/Symbol, Byte gốc, Byte mới/Giá trị trả về, Hành vi gốc, Lý do.

## Khóa phiên bản mục tiêu (`../Never_gone/never-gone-1.0.9.apk`)

| Tệp | Kích thước (bytes) | SHA-256 | Ghi chú |
|---|---:|---|---|
| `never-gone-1.0.9.apk` | `653,819,390` | `aa696923a2f1cbdffcaff11e11b292d4055ba13df9950e1ccb5d71c50a03125d` | APK nguồn |
| `lib/armeabi-v7a/libcocos2dcpp.so` | `9,684,428` | `94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e` | Nạp bắt buộc (softfp, `LOAD #1` dịch `+0x1000` VA vs file offset) |
| `lib/armeabi-v7a/libffmpeg.so` | `14,712,492` | `f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde` | Nạp bắt buộc trước `libcocos2dcpp.so` (softfp) |
| `assets/obb0` (trong APK) | `624,836,157` | `f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51` | Repack thành `STORED` 4 KB-aligned (`main.9.com.hippiegame.nevergone.obb`) |
| `lib/armeabi-v7a/libRMS.so` | `546,268` | `c012e0785bd5977476e03d181be05740ed92e2feb426a23e39eb91c0a0e7fe36` | **KHÔNG NẠP** (5play mod wrapper) |

---

## Phần 1 — Byte Patches vào Guest `.so` (`P001`–`P066`: Linux ARM `__kuser_*` High-Vector Helpers)

Tất cả 66 vị trí đều được kiểm tra exact 4-byte preimage (`0xffff0fa0` hoặc `0xffff0fc0`) bằng `patch_u32_checked()` trong `src/loader/so_util.c`, và flush D/I-cache qua `kuKernelFlushCaches()` trước khi chạy `DT_INIT_ARRAY`. **Không có patch logic game nào (`0` logic patches).** 7 vị trí `0xffff0fe0` không căn 4-byte (`mod4=3`) trong `libffmpeg.so` là biên opcode ARM ngẫu nhiên — **KHÔNG PATCH**.

### 1.1 `libcocos2dcpp.so` (`P001`–`P018` — 18 vị trí trong `.data`, `ELF VA = file_offset + 0x1000`)

| ID | Mốc | Loại | Offset / Symbol (ELF VA / File Off) | Byte gốc (LE 4B) | Byte mới / Giá trị trả về | Hành vi gốc | Lý do |
|----|-----|------|-------------------------------------|------------------|---------------------------|-------------|-------|
| `P001` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932004` (off `0x00931004`) / `google::protobuf::internal::pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` (`dmb ish; bx lr`) | Gọi Linux `__kuser_memory_barrier` tại `0xffff0fa0` | Vùng `0xffff0fxx` không ánh xạ trên PS Vita (Prefetch Abort) |
| `P002` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932008` (off `0x00931008`) / `google::protobuf::internal::pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` (`ldrex`/`strex` + CPSR C) | Gọi Linux `__kuser_cmpxchg` tại `0xffff0fc0` | Vùng `0xffff0fxx` không ánh xạ trên PS Vita (Prefetch Abort) |
| `P003` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932680` (off `0x00931680`) / Static Protobuf TU #2 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P004` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932684` (off `0x00931684`) / Static Protobuf TU #2 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P005` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x0093268c` (off `0x0093168c`) / Static Protobuf TU #3 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P006` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932690` (off `0x00931690`) / Static Protobuf TU #3 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P007` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x00932698` (off `0x00931698`) / Static Protobuf TU #4 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P008` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x0093269c` (off `0x0093169c`) / Static Protobuf TU #4 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P009` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326a0` (off `0x009316a0`) / Static Protobuf TU #5 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P010` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326a4` (off `0x009316a4`) / Static Protobuf TU #5 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P011` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326a8` (off `0x009316a8`) / Static Protobuf TU #6 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P012` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326ac` (off `0x009316ac`) / Static Protobuf TU #6 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P013` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326b0` (off `0x009316b0`) / Static Protobuf TU #7 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P014` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326b4` (off `0x009316b4`) / Static Protobuf TU #7 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P015` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326b8` (off `0x009316b8`) / Static Protobuf TU #8 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P016` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326bc` (off `0x009316bc`) / Static Protobuf TU #8 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |
| `P017` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326c4` (off `0x009316c4`) / Static Protobuf TU #9 `pLinuxKernelMemoryBarrier` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | Gọi Linux `__kuser_memory_barrier` | Tránh Prefetch Abort trên PS Vita |
| `P018` | M1 | Data ptr patch | `libcocos2dcpp.so` VA `0x009326c8` (off `0x009316c8`) / Static Protobuf TU #9 `pLinuxKernelCmpxchg` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | Gọi Linux `__kuser_cmpxchg` | Tránh Prefetch Abort trên PS Vita |

### 1.2 `libffmpeg.so` (`P019`–`P066` — 48 vị trí trong `.text` literal pool, `ELF VA == file_offset`)

| ID | Mốc | Loại | Offset / Symbol (`libffmpeg.so` `.text`) | Byte gốc (LE 4B) | Byte mới / Giá trị trả về | Hành vi gốc | Lý do |
|----|-----|------|------------------------------------------|------------------|---------------------------|-------------|-------|
| `P019` | M1 | Literal pool | `0x00b48dc8` / `__sync_fetch_and_add_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` (`linux-atomic.c`) | ARMv5TE libgcc helper không chạy được trên PS Vita |
| `P020` | M1 | Literal pool | `0x00b48e00` / `__sync_fetch_and_sub_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P021` | M1 | Literal pool | `0x00b48e38` / `__sync_fetch_and_or_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P022` | M1 | Literal pool | `0x00b48e70` / `__sync_fetch_and_and_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P023` | M1 | Literal pool | `0x00b48ea8` / `__sync_fetch_and_xor_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P024` | M1 | Literal pool | `0x00b48ee4` / `__sync_fetch_and_nand_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P025` | M1 | Literal pool | `0x00b48f48` / `__sync_fetch_and_add_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P026` | M1 | Literal pool | `0x00b48fac` / `__sync_fetch_and_sub_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P027` | M1 | Literal pool | `0x00b49010` / `__sync_fetch_and_or_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P028` | M1 | Literal pool | `0x00b49074` / `__sync_fetch_and_and_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P029` | M1 | Literal pool | `0x00b490d8` / `__sync_fetch_and_xor_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P030` | M1 | Literal pool | `0x00b49140` / `__sync_fetch_and_nand_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P031` | M1 | Literal pool | `0x00b4919c` / `__sync_fetch_and_add_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P032` | M1 | Literal pool | `0x00b491f8` / `__sync_fetch_and_sub_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P033` | M1 | Literal pool | `0x00b49254` / `__sync_fetch_and_or_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P034` | M1 | Literal pool | `0x00b492b0` / `__sync_fetch_and_and_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P035` | M1 | Literal pool | `0x00b4930c` / `__sync_fetch_and_xor_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P036` | M1 | Literal pool | `0x00b4936c` / `__sync_fetch_and_nand_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P037` | M1 | Literal pool | `0x00b493a4` / `__sync_add_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P038` | M1 | Literal pool | `0x00b493dc` / `__sync_sub_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P039` | M1 | Literal pool | `0x00b49414` / `__sync_or_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P040` | M1 | Literal pool | `0x00b4944c` / `__sync_and_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P041` | M1 | Literal pool | `0x00b49484` / `__sync_xor_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P042` | M1 | Literal pool | `0x00b494c0` / `__sync_nand_and_fetch_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P043` | M1 | Literal pool | `0x00b4952c` / `__sync_add_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P044` | M1 | Literal pool | `0x00b49598` / `__sync_sub_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P045` | M1 | Literal pool | `0x00b49604` / `__sync_or_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P046` | M1 | Literal pool | `0x00b49670` / `__sync_and_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P047` | M1 | Literal pool | `0x00b496dc` / `__sync_xor_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P048` | M1 | Literal pool | `0x00b4974c` / `__sync_nand_and_fetch_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P049` | M1 | Literal pool | `0x00b497b0` / `__sync_add_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P050` | M1 | Literal pool | `0x00b49814` / `__sync_sub_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P051` | M1 | Literal pool | `0x00b49878` / `__sync_or_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P052` | M1 | Literal pool | `0x00b498dc` / `__sync_and_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P053` | M1 | Literal pool | `0x00b49940` / `__sync_xor_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P054` | M1 | Literal pool | `0x00b499a8` / `__sync_nand_and_fetch_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P055` | M1 | Literal pool | `0x00b499ec` / `__sync_val_compare_and_swap_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P056` | M1 | Literal pool | `0x00b49a58` / `__sync_val_compare_and_swap_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P057` | M1 | Literal pool | `0x00b49abc` / `__sync_val_compare_and_swap_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P058` | M1 | Literal pool | `0x00b49ae8` / `__sync_bool_compare_and_swap_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P059` | M1 | Literal pool | `0x00b49b34` / `__sync_synchronize` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | `blx 0xffff0fa0` | Thay bằng Cortex-A9 `dmb ish; bx lr` |
| `P060` | M1 | Literal pool | `0x00b49b6c` / `__sync_lock_test_and_set_4` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P061` | M1 | Literal pool | `0x00b49bcc` / `__sync_lock_test_and_set_2` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P062` | M1 | Literal pool | `0x00b49c24` / `__sync_lock_test_and_set_1` | `c0 0f ff ff` (`0xffff0fc0`) | `&ng_kuser_cmpxchg` | `blx 0xffff0fc0` | Thay bằng Cortex-A9 `ldrex`/`strex` |
| `P063` | M1 | Literal pool | `0x00b49c48` / `__sync_lock_release_8` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | `blx 0xffff0fa0` | Thay bằng Cortex-A9 `dmb ish; bx lr` |
| `P064` | M1 | Literal pool | `0x00b49c68` / `__sync_lock_release_4` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | `blx 0xffff0fa0` | Thay bằng Cortex-A9 `dmb ish; bx lr` |
| `P065` | M1 | Literal pool | `0x00b49c88` / `__sync_lock_release_2` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | `blx 0xffff0fa0` | Thay bằng Cortex-A9 `dmb ish; bx lr` |
| `P066` | M1 | Literal pool | `0x00b49ca8` / `__sync_lock_release_1` | `a0 0f ff ff` (`0xffff0fa0`) | `&ng_kuser_memory_barrier` | `blx 0xffff0fa0` | Thay bằng Cortex-A9 `dmb ish; bx lr` |

---

## Phần 2 — JNI / Platform System Hooks & Shims (`H001`–`H005`)

| ID | Mốc | Loại | Offset / Symbol | Byte gốc | Byte mới / Giá trị trả về | Hành vi gốc | Lý do |
|----|-----|------|-----------------|----------|---------------------------|-------------|-------|
| `H001` | M1 | JNI shim | `Cocos2dxHelper.getBoolForKey("main.9.com.hippiegame.nevergone.obb")` (`src/jni/ng_jni.c`) | — | `JNI_TRUE` | Kiểm tra xem OBB đã giải nén ra đĩa chưa; nếu `false` sẽ giải nén 8,141 tệp (647 MiB) rồi xóa OBB | Tránh bung 8,141 tệp lên FAT32 SD card; tài nguyên được phục vụ trực tiếp từ OBB `STORED` 4 KB-aligned |
| `H002` | M1 | POSIX I/O shim | `bionic_fopen` / `open` / `stat` / `access` trên `/nevergone/assets/*` (`src/reimpl/bionic_io.c`) | — | Phục vụ trực tiếp từ bảng ZIP Central Directory của `ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb` (LRU 32×64 KB); `/nevergone/<other>` ánh xạ sang `ux0:data/nevergone/save/` | Đọc tệp trực tiếp từ thư mục đã giải nén `<writable>/assets/` | Hỗ trợ zero-extraction direct-OBB khi `AppDelegate::AddAllSearchPath` tạo 59 search path dưới `getWritablePath() + "assets/"` |
| `H003` | M1 | GLSL shim | `glShaderSource` / `glCompileShader` (`src/reimpl/egl_shim.c`) | — | Tiền xử lý GLSL ES 1.00 (bỏ comment/non-ASCII, hậu tố `f`, đổi `uniform ... = val;` sang `const`, đổi tên `sample`/`noise`/`distance`, sửa hằng `int` & `Glow.glsl`) | Chuyển thẳng GLSL tới driver Android; gọi `abort()` nếu lỗi biên dịch | Tránh lỗi biên dịch `SceShaccCg` trên PS Vita mà vẫn giữ nguyên toán học shader |
| `H004` | M1 | JNI shim | `GooglePlayIABPlugin.{ReqItemInfo,PayStart,PayEnd}` & BSD `socket`/`connect` (`src/jni/ng_jni.c`, `src/reimpl/dynlib.c`) | — | No-op / trả `-1` (`ENETUNREACH`) | Gọi Google Play Billing / socket offline | Bản `NG_Single_Korea` là offline single-player (không xin quyền `INTERNET`); fail-fast sạch không treo game |
| `H005` | M1 | JNI shim | `TJ_P_01.playVideo` (`src/jni/ng_jni.c`, `src/reimpl/video_vita.c`) | — | Ghi log và đẩy callback `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` | Phát `enemy10_01.mp4` (`mp4v`) rồi gọi `SendInfo` → `GameSceneUI::playVideoDone()` | M1/M2 bỏ qua sạch không soft-lock `m_bIsPlayingVideo` (phát video hoặc transcode ở M3/M4) |
