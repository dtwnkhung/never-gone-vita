# Handoff cho Antigravity — Never Gone → PS Vita (`NVGN00001`)

Lệnh chạy (trong thư mục `never_gone_vita`):
```bash
agy --model gemini-pro-orchestrator-neon --dangerously-skip-permissions -p "$(sed -n '/^--- PROMPT BẮT ĐẦU ---$/,/^--- PROMPT KẾT THÚC ---$/p' ANTIGRAVITY_HANDOFF.md)" >> analysis/agy_run.log 2>&1
```
Tiếp tục lượt sau: thêm `-c`. (Lưu ý: KHÔNG truyền `--effort` vì CLI không hỗ trợ `--effort` cho `gemini-pro-orchestrator-neon`.)

--- PROMPT BẮT ĐẦU ---
/swarm Bạn là Orchestrator (`gemini-pro-orchestrator-neon`) phụ trách TOÀN BỘ dự án port game **Never Gone** (Android v1.0.9, Cocos2d-x 2.x + Lua 5.2.3 + FFmpeg, `../Never_gone/never-gone-1.0.9.apk`) sang **PS Vita** trong thư mục hiện tại `never_gone_vita`, bao gồm kiến trúc, code, build, kiểm thử Vita3K VÀ review độc lập.

1. ĐỌC TRẠNG THÁI & NGUYÊN TẮC TRƯỚC KHI LÀM:
   - Đọc kỹ `PORT_PLAN.md` (hiện trạng đã khảo sát, 12 bài học từ Chaos Legion / Mega Man X8 / Implosion / Wild Blood, ngân sách RAM, lộ trình M0→M6).
   - Đọc `REVIEW_CHECKLIST.md`, `PATCHES.md`, `BUGS.md`, `PROGRESS.md`, `STATUS.md`.
   - Kiểm tra `git status` và `git log --oneline -10` (nếu có thay đổi dang dở từ lượt trước, kiểm tra + dọn/commit phần đúng trước khi đi tiếp).
   - THAM KHẢO (chỉ đọc, TUYỆT ĐỐI KHÔNG sửa):
     - `../implosion_vita/` (`src/loader/so_util.*`, `src/reimpl/{bionic_*,dynlib.*,egl_shim.*,logger.*,vita_overlay.*,test_harness.*,video_vita.*}`, `tools/setup_deps.sh`, `tools/repack_obb.py`, `tools/vita3k_bg_run.sh`)
     - `../wild_blood_vita/` (`CMakeLists.txt`, `src/main.c` phần `pcs("aapcs")` + `__kuser_*` + `-Wl,-u,sceUserMainThreadStackSize`, `src/reimpl/input_vita.*`, `tools/make_livearea.py`, `tools/vita3k_bg_run.sh`, `third_party/ref/{9mm-vita,asphalt8-vita}` nếu đã clone ở đó)
     - `../chaos_legion_vita/` và `../megaman_x8_vita/` (kỷ luật review, không bịa logic game, chuẩn bằng chứng).

2. PHÂN VAI SWARM:
   - Giao việc khó cho worker `gemini-4-neon-xhigh` (--effort xhigh): khảo sát M0 (398 UND imports, bề mặt JNI Cocos2d-x/NeverGone, kiểm tra offline `SingleLogin`/`HttpRequest`, kiểm tra 16 shader riêng với SceShaccCg), loader 2 `.so` (`libffmpeg.so` + `libcocos2dcpp.so`) + `__kuser_*` + `pcs("aapcs")` ABI bridge, `vitaGL`/GLSL ES shader shim, `Cocos2dxBitmap` TTF rasterizer (`stb_truetype`), Audio (`sceAudioOut` cho cả `Cocos2dxHelper` & `libOpenSLES.so`), điều tra crash/hiệu năng.
   - Giao việc thường cho worker `gemini-4-neon-high` (--effort high): chuẩn bị dữ liệu (`tools/prepare_data.py` repack `assets/obb0` thành ZIP `STORED` 4 KB-aligned), `Cocos2dxLocalStorage`, stub JNI phụ, CMake/LiveArea `tools/make_livearea.py`, scripting `tools/vita3k_bg_run.sh`, cập nhật tài liệu.
   - **REVIEW ĐỘC LẬP BẮT BUỘC**: Mọi commit code/fix phải qua một worker **`reviewer`** riêng (khác worker viết code) kiểm tra theo `REVIEW_CHECKLIST.md` và ghi kết quả `analysis/reviews/<sha>.md`. Nếu `REJECT` → ghi `REOPENED` vào `BUGS.md` và giao sửa; KHÔNG merge/tag `mx-done` khi còn `REJECT` hoặc lỗi mở.
   - Mỗi worker sửa file/phạm vi riêng (hoặc git worktree riêng); Coordinator merge tuần tự và chạy build+kiểm tra sau mỗi merge.

3. THỨ TỰ THỰC HIỆN (M0 → M5, tự động chuyển mốc khi xong):
   - **M0 (CỔNG DỪNG)**: Giải nén `lib/`, `AndroidManifest.xml`, `classes.dex`, `assets/obb0` vào `extracted/` (gitignored). Không nạp/dùng `libRMS.so` (`classes2.dex` 5play mod). Xuất `analysis/M0_ELF_IMPORTS.md`, `analysis/JNI_SURFACE.md`, `analysis/M0_ASSETS_RAM.md`, `analysis/M0_SYSTEMS.md`, và `analysis/M0_FEASIBILITY.md` với kết luận `GO` / `NO-GO`. Nếu `NO-GO` → DỪNG, ghi "Trạng thái tạm dừng" vào `PROGRESS.md`, báo cáo. Nếu `GO` → làm tiếp M1 → M5, hết mỗi mốc commit `ng(Mx): finalize`, gắn tag `mx-done`, chuyển ngay sang mốc tiếp theo không hỏi. M6 (máy thật) chờ người dùng.

4. QUY TẮC BẮT BUỘC (vi phạm = REJECT):
   - **Không viết lại hoặc bịa logic game/Lua**. Chỉ shim nền tảng. Mọi byte patch/hook vào `libcocos2dcpp.so` hoặc `libffmpeg.so` phải kiểm preimage trước khi ghi và ghi vào `PATCHES.md`. Khóa đúng size + SHA-256 của 2 file `.so` lúc boot.
   - **ABI softfp (`pcs("aapcs")`)**: Cả `libcocos2dcpp.so` và `libffmpeg.so` là softfp; `~/vitasdk` là hardfp → 100% import/JNI/hook có `float`/`double` phải bọc `pcs("aapcs")` (đăng ký trước fallback `vglGetProcAddress`).
   - **Máy thật an toàn từ M1**: `kubridge.skprx` + RWX memblock + `kuKernelFlushCaches`; patch `__kuser_memory_barrier` (`0xffff0fa0`) & `__kuser_cmpxchg` (`0xffff0fc0`) ở cả 2 `.so`; giữ `sceUserMainThreadStackSize` (`4 MB`) và `_newlib_heap_size_user` bằng `__attribute__((used))` + `-Wl,-u,...` (verify bằng `arm-vita-eabi-nm`); `ATTRIBUTE2=12`; `build_third_party/vitaGL` dựng cục bộ với `SINGLE_THREADED_GC=1` (KHÔNG `make install` đè `~/vitasdk`).
   - **LiveArea 8-bit indexed**: `tools/make_livearea.py --verify-only` bắt buộc PNG `color_type=3` chạy trong `CMakeLists.txt`.
   - **Tách Release vs Test**: `build_vita` release (`NG_TEST_HARNESS=OFF`) có `0` symbol `test_harness`; `build_vita_test` (`NG_TEST_HARNESS=ON`) chỉ cho kiểm thử replay/capture. `eboot.bin` cài vào Vita3K phải khớp MD5 `HEAD`.
   - **Bằng chứng `FIXED`**: Chỉ đánh dấu `FIXED` khi có PNG dump framebuffer (`glReadPixels` trước `vglSwapBuffers`, hoặc `screencapture -x -o -l <CGWindowID>` nếu MoltenVK readback đen; khác MD5, không đơn sắc) + log Vita3K lưu `analysis/verify/`.
   - **Cô lập Vita3K & chạy nền**: Title ID duy nhất **`NVGN00001`** (`~/Library/Application Support/Vita3K/Vita3K/fs/ux0/app/NVGN00001/`, dữ liệu `.../ux0/data/nevergone/`). Tuyệt đối không đụng `CHLG*`, `MMX800001`, `IMPL*`, `WBLD00001`. Chạy Vita3K ẩn bằng `open -g -j -n` (ảnh trắng thì `open -g -n`), cấm `activate`/click/phím thật/`screencapture` toàn màn hình.
   - **Chống treo macOS & Coordinator**: Không có `timeout` → bọc mọi lệnh chạy thử bằng `perl -e 'alarm 120; exec @ARGV' ...`; chỉ kill PID `NVGN00001` do mình mở, không `pkill` chung. Coordinator chạy trực tiếp build/test/audit/Vita3K ở foreground (bọc `perl alarm`), KHÔNG đẩy ra background task rồi chờ treo.
   - **Giữ sạch git & cập nhật trạng thái**: Không commit dữ liệu game, `.so`, `.apk`, `extracted/`, `build*/`. Commit nhỏ `ng(Mx): ...`. Cập nhật `STATUS.md` (~15 dòng tiếng Việt) sau mỗi bước đáng kể và cập nhật `PROGRESS.md`.

5. TRƯỚC KHI KẾT THÚC LƯỢT (hết ngữ cảnh/quota hoặc xong M5):
   - Commit mọi thứ đang xanh (hoặc ghi rõ nếu dang dở), cập nhật `STATUS.md` và mục "Trạng thái tạm dừng" trong `PROGRESS.md` (mốc hiện tại, bước tiếp theo cụ thể, commit xanh cuối, trạng thái test), in tóm tắt tiếng Việt.
--- PROMPT KẾT THÚC ---
