# Never Gone (Android v1.0.9) — Shaders, Offline Flow, Audio, Video & Lua Systems Audit

**Milestone:** M0 (Analysis & Contracts)  
**Assets Audited:** `extracted/assets/obb0` (8,644 entries; 8,141 files; 594.2 MiB compressed / 647.2 MiB uncompressed)  
**Binary Audited:** `extracted/lib/armeabi-v7a/libcocos2dcpp.so` (Cocos2d-x 2.x + Lua 5.2.3 + Box2D + RapidJSON + FFmpeg)  
**Verdict:** **GO — ZERO NO-GO BLOCKERS.** All shader issues are cleanly solvable in `egl_shim.c`; the APK is an offline standalone single-player build (`NG_Single_Korea`) requiring **0 `.so` logic patches** (only the 66 `__kuser_*` patches documented in `analysis/M0_ELF_IMPORTS.md`).

---

## 1. Complete Shader Audit (16 OBB Shaders + 17 Embedded `cc*` + 5 Inline VS)

### 1.1 `CCGLProgram::compileShader` Behavior (CRITICAL)
Disassembly of `cocos2d::CCGLProgram::compileShader` (`0x536f54..0x536ff8`) shows:
1. For EVERY vertex/fragment shader, Cocos2d-x passes **3 source strings** to `glShaderSource`:
   - `[0]`: `"precision highp float;\n"` (`0x78cb3d`, VS) or `"precision mediump float;\n"` (`0x78cb55`, FS)
   - `[1]`: Built-in 195-byte Cocos2d-x uniform header (`0x78cb6f`):
     ```glsl
     uniform mat4 CC_PMatrix;
     uniform mat4 CC_MVMatrix;
     uniform mat4 CC_MVPMatrix;
     uniform vec4 CC_Time;
     uniform vec4 CC_SinTime;
     uniform vec4 CC_CosTime;
     uniform vec4 CC_Random01;
     //CC INCLUDES END
     ```
   - `[2]`: The shader body (either from `obb0` or an embedded `.rodata` string)
2. **ABORT ON COMPILE ERROR (`0x536fd8`):** If `glGetShaderiv(shader, GL_COMPILE_STATUS, &status)` returns `GL_FALSE`, `compileShader` dumps the source and calls **`abort()`**! Therefore, **every shader loaded at runtime MUST compile cleanly through vitaGL / `SceShaccCg`**.

---

### 1.2 Master Audit Matrix — All 16 Shader Files in `extracted/assets/obb0`

| # | OBB Path | Size | ELF Loader (`VA`) | Runtime Used? | Hard SceShaccCg Blockers | Warnings / Safety Fixes | Severity |
|---|---|---|---|---|---|---|---|
| 1 | `assets/gamescene_ui/WS_Soul/lightningBolt.vsh` | 275 B | `ClightningBoltSprite::initProgram` (`0x357a60`) | **Yes** | None | L10 int literals `vec4(a_position.xy,0,1)` → `0.0,1.0` | Low |
| 2 | `assets/gamescene_ui/WS_Soul/lightningBolt.fsh` | 268 B | `ClightningBoltSprite::initProgram` (`0x357a60`) | **Yes** | None | Clean GLSL ES 1.00 | Clean |
| 3 | `assets/shader/Blur.glsl` | 1,035 B | `ShaderBlur::initProgram` (`0x353e50`) | **Yes** | None | L31 div-by-zero `dir /= dist`; L18 `float samples[8]` const-index loop | Low |
| 4 | `assets/shader/Glow.glsl` | 3,109 B | `ShaderGlow::initProgram` (`0x354258`) | **Yes** | L32 `aryAttenuation[g_iFilterTime]` (non-literal `const int` size) | UTF-8 Chinese comments; L67–102 missing final `else` (uninit `gl_FragColor`); 19 tex fetches | **Medium** |
| 5 | `assets/shader/Grey.glsl` | 2,787 B | `ShaderGrey::initProgram` (`0x354618`) | **Yes** | None | Clean GLSL ES 1.00 (`RGBtoHSV`/`HSVtoRGB`) | Clean |
| 6 | `assets/shader/Negative.glsl` | 317 B | `ShaderNegative::initProgram` (`0x355024`) | **Yes** | None | Clean GLSL ES 1.00 | Clean |
| 7 | `assets/shader/PostProcessing.glsl` | 833 B | *None (0 ELF / 0 Lua refs)* | No | **INVALID UTF-8 (GB18030 `//曝光度` on L15)** | Strip comments / non-ASCII bytes defensively | **High** (if loaded) |
| 8 | `assets/shader/PostProcessingOrg.glsl` | 11,921 B | *None (0 ELF / 0 Lua refs)* | No | None | 327 B UTF-8 comments, 260-line commented block, dead uniforms | Low |
| 9 | `assets/shader/Ripple.glsl` | 1,019 B | `ShaderRipple::initProgram` (`0x355a34`) | **Yes** | **L21 `float distance` shadows Cg stdlib `distance()`** | L22 div-by-zero `toPixel / distance`; L23 2-arg `atan(y,x)` | **CRITICAL** |
| 10 | `assets/shader/adjObjColor.glsl` | 4,632 B | `ShaderPostProcessing::initProgram` (`0x3554fc`) | **Yes** | None | L2 UTF-8 Chinese comment; `uniform int` compares; empty `if` body | Low |
| 11 | `assets/shader/efx_blind.fsh` | 1,038 B | `BlindSprite::initWithFile` (`0x483eac`) | **Yes** | None | L17 `v_texCoord[0]` subscript (safer as `.x`); 2 samplers `texture0`/`texture1` | Low |
| 12 | `assets/shader/efx_blur.fsh` | 845 B | `BlurSprite` (`0x4849d0`) & `BloomSprite` (`0x4843e8`) | **Yes** | None | L13 int literals `vec4(0, 0, 0, 0)` → `0.0` | Low |
| 13 | `assets/shader/efx_brightness.fsh` | 615 B | `BloomSprite::initWithFile`/`Texture` (`0x484564`/`0x4843e8`) | **Yes** | **L9–10 illegal uniform initializers; L16 illegal `0.3f`/`0.59f`/`0.11f` suffixes** | Confirmed `BloomSprite` NEVER queries `intensity_offset`/`intensity_scale` via `glGetUniformLocation` → rewrite to `const float`! | **CRITICAL** |
| 14 | `assets/shader/efx_frost.fsh` | 2,126 B | `FrostSprite::initWithFile` (`0x484c60`) | **Yes** | **L9–11 illegal uniform initializers; L75 `vec3 noise(vec2 p)` collides with Cg `noise()`** | Confirmed `FrostSprite` NEVER queries `PixelX`/`PixelY`/`Freq` (only `pix_size` & `tex_noise`) → rewrite to `const float` + rename `noise` | **CRITICAL** |
| 15 | `assets/shader/efx_stream.fsh` | 1,331 B | `StreamSprite::initWithFile`/`SpriteFrame` (`0x4850a8`/`0x484d80`) | **Yes** | **L29–39 Cg reserved keyword `sample`; L24–33 stdlib shadow `distance`** | Subscript indexing `v_texCoord[0..1]`, `color[0..2]`, `texColor[0..3]`, `sample[0..3]` | **CRITICAL** |
| 16 | `assets/shader/water.fsh` | 1,489 B | *None (0 ELF / 0 Lua refs)* | No | **L13 `vec2(500,500)`; L52–53 `/ 500` float/int; L37 local `col` shadows fn `col()`; L69 scalar `dot(dx,dy)`** | Trailing-dot literals `3.`, `20.`, `400.`, `1.` | **CRITICAL** (if loaded) |

---

### 1.3 Line-by-Line Audit of All 16 `obb0` Shaders

1. **`assets/gamescene_ui/WS_Soul/lightningBolt.vsh` (15 lines)**
   - **L10:** `vec4 pos=vec4(a_position.xy,0,1);` — integer literals `0, 1` in `vec4(...)` constructor. While Cg often accepts numeric promotion in constructors, strict GLSL ES 1.00 / vitaGL translators prefer explicit floats: `vec4(a_position.xy, 0.0, 1.0)`.
   - Attributes: `a_position` (0), `a_color` (1), `a_texCoord` (2). Uses `CC_MVPMatrix`.
2. **`assets/gamescene_ui/WS_Soul/lightningBolt.fsh` (16 lines)**
   - Clean GLSL ES 1.00. Uses `CC_Texture0` (unit 0), `u_opacity`, `v_texCoord`, `v_color`.
3. **`assets/shader/Blur.glsl` (50 lines)**
   - **L18–26, L37–40:** `float samples[8];` initialized element-by-element and indexed in `for (int i = 0; i < 8; i++)` (constant loop bounds — unrollable by SceShaccCg).
   - **L30–31:** `float dist = length(dir); dir /= dist;` — division by zero (`NaN` artifact) when `v_texCoord == v_playerPos`. Guard `dir /= max(dist, 0.0001);`.
   - Uniforms: `u_texture`, `fSampleDist`, `fSampleStrength`, `v_playerPos`.
4. **`assets/shader/Glow.glsl` (103 lines)**
   - **L11, L12, L16, L17, L18, L43, L50, L51, L54, L57:** 144 bytes of UTF-8 Chinese comments — strip all `//` and `/* */` comments before passing to vitaGL.
   - **L11 & L32:** `const int g_iFilterTime = 9;` followed by `float aryAttenuation[g_iFilterTime];`. Some GLSL-to-Cg translators fail when an array dimension is a `const int` identifier rather than an integer literal; substitute `g_iFilterTime` → `9` (or keep `const int` after verifying, safest is literal `9`).
   - **L67–102:** `if (g_glowColorIdx == 0) ... else if (g_glowColorIdx == 8)` has **no trailing `else`**, leaving `gl_FragColor` potentially uninitialized in SceShaccCg static analysis. Initialize `gl_FragColor = vec4OrgColor;` before L67 (or append `else { gl_FragColor = vec4OrgColor; }`).
   - **Perf Note:** Executes 19 `texture2D` fetches per pixel when `g_glowColorIdx != 0` — watch GPU fill-rate on SGX543MP4+ if applied full-screen.
5. **`assets/shader/Grey.glsl` (151 lines)**
   - Pure GLSL ES 1.00 (`MinRGB`, `MaxRGB`, `RGBtoHSV`, `HSVtoRGB`, `mod(H, 360.0)/60.0`, `int i = int(H)`). All float literals have `.0`. Uniforms: `u_texture`, `SNumber`.
6. **`assets/shader/Negative.glsl` (16 lines)**
   - Clean GLSL ES 1.00. Uniforms: `u_texture`, `frequency`.
7. **`assets/shader/PostProcessing.glsl` (36 lines — unused)**
   - **L15:** `const float expfactor = 0.5;//曝光度` — encoded in **GB18030** (`0xc6 0xd8 ...`), which is **invalid UTF-8**! Stripping comments/non-ASCII bytes fixes it completely.
   - Helper `xposure` (L18–21) is unused; L26–28 empty `if(texColor.a == 0.0){}` is valid Cg.
8. **`assets/shader/PostProcessingOrg.glsl` (477 lines — unused)**
   - Contains 327 bytes of UTF-8 Chinese comments and a 260-line commented-out block (L216–474). Active `main()` only sets `gl_FragColor = texture2D(u_texture, vec2(v_texCoord.s, v_texCoord.t));`. Comment stripping eliminates all non-ASCII text and shrinks shader size by >60%.
9. **`assets/shader/Ripple.glsl` (44 lines)**
   - **L21, L22, L25, L26, L28, L31, L34 (CRITICAL):** Declares local variable `float distance = length(toPixel);` — **shadows Cg/GLSL built-in `distance(x, y)`**! SceShaccCg rejects or misparses identifiers shadowing stdlib functions. Rename identifier `distance` → `_ng_dist`.
   - **L22:** `vec2 direction = toPixel / distance;` — division by zero when `v_texCoord == center`. Guard `toPixel / max(_ng_dist, 0.0001)`.
   - **L23:** `float angle = atan(direction.y, direction.x);` — 2-argument GLSL `atan(y, x)` must translate to Cg `atan2(y, x)` (vitaGL's translator handles 2-arg `atan`, verify at M2/M3).
   - Uniforms: `u_texture`, `center`, `amplitude`, `frequency`, `phase`, `falloffR`.
10. **`assets/shader/adjObjColor.glsl` (213 lines — loaded by `ShaderPostProcessing`)**
    - **L2:** UTF-8 Chinese comment `//0.18 基色范围调整` — strip comments.
    - **L16–18:** `uniform int enableColorAdjust; uniform int blendColorAdjust; uniform int blendColorType;` — standard `glUniform1i` integer uniforms; valid in vitaGL.
    - **L152–154:** Empty `if(texColor.a == 0.0) {}` — valid.
11. **`assets/shader/efx_blind.fsh` (31 lines)**
    - **L17:** `float modPart = mod(v_texCoord[0], lineWidth);` — vector subscript `[0]` (safe to normalize `[0]`→`.x`, `[1]`→`.y`).
    - Uses 2 samplers: `texture0` (unit 0) and `texture1` (unit 1). Uniforms: `flag`, `lineWidth`, `offset`.
12. **`assets/shader/efx_blur.fsh` (28 lines)**
    - **L11:** `void main(void)` — valid.
    - **L13:** `vec4 sum = vec4(0, 0, 0, 0);` — rewrite integer literals to `vec4(0.0, 0.0, 0.0, 0.0)`.
    - Uniforms: `u_texture`, `pix_size`.
13. **`assets/shader/efx_brightness.fsh` (28 lines)**
    - **L9–10 (CRITICAL):**
      ```glsl
      uniform float intensity_offset = 1.0;
      uniform float intensity_scale = 2.0;
      ```
      Uniform initializers are **illegal in GLSL ES 1.00** (Section 4.3.5) and rejected by vitaGL / SceShaccCg! Disassembly of `BloomSprite::initWithTexture` (`0x4843e8`), `BloomSprite::initWithFile` (`0x484564`), `BloomSprite::draw` (`0x4840ec`), and `BloomSprite::update` (`0x484086`) confirms **neither uniform is EVER queried via `glGetUniformLocation`** (only `pix_size` on `efx_blur.fsh` is queried). **Fix:** Rewrite `uniform <type> <name> = <literal>;` → `const <type> <name> = <literal>;` so the exact intended defaults (`1.0`, `2.0`) are preserved! (Simply stripping `= 1.0` would leave them zero-initialized to `0.0`, turning the bloom pass black!)
    - **L16 (CRITICAL):** `float gray = dot(texColor.rgb, vec3(0.3f, 0.59f, 0.11f));` — trailing **`f`** float suffixes are **illegal in GLSL ES 1.00**! Strip `f`/`F` suffix from float literals → `vec3(0.3, 0.59, 0.11)`.
14. **`assets/shader/efx_frost.fsh` (109 lines)**
    - **L9–11 (CRITICAL):**
      ```glsl
      uniform float PixelX = 0.5;
      uniform float PixelY = 0.5;
      uniform float Freq = 0.115;
      ```
      Same illegal GLSL ES 1.00 uniform initializers! Disassembly of `FrostSprite::initWithFile` (`0x484c60`), `FrostSprite::draw` (`0x484afc`), and `FrostSprite::update` (`0x484ab8`) confirms `FrostSprite` ONLY queries `pix_size` and `tex_noise` — NEVER `PixelX`, `PixelY`, or `Freq`. **Fix:** Rewrite `uniform <type> <name> = <literal>;` → `const <type> <name> = <literal>;` to preserve `0.5`, `0.5`, `0.115`!
    - **L75 & L102 (CRITICAL):** `vec3 noise(vec2 p)` / `noise(Freq*uv).x` — **`noise` collides with Cg stdlib `noise()`**! Rename identifier `noise` → `_ng_noise`.
    - Uses 2 samplers (`u_texture` unit 0, `tex_noise` unit 1 bound to `noise_2d_std.png`).
15. **`assets/shader/efx_stream.fsh` (41 lines)**
    - **L29–39 (CRITICAL):** `vec4 sample = vec4(0.0,0.0,0.0,0.0); sample[0] = ...` — **`sample` is a RESERVED KEYWORD in Cg / `SceShaccCg`**! Instant compile failure (`abort()`). Rename identifier `sample` → `_ng_sample`.
    - **L24–33 (CRITICAL):** `float distance = abs(...)/1.414;` — shadows Cg stdlib `distance()`! Rename identifier `distance` → `_ng_dist`.
    - **L24, L30–39:** Vector subscripting `v_texCoord[0]`, `v_texCoord[1]`, `color[0..2]`, `texColor[0..3]`, `sample[0..3]` — rewrite constant subscripts `[0]→.x`, `[1]→.y`, `[2]→.z`, `[3]→.w` on known vector variables (or let Cg handle after keyword rename; `.xyzw` is cleaner and universally accepted).
    - **L27:** `1.0 - (1.0 / width) * distance` — safe as long as `StreamSprite` sets `width > 0`.
    - Uniforms: `u_texture`, `u_mask` (declared unused), `factor`, `width`, `offset`, `color`.
16. **`assets/shader/water.fsh` (72 lines — unused, 0 ELF / 0 Lua refs, handle defensively)**
    - **L13 (CRITICAL):** `const vec2 resolution = vec2(500, 500);` → `vec2(500.0, 500.0)`.
    - **L22, L28, L29, L69:** Trailing-dot float literals `3.`, `20.`, `400.`, `1.` → `3.0`, `20.0`, `400.0`, `1.0`.
    - **L33 & L37 (CRITICAL):** Function `float col(vec2 coord)` declares local `float col = 0.0;` (shadows own function name; illegal in Cg). Rename local `col` → `_ng_col_acc`.
    - **L52–53 (CRITICAL):** `p.x = v_texCoord.x / 500; p.y = v_texCoord.y / 500;` — illegal `float / int` implicit cast in GLSL ES 1.00! Rewrite `/ 500` → `/ 500.0`.
    - **L69 (CRITICAL):** `float alpha = 1.+dot(dx,dy)*intence;` where `dx` and `dy` are scalar `float`s — `dot(float, float)` is rejected by Cg! Rewrite `dot(dx,dy)` → `(dx * dy)`.

---

### 1.4 Audit of All 17 Embedded `cc*` Shaders & 5 Inline Vertex Shaders

All 17 global `cocos2d::cc*` shader pointers (`0x932744..0x932784`) and all 5 inline vertex shader strings (`0x773091`, `0x77f5ec`, `0x77f82e`, `0x780705`, `0x78092e`) in `libcocos2dcpp.so` were extracted verbatim and inspected:

| Group / Symbol | Pointer VA | Size | vitaGL / SceShaccCg Status | Notes |
|---|---|---|---|---|
| `ccPositionTextureColor_vert` (aliased by `ccPositionTextureA8Color_vert`) | `0x78bb4c` | 514 B | **Clean** | Standard MVP + color + texCoord |
| `ccPositionTextureColor_frag` | `0x78bd4f` | 321 B | **Clean** | `v_fragmentColor * texture2D(CC_Texture0, v_texCoord)` |
| `ccPositionTextureColorAlphaTest_frag` | `0x78b89e` | 685 B | **Clean** | Uses `discard;` (`texColor.a <= CC_alpha_value`) — supported in vitaGL/Cg |
| `ccPositionTextureA8Color_frag` | `0x78be91` | 457 B | **Clean** | Samples `.a` from `CC_Texture0` |
| `ccPositionTexture_vert` / `_frag` | `0x78c05b` / `0x78c1df` | 387 / 349 B | **Clean** | Standard textured quad |
| `ccPositionColor_vert` / `_frag` | `0x78c33d` / `0x78c4b8` | 378 / 241 B | **Clean** | Standard untextured vertex color |
| `ccPosition_uColor_vert` / `_frag` | `0x78c5aa` / `0x78c768` | 445 / 208 B | **Clean** | VS writes `gl_PointSize = u_pointSize;` (valid in vitaGL). Note: `CCShaderCache::loadDefaultShader` (`0x537d50`) binds `"aVertex"` on one shader while VS uses `a_position` — standard Cocos2d-x 2.x harmless quirk |
| `ccPositionTexture_uColor_vert` / `_frag` | `0x78b624` / `0x78b761` | 316 / 316 B | **Clean** | Standard uniform-color textured |
| `ccPositionColorLengthTexture_vert` / `_frag` | `0x78ab4f` / `0x78ae5c` | 780 / 921 B | **Clean** | `#extension GL_OES_standard_derivatives` is **already commented out** (`// #extension`); uses `step(0.0, 1.0 - length(v_texcoord))` |
| `ccExSwitchMask_frag` | `0x78b1f6` | 1,069 B | **Clean** | 2 samplers (`u_texture`, `u_mask`); no reserved keywords (`sample` substring was inside `sampler2D`) |
| `ccPositionTextureGray_frag` | `0x78c839` | 695 B | **Clean** | NTSC luminance `dot(col.rgb, vec3(0.299, 0.587, 0.114))` |
| 5 Inline Vertex Shaders (`Shader*`, `BlindSprite`, `BloomSprite`, `BlurSprite`, `FrostSprite`, `StreamSprite`) | `0x773091`, `0x77f5ec`, `0x77f82e`, `0x780705`, `0x78092e` | 482–2,000 B | **Clean** | Identical logic (whitespace variants): `gl_Position = CC_MVPMatrix * a_position; v_fragmentColor = a_color; v_texCoord = a_texCoord;` |

---

### 1.5 Exact GLSL Preprocessor Specification for `src/gl/egl_shim.c`

Intercept `glShaderSource(shader, count, strings, lengths)` in `src/gl/egl_shim.c`, concatenate all `count` chunks into a single NUL-terminated buffer, and run `ng_preprocess_glsl()` in the exact order below **before** passing the rewritten source to vitaGL (`vglShaderSource` / `glShaderSource`):

1. **Strip Comments & Non-ASCII Bytes (Pass 1):**
   - Remove `/* ... */` block comments and `// ... \n` line comments (preserve `\n` for line-number correlation).
   - Replace any remaining byte `>= 0x80` with `' '` (neutralizes GB18030 `PostProcessing.glsl` and UTF-8 Chinese comments in `Glow.glsl`, `adjObjColor.glsl`, `PostProcessingOrg.glsl`).
2. **Strip Illegal Float Literal Suffixes `f`/`F` (Pass 2):**
   - Match numeric float tokens `\b[0-9]+\.[0-9]*([eE][+-]?[0-9]+)?[fF]\b` (e.g. `0.3f`, `0.59f`, `0.11f` in `efx_brightness.fsh`) and strip the trailing `f`/`F`.
   - Normalize trailing-dot floats (`3.` → `3.0`, `20.` → `20.0`, `400.` → `400.0`, `1.` → `1.0`) so Cg never misreads `.` as swizzle/token boundary.
3. **Rewrite Illegal Uniform Initializers to `const` (Pass 3):**
   - Match `uniform\s+(float|int|bool|vec[234]|ivec[234])\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*([^;]+);` → rewrite to `const \1 \2 = \3;`.
   - Fixes `efx_brightness.fsh` (`intensity_offset = 1.0`, `intensity_scale = 2.0`) and `efx_frost.fsh` (`PixelX = 0.5`, `PixelY = 0.5`, `Freq = 0.115`) while preserving their exact non-zero defaults! (Verified via disassembly that zero `glGetUniformLocation` calls reference those 5 names.)
4. **Word-Boundary Reserved / Shadowed Identifier Renaming (Pass 4):**
   - Only replace whole identifiers (not preceded/followed by `[A-Za-z0-9_.]` — MUST NOT match `sampler2D` or `.sample`!).
   - **`sample`** → **`_ng_sample`** (fixes `efx_stream.fsh` Cg keyword error).
   - **`noise`** → **`_ng_noise`** when declared/called as user function (`vec3 noise(` / `noise(` in `efx_frost.fsh`).
   - **`distance`** → **`_ng_dist`** whenever `float distance` is declared in the same shader (`Ripple.glsl`, `efx_stream.fsh`; do NOT rename if shader calls stdlib `distance(a, b)` without declaring `float distance`).
5. **Fix Known Int-to-Float & Constructor / Array / Control-Flow Idioms (Pass 5):**
   - `vec4(a_position.xy,0,1)` → `vec4(a_position.xy, 0.0, 1.0)` (`lightningBolt.vsh`)
   - `vec4(0, 0, 0, 0)` → `vec4(0.0, 0.0, 0.0, 0.0)` (`efx_blur.fsh`)
   - `float aryAttenuation[g_iFilterTime];` → `float aryAttenuation[9];` (`Glow.glsl`)
   - In `Glow.glsl`: insert `gl_FragColor = vec4OrgColor;` immediately before `if(g_glowColorIdx == 0)` so all paths initialize `gl_FragColor`.
   - In `Blur.glsl` / `Ripple.glsl`: guard `dir /= dist;` → `dir /= max(dist, 0.0001);` and `toPixel / _ng_dist` → `toPixel / max(_ng_dist, 0.0001)`.
   - Defensive `water.fsh` rewrites (if ever loaded): `vec2(500, 500)` → `vec2(500.0, 500.0)`, `/ 500` → `/ 500.0`, `dot(dx,dy)` → `(dx * dy)`, local `float col = 0.0;` inside `float col(vec2 coord)` → `_ng_col_acc`.
6. **Diagnostic Safety Hook (`glCompileShader`):**
   - Immediately after forwarding to vitaGL's `glCompileShader`, check `GL_COMPILE_STATUS`. On any error, log the **exact preprocessed GLSL source** and vitaGL `glGetShaderInfoLog` to `ux0:data/nevergone/nevergone.log` BEFORE returning to `CCGLProgram::compileShader` (which calls `abort()`).

---

## 2. Offline / Single-Player / Network / DRM / IAB Verification

### 2.1 Edition Proof: Standalone Offline Build (`NG_Single_Korea`)
- Source paths embedded in `.rodata` show `/Users/<redacted>/Documents/svn/NG_Single_Korea/` — this APK is specifically the **offline single-player edition** of Never Gone.
- `extracted/AndroidManifest.xml` does **not even request `android.permission.INTERNET`**!

### 2.2 Disassembly-Verified Boot-to-Gameplay Flow (100% Offline)

Every hop from launch to active combat was verified by disassembling `libcocos2dcpp.so`:

1. **`AppDelegate::applicationDidFinishLaunching()` (`0x291ac0`):**
   - Calls `AppDelegate::AddAllSearchPath()` (`0x2915d8`), sets design resolution (`1136×640`), enables GL, starts `HelloWorld::scene()` (`0x2c7448`).
2. **`HelloWorld::ShowUI()` (`0x2c756c`) → `ManagementLayer::init()` (`0x2f723c`) → `ManagementLayer::initLoginLayer()`:**
   - Loads `Login/ALL_Loin.csv`, applies saved audio volumes (`NumEffectp`, `NumBMG`) if `haveSettings == true`.
   - Creates `ServerInteractionLayer` (which initializes Lua 5.2.3 via `StartLua.lua` — see §5, **zero network connect** because `G_bTest` is commented out).
   - Creates `SingleLoginLayer` + `TapToStart` (`0x2fcaf8`).
3. **OBB Check in `TapToStart::init()` (`0x2fcaf8`):**
   - Queries `CCUserDefault::getBoolForKey("main.9.com.hippiegame.nevergone.obb", false)`.
   - When `true` (provided by Vita `Cocos2dxHelper.getBoolForKey`), skips OBB extraction immediately and displays the "Tap to Start" prompt.
4. **Tap-to-Start → Offline Auto-Login (ZERO Network / ZERO JNI):**
   - User taps screen → `TapToStart::OnTapScreen()` → `AndroidSdkMgr::platformAutoLogin()` (`0x290b0c`) → `AndroidSdkLogin::autoLogin()` (`0x290734`).
   - Disassembly of `AndroidSdkLogin::autoLogin()` (`0x290734`) proves it **immediately calls `AndroidSdkMgr::platformLoginSuccess(-1, "")`** with ZERO sockets, ZERO HTTP, and ZERO JNI calls!
5. **Post-Login → Character Select / New Game (ZERO iCloud / ZERO Jailbreak Gate):**
   - `AndroidSdkMgr::platformLoginSuccess` → `ManagementLayer::androidSdkCallBack(0, ...)` → `TapToStart::OnLogin()` (`0x2fc454`) → calls `AppParameters::loadRes()` and `ManagementLayer::OnSelectCharacter()` (`0x2f7154`).
   - `ManagementLayer::OnSelectCharacter()` calls `HPGameCenter::isJailBreak()` (`0x2bd074`), which is compiled as **`movs r0, #1; bx lr`** (hardcoded `return true;`), jumping directly to `ManagementLayer::ReadIcloud()` (`0x2f7028`). *(Even on the `false` branch, `HPGameCenter::DownOrUpdata(true)` at `0x2bd05e` also jumps directly to `ReadIcloud()`!)*
   - `ManagementLayer::ReadIcloud()` (`0x2f7028`) reads **local disk** via `GameSaveData::LoadStandaloneHeroDataList()` (`0x33ba90`, opening `getWritablePath() + "DMG_%02d.sData"`):
     - If no save exists (`count <= 0`, `0x2f7058`): starts opening dialogue (`ManagementLayer::initOpeningDalogue()`, `0x2f62a0`) → new character creation & gameplay!
     - If save(s) exist (`count > 0`): skips cloud upload button (`isJailBreak() == 1`, `0x2f7070`), calls `ManagementLayer::GoToChooseRole()` (`0x2f6454`) + `GameSceneUI::showChooseHeroPane()` (`0x3d6a20`) → `ManagementLayer::GoToGameLayer()`.

### 2.3 `LogicManager::Single_*` Gameplay Progression Audit
All **22** `LogicManager::Single_*` methods in `libcocos2dcpp.so` (`0x2a0935..0x2a17d0`) operate **100% locally** on in-memory `MEPlayer` / `DataManager` state and persist via `GameSaveData::write()`:
- Active local gameplay handlers: `Single_RemoveItemFromBackpack`, `Single_EquipWeapon`, `Single_EquipmentDecompose`, `Single_MercenaryEquipDecompose`, `Single_EquipPart`, `Single_UpDownEquipPart`, `Single_EquipItem`, `Single_ReplaceBackpackItem`, `Single_LvUpArmbandEffect`, `Single_SureResetArmbandEffect`, `Single_BuyGold`, `Single_ResetArmbandEffect`.
- Empty 2-byte `bx lr` stubs (handled elsewhere locally): `Single_UseItem`, `Single_ForgeEquipment`, `Single_UpgradeEquipment`, `Single_BuyGoodsWithType`, `Single_EndlessBuyGoodsWithType`, `Single_SSBuyGoodsWithType`, `Single_SSTenBuyGoodsWithType`, `Single_BuyDiamond`, `Single_ResetAddHeroProperty`, `Single_EndlessAddHeroProperty`.
- `DataManager::loadOLGameSaveData(unsigned int)` (`0x29d1b4`) is a 4-byte no-op stub — online save loading is completely compiled out.

### 2.4 Network, HTTP, Sockets & IAB Audit
- **`CCHttpClient`:** `cocos2d::extension::CCHttpClient::send` has **0 callers** anywhere in `libcocos2dcpp.so`.
- **BSD Sockets (`socket`/`connect`):** Referenced only by dormant multiplayer classes (`P2PSock`, `SockClient`, `SockServer`, `sngSocketConnection`), OpenSSL `RAND_query_egd_bytes`, and statically-linked `libcurl`. None are invoked during single-player boot, character selection, combat, shop, or save/load.
- **Google Play IAB / `PaymentMgr` / `AndroidSdkPay`:**
  - `ManagementLayer::GoToGameLayer()` calls `PaymentMgr::ReqItemInfo()` → JNI `GooglePlayIABPlugin.ReqItemInfo(String)` (asynchronous fire-and-forget; never blocks gameplay).
  - `AndroidSdkPay::pay()` (`0x2913d8`) does not even call Google Play — it immediately tail-calls `AndroidSdkPay::payCallBack(0, productId)`.
  - `PaymentMgr::PayServerVerify()` (`0x2c3932`) does not contact any verification server — it immediately invokes `OnServerVerifyResult` → `PayEnd`.
  - **No Play Licensing (LVL), no SafetyNet, no online DRM check exists.**

> **Conclusion:** The game boots, enters single-player, creates characters, saves/loads progress, and progresses through gameplay **100% offline without server auth, IAB, or any `.so` game-logic patch** (only the 66 `__kuser_*` patches documented in `analysis/M0_ELF_IMPORTS.md` are needed).

### 2.5 Critical Storage & Asset-Loading Architecture (`OBB` + `CCFileUtilsAndroid`)
Disassembly of `AppDelegate::AddAllSearchPath` (`0x2915d8`), `TapToStart::init` (`0x2fcaf8`), `CCFileUtilsAndroid` (`0x53476e..0x534cc4`), and `GameSaveData` (`0x33a7aa..0x33e71c`) uncovered **three critical storage rules**:

1. **OBB Extraction Trap:** `TapToStart::init()` checks `CCUserDefault::getBoolForKey("main.9.com.hippiegame.nevergone.obb")`. If `false`, it tries to extract all 8,141 files (647 MiB) from the OBB into `getWritablePath() + "assets/"` and then `remove()`s the OBB. **Fix:** Return `JNI_TRUE` for this key from `Cocos2dxHelper.getBoolForKey`.
2. **`'/'` Absolute-Path Check & 60 Search Paths (CRITICAL `vt+0x64` Proof):**
   - `CCFileUtilsAndroid::isAbsolutePath` (`0x53476e`), `isFileExist` (`0x5347dc`), and `getFileData` (`0x534a60`) **all test `path[0] == '/'`** to distinguish filesystem files (`fopen`) from ZIP entries (`s_pZipFile`).
   - `AppDelegate::AddAllSearchPath()` (`0x291a20`) explicitly calls **`vt+0x64` = `CCFileUtilsAndroid::getWritablePath()` (`0x534950`)** — **NOT** `vt+0x40` (`getExternalFilesDir()`). It registers only 4 relative search paths (`Login/ChooseHero`, `Login/LoginScreenUI`, `gamescene_ui`, `gamescene_ui/SingleLogin_UI/actions`), and prefixes all **59 other asset subdirectories** (`player`, `shader`, `Map`, `Music`, `Effect`, etc.) with `getWritablePath() + "assets/"`!
   - **Important Interaction with Zero-Extraction Direct-OBB Mounting:** Because `getWritablePath()` MUST start with `'/'` (so `GameSaveData::write`'s `isFileExist` check at `0x33bef6` tests the real filesystem rather than `s_pZipFile`), all 59 search paths become `/nevergone/assets/<subdir>` (leading `'/'`), causing `isFileExist` and `getFileData` to call `fopen("/nevergone/assets/...")` instead of `s_pZipFile`! Therefore, to support **zero-extraction direct-OBB mounting** (repacked 4 KB-aligned STORED `main.9.com.hippiegame.nevergone.obb`), `dynlib.c`'s `fopen`/`fread`/`fseek`/`ftell`/`fclose` shim MUST either:
     - **(Option A — Recommended for zero-unpack direct-OBB):** Intercept `fopen("/nevergone/assets/<rel>", "r"/"rb")` and serve the matching `assets/<rel>` entry directly from the in-memory OBB central directory index (virtual `FILE*` backed by `pread` on the STORED 4 KB-aligned OBB), while routing all other `/nevergone/...` paths (saves `DMG_%02d.sData`, `DMG_%02d.sData.back`) to `ux0:data/nevergone/save/...`; **OR**
     - **(Option B — Unpacked fallback):** Unpack `obb0`'s `assets/` folder onto `ux0:data/nevergone/assets/` and translate `/nevergone/` → `ux0:data/nevergone/` in `dynlib.c`.
   - In **both** options, `nativeSetApkPath("ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb")` MUST still be called before `nativeInit` so `s_pZipFile` is non-NULL for the 4 relative search paths and direct relative `getFileData()` calls.
3. **Save Files (`GameSaveData`):**
   - Written to `getWritablePath() + "DMG_%02d.sData"` and `"DMG_%02d.sData.back"` (`ux0:data/nevergone/DMG_01.sData`) via `std::ofstream`/`std::ifstream` + XOR/byte-offset encoding (`GameSaveData::Encode`/`Decode`).
   - Embeds `lua_LGGDevice::getDeviceUUID()` (`Cocos2dxHelper.getUDID()`), so `getUDID()` **must** return a persistent ID across boots.

---

## 3. Audio Subsystem (`SimpleAudioEngine` JNI vs `OpenSLEngine`)

### 3.1 Active Runtime Audio Path: 100% JNI (`Cocos2dxHelper`)
Disassembly of `CocosDenshion::SimpleAudioEngine` (`0x549f84..0x54a124`) confirms:
- `SimpleAudioEngine::SimpleAudioEngine()` (`0x549f84`) calls `Cocos2dxHelper.getDeviceModel()` solely to log it — it **never** branches to `SimpleAudioEngineOpenSL`.
- Every `SimpleAudioEngine` method (`playBackgroundMusic`, `playEffect`, `preloadEffect`, `setEffectsVolume`, etc.) calls the `*JNI` wrappers (`0x54a250..0x54a702`), which dispatch all **21** audio methods to `org/cocos2dx/lib/Cocos2dxHelper`.
- Cross-reference scan of `.text`, `.rodata`, `.data.rel.ro`, and `.got` confirms **`SimpleAudioEngineOpenSL::sharedEngine` (`0x54b4f8`) has 0 callers** anywhere in `libcocos2dcpp.so`!

### 3.2 Complete Audit of Dormant `OpenSLEngine` (`0x54a770..0x54b698`)
Although unreachable in normal execution, `OpenSLEngine` is linked into `libcocos2dcpp.so`. Its exact dynamic dependency footprint (also cross-checked with `analysis/M0_ELF_IMPORTS.md`):
- **`dlopen` targets (2):** `"libOpenSLES.so"` (`0x54a770` via `getFuncPtr`/`getInterfaceID`), `"libandroid.so"` (`0x54abb2` in `OpenSLEngine::createEngine`).
- **`dlsym` symbols (11):**
  - From `libOpenSLES.so` (7): `slCreateEngine`, `SL_IID_ENGINE`, `SL_IID_ENVIRONMENTALREVERB`, `SL_IID_PLAY`, `SL_IID_SEEK`, `SL_IID_MUTESOLO`, `SL_IID_VOLUME` *(note `getInterfaceID` dereferences the returned `const SLInterfaceID*` pointer, so each `SL_IID_*` symbol must resolve to a valid pointer-to-GUID, not NULL!)*.
  - From `libandroid.so` (4): `AAssetManager_fromJava`, `AAssetManager_open`, `AAsset_openFileDescriptor`, `AAsset_close` *(called inside `getFileDescriptor` at `0x54a834` **without NULL checks** on `dlsym` results — if ever triggered, `dlsym` must return stub functions that return `NULL`/`-1`, causing `initAudioPlayer` at `0x54aada` to fall back to `fopen` cleanly)*.
- **OpenSL COM vtable slots invoked if ever called:**
  - `SLObjectItf`: `+0x00` (`Realize`), `+0x0c` (`GetInterface`), `+0x18` (`Destroy`)
  - `SLEngineItf`: `+0x08` (`CreateAudioPlayer`), `+0x1c` (`CreateOutputMix`)
  - `SLPlayItf`: `+0x00` (`SetPlayState`), `+0x04` (`GetPlayState`), `+0x08` (`RegisterCallback`), `+0x14` (`SetCallbackEventsMask`)
  - `SLSeekItf`: `+0x04` (`SetLoop`)
  - `SLVolumeItf`: `+0x00` (`SetVolumeLevel`)
- **Vita Recommendation:** Implement all game audio in `src/audio/vita_audio.c` behind the 21 `Cocos2dxHelper` JNI methods (100% coverage of all game BGM/SFX). Keep minimal non-crashing `dlopen`/`dlsym` stubs for `libOpenSLES.so` and `libandroid.so` in `dynlib.c` purely as defense-in-depth.

---

## 4. Video Subsystem (`TJ_P_01.playVideo` & `HPVideoSprite`)

There are two video mechanisms present in `libcocos2dcpp.so`:

### 4.1 Path 1 (ACTIVE): `GameScene::showCG` → `TJ_P_01.playVideo`
- **Call Chain:** `GameScene::showCG()` (`0x33f17c`) → `GameSceneUI::showVideo(int)` (`0x3d6bc8`) → JNI `com/hippiegame/nevergone/TJ_P_01.playVideo("enemy/enemy_video/enemy10_01.mp4")`.
- **Asset:** `assets/enemy/enemy_video/enemy10_01.mp4` (`3,243,990 B`, MPEG-4 Part 2 `mp4v` 1280×576@30fps yuv420p + AAC-LC 44.1 kHz stereo; **NOT H.264**, so Vita `SceAvPlayer` cannot decode the raw stream without transcoding) — this is the **only** video file in the entire APK/OBB!
- **Completion Contract (CRITICAL):**
  - `GameSceneUI::showVideo` sets `m_bIsPlayingVideo = true` (`[this + 0x1f8]`).
  - On Android, `TJ_P_01.onVideoFinish()` calls `Cocos2dxHelper.SendInfo("send info seccesfully!")` → `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` (`0x3d9610`) → **`GameSceneUI::sharedGameSceneUI()->playVideoDone()` (`0x3d8a1a`)**, which resets `m_bIsPlayingVideo` and resumes scene progression.
  - **Vita Implementation:** In M2/M3, `TJ_P_01.playVideo` shim immediately invokes `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` to skip cleanly without soft-locking. In M4, decode `enemy10_01.mp4` via `libffmpeg.so` + GL quad (or pre-transcode to H.264 for `SceAvPlayer`, with Cross/Start skip), then invoke `SendInfo`.

### 4.2 Path 2 (DORMANT): `cocos2d::HPVideoSprite` (`libffmpeg.so`)
- Disassembly of `HPVideoSprite` (`0x339ca0..0x33a72a`) shows an in-engine FFmpeg decoder using `libffmpeg.so` (`avformat_open_input` with custom `avio_alloc_context` reading from `CCFileUtils::getFileData`, `avcodec_decode_video2`, `sws_scale`, and `glTexImage2D` in `draw()`).
- Cross-reference scan across `.text`, `.rodata`, `.data.rel.ro`, and `.got` confirms **`HPVideoSprite::create` (`0x33a6f0`) has 0 callers** in `libcocos2dcpp.so` (and 0 references in Lua scripts).
- Even if ever invoked, `libffmpeg.so` is loaded first by our ELF loader and `glTexImage2D` works natively through `egl_shim.c` / vitaGL — zero blocker.

---

## 5. Lua 5.2.3 Scripting (`StartLua.lua`) & Asset Encryption

### 5.1 Transparent Asset Decryption (`cocos2d::Decode`)
- `CCFileUtilsAndroid::getFileData` (`0x534a60`) inspects the file extension and automatically invokes `cocos2d::Decode(in, len, out, 1)` (`0x534a40`) for `.png`, `.hpc`, `.csv`, and `.lua` files:
  ```c
  out[i] = (uint8_t)((in[i] ^ 1) - (i % 127));
  ```
- Because this runs inside `libcocos2dcpp.so` itself, **zero host decryption code is needed** — assets remain in their exact original encrypted form from `obb0`.

### 5.2 Lua 5.2.3 Entry (`ServerInteractionLayer::init` → `StartLua.lua`)
- `ServerInteractionLayer::init()` (`0x2fb290..0x2fbe60`) initializes `CCLuaEngine` (Lua 5.2.3 compiled into `libcocos2dcpp.so`) and executes `"assets/Script/Game/StartLua.lua"` (located at `assets/assets/Script/Game/StartLua.lua` in `obb0`, alongside 148 other `.lua` scripts).
- Decoded `StartLua.lua` audit confirms:
  1. `--G_bTest = true` is **commented out**, so `if G_bTest then g_UILogin:StartLoginRPC() end` **never executes** (no network login RPC on boot!).
  2. Loads `ShareLogic.require` and `Game.ClientRequire` via `CAddDoString` (C++ wrapper using `CCFileUtils::getFileData` + `cocos2d::Decode` + `luaL_loadbuffer`).
  3. Initializes `g_UIGameRPCManager:InitRpc()`, `g_UILoginRPCManager:InitRpc()`, `G_ConfigManager:Init()`, and `g_MainUI:InitUI()` entirely in-memory with zero sockets.
  4. Uses standard Lua 5.2.3 `goto Exit0` syntax and `os.date` (handled by `dynlib.c` `localtime`/`mktime`/`strftime`).

---

## 6. Go / No-Go Verdict & M1–M4 Risk Register

| Subsystem | Verdict | Blocker Count | Primary M1–M4 Mitigation |
|---|---|---|---|
| **Shaders (16 OBB + 22 ELF)** | **GO** | 0 | Implement 5-pass `ng_preprocess_glsl()` in `src/gl/egl_shim.c` (`sample`, `noise`, `distance`, uniform→`const`, `f`-suffix, int→float, GB18030/UTF-8 comment strip) + fail-loud compile log before `CCGLProgram`'s `abort()` |
| **Offline / Login / DRM / IAB** | **GO** | 0 | 100% offline `NG_Single_Korea` build; no server/IAB/DRM gate; 0 `.so` game-logic patches needed |
| **OBB & Save Storage** | **GO** | 0 | Return `JNI_TRUE` for `CCUserDefault("main.9.com.hippiegame.nevergone.obb")`; return `"/nevergone"` from `getCocos2dxWritablePath()` with `dynlib.c` `/nevergone/` → `ux0:data/nevergone/` translation; persist `getUDID()` for `GameSaveData` |
| **JNI & Text Rendering** | **GO** | 0 | Implement 65 static methods across 7 classes in FalsoJNI; use `pcs("aapcs")` on `nativeTouchesBegin/End`/`onSensorChanged` & FP JNI calls; bundle free TTF font + `stb_truetype` outputting premultiplied white `(a,a,a,a)` for `nativeInitBitmapDC`'s `ror #24` |
| **Audio** | **GO** | 0 | Implement 21 `Cocos2dxHelper` audio methods on `sceAudioOut`; keep dormant `libOpenSLES.so`/`libandroid.so` `dlsym` safety stubs |
| **Video & Lua 5.2.3** | **GO** | 0 | `TJ_P_01.playVideo` MUST invoke `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` (`playVideoDone`); `StartLua.lua` runs cleanly offline |

### Key Risks to Track in M1–M4
1. **Shader compile `abort()` on first draw of rare VFX (`Glow.glsl`, `Ripple.glsl`, `efx_*`):** Add an optional M2/M3 startup self-test or debug log in `egl_shim.c` that dumps full preprocessed source on any `glCompileShader` error before `abort()`.
2. **Font Coverage for CJK/Korean/English UI Text:** `obb0` contains 0 TTF files. Verify which language `SystemLanguage::ReturnSystemLanguage()` selects (`"en"` default) and ensure the bundled TTF covers all glyph ranges rendered by `CCLabelTTF` (Latin + punctuation + any CJK/Hangul if locale switched).
3. **`Glow.glsl` SGX543 Fill-Rate:** 19 texture fetches per fragment inside `Glow.glsl` and multi-pass `CCRenderTexture` inside `BloomSprite` could dip frame rate on Vita — profile in M4.
4. **OBB Unpack vs Direct-Mount Footprint:** Unpacking `obb0` into `ux0:data/nevergone/assets/` requires ~650 MiB of storage (8,141 files) on Vita's memory card, but avoids runtime DEFLATE decompression overhead on 5,106 compressed entries and matches Android's post-first-launch layout directly.
