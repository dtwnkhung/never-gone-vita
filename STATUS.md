# STATUS — Never Gone PS Vita (`NVGN00001`)

- **Mốc hiện tại**: M0 (Khảo sát khả thi — kết luận **GO**, đang chờ review độc lập)
- **Việc đang làm**:
  - Đã hoàn thành `analysis/M0_ELF_IMPORTS.md`, `analysis/JNI_SURFACE.md`, `analysis/M0_SYSTEMS.md`, `analysis/M0_ASSETS_RAM.md` và tổng hợp `analysis/M0_FEASIBILITY.md`.
  - Xác nhận: `398` platform UND (`68` `pcs("aapcs")`), `66` `__kuser_*` patches (`18` `.data` ở VA `+0x1000` + `48` `.text`), `65` JNI static + `22` exports, `16` OBB shader + `22` embedded sạch qua tiền xử lý 5 bước, game `NG_Single_Korea` chạy offline 100%, `obb0` repack `STORED` 4 KB-aligned (`668.27 MiB`), `_newlib_heap_size_user = 192 MiB`.
  - Đang gửi commit M0 cho `reviewer` kiểm tra trước khi tag `m0-done` và chuyển sang M1.
- **Review gần nhất**: Đang chờ review M0.
- **Blocker**: Không có.
