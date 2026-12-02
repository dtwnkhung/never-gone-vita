#!/usr/bin/env bash
# Fetch pinned upstream dependencies, apply the checked-in patches, and build
# local VitaGL and kubridge archives without modifying the global VitaSDK.
# Set NG_REAL_VITA=1 for a hardware build.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${ROOT_DIR}"

export VITASDK="${VITASDK:-$HOME/vitasdk}"
export PATH="${VITASDK}/bin:${PATH}"

if [ ! -x "${VITASDK}/bin/arm-vita-eabi-gcc" ]; then
  echo "ERROR: VitaSDK not found at ${VITASDK}" >&2
  exit 1
fi

if [ "${NG_REAL_VITA:-0}" = "1" ]; then
  VITAGL_OUT_DIR="build_third_party/vitaGL_real"
else
  VITAGL_OUT_DIR="build_third_party/vitaGL"
fi

mkdir -p third_party build_third_party/kubridge "${VITAGL_OUT_DIR}"

# Pin the upstream revisions against which the checked-in patches were generated.
checkout_dependency() {
  local name="$1" url="$2" revision="$3" dst="third_party/$1"
  if [ ! -d "${dst}" ]; then
    git clone --no-checkout "${url}" "${dst}"
    git -C "${dst}" checkout --detach "${revision}"
  elif [ ! -f "${dst}/.ng-revision" ]; then
    echo "ERROR: ${dst} already exists but is not managed by this script." >&2
    echo "Move it aside and rerun setup to use the pinned dependency." >&2
    exit 1
  fi
  if [ -f "${dst}/.ng-revision" ] && [ "$(cat "${dst}/.ng-revision")" != "${revision}" ]; then
    echo "ERROR: ${dst} has a different pinned revision; move it aside and rerun setup." >&2
    exit 1
  fi
  printf '%s\n' "${revision}" > "${dst}/.ng-revision"
}
apply_dependency_patch() {
  local dst="$1" patch="$2"
  if git -C "${dst}" apply --reverse --check "${ROOT_DIR}/${patch}" 2>/dev/null; then
    echo "[setup_deps] ${patch} already applied"
  elif git -C "${dst}" apply --check "${ROOT_DIR}/${patch}"; then
    git -C "${dst}" apply "${ROOT_DIR}/${patch}"
  else
    echo "ERROR: ${patch} does not match ${dst}; move the dependency aside and rerun setup." >&2
    exit 1
  fi
}
checkout_dependency kubridge https://github.com/bythos14/kubridge.git 417ddde9a744eba98d769382c1c1372b8e119139
checkout_dependency vitaGL https://github.com/Rinnegatamante/vitaGL.git 788c61d527cfafc3a11bab5870c9f1bf0132ec26
checkout_dependency falso_jni https://github.com/v-atamanenko/FalsoJNI.git 083d5a07e025c6dfbb54ac68fd1acf696c23a86c
apply_dependency_patch third_party/vitaGL patches/vitaGL.patch
apply_dependency_patch third_party/falso_jni patches/FalsoJNI.patch

# Fetch single-header C libraries (stb_truetype, dr_mp3, dr_wav) and open-source TTF font
download_if_missing() {
  local dst="$1"
  local url="$2"
  if [ -s "${dst}" ]; then
    echo "[setup_deps] ${dst} already present"
    return 0
  fi
  mkdir -p "$(dirname "${dst}")"
  echo "[setup_deps] Downloading ${dst} from ${url}"
  curl -fsSL --retry 3 --connect-timeout 20 -o "${dst}.tmp" "${url}"
  mv -f "${dst}.tmp" "${dst}"
}

download_if_missing "third_party/stb/stb_truetype.h" \
  "https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_truetype.h"
download_if_missing "third_party/dr_libs/dr_mp3.h" \
  "https://raw.githubusercontent.com/mackron/dr_libs/dfbebc36e7a17a0f9511798c1bd77d96f0e74413/dr_mp3.h"
download_if_missing "third_party/dr_libs/dr_wav.h" \
  "https://raw.githubusercontent.com/mackron/dr_libs/dfbebc36e7a17a0f9511798c1bd77d96f0e74413/dr_wav.h"
download_if_missing "third_party/fonts/font.ttf" \
  "https://raw.githubusercontent.com/googlefonts/noto-fonts/ffebf8c1ee449e544955a7e813c54f9b73848eac/hinted/ttf/NotoSans/NotoSans-Regular.ttf"

# Validate downloaded headers and TTF font (\x00\x01\x00\x00 header and size > 50 KB)
python3 - <<'PY'
from pathlib import Path
import sys

for hdr in [
    Path("third_party/stb/stb_truetype.h"),
    Path("third_party/dr_libs/dr_mp3.h"),
    Path("third_party/dr_libs/dr_wav.h"),
]:
    if not hdr.is_file() or hdr.stat().st_size < 10_000:
        print(f"ERROR: Missing or truncated header: {hdr}", file=sys.stderr)
        sys.exit(1)
    print(f"[setup_deps] Verified {hdr} ({hdr.stat().st_size:,} B)")

font = Path("third_party/fonts/font.ttf")
if not font.is_file():
    print(f"ERROR: Missing font file: {font}", file=sys.stderr)
    sys.exit(1)
sz = font.stat().st_size
magic = font.read_bytes()[:4]
if magic != b"\x00\x01\x00\x00" or sz <= 50 * 1024:
    print(
        f"ERROR: Invalid TTF font {font}: magic={magic!r} (expected b'\\x00\\x01\\x00\\x00'), size={sz} (expected > 51200)",
        file=sys.stderr,
    )
    sys.exit(1)
print(f"[setup_deps] Verified {font} ({sz:,} B, TTF magic=00010000)")
PY

# 1. Build kubridge stub
cmake -S third_party/kubridge -B build_third_party/kubridge \
  -DCMAKE_TOOLCHAIN_FILE="${VITASDK}/share/vita.toolchain.cmake"
cmake --build build_third_party/kubridge --target kubridge_all -j8

# 2. Build vitaGL locally (NEVER run `make install` into ~/vitasdk!)
VGL_FLAGS=(
  HAVE_SHADER_CACHE=1
  CIRCULAR_POOL_SPEEDHACK=1
  MATH_SPEEDHACK=1
  SAFE_UNIFORMS=1
  NO_SPLASHSCREEN=1
  HAVE_GLSL_TEXTURE_SIZE=1
  HAVE_GLSL_UBOS=1
)
if [ "${NG_VGL_SAFE_DRAW:-0}" = "1" ]; then
  VGL_FLAGS+=(SAFE_DRAW=1)
else
  VGL_FLAGS+=(HAVE_VERTEX_LAYOUT_CACHE=1 INDICES_SPEEDHACK=1)
fi
if [ "${NG_VGL_DEBUG:-0}" = "1" ]; then
  VGL_FLAGS+=(LOG_ERRORS=1 HAVE_SHARK_LOG=1)
else
  VGL_FLAGS+=(NO_DEBUG=1)
fi
if [ "${NG_REAL_VITA:-0}" = "1" ]; then
  echo "[setup_deps] Building vitaGL for REAL PS Vita hardware (NG_REAL_VITA=1, omitting HAVE_VITA3K_SUPPORT=1) -> ${VITAGL_OUT_DIR}/libvitaGL.a"
else
  echo "[setup_deps] Building vitaGL for Vita3K (HAVE_VITA3K_SUPPORT=1) -> ${VITAGL_OUT_DIR}/libvitaGL.a"
  VGL_FLAGS=(HAVE_VITA3K_SUPPORT=1 "${VGL_FLAGS[@]}")
fi

# Clean any copied/stale object files so flags and patches always take effect
rm -f third_party/vitaGL/libvitaGL.a
find third_party/vitaGL/source -name '*.o' -delete

make -C third_party/vitaGL "${VGL_FLAGS[@]}" -j8 libvitaGL.a
cp -f third_party/vitaGL/libvitaGL.a "${VITAGL_OUT_DIR}/libvitaGL.a"

# Verify both archives exist and are non-empty
ls -lh build_third_party/kubridge/stubs/libkubridge_stub.a "${VITAGL_OUT_DIR}/libvitaGL.a"
echo "[OK] Dependencies built locally (global VITASDK libvitaGL.a untouched)."
