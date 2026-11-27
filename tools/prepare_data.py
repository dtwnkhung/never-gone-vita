#!/usr/bin/env python3
"""Prepare and verify PS Vita data directory (ux0:data/nevergone/) for Never Gone (NVGN00001).

Implements the exact specification in analysis/M0_ASSETS_RAM.md Section 5:
  - Accepts either --apk <never-gone-1.0.9.apk> or --extracted <extracted/>
  - Repacks assets/obb0 -> <dst>/main.9.com.hippiegame.nevergone.obb as a 100% STORED,
    4 KB-aligned, standard 32-bit ZIP preserving all 8,644 entries and encrypted payloads
    verbatim (NEVER decrypts .png/.lua/.csv/.hpc — libcocos2dcpp.so runs cocos2d::Decode).
  - Copies and SHA-256 verifies ONLY libcocos2dcpp.so and libffmpeg.so.
    Explicitly NEVER copies libRMS.so or classes2.dex.
  - Creates <dst>/{save,shader_cache,proc}/ and writes <dst>/manifest.json.
  - Optionally copies --font <ttf> (or auto-detected assets_vita/font.ttf) to <dst>/font.ttf.
  - Supports --verify-only and idempotent skipping unless --force is set.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
import shutil
import struct
import sys
import tempfile
import time
import zipfile
import zlib
from typing import Dict, List, Optional, Tuple

LOCAL_FILE_HEADER_SIG = 0x04034B50
CENTRAL_DIR_SIG       = 0x02014B50
EOCD_SIG              = 0x06054B50
ZIP32_MAX             = 0xFFFFFFFF

OBB_OUT_NAME = "main.9.com.hippiegame.nevergone.obb"

EXPECTED_COCOS_SIZE   = 9_684_428
EXPECTED_COCOS_SHA256 = "94b1ef6a9469e261183ac08199c5b0eb65c0c40b81918ca097bd32920828eb5e"

EXPECTED_FFMPEG_SIZE   = 14_712_492
EXPECTED_FFMPEG_SHA256 = "f5e8392d27b182671be5070bc7aa5772a8b19711af222833651faf8516eacdde"

EXPECTED_OBB0_SIZE    = 624_836_157
EXPECTED_OBB0_SHA256  = "f92a3a28f7beb744fb2b1aef4736b27e4dcc042a5c43f164b08d31d877c95f51"
EXPECTED_OBB_ENTRIES  = 8_644

FORBIDDEN_ARTIFACTS = ("libRMS.so", "classes2.dex")

# Sentinel entries (name, expected_size, expected_crc32, optional_magic_prefix)
SENTINEL_ENTRIES: List[Tuple[str, int, int, Optional[bytes]]] = [
    ("assets/assets/Script/Game/StartLua.lua", 7_407, 0x60E1C5F9, None),
    (
        "assets/gamescene/gs_res_image_file/maintown_scene_res.png",
        5_268_172,
        0xA5B418D2,
        bytes.fromhex("8850514b100e2110"),
    ),
    ("assets/shader/water.fsh", 1_489, 0x98D025D8, None),
    ("assets/sound/Ship_of_Luna_End.mp3", 4_231_870, 0x56442FD9, None),
    ("assets/enemy/enemy_video/enemy10_01.mp4", 3_243_990, 0xB85BB635, None),
]

VALID_FONT_MAGICS = (
    b"\x00\x01\x00\x00",  # TrueType
    b"OTTO",              # OpenType CFF
    b"true",              # Apple TrueType
    b"ttcf",              # TrueType Collection
)


def sha256_file(path: str) -> Tuple[int, str]:
    h = hashlib.sha256()
    total = 0
    with open(path, "rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            total += len(chunk)
            h.update(chunk)
    return total, h.hexdigest()


def dos_time_date(dt: Tuple[int, int, int, int, int, int]) -> Tuple[int, int]:
    y, mo, d, h, mi, s = dt
    if y < 1980:
        y, mo, d, h, mi, s = (1980, 1, 1, 0, 0, 0)
    dos_time = (h << 11) | (mi << 5) | (s // 2)
    dos_date = ((y - 1980) << 9) | (mo << 5) | d
    return dos_time, dos_date


def copy_atomic_with_verify(
    src_path: str,
    dst_path: str,
    expected_size: int,
    expected_sha256: str,
    label: str,
) -> Tuple[int, str]:
    os.makedirs(os.path.dirname(os.path.abspath(dst_path)), exist_ok=True)
    tmp_path = dst_path + ".tmp"
    h = hashlib.sha256()
    total = 0
    try:
        with open(src_path, "rb") as src, open(tmp_path, "wb", buffering=4 * 1024 * 1024) as dst:
            while True:
                chunk = src.read(4 * 1024 * 1024)
                if not chunk:
                    break
                total += len(chunk)
                h.update(chunk)
                dst.write(chunk)
        digest = h.hexdigest()
        if total != expected_size or digest != expected_sha256:
            raise RuntimeError(
                f"{label} integrity mismatch: got size={total} sha256={digest}, "
                f"expected size={expected_size} sha256={expected_sha256}"
            )
        os.replace(tmp_path, dst_path)
    except Exception:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)
        raise
    return total, digest


def verify_font_file(path: str) -> int:
    if not os.path.isfile(path):
        raise RuntimeError(f"Font file does not exist: {path}")
    sz = os.path.getsize(path)
    with open(path, "rb") as f:
        hdr = f.read(4)
    if sz < 16 or hdr not in VALID_FONT_MAGICS:
        raise RuntimeError(f"Invalid TTF/OTF font magic in {path}: {hdr!r} (size={sz})")
    return sz


def repack_obb(src_obb0: str, dst_obb: str, align: int = 4096) -> Dict[str, object]:
    """Repack assets/obb0 into a 100% STORED, align-byte aligned standard 32-bit ZIP."""
    t0 = time.time()
    os.makedirs(os.path.dirname(os.path.abspath(dst_obb)), exist_ok=True)
    tmp_path = dst_obb + ".tmp"

    ok_defl = 0
    ok_stor = 0
    cd_records: List[Tuple[int, int, int, int, int, bytes, int, int, int]] = []

    try:
        with (
            open(src_obb0, "rb") as raw_in,
            zipfile.ZipFile(src_obb0, "r") as zf_in,
            open(tmp_path, "wb", buffering=4 * 1024 * 1024) as out,
        ):
            infos = zf_in.infolist()
            total = len(infos)
            if total != EXPECTED_OBB_ENTRIES:
                raise RuntimeError(
                    f"Unexpected obb0 entry count: {total} != expected {EXPECTED_OBB_ENTRIES}"
                )
            print(f"[prepare_data] Repacking {src_obb0} ({total:,} entries, align={align} B) -> {dst_obb}")

            cur_off = 0
            for idx, info in enumerate(infos):
                name_bytes = info.filename.encode("utf-8")
                flag_bits = 0x0800 if (info.flag_bits & 0x0800) else 0
                dos_t, dos_d = dos_time_date(info.date_time)

                raw_in.seek(info.header_offset)
                lh = raw_in.read(30)
                if len(lh) < 30:
                    raise RuntimeError(f"Truncated local header for {info.filename}")
                lsig, _, _, _, _, _, _, _, _, lnlen, lelen = struct.unpack("<IHHHHHIIIHH", lh)
                if lsig != LOCAL_FILE_HEADER_SIG:
                    raise RuntimeError(
                        f"Corrupt local header sig=0x{lsig:08x} for {info.filename}"
                    )

                data_off = info.header_offset + 30 + lnlen + lelen
                base_hdr_len = 30 + len(name_bytes)
                if align > 1:
                    rem = (cur_off + base_hdr_len) % align
                    pad_len = (align - rem) % align
                else:
                    pad_len = 0
                local_extra = b"\x00" * pad_len

                if info.compress_type == zipfile.ZIP_STORED:
                    payload_size = info.file_size
                    if cur_off + base_hdr_len + pad_len + payload_size > ZIP32_MAX:
                        raise RuntimeError(f"Output exceeds 4 GiB ZIP32 limit at {info.filename}")

                    lh_pos = cur_off
                    out.write(
                        struct.pack(
                            "<IHHHHHIIIHH",
                            LOCAL_FILE_HEADER_SIG,
                            20,
                            flag_bits,
                            0,
                            dos_t,
                            dos_d,
                            info.CRC,
                            payload_size,
                            payload_size,
                            len(name_bytes),
                            pad_len,
                        )
                    )
                    out.write(name_bytes)
                    if pad_len:
                        out.write(local_extra)

                    raw_in.seek(data_off)
                    rem_bytes = payload_size
                    crc_acc = 0
                    while rem_bytes > 0:
                        chunk = raw_in.read(min(rem_bytes, 4 * 1024 * 1024))
                        if not chunk:
                            raise RuntimeError(f"Unexpected EOF reading stored entry {info.filename}")
                        crc_acc = zlib.crc32(chunk, crc_acc)
                        out.write(chunk)
                        rem_bytes -= len(chunk)
                    actual_crc = crc_acc & 0xFFFFFFFF
                    if actual_crc != info.CRC:
                        raise RuntimeError(
                            f"STORED CRC mismatch for {info.filename}: "
                            f"actual=0x{actual_crc:08x} expected=0x{info.CRC:08x}"
                        )
                    ok_stor += 1

                elif info.compress_type == zipfile.ZIP_DEFLATED:
                    raw_in.seek(data_off)
                    comp = raw_in.read(info.compress_size)
                    if len(comp) != info.compress_size:
                        raise RuntimeError(f"Unexpected EOF reading deflated entry {info.filename}")
                    decomp = zlib.decompress(comp, -15)
                    actual_crc = zlib.crc32(decomp) & 0xFFFFFFFF
                    if len(decomp) != info.file_size or actual_crc != info.CRC:
                        raise RuntimeError(
                            f"DEFLATED CRC/size mismatch for {info.filename}: "
                            f"len={len(decomp)}/{info.file_size}, crc=0x{actual_crc:08x}/0x{info.CRC:08x}"
                        )
                    payload_size = len(decomp)
                    if cur_off + base_hdr_len + pad_len + payload_size > ZIP32_MAX:
                        raise RuntimeError(f"Output exceeds 4 GiB ZIP32 limit at {info.filename}")

                    lh_pos = cur_off
                    out.write(
                        struct.pack(
                            "<IHHHHHIIIHH",
                            LOCAL_FILE_HEADER_SIG,
                            20,
                            flag_bits,
                            0,
                            dos_t,
                            dos_d,
                            actual_crc,
                            payload_size,
                            payload_size,
                            len(name_bytes),
                            pad_len,
                        )
                    )
                    out.write(name_bytes)
                    if pad_len:
                        out.write(local_extra)
                    out.write(decomp)
                    ok_defl += 1
                else:
                    raise RuntimeError(
                        f"Unsupported compression method {info.compress_type} for {info.filename}"
                    )

                cd_records.append(
                    (
                        flag_bits,
                        dos_t,
                        dos_d,
                        actual_crc,
                        payload_size,
                        name_bytes,
                        info.internal_attr,
                        info.external_attr,
                        lh_pos,
                    )
                )
                cur_off = out.tell()

                if (idx + 1) % 2000 == 0 or (idx + 1) == total:
                    print(
                        f"  [{idx + 1:,}/{total:,}] stored={ok_stor:,} deflated->stored={ok_defl:,} "
                        f"out={cur_off / (1024 * 1024):.1f} MiB"
                    )

            cd_offset = out.tell()
            if cd_offset > ZIP32_MAX:
                raise RuntimeError("Central Directory offset exceeds ZIP32 limit")
            for (flag_bits, dos_t, dos_d, crc, sz, name_bytes, iattr, eattr, lh_pos) in cd_records:
                out.write(
                    struct.pack(
                        "<IHHHHHHIIIHHHHHII",
                        CENTRAL_DIR_SIG,
                        20,
                        20,
                        flag_bits,
                        0,
                        dos_t,
                        dos_d,
                        crc,
                        sz,
                        sz,
                        len(name_bytes),
                        0,
                        0,
                        0,
                        iattr,
                        eattr,
                        lh_pos,
                    )
                )
                out.write(name_bytes)
            cd_size = out.tell() - cd_offset

            n_entries = len(cd_records)
            out.write(
                struct.pack(
                    "<IHHHHIIH",
                    EOCD_SIG,
                    0,
                    0,
                    n_entries,
                    n_entries,
                    cd_size,
                    cd_offset,
                    0,
                )
            )
            final_size = out.tell()

        os.replace(tmp_path, dst_obb)
    except Exception:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)
        raise

    elapsed = time.time() - t0
    print(
        f"[prepare_data] Repacked {dst_obb} in {elapsed:.1f}s: "
        f"{final_size:,} B ({final_size / (1024 * 1024):.2f} MiB), "
        f"{n_entries:,} entries (STORED: {ok_stor:,}, DEFLATED->STORED: {ok_defl:,})"
    )
    return {
        "size": final_size,
        "entries": n_entries,
        "stored_orig": ok_stor,
        "deflated_repacked": ok_defl,
        "align": align,
        "cd_offset": cd_offset,
        "cd_size": cd_size,
    }


def verify_deployed_dir(dst_dir: str, align: int = 4096) -> Dict[str, object]:
    """Full self-verification of <dst_dir> (used both post-write and by --verify-only)."""
    t0 = time.time()
    if not os.path.isdir(dst_dir):
        raise RuntimeError(f"Destination directory does not exist: {dst_dir}")

    # 1. Forbidden mod artifacts must NEVER be present
    for bad in FORBIDDEN_ARTIFACTS:
        bad_path = os.path.join(dst_dir, bad)
        if os.path.exists(bad_path):
            raise RuntimeError(f"Forbidden mod artifact present in destination: {bad_path}")

    # 2. Required runtime subdirectories
    for sub in ("save", "shader_cache", "proc"):
        sub_path = os.path.join(dst_dir, sub)
        if not os.path.isdir(sub_path):
            raise RuntimeError(f"Missing required runtime subdirectory: {sub_path}")

    # 3. Verify native shared libraries
    cocos_path = os.path.join(dst_dir, "libcocos2dcpp.so")
    ffmpeg_path = os.path.join(dst_dir, "libffmpeg.so")
    for p, exp_sz, exp_sha, label in (
        (cocos_path, EXPECTED_COCOS_SIZE, EXPECTED_COCOS_SHA256, "libcocos2dcpp.so"),
        (ffmpeg_path, EXPECTED_FFMPEG_SIZE, EXPECTED_FFMPEG_SHA256, "libffmpeg.so"),
    ):
        if not os.path.isfile(p):
            raise RuntimeError(f"Missing {label}: {p}")
        sz, sha = sha256_file(p)
        if sz != exp_sz or sha != exp_sha:
            raise RuntimeError(
                f"{label} verification failed: got size={sz} sha256={sha}, "
                f"expected size={exp_sz} sha256={exp_sha}"
            )
        print(f"[verify] OK {label} ({sz:,} B, sha256={sha[:16]}...)")

    # 4. Verify optional font.ttf if present
    font_path = os.path.join(dst_dir, "font.ttf")
    font_info: Optional[Dict[str, object]] = None
    if os.path.exists(font_path):
        fsz = verify_font_file(font_path)
        _, fsha = sha256_file(font_path)
        font_info = {"size": fsz, "sha256": fsha}
        print(f"[verify] OK font.ttf ({fsz:,} B, sha256={fsha[:16]}...)")

    # 5. Verify repacked OBB: count, 100% STORED, 100% align-byte aligned, sentinels, full CRC-32 scan
    obb_path = os.path.join(dst_dir, OBB_OUT_NAME)
    if not os.path.isfile(obb_path):
        raise RuntimeError(f"Missing repacked OBB: {obb_path}")
    obb_size = os.path.getsize(obb_path)

    sentinel_map = {name: (sz, crc, magic) for name, sz, crc, magic in SENTINEL_ENTRIES}
    found_sentinels: Dict[str, bool] = {}

    with open(obb_path, "rb") as raw, zipfile.ZipFile(obb_path, "r") as zf:
        infos = zf.infolist()
        if len(infos) != EXPECTED_OBB_ENTRIES:
            raise RuntimeError(
                f"OBB entry count mismatch: {len(infos)} != expected {EXPECTED_OBB_ENTRIES}"
            )

        unaligned = 0
        non_stored = 0
        for info in infos:
            if info.compress_type != zipfile.ZIP_STORED:
                non_stored += 1
                continue
            if info.compress_size != info.file_size:
                raise RuntimeError(
                    f"STORED entry size mismatch for {info.filename}: "
                    f"comp={info.compress_size} uncomp={info.file_size}"
                )

            raw.seek(info.header_offset)
            lh = raw.read(30)
            if len(lh) < 30:
                raise RuntimeError(f"Truncated local header in repacked OBB for {info.filename}")
            lsig, _, _, lmethod, _, _, lcrc, lcsz, lusz, lnlen, lelen = struct.unpack(
                "<IHHHHHIIIHH", lh
            )
            if lsig != LOCAL_FILE_HEADER_SIG or lmethod != 0:
                raise RuntimeError(
                    f"Invalid local header in repacked OBB for {info.filename} "
                    f"(sig=0x{lsig:08x}, method={lmethod})"
                )
            if lcrc != info.CRC or lcsz != info.file_size or lusz != info.file_size:
                raise RuntimeError(f"Local/CD header mismatch for {info.filename}")

            data_off = info.header_offset + 30 + lnlen + lelen
            if align > 1 and (data_off % align) != 0:
                unaligned += 1

            # Full CRC-32 verification directly over the raw aligned payload
            raw.seek(data_off)
            rem = info.file_size
            crc_acc = 0
            first_bytes = b""
            while rem > 0:
                chunk = raw.read(min(rem, 4 * 1024 * 1024))
                if not chunk:
                    raise RuntimeError(f"Unexpected EOF verifying {info.filename}")
                if not first_bytes:
                    first_bytes = chunk[:16]
                crc_acc = zlib.crc32(chunk, crc_acc)
                rem -= len(chunk)
            actual_crc = crc_acc & 0xFFFFFFFF
            if actual_crc != info.CRC:
                raise RuntimeError(
                    f"CRC-32 verification failed for {info.filename}: "
                    f"actual=0x{actual_crc:08x} expected=0x{info.CRC:08x}"
                )

            if info.filename in sentinel_map:
                exp_sz, exp_crc, exp_magic = sentinel_map[info.filename]
                if info.file_size != exp_sz or actual_crc != exp_crc:
                    raise RuntimeError(
                        f"Sentinel mismatch for {info.filename}: "
                        f"got size={info.file_size} crc=0x{actual_crc:08x}, "
                        f"expected size={exp_sz} crc=0x{exp_crc:08x}"
                    )
                if exp_magic is not None and not first_bytes.startswith(exp_magic):
                    raise RuntimeError(
                        f"Sentinel encrypted magic mismatch for {info.filename}: "
                        f"got {first_bytes[:len(exp_magic)].hex()}, expected {exp_magic.hex()} "
                        f"(assets must NOT be decrypted!)"
                    )
                found_sentinels[info.filename] = True

        if non_stored > 0:
            raise RuntimeError(f"Repacked OBB has {non_stored} non-STORED entries (must be 0)")
        if unaligned > 0:
            raise RuntimeError(
                f"Repacked OBB has {unaligned} entries not aligned to {align} bytes (must be 0)"
            )
        missing_sentinels = [name for name in sentinel_map if name not in found_sentinels]
        if missing_sentinels:
            raise RuntimeError(f"Missing sentinel entries in OBB: {missing_sentinels}")

    elapsed = time.time() - t0
    print(
        f"[verify] OK {OBB_OUT_NAME} ({obb_size:,} B = {obb_size / (1024 * 1024):.2f} MiB, "
        f"{EXPECTED_OBB_ENTRIES:,} entries, 100% STORED, 100% {align}B-aligned, "
        f"{len(SENTINEL_ENTRIES)}/{len(SENTINEL_ENTRIES)} sentinels & full CRC-32 verified in {elapsed:.1f}s)"
    )
    return {
        "obb_size": obb_size,
        "obb_entries": EXPECTED_OBB_ENTRIES,
        "align": align,
        "font": font_info,
    }


def extract_video_from_obb(obb_path: str, dst_dir: str) -> str:
    video_entry = "assets/enemy/enemy_video/enemy10_01.mp4"
    out_path = os.path.join(dst_dir, "video", "enemy10_01.mp4")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    tmp_path = out_path + ".tmp"
    try:
        with zipfile.ZipFile(obb_path, "r") as zf:
            with zf.open(video_entry, "r") as src, open(tmp_path, "wb") as dst:
                shutil.copyfileobj(src, dst, length=1024 * 1024)
        os.replace(tmp_path, out_path)
    except Exception:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)
        raise
    print(f"[prepare_data] Extracted video -> {out_path} ({os.path.getsize(out_path):,} B)")
    return out_path


def manifest_matches(dst_dir: str, align: int) -> bool:
    manifest_path = os.path.join(dst_dir, "manifest.json")
    if not os.path.isfile(manifest_path):
        return False
    try:
        with open(manifest_path, "r", encoding="utf-8") as f:
            m = json.load(f)
    except Exception:
        return False
    if m.get("align") != align:
        return False
    if m.get("obb", {}).get("entries") != EXPECTED_OBB_ENTRIES:
        return False
    obb_path = os.path.join(dst_dir, OBB_OUT_NAME)
    cocos_path = os.path.join(dst_dir, "libcocos2dcpp.so")
    ffmpeg_path = os.path.join(dst_dir, "libffmpeg.so")
    if not (os.path.isfile(obb_path) and os.path.isfile(cocos_path) and os.path.isfile(ffmpeg_path)):
        return False
    if os.path.getsize(obb_path) != m.get("obb", {}).get("size"):
        return False
    if os.path.getsize(cocos_path) != EXPECTED_COCOS_SIZE:
        return False
    if os.path.getsize(ffmpeg_path) != EXPECTED_FFMPEG_SIZE:
        return False
    return True


def main() -> int:
    default_dst = os.path.expanduser(
        "~/Library/Application Support/Vita3K/Vita3K/fs/ux0/data/nevergone"
    )
    script_dir = os.path.dirname(os.path.abspath(__file__))
    repo_root = os.path.abspath(os.path.join(script_dir, ".."))

    ap = argparse.ArgumentParser(
        description="Prepare & verify ux0:data/nevergone/ for Never Gone PS Vita port (NVGN00001)."
    )
    src_group = ap.add_mutually_exclusive_group()
    src_group.add_argument(
        "--apk",
        default=None,
        help="Path to never-gone-1.0.9.apk",
    )
    src_group.add_argument(
        "--extracted",
        default=None,
        help="Path to extracted APK directory containing assets/obb0 and lib/armeabi-v7a/*.so",
    )
    ap.add_argument(
        "--dst",
        default=default_dst,
        help=f"Destination data directory (default: {default_dst})",
    )
    ap.add_argument(
        "--align",
        type=int,
        default=4096,
        help="Payload alignment in bytes for repacked OBB (default: 4096)",
    )
    ap.add_argument(
        "--font",
        default=None,
        help="Optional free TTF/OTF font copied to <dst>/font.ttf (auto-checks third_party/fonts/font.ttf, then assets_vita/font.ttf)",
    )
    ap.add_argument(
        "--extract-video",
        action="store_true",
        help="Also extract assets/enemy/enemy_video/enemy10_01.mp4 to <dst>/video/enemy10_01.mp4",
    )
    ap.add_argument(
        "--verify-only",
        action="store_true",
        help="Verify an existing <dst> directory without modifying any files",
    )
    ap.add_argument(
        "--force",
        action="store_true",
        help="Rebuild/overwrite even if manifest.json already matches",
    )
    args = ap.parse_args()

    dst_dir = os.path.abspath(os.path.expanduser(args.dst))

    if args.verify_only:
        try:
            verify_deployed_dir(dst_dir, align=args.align)
        except Exception as exc:
            print(f"[prepare_data] VERIFY FAILED: {exc}", file=sys.stderr)
            return 1
        print(f"[prepare_data] VERIFY PASSED -> {dst_dir}")
        return 0

    # Resolve font if provided or present at third_party/fonts/font.ttf (fallback assets_vita/font.ttf)
    font_src = args.font
    if font_src is None:
        for candidate in (
            os.path.join(repo_root, "third_party", "fonts", "font.ttf"),
            os.path.join(repo_root, "assets_vita", "font.ttf"),
        ):
            if os.path.isfile(candidate):
                font_src = candidate
                break

    # Idempotent fast path when manifest already matches and --force is not set
    if not args.force and manifest_matches(dst_dir, args.align):
        print(f"[prepare_data] Manifest already matches in {dst_dir} (use --force to rewrite); verifying...")
        if font_src:
            font_src_abs = os.path.abspath(os.path.expanduser(font_src))
            fsz = verify_font_file(font_src_abs)
            dst_font = os.path.join(dst_dir, "font.ttf")
            tmp_font = dst_font + ".tmp"
            shutil.copy2(font_src_abs, tmp_font)
            os.replace(tmp_font, dst_font)
            _, fsha = sha256_file(dst_font)
            print(f"[prepare_data] Updated font.ttf ({fsz:,} B, sha256={fsha[:16]}...) from {font_src_abs}")
            manifest_path = os.path.join(dst_dir, "manifest.json")
            try:
                with open(manifest_path, "r", encoding="utf-8") as mf:
                    m = json.load(mf)
                m["font"] = {"source": font_src_abs, "size": fsz, "sha256": fsha}
                tmp_manifest = manifest_path + ".tmp"
                with open(tmp_manifest, "w", encoding="utf-8") as mf:
                    json.dump(m, mf, indent=2)
                    mf.write("\n")
                os.replace(tmp_manifest, manifest_path)
            except Exception:
                pass
        if args.extract_video and not os.path.isfile(os.path.join(dst_dir, "video", "enemy10_01.mp4")):
            extract_video_from_obb(os.path.join(dst_dir, OBB_OUT_NAME), dst_dir)
        verify_deployed_dir(dst_dir, align=args.align)
        print(f"[prepare_data] OK (up to date) -> {dst_dir}")
        return 0

    # Resolve input source (--extracted or --apk)
    extracted_dir = args.extracted
    apk_path = args.apk
    if extracted_dir is None and apk_path is None:
        default_extracted = os.path.join(repo_root, "extracted")
        default_apk = os.path.abspath(os.path.join(repo_root, "..", "Never_gone", "never-gone-1.0.9.apk"))
        if os.path.isdir(default_extracted):
            extracted_dir = default_extracted
        elif os.path.isfile(default_apk):
            apk_path = default_apk
        else:
            print(
                "ERROR: Specify --extracted <dir> or --apk <never-gone-1.0.9.apk>",
                file=sys.stderr,
            )
            return 2

    os.makedirs(dst_dir, exist_ok=True)
    for sub in ("save", "shader_cache", "proc"):
        os.makedirs(os.path.join(dst_dir, sub), exist_ok=True)

    # Remove any forbidden artifacts if somehow lingering from a bad manual copy
    for bad in FORBIDDEN_ARTIFACTS:
        bad_path = os.path.join(dst_dir, bad)
        if os.path.exists(bad_path):
            raise RuntimeError(f"Refusing to proceed while forbidden artifact exists: {bad_path}")

    temp_ctx = None
    try:
        if apk_path is not None:
            apk_path = os.path.abspath(os.path.expanduser(apk_path))
            if not os.path.isfile(apk_path):
                raise RuntimeError(f"APK file not found: {apk_path}")
            temp_ctx = tempfile.TemporaryDirectory(prefix="ng_prepare_data_")
            stage = temp_ctx.name
            print(f"[prepare_data] Extracting required members from APK {apk_path} into $TMPDIR...")
            with zipfile.ZipFile(apk_path, "r") as zf_apk:
                for member in (
                    "assets/obb0",
                    "lib/armeabi-v7a/libcocos2dcpp.so",
                    "lib/armeabi-v7a/libffmpeg.so",
                ):
                    out_m = os.path.join(stage, member)
                    os.makedirs(os.path.dirname(out_m), exist_ok=True)
                    with zf_apk.open(member, "r") as src_m, open(out_m, "wb") as dst_m:
                        shutil.copyfileobj(src_m, dst_m, length=4 * 1024 * 1024)
            src_obb0 = os.path.join(stage, "assets", "obb0")
            src_cocos = os.path.join(stage, "lib", "armeabi-v7a", "libcocos2dcpp.so")
            src_ffmpeg = os.path.join(stage, "lib", "armeabi-v7a", "libffmpeg.so")
            source_desc = f"apk:{apk_path}"
        else:
            extracted_dir = os.path.abspath(os.path.expanduser(extracted_dir))
            src_obb0 = os.path.join(extracted_dir, "assets", "obb0")
            src_cocos = os.path.join(extracted_dir, "lib", "armeabi-v7a", "libcocos2dcpp.so")
            src_ffmpeg = os.path.join(extracted_dir, "lib", "armeabi-v7a", "libffmpeg.so")
            source_desc = f"extracted:{extracted_dir}"

        for p in (src_obb0, src_cocos, src_ffmpeg):
            if not os.path.isfile(p):
                raise RuntimeError(f"Missing required source file: {p}")

        # Verify source assets/obb0 exact size & SHA-256
        obb0_sz, obb0_sha = sha256_file(src_obb0)
        if obb0_sz != EXPECTED_OBB0_SIZE or obb0_sha != EXPECTED_OBB0_SHA256:
            raise RuntimeError(
                f"Source assets/obb0 mismatch: got size={obb0_sz} sha256={obb0_sha}, "
                f"expected size={EXPECTED_OBB0_SIZE} sha256={EXPECTED_OBB0_SHA256}"
            )
        print(f"[prepare_data] Source obb0 verified ({obb0_sz:,} B, sha256={obb0_sha[:16]}...)")

        # Copy & SHA-256 verify ONLY libcocos2dcpp.so and libffmpeg.so
        cocos_sz, cocos_sha = copy_atomic_with_verify(
            src_cocos,
            os.path.join(dst_dir, "libcocos2dcpp.so"),
            EXPECTED_COCOS_SIZE,
            EXPECTED_COCOS_SHA256,
            "libcocos2dcpp.so",
        )
        ffmpeg_sz, ffmpeg_sha = copy_atomic_with_verify(
            src_ffmpeg,
            os.path.join(dst_dir, "libffmpeg.so"),
            EXPECTED_FFMPEG_SIZE,
            EXPECTED_FFMPEG_SHA256,
            "libffmpeg.so",
        )

        # Repack assets/obb0 -> main.9.com.hippiegame.nevergone.obb (100% STORED, 4KB-aligned)
        dst_obb = os.path.join(dst_dir, OBB_OUT_NAME)
        obb_meta = repack_obb(src_obb0, dst_obb, align=args.align)

        # Optional font.ttf
        font_manifest = None
        if font_src is not None:
            font_src_abs = os.path.abspath(os.path.expanduser(font_src))
            fsz = verify_font_file(font_src_abs)
            dst_font = os.path.join(dst_dir, "font.ttf")
            tmp_font = dst_font + ".tmp"
            shutil.copy2(font_src_abs, tmp_font)
            os.replace(tmp_font, dst_font)
            _, fsha = sha256_file(dst_font)
            font_manifest = {"source": font_src_abs, "size": fsz, "sha256": fsha}
            print(f"[prepare_data] Copied font.ttf ({fsz:,} B) from {font_src_abs}")
        else:
            print("[prepare_data] Note: no --font or assets_vita/font.ttf supplied (optional in M1; required for M2 Cocos2dxBitmap)")

        # Optional standalone video extraction
        if args.extract_video:
            extract_video_from_obb(dst_obb, dst_dir)

        # Full post-write verification
        verify_deployed_dir(dst_dir, align=args.align)

        # Write manifest.json atomically
        manifest = {
            "game": "Never Gone",
            "title_id": "NVGN00001",
            "version": "1.0.9",
            "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "source": source_desc,
            "align": args.align,
            "source_obb0": {
                "size": obb0_sz,
                "sha256": obb0_sha,
            },
            "obb": {
                "filename": OBB_OUT_NAME,
                **obb_meta,
            },
            "libraries": {
                "libcocos2dcpp.so": {"size": cocos_sz, "sha256": cocos_sha},
                "libffmpeg.so": {"size": ffmpeg_sz, "sha256": ffmpeg_sha},
            },
            "excluded_mod_artifacts": list(FORBIDDEN_ARTIFACTS),
            "font": font_manifest,
        }
        manifest_path = os.path.join(dst_dir, "manifest.json")
        tmp_manifest = manifest_path + ".tmp"
        with open(tmp_manifest, "w", encoding="utf-8") as mf:
            json.dump(manifest, mf, indent=2)
            mf.write("\n")
        os.replace(tmp_manifest, manifest_path)
        print(f"[prepare_data] Wrote manifest -> {manifest_path}")
        print(f"[prepare_data] DONE -> {dst_dir}")
        return 0
    finally:
        if temp_ctx is not None:
            temp_ctx.cleanup()


if __name__ == "__main__":
    raise SystemExit(main())
