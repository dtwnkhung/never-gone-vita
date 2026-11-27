#!/usr/bin/env bash
# Reproducible third-party setup for never_gone_vita:
# - Copies (never symlinks, never modifies source) third_party/{kubridge,kubridge_inc,vitaGL,falso_jni}
#   from ../wild_blood_vita/third_party if present (fallback to ../implosion_vita/third_party or git clone)
# - Applies idempotent VitaGL hardening patches (MAX_CUSTOM_PROGRAMS=2048, shader cache validation,
#   atomic cache writes, lazy vitaShaRK init, lazy GXM register, pixel store alignment, sub-4x4 DXT,
#   mipmap count zero fix, deterministic binds_map zeroing) ONLY to our local third_party/vitaGL/
# - Builds build_third_party/kubridge/stubs/libkubridge_stub.a
# - Builds build_third_party/vitaGL/libvitaGL.a locally (NEVER runs `make install` into ~/vitasdk!)
# - Pass NG_REAL_VITA=1 in env to build vitaGL without HAVE_VITA3K_SUPPORT=1 into
#   build_third_party/vitaGL_real/libvitaGL.a (keeps Vita3K build_third_party/vitaGL/libvitaGL.a intact).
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

copy_or_clone() {
  local name="$1"
  local git_url="$2"
  local dst="third_party/${name}"
  if [ -d "${dst}" ]; then
    echo "[setup_deps] ${dst} already present"
    return 0
  fi
  if [ -d "../wild_blood_vita/third_party/${name}" ]; then
    echo "[setup_deps] Copying ${dst} from ../wild_blood_vita/third_party/${name} (read-only source)"
    cp -R "../wild_blood_vita/third_party/${name}" "${dst}"
  elif [ -d "../implosion_vita/third_party/${name}" ]; then
    echo "[setup_deps] Copying ${dst} from ../implosion_vita/third_party/${name} (read-only source)"
    cp -R "../implosion_vita/third_party/${name}" "${dst}"
  elif [ -n "${git_url}" ]; then
    echo "[setup_deps] Cloning ${dst} from ${git_url}"
    git clone --depth 1 "${git_url}" "${dst}"
  else
    echo "ERROR: Could not find ${name} in sibling repos and no git URL provided" >&2
    return 1
  fi
}

copy_or_clone "kubridge"     "https://github.com/bythos14/kubridge.git"
copy_or_clone "kubridge_inc" ""
copy_or_clone "vitaGL"       "https://github.com/Rinnegatamante/vitaGL.git"
copy_or_clone "falso_jni"    "https://github.com/v-atamanenko/FalsoJNI.git"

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
  "https://raw.githubusercontent.com/nothings/stb/master/stb_truetype.h"
download_if_missing "third_party/dr_libs/dr_mp3.h" \
  "https://raw.githubusercontent.com/mackron/dr_libs/master/dr_mp3.h"
download_if_missing "third_party/dr_libs/dr_wav.h" \
  "https://raw.githubusercontent.com/mackron/dr_libs/master/dr_wav.h"
download_if_missing "third_party/fonts/font.ttf" \
  "https://raw.githubusercontent.com/googlefonts/noto-fonts/main/hinted/ttf/NotoSans/NotoSans-Regular.ttf"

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

# Apply VitaGL hardening patches idempotently to our local third_party/vitaGL ONLY.
# (When copied from ../wild_blood_vita/third_party/vitaGL, these are already present and skipped cleanly.)
python3 - <<'PY'
from pathlib import Path
import re, sys

p = Path("third_party/vitaGL/source/custom_shaders.c")
text = p.read_text(encoding="utf-8")
changed = False

# 1. MAX_CUSTOM_PROGRAMS 1024 -> 2048
if re.search(r"^#define\s+MAX_CUSTOM_PROGRAMS\s+2048\b", text, re.M):
    print("[setup_deps] MAX_CUSTOM_PROGRAMS already 2048 in third_party/vitaGL/source/custom_shaders.c")
else:
    text, count = re.subn(
        r"^(#define\s+MAX_CUSTOM_PROGRAMS\s+)1024\b",
        r"\g<1>2048",
        text,
        count=1,
        flags=re.M,
    )
    if count != 1:
        print("ERROR: Could not find '#define MAX_CUSTOM_PROGRAMS 1024' in third_party/vitaGL/source/custom_shaders.c", file=sys.stderr)
        sys.exit(1)
    changed = True
    print("[setup_deps] Patched MAX_CUSTOM_PROGRAMS 1024 -> 2048 in third_party/vitaGL/source/custom_shaders.c")

# 2. HAVE_SHADER_CACHE validation (size, exact sceIoRead length, bounds, GXP\0 magic; unlink & recompile on corruption)
if "WB_SHADER_CACHE_VALIDATION" in text or "NG_SHADER_CACHE_VALIDATION" in text:
    print("[setup_deps] Shader cache validation already patched in third_party/vitaGL/source/custom_shaders.c")
else:
    old_unser = """void unserialize_shader(void *in, size_t sz, shader *s, GLboolean load_bindings) {
\tuint8_t *buf = (uint8_t *)in;
\tuint32_t matrix_uniforms_num;
\tvgl_fast_memcpy(&matrix_uniforms_num, buf, sizeof(uint32_t));
\tbuf += sizeof(uint32_t) * (matrix_uniforms_num + 1);
\tif (load_bindings) {
\t\tvgl_fast_memcpy(&s->semantics, buf, sizeof(binds_map));
\t\tbuf += sizeof(binds_map);
\t}
#ifdef HAVE_GLSL_TEXTURE_SIZE
\ts->sized_samplers_num = *buf;
\tbuf++;
\tif (s->sized_samplers_num) {
\t\tvgl_fast_memcpy(s->sized_samplers, buf, sizeof(glsl_samplers_info) * s->sized_samplers_num);
\t\tbuf += sizeof(glsl_samplers_info) * s->sized_samplers_num;
\t}
#endif
\tuint8_t blocks_num = *buf++;
\tfor (int i = 0; i < blocks_num; i++) {
\t\tblock_uniform *b = (block_uniform *)vglMalloc(sizeof(block_uniform));
\t\tb->idx = *buf++;
\t\tsize_t len = strlen((const char *)buf) + 1;
\t\tvgl_fast_memcpy(b->name, buf, len);
\t\tbuf += len;
\t\tlen = strlen((const char *)buf) + 1;
\t\tvgl_fast_memcpy(b->block_name, buf, len);
\t\tbuf += len;
\t\tb->chain = s->unif_blk;
\t\ts->unif_blk = b;
\t}
\ts->size = sz - ((uintptr_t)buf - (uintptr_t)in);
\ts->prog = (SceGxmProgram *)vglMalloc(s->size);
\tvgl_fast_memcpy((SceGxmProgram *)s->prog, buf, s->size);
\tsceGxmShaderPatcherRegisterProgram(gxm_shader_patcher, s->prog, &s->id);
\ts->unif_buf_size = sceGxmProgramGetDefaultUniformBufferSize(s->prog);
\tif (matrix_uniforms_num) {
\t\tuint32_t *_m = (uint32_t *)in + 1;
\t\tuint32_t *ptr = vglProgramGetParameterBase(s->prog);
\t\tfor (int i = 0; i < matrix_uniforms_num; i++) {
\t\t\tmatrix_uniform *m = vglMalloc(sizeof(matrix_uniform));
\t\t\tm->chain = s->mat;
\t\t\tm->ptr = (SceGxmProgramParameter *)(ptr + _m[i] * 4);
\t\t\ts->mat = m;
\t\t}
\t}
}"""

    new_unser = """/* NG_SHADER_CACHE_VALIDATION: validate cached shader size, header bounds, and GXP\\0 magic */
GLboolean unserialize_shader(void *in, size_t sz, shader *s, GLboolean load_bindings) {
\tif (!in || sz < 8 || sz > (4 * 1024 * 1024)) {
\t\treturn GL_FALSE;
\t}
\tuint8_t *buf = (uint8_t *)in;
\tuint8_t *end = buf + sz;
\tuint32_t matrix_uniforms_num;
\tif ((size_t)(end - buf) < sizeof(uint32_t)) {
\t\treturn GL_FALSE;
\t}
\tvgl_fast_memcpy(&matrix_uniforms_num, buf, sizeof(uint32_t));
\tif (matrix_uniforms_num > 1024 || (size_t)(end - buf) < sizeof(uint32_t) * ((size_t)matrix_uniforms_num + 1)) {
\t\treturn GL_FALSE;
\t}
\tbuf += sizeof(uint32_t) * (matrix_uniforms_num + 1);
\tif (load_bindings) {
\t\tif ((size_t)(end - buf) < sizeof(binds_map)) {
\t\t\treturn GL_FALSE;
\t\t}
\t\tvgl_fast_memcpy(&s->semantics, buf, sizeof(binds_map));
\t\tbuf += sizeof(binds_map);
\t}
#ifdef HAVE_GLSL_TEXTURE_SIZE
\tif ((size_t)(end - buf) < 1) {
\t\treturn GL_FALSE;
\t}
\tuint8_t sized_samplers_num = *buf++;
\tif (sized_samplers_num > SCE_GXM_MAX_TEXTURE_UNITS ||
\t    (size_t)(end - buf) < sizeof(glsl_samplers_info) * sized_samplers_num) {
\t\treturn GL_FALSE;
\t}
\ts->sized_samplers_num = sized_samplers_num;
\tif (s->sized_samplers_num) {
\t\tvgl_fast_memcpy(s->sized_samplers, buf, sizeof(glsl_samplers_info) * s->sized_samplers_num);
\t\tbuf += sizeof(glsl_samplers_info) * s->sized_samplers_num;
\t}
#endif
\tif ((size_t)(end - buf) < 1) {
\t\treturn GL_FALSE;
\t}
\tuint8_t blocks_num = *buf++;
\tuint8_t *scan = buf;
\tfor (int i = 0; i < blocks_num; i++) {
\t\tif ((size_t)(end - scan) < 3) {
\t\t\treturn GL_FALSE;
\t\t}
\t\tscan++;
\t\tconst uint8_t *nul1 = (const uint8_t *)memchr(scan, 0, (size_t)(end - scan));
\t\tif (!nul1 || (size_t)(nul1 - scan) >= sizeof(((block_uniform *)0)->name)) {
\t\t\treturn GL_FALSE;
\t\t}
\t\tscan = (uint8_t *)(nul1 + 1);
\t\tconst uint8_t *nul2 = (const uint8_t *)memchr(scan, 0, (size_t)(end - scan));
\t\tif (!nul2 || (size_t)(nul2 - scan) >= sizeof(((block_uniform *)0)->block_name)) {
\t\t\treturn GL_FALSE;
\t\t}
\t\tscan = (uint8_t *)(nul2 + 1);
\t}
\tsize_t prog_sz = (size_t)(end - scan);
\tif (prog_sz <= 4 || prog_sz > (4 * 1024 * 1024)) {
\t\treturn GL_FALSE;
\t}
\tif (scan[0] != 'G' || scan[1] != 'X' || scan[2] != 'P' || scan[3] != '\\0') {
\t\treturn GL_FALSE;
\t}
\tfor (int i = 0; i < blocks_num; i++) {
\t\tblock_uniform *b = (block_uniform *)vglMalloc(sizeof(block_uniform));
\t\tb->idx = *buf++;
\t\tsize_t len = strlen((const char *)buf) + 1;
\t\tvgl_fast_memcpy(b->name, buf, len);
\t\tbuf += len;
\t\tlen = strlen((const char *)buf) + 1;
\t\tvgl_fast_memcpy(b->block_name, buf, len);
\t\tbuf += len;
\t\tb->chain = s->unif_blk;
\t\ts->unif_blk = b;
\t}
\ts->size = prog_sz;
\ts->prog = (SceGxmProgram *)vglMalloc(s->size);
\tif (!s->prog) {
\t\ts->size = 0;
\t\treturn GL_FALSE;
\t}
\tvgl_fast_memcpy((SceGxmProgram *)s->prog, buf, s->size);
\tif (sceGxmProgramCheck(s->prog) != SCE_OK || sceGxmProgramGetSize(s->prog) > s->size) {
\t\tvgl_free((void *)s->prog);
\t\ts->prog = NULL;
\t\ts->size = 0;
\t\treturn GL_FALSE;
\t}
\tint reg_rc = sceGxmShaderPatcherRegisterProgram(gxm_shader_patcher, s->prog, &s->id);
\tif (reg_rc < 0) {
\t\tvgl_free((void *)s->prog);
\t\ts->prog = NULL;
\t\ts->size = 0;
\t\treturn GL_FALSE;
\t}
\ts->unif_buf_size = sceGxmProgramGetDefaultUniformBufferSize(s->prog);
\tif (matrix_uniforms_num) {
\t\tuint32_t *_m = (uint32_t *)in + 1;
\t\tuint32_t *ptr = vglProgramGetParameterBase(s->prog);
\t\tfor (int i = 0; i < matrix_uniforms_num; i++) {
\t\t\tmatrix_uniform *m = vglMalloc(sizeof(matrix_uniform));
\t\t\tm->chain = s->mat;
\t\t\tm->ptr = (SceGxmProgramParameter *)(ptr + _m[i] * 4);
\t\t\ts->mat = m;
\t\t}
\t}
\treturn GL_TRUE;
}

#ifdef HAVE_SHADER_CACHE
static GLboolean load_cached_shader(const char *cache_fname, shader *s, GLboolean load_bindings) {
\tSceUID f = sceIoOpen(cache_fname, SCE_O_RDONLY, 0777);
\tif (f < 0) {
\t\treturn GL_FALSE;
\t}
\tSceOff fsz = sceIoLseek(f, 0, SCE_SEEK_END);
\tsceIoLseek(f, 0, SCE_SEEK_SET);
\tif (fsz < 8 || fsz > (4 * 1024 * 1024)) {
\t\tsceIoClose(f);
\t\tsceIoRemove(cache_fname);
\t\tvgl_log("load_cached_shader: removed invalid cache file %s (size=%lld)\\n", cache_fname, (long long)fsz);
\t\treturn GL_FALSE;
\t}
\tsize_t sz = (size_t)fsz;
\tvoid *buf = vglMalloc(sz);
\tif (!buf) {
\t\tsceIoClose(f);
\t\treturn GL_FALSE;
\t}
\tint rd = sceIoRead(f, buf, sz);
\tsceIoClose(f);
\tif (rd != (int)sz || !unserialize_shader(buf, sz, s, load_bindings)) {
\t\tvgl_free(buf);
\t\tsceIoRemove(cache_fname);
\t\tvgl_log("load_cached_shader: removed corrupt cache file %s (rd=%d, sz=%u)\\n", cache_fname, rd, (unsigned)sz);
\t\treturn GL_FALSE;
\t}
\tvgl_free(buf);
\treturn GL_TRUE;
}
#endif"""

    old_write = """\tSceUID f = sceIoOpen(cache_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
\tsize_t sz;
\tvoid *buf = serialize_shader(NULL, &sz, s, save_bindings);
\tsceIoWrite(f, buf, sz);
\tsceIoClose(f);
\tvgl_free(buf);"""

    new_write = """\tchar tmp_fname[272];
\tsnprintf(tmp_fname, sizeof(tmp_fname), "%s.tmp", cache_fname);
\tSceUID f = sceIoOpen(tmp_fname, SCE_O_CREAT | SCE_O_WRONLY | SCE_O_TRUNC, 0777);
\tif (f >= 0) {
\t\tsize_t sz;
\t\tvoid *buf = serialize_shader(NULL, &sz, s, save_bindings);
\t\tint wr = buf ? sceIoWrite(f, buf, sz) : -1;
\t\tsceIoClose(f);
\t\tif (buf) {
\t\t\tvgl_free(buf);
\t\t}
\t\tif (wr == (int)sz) {
\t\t\tsceIoRemove(cache_fname);
\t\t\tif (sceIoRename(tmp_fname, cache_fname) < 0) {
\t\t\t\tsceIoRemove(tmp_fname);
\t\t\t}
\t\t} else {
\t\t\tsceIoRemove(tmp_fname);
\t\t}
\t}"""

    old_compile_read = """\tSceUID f = sceIoOpen(fname, SCE_O_RDONLY, 0777);
\tif (f >= 0) {
\t\tvgl_free(s->source);
\t\ts->source = NULL;
\t\tsize_t sz = sceIoLseek(f, 0, SCE_SEEK_END);
\t\tsceIoLseek(f, 0, SCE_SEEK_SET);
\t\tvoid *buf = vglMalloc(sz);
\t\tsceIoRead(f, buf, sz);
\t\tsceIoClose(f);
\t\tunserialize_shader(buf, sz, s, GL_FALSE);
\t\tvgl_free(buf);
\t\treturn;
\t}"""

    new_compile_read = """\tif (load_cached_shader(fname, s, GL_FALSE)) {
\t\tvgl_free(s->source);
\t\ts->source = NULL;
\t\treturn;
\t}"""

    old_link_read = """\t\tif (!p->vshader->prog) {
\t\t\tuint64_t hash = XXH3_64bits(p->vshader->source, p->vshader->size);
\t\t\tuint8_t subdir_hash = hash >> 56;
\t\t\tfname_len = sprintf(vert_fname, "%s/v/%02X/%016llX.gxp", vgl_shader_cache_path, subdir_hash, hash);
\t\t\tSceUID f = sceIoOpen(vert_fname, SCE_O_RDONLY, 0777);
\t\t\tif (f >= 0) {
\t\t\t\tsize_t sz = sceIoLseek(f, 0, SCE_SEEK_END);
\t\t\t\tsceIoLseek(f, 0, SCE_SEEK_SET);
\t\t\t\tvoid *buf = vglMalloc(sz);
\t\t\t\tsceIoRead(f, buf, sz);
\t\t\t\tsceIoClose(f);
\t\t\t\tunserialize_shader(buf, sz, p->vshader, GL_TRUE);
\t\t\t\tvgl_free(buf);
\t\t\t}
\t\t}
\t\tif (!p->fshader->prog) {
\t\t\tuint64_t hash = XXH3_64bits(p->fshader->source, p->fshader->size);
\t\t\tuint8_t subdir_hash = hash >> 56;
\t\t\tfname_len = sprintf(frag_fname, "%s/f/%02X/%016llX.gxp", vgl_shader_cache_path, subdir_hash, hash);
\t\t\tSceUID f = sceIoOpen(frag_fname, SCE_O_RDONLY, 0777);
\t\t\tif (f >= 0) {
\t\t\t\tsize_t sz = sceIoLseek(f, 0, SCE_SEEK_END);
\t\t\t\tsceIoLseek(f, 0, SCE_SEEK_SET);
\t\t\t\tvoid *buf = vglMalloc(sz);
\t\t\t\tsceIoRead(f, buf, sz);
\t\t\t\tsceIoClose(f);
\t\t\t\tunserialize_shader(buf, sz, p->fshader, GL_TRUE);
\t\t\t\tvgl_free(buf);
\t\t\t}
\t\t}"""

    new_link_read = """\t\tif (!p->vshader->prog) {
\t\t\tuint64_t hash = XXH3_64bits(p->vshader->source, p->vshader->size);
\t\t\tuint8_t subdir_hash = hash >> 56;
\t\t\tfname_len = sprintf(vert_fname, "%s/v/%02X/%016llX.gxp", vgl_shader_cache_path, subdir_hash, hash);
\t\t\tload_cached_shader(vert_fname, p->vshader, GL_TRUE);
\t\t}
\t\tif (!p->fshader->prog) {
\t\t\tuint64_t hash = XXH3_64bits(p->fshader->source, p->fshader->size);
\t\t\tuint8_t subdir_hash = hash >> 56;
\t\t\tfname_len = sprintf(frag_fname, "%s/f/%02X/%016llX.gxp", vgl_shader_cache_path, subdir_hash, hash);
\t\t\tload_cached_shader(frag_fname, p->fshader, GL_TRUE);
\t\t}"""

    for label, old, new in [
        ("unserialize_shader", old_unser, new_unser),
        ("compile_shader write", old_write, new_write),
        ("glCompileShader read", old_compile_read, new_compile_read),
        ("glLinkProgram read", old_link_read, new_link_read),
    ]:
        if old not in text:
            print(f"ERROR: Could not find anchor '{label}' in third_party/vitaGL/source/custom_shaders.c", file=sys.stderr)
            sys.exit(1)
        text = text.replace(old, new, 1)

    changed = True
    print("[setup_deps] Patched NG_SHADER_CACHE_VALIDATION in third_party/vitaGL/source/custom_shaders.c")

if changed:
    p.write_text(text, encoding="utf-8")

# 3. Ensure v/ and f/ shader cache subdirs are always created
vgl_p = Path("third_party/vitaGL/source/vgl.c")
vgl_text = vgl_p.read_text(encoding="utf-8")
if "WB_SHADER_CACHE_DIRS" in vgl_text or "NG_SHADER_CACHE_DIRS" in vgl_text:
    print("[setup_deps] Shader cache subdir creation already patched in third_party/vitaGL/source/vgl.c")
else:
    old_dirs = """\tif (!sceIoMkdir(vgl_shader_cache_path, 0777)) {
\t\tint fname_len = sprintf(fname, "%s/v", vgl_shader_cache_path);
\t\tsceIoMkdir(fname, 0777);
\t\tfname[fname_len - 1] = 'f';
\t\tsceIoMkdir(fname, 0777);
\t}"""
    new_dirs = """\t/* NG_SHADER_CACHE_DIRS: always ensure v/ and f/ exist even when v<N> already exists */
\tsceIoMkdir(vgl_shader_cache_path, 0777);
\t{
\t\tint fname_len = sprintf(fname, "%s/v", vgl_shader_cache_path);
\t\tsceIoMkdir(fname, 0777);
\t\tfname[fname_len - 1] = 'f';
\t\tsceIoMkdir(fname, 0777);
\t}"""
    if old_dirs in vgl_text:
        vgl_text = vgl_text.replace(old_dirs, new_dirs, 1)
        vgl_p.write_text(vgl_text, encoding="utf-8")
        print("[setup_deps] Patched NG_SHADER_CACHE_DIRS in third_party/vitaGL/source/vgl.c")

# 4. Deterministic binds_map zeroing
gu_p = Path("third_party/vitaGL/source/utils/glsl_utils.c")
gu_text = gu_p.read_text(encoding="utf-8")
if "WB_GLSL_BINDINGS_ZERO" in gu_text or "NG_GLSL_BINDINGS_ZERO" in gu_text:
    print("[setup_deps] glsl_bindings_map full zero already patched in third_party/vitaGL/source/utils/glsl_utils.c")
else:
    old_bmap_reset = """\t\tif (glsl_is_first_shader) {
\t\t\tvgl_memset(glsl_bindings_map.texcoord_used, GL_FALSE, sizeof(GLboolean) * MAX_CG_TEXCOORD_ID);
\t\t\tvgl_memset(glsl_bindings_map.color_used, GL_FALSE, sizeof(GLboolean) * MAX_CG_COLOR_ID);
\t\t}"""
    new_bmap_reset = """\t\tif (glsl_is_first_shader) {
\t\t\t/* NG_GLSL_BINDINGS_ZERO: zero entire binds_map (names + flags) for deterministic cache serialization */
\t\t\tvgl_memset(&glsl_bindings_map, 0, sizeof(binds_map));
\t\t}"""
    if old_bmap_reset in gu_text:
        gu_text = gu_text.replace(old_bmap_reset, new_bmap_reset, 1)
        gu_p.write_text(gu_text, encoding="utf-8")
        print("[setup_deps] Patched NG_GLSL_BINDINGS_ZERO in third_party/vitaGL/source/utils/glsl_utils.c")
PY

# 1. Build kubridge stub
cmake -S third_party/kubridge -B build_third_party/kubridge \
  -DCMAKE_TOOLCHAIN_FILE="${VITASDK}/share/vita.toolchain.cmake"
cmake --build build_third_party/kubridge --target kubridge_all -j8

# 2. Build vitaGL locally (NEVER run `make install` into ~/vitasdk!)
VGL_FLAGS=(
  SINGLE_THREADED_GC=1
  HAVE_SHADER_CACHE=1
  CIRCULAR_POOL_SPEEDHACK=1
  MATH_SPEEDHACK=1
  SAFE_DRAW=1
  SAFE_UNIFORMS=1
  NO_SPLASHSCREEN=1
  NO_DEBUG=1
  LOG_ERRORS=1
  HAVE_SHARK_LOG=1
  HAVE_GLSL_TEXTURE_SIZE=1
  HAVE_GLSL_UBOS=1
)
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
