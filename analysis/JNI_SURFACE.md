# Never Gone (Android v1.0.9) — JNI Surface & PS Vita Implementation Map

**Milestone:** M0 (Analysis & Contracts)  
**Target Binary:** `extracted/lib/armeabi-v7a/libcocos2dcpp.so` (Cocos2d-x 2.x + Lua 5.2.3)  
**DEX / Manifest:** `extracted/classes.dex` (`3,236,976 B`, DEX v035), `extracted/AndroidManifest.xml`  
**Excluded Mod Wrapper:** `libRMS.so`, `classes2.dex`, `com.fiveplay.mod.RMS.Recovery` (5play mod wrapper — ignored completely)

---

## 1. Executive Summary & APK Metadata

### 1.1 `AndroidManifest.xml` Summary
Decoded directly from the binary AXML in `extracted/AndroidManifest.xml`:

| Field | Value |
|---|---|
| Package | `com.hippiegame.nevergone` |
| `versionCode` / `versionName` | `9` / `1.0.9` |
| `minSdkVersion` / `targetSdkVersion` | `19` / `21` |
| `glEsVersion` | `0x00020000` (OpenGL ES 2.0) |
| Permissions | `android.permission.WAKE_LOCK`, `com.android.vending.BILLING` (**NO `android.permission.INTERNET`!**) |
| Application class | `com.hippiegame.nevergone.StartApp` |
| Launcher Activity | `com.hippiegame.nevergone.TJ_P_01` (extends `org.cocos2dx.lib.Cocos2dxActivity`, `screenOrientation="0"` landscape) |
| Excluded Wrapper Activity | `com.fiveplay.mod.RMS.Recovery` (5play mod wrapper — ignored) |

### 1.2 `classes.dex` vs `libcocos2dcpp.so` Cross-Check
- **`ACC_NATIVE` methods in `classes.dex`:** **27 total**:
  - **21** match exported `Java_*` symbols in `libcocos2dcpp.so`.
  - **6** belong to `com/ngds/cocos/GamepadBridge` (`onKeyDown`, `onKeyPressure`, `onKeyUp`, `onLeftStick`, `onRightStick`, `onStateEvent`) and have **0** exported symbols in `libcocos2dcpp.so` (the C++ `NGGamepadListener::onKeyDown`/`onKeyUp` methods at `0x2990a8` are empty `bx lr` stubs).
- **Duplicate legacy package in `classes.dex`:** `classes.dex` contains both `com/cocos2dx/org/TJ_P_01` (+ `VideoView`) and `com/hippiegame/nevergone/TJ_P_01`. Disassembly confirms `libcocos2dcpp.so` calls **`com/hippiegame/nevergone/TJ_P_01`** exclusively.
- **Complete C++ → Java JNI surface in `libcocos2dcpp.so`:**
  - **7 Java classes**, **65 unique static methods**
  - **0 instance methods** (`cocos2d::JniHelper::getMethodInfo` is defined at `0x536860` but has **0 callers**)
  - **0 Java fields** (`0` calls to `GetFieldID` or `GetStaticFieldID`)
  - **0 `RegisterNatives` calls** (all 21 `Java_*` exports use standard JNI symbol naming)
- **Critical Anomalies Discovered in `.so` vs `classes.dex`:**
  1. **4 methods queried by `.so` are MISSING from `classes.dex`** (on Android `GetStaticMethodID` returns `NULL` and C++ falls back to empty string/no-op):
     - `org/cocos2dx/lib/Cocos2dxHelper.getCocos2dxsExternalFilesDir()Ljava/lang/String;` *(note typo `Cocos2dxs`!)*
     - `org/cocos2dx/lib/Cocos2dxHelper.getCocos2dxPackageVersion()Ljava/lang/String;`
     - `org/cocos2dx/lib/Cocos2dxHelper.deletePath(Ljava/lang/String;)Z`
     - `org/cocos2dx/lib/Cocos2dxHelper.showUmengFeedback()V`
  2. **1 JNI signature mismatch:** `setAccelerometerIntervalJNI` (`0x535f54`) queries `org/cocos2dx/lib/Cocos2dxHelper.setAccelerometerInterval` with signature **`"(I)V"`**, whereas `classes.dex` declares **`"(F)V"`** (and C++ promotes `float` to `double` in `CallStaticVoidMethod` varargs). FalsoJNI must register **`"(I)V"`** (or both) as a no-op.
  3. **Cocos2d-x upstream typo preserved:** `org/cocos2dx/lib/Cocos2dxLocalStorage.destory()V` (spelled **`destory`**, not `destroy`).
  4. **3 `Java_*` exports take scalar `float`/`double` arguments** and **MUST** be invoked from hard-float Vita host code via `__attribute__((pcs("aapcs")))` function pointers: `nativeTouchesBegin`, `nativeTouchesEnd`, and `onSensorChanged`.

---

## 2. Complete C++ → Java JNI Surface (All 7 Classes, 65 Static Methods)

Every lookup in `libcocos2dcpp.so` goes through one of three helpers:
- `cocos2d::JniHelper::getStaticMethodInfo` (`0x536800`) — 43 call sites
- `SimpleAudioEngine` internal `getJNIStaticMethodInfo` (`0x54a124`, hardcoded class `"org/cocos2dx/lib/Cocos2dxHelper"`) — 21 call sites
- Direct `JNIEnv::FindClass` + `GetStaticMethodID` inside `OpenSLEngine`'s `getFileDescriptor` (`0x54a834`) — 1 call site (`getAssetManager`)

> **Softfp / `pcs("aapcs")` ABI Note for `FalsoJNI` (`src/jni/`):**  
> `libcocos2dcpp.so` is compiled softfp (`aapcs`). Every `JNIEnv` function pointer (`CallStaticFloatMethod`, `CallStaticDoubleMethod`, `CallStaticVoidMethod`, etc.) and every FalsoJNI thunk invoked from `.so` MUST use `__attribute__((pcs("aapcs")))` when returning or receiving `float`/`double`. Notice that in C varargs (`CallStatic*Method(env, cls, mid, ...)`), `float` arguments are promoted to `double` and passed in integer register pairs (`r0..r3`) / stack under `aapcs`, whereas `CallStatic*MethodV`/`A` passes `va_list`/`jvalue*`. Methods marked **`FP-ABI`** below carry `float` (`F`) or `double` (`D`) arguments or return values.

### 2.1 `org/cocos2dx/lib/Cocos2dxHelper` (50 Static Methods)

#### A. Paths, Device Info, Dialogs & Lifecycle (16 Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes / ABI |
|---|---|---|---|---|---|---|
| 1 | `getCocos2dxPackageName` | `()Ljava/lang/String;` | `getPackageNameJNI` (`0x535dd8`) | `CallStaticObjectMethod` | Yes | Returns `"com.hippiegame.nevergone"` |
| 2 | `getCocos2dxWritablePath` | `()Ljava/lang/String;` | `getFileDirectoryJNI` (`0x535e44`) | `CallStaticObjectMethod` | Yes | Back-end of `CCFileUtilsAndroid::getWritablePath()` (`0x534950`, appends `"/"`). **MUST start with `'/'`!** (See §4.2) |
| 3 | `getCocos2dxsExternalFilesDir` | `()Ljava/lang/String;` | `getExternalFilesDirJNI` (`0x5363e8`) | `CallStaticObjectMethod` | **NO** | Typo `Cocos2dxs` in `.so`; `CCFileUtilsAndroid::getExternalFilesDir()` (`0x534840`). Return `"/nevergone"` or `""` |
| 4 | `getCocos2dxExternalStorageDirectory` | `()Ljava/lang/String;` | `getExternalStorageDirectoryJNI` (`0x536454`) | `CallStaticObjectMethod` | Yes | `CCFileUtilsAndroid::getExternalStorageDirectory()` (`0x5348b0`) |
| 5 | `getCocos2dxUUID` | `()Ljava/lang/String;` | `getUUIDJNI` (`0x5364c0`) | `CallStaticObjectMethod` | Yes | Called by `AppParameters::gen_uuid()`. In DEX generates random UUID per call |
| 6 | `getUDID` | `()Ljava/lang/String;` | `getUDIDJNI` (`0x53652c`) | `CallStaticObjectMethod` | Yes | Called by `lua_LGGDevice::getDeviceUUID()` (`0x4c8250`) and **embedded in `GameSaveData::write()` (`0x33bf26`)!** Must be **persistent** across restarts |
| 7 | `getCocos2dxPackageVersion` | `()Ljava/lang/String;` | `getPackageVersionJNI` (`0x536598`) | `CallStaticObjectMethod` | **NO** | Return `"1.0.9"` |
| 8 | `getCurrentLanguage` | `()Ljava/lang/String;` | `getCurrentLanguageJNI` (`0x535eb0`) | `CallStaticObjectMethod` | Yes | Called by `CCApplication::getCurrentLanguage()`. Returns 2-letter ISO code (`"en"`, `"zh"`, `"ko"`, `"ja"`, etc.) |
| 9 | `getDeviceModel` | `()Ljava/lang/String;` | `SimpleAudioEngine::SimpleAudioEngine` (`0x549f84`) | `CallStaticObjectMethod` | Yes | Logged in `SimpleAudioEngine` ctor only (does not switch audio backend) |
| 10 | `getDPI` | `()I` | `getDPIJNI` (`0x536b4c`) | `CallStaticIntMethod` | Yes | Back-end of `CCDevice::getDPI()`. Note: on `Cocos2dxHelper`, NOT `Cocos2dxGLSurfaceView` |
| 11 | `getAssetManager` | `()Landroid/content/res/AssetManager;` | `getFileDescriptor` (`0x54a834`) | `CallStaticObjectMethod` | Yes | Only reachable if `OpenSLEngine` is invoked (dormant in runtime; return non-null dummy jobject if stubbed) |
| 12 | `deletePath` | `(Ljava/lang/String;)Z` | `CCFileUtilsAndroid::deletePath` (`0x5349c0`) | `CallStaticBooleanMethod` | **NO** | Recursive file/dir delete; return `JNI_TRUE` on success |
| 13 | `showDialog` | `(Ljava/lang/String;Ljava/lang/String;)V` | `showDialogJNI` (`0x535c98`) | `CallStaticVoidMethod` | Yes | Back-end of `CCMessageBox(msg, title)` (`0x53474c`). Log & no-op or Vita message dialog |
| 14 | `showEditTextDialog` | `(Ljava/lang/String;Ljava/lang/String;IIII)V` | `showEditTextDialogJNI` (`0x535d0c`) | `CallStaticVoidMethod` | Yes | Back-end of `CCEditBoxImplAndroid::openKeyboard`. Args: `(title, msg, inputMode, inputFlag, returnType, maxLength)`. Result returns via `nativeSetEditTextDialogResult` |
| 15 | `showUmengFeedback` | `()V` | `showUmengFeedbackJNI` (`0x536604`) | `CallStaticVoidMethod` | **NO** | Analytics/feedback SDK hook — safe no-op |
| 16 | `terminateProcess` | `()V` | `terminateProcessJNI` (`0x535da0`) | `CallStaticVoidMethod` | Yes | Exit app cleanly (`sceKernelExitProcess(0)`) |

#### B. Accelerometer (3 Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes / ABI |
|---|---|---|---|---|---|---|
| 17 | `enableAccelerometer` | `()V` | `enableAccelerometerJNI` (`0x535f1c`) | `CallStaticVoidMethod` | Yes | No-op (game does not require tilt controls) |
| 18 | `disableAccelerometer` | `()V` | `disableAccelerometerJNI` (`0x535fa4`) | `CallStaticVoidMethod` | Yes | No-op |
| 19 | `setAccelerometerInterval` | **`(I)V`** | `setAccelerometerIntervalJNI` (`0x535f54`) | `CallStaticVoidMethod` | **MISMATCH** (`(F)V` in DEX) | **Register `(I)V`!** C++ passes `(double)interval` in varargs; implement as no-op |

#### C. SharedPreferences / `CCUserDefault` (10 Methods)

All `cocos2d::CCUserDefault` reads and writes in `libcocos2dcpp.so` route 100% through these 10 JNI calls (zero XML file I/O on Android):

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | FP-ABI? | Notes |
|---|---|---|---|---|---|---|
| 20 | `getBoolForKey` | `(Ljava/lang/String;Z)Z` | `getBoolForKeyJNI` (`0x535fdc`) | `CallStaticBooleanMethod` | — | **CRITICAL:** Key `"main.9.com.hippiegame.nevergone.obb"` MUST return `JNI_TRUE` (see §4.2) |
| 21 | `getIntegerForKey` | `(Ljava/lang/String;I)I` | `getIntegerForKeyJNI` (`0x53603c`) | `CallStaticIntMethod` | — | Persistent KV lookup |
| 22 | `getFloatForKey` | `(Ljava/lang/String;F)F` | `getFloatForKeyJNI` (`0x536094`) | `CallStaticFloatMethod` | **FP-ABI** (`F` arg & ret) | Used by `ManagementLayer::init()` for `"NumEffectp"`, `"NumBMG"` |
| 23 | `getDoubleForKey` | `(Ljava/lang/String;D)D` | `getDoubleForKeyJNI` (`0x536100`) | `CallStaticDoubleMethod` | **FP-ABI** (`D` arg & ret) | Persistent KV lookup |
| 24 | `getStringForKey` | `(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;` | `getStringForKeyJNI` (`0x536158`) | `CallStaticObjectMethod` | — | Persistent KV lookup |
| 25 | `setBoolForKey` | `(Ljava/lang/String;Z)V` | `setBoolForKeyJNI` (`0x536220`) | `CallStaticVoidMethod` | — | Persist to `prefs.kv` |
| 26 | `setIntegerForKey` | `(Ljava/lang/String;I)V` | `setIntegerForKeyJNI` (`0x536274`) | `CallStaticVoidMethod` | — | Persist to `prefs.kv` |
| 27 | `setFloatForKey` | `(Ljava/lang/String;F)V` | `setFloatForKeyJNI` (`0x5362c8`) | `CallStaticVoidMethod` | **FP-ABI** (`F` arg) | Persist to `prefs.kv` |
| 28 | `setDoubleForKey` | `(Ljava/lang/String;D)V` | `setDoubleForKeyJNI` (`0x53632c`) | `CallStaticVoidMethod` | **FP-ABI** (`D` arg) | Persist to `prefs.kv` |
| 29 | `setStringForKey` | `(Ljava/lang/String;Ljava/lang/String;)V` | `setStringForKeyJNI` (`0x536384`) | `CallStaticVoidMethod` | — | Persist to `prefs.kv` |

#### D. Audio / `CocosDenshion::SimpleAudioEngine` (21 Methods)

All runtime BGM and SFX calls in `libcocos2dcpp.so` route 100% through these 21 static methods on `org/cocos2dx/lib/Cocos2dxHelper`:

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | FP-ABI? | Notes |
|---|---|---|---|---|---|---|
| 30 | `preloadBackgroundMusic` | `(Ljava/lang/String;)V` | `preloadBackgroundMusicJNI` (`0x54a250`) | `CallStaticVoidMethod` | — | Preload BGM track |
| 31 | `playBackgroundMusic` | `(Ljava/lang/String;Z)V` | `playBackgroundMusicJNI` (`0x54a294`) | `CallStaticVoidMethod` | — | `(path, isLoop)` |
| 32 | `stopBackgroundMusic` | `()V` | `stopBackgroundMusicJNI` (`0x54a2e0`) | `CallStaticVoidMethod` | — | Stop BGM |
| 33 | `pauseBackgroundMusic` | `()V` | `pauseBackgroundMusicJNI` (`0x54a310`) | `CallStaticVoidMethod` | — | Pause BGM |
| 34 | `resumeBackgroundMusic` | `()V` | `resumeBackgroundMusicJNI` (`0x54a340`) | `CallStaticVoidMethod` | — | Resume BGM |
| 35 | `rewindBackgroundMusic` | `()V` | `rewindBackgroundMusicJNI` (`0x54a370`) | `CallStaticVoidMethod` | — | Seek BGM to 0 |
| 36 | `isBackgroundMusicPlaying` | `()Z` | `isBackgroundMusicPlayingJNI` (`0x54a3a0`) | `CallStaticBooleanMethod` | — | Query BGM state |
| 37 | `getBackgroundMusicVolume` | `()F` | `getBackgroundMusicVolumeJNI` (`0x54a3d8`) | `CallStaticFloatMethod` | **FP-ABI** (`F` ret) | `0.0f..1.0f` |
| 38 | `setBackgroundMusicVolume` | `(F)V` | `setBackgroundMusicVolumeJNI` (`0x54a414`) | `CallStaticVoidMethod` | **FP-ABI** (`F` arg) | `0.0f..1.0f` |
| 39 | `playEffect` | `(Ljava/lang/String;Z)I` | `playEffectJNI` (`0x54a45c`) | `CallStaticIntMethod` | — | `(path, isLoop)` → returns `streamId` (`> 0`) |
| 40 | `stopEffect` | `(I)V` | `stopEffectJNI` (`0x54a4ac`) | `CallStaticVoidMethod` | — | Stop `streamId` |
| 41 | `end` | `()V` | `endJNI` (`0x54a4e0`) | `CallStaticVoidMethod` | — | Shutdown audio engine |
| 42 | `getEffectsVolume` | `()F` | `getEffectsVolumeJNI` (`0x54a510`) | `CallStaticFloatMethod` | **FP-ABI** (`F` ret) | `0.0f..1.0f` |
| 43 | `setEffectsVolume` | `(F)V` | `setEffectsVolumeJNI` (`0x54a54c`) | `CallStaticVoidMethod` | **FP-ABI** (`F` arg) | `0.0f..1.0f` |
| 44 | `preloadEffect` | `(Ljava/lang/String;)V` | `preloadEffectJNI` (`0x54a594`) | `CallStaticVoidMethod` | — | Cache SFX PCM/handle |
| 45 | `unloadEffect` | `(Ljava/lang/String;)V` | `unloadEffectJNI` (`0x54a5d8`) | `CallStaticVoidMethod` | — | Evict cached SFX |
| 46 | `pauseEffect` | `(I)V` | `pauseEffectJNI` (`0x54a61c`) | `CallStaticVoidMethod` | — | Pause `streamId` |
| 47 | `pauseAllEffects` | `()V` | `pauseAllEffectsJNI` (`0x54a650`) | `CallStaticVoidMethod` | — | Pause all active SFX |
| 48 | `resumeEffect` | `(I)V` | `resumeEffectJNI` (`0x54a680`) | `CallStaticVoidMethod` | — | Resume `streamId` |
| 49 | `resumeAllEffects` | `()V` | `resumeAllEffectsJNI` (`0x54a6b4`) | `CallStaticVoidMethod` | — | Resume all paused SFX |
| 50 | `stopAllEffects` | `()V` | `stopAllEffectsJNI` (`0x54a6e4`) | `CallStaticVoidMethod` | — | Stop all active SFX |

---

### 2.2 `org/cocos2dx/lib/Cocos2dxBitmap` (3 Static Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | FP-ABI? | Notes |
|---|---|---|---|---|---|---|
| 51 | `createTextBitmap` | `(Ljava/lang/String;Ljava/lang/String;IIII)V` | `CCImage::initWithString` (`0x535940`) | `CallStaticVoidMethod` | — | Args: `(text, fontName, fontSize, alignMask, width, height)`. MUST synchronously invoke `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC` |
| 52 | `getFontSizeAccordingHeight` | `(I)I` | `getFontSizeAccordingHeightJni` (`0x535aa0`) | `CallStaticIntMethod` | — | Called by `CCEditBoxImplAndroid::initWithSize` to pick font size matching edit box height |
| 53 | `getStringWithEllipsis` | `(Ljava/lang/String;FF)Ljava/lang/String;` | `getStringWithEllipsisJni` (`0x535ae4`) | `CallStaticObjectMethod` | **FP-ABI** (2 `F` args) | Args: `(str, maxWidth, fontSize)`. Truncates string with `"..."` to fit `maxWidth` |

---

### 2.3 `org/cocos2dx/lib/Cocos2dxLocalStorage` (5 Static Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes |
|---|---|---|---|---|---|---|
| 54 | `init` | `(Ljava/lang/String;Ljava/lang/String;)Z` | `localStorageInit` (`0x4af374`) | `CallStaticBooleanMethod` | Yes | Passes `(dbName, "data")`; return `JNI_TRUE` |
| 55 | `destory` | `()V` | `localStorageFree` (`0x4af450`) | `CallStaticVoidMethod` | Yes | **Exact typo `destory`!** Flush & close KV store |
| 56 | `setItem` | `(Ljava/lang/String;Ljava/lang/String;)V` | `localStorageSetItem` (`0x4af4a0`) | `CallStaticVoidMethod` | Yes | Store `(key, value)` |
| 57 | `getItem` | `(Ljava/lang/String;)Ljava/lang/String;` | `localStorageGetItem` (`0x4af504`) | `CallStaticObjectMethod` | Yes | Return `jstring` (empty `""` or `NULL` if absent; `jstring2string` handles `NULL` safely) |
| 58 | `removeItem` | `(Ljava/lang/String;)V` | `localStorageRemoveItem` (`0x4af580`) | `CallStaticVoidMethod` | Yes | Remove key |

---

### 2.4 `org/cocos2dx/lib/Cocos2dxGLSurfaceView` (2 Static Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes |
|---|---|---|---|---|---|---|
| 59 | `openIMEKeyboard` | `()V` | `openKeyboardJNI` (`0x536938`) | `CallStaticVoidMethod` | Yes | Trigger `SceImeDialog` (or no-op) + feed result via `nativeInsertText` |
| 60 | `closeIMEKeyboard` | `()V` | `closeKeyboardJNI` (`0x536974`) | `CallStaticVoidMethod` | Yes | Dismiss IME / no-op |

---

### 2.5 `org/cocos2dx/lib/Cocos2dxRenderer` (1 Static Method)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | FP-ABI? | Notes |
|---|---|---|---|---|---|---|
| 61 | `setAnimationInterval` | `(D)V` | `CCApplication::setAnimationInterval` (`0x534674`) | `CallStaticVoidMethod` | **FP-ABI** (`D` arg) | Receives interval in **seconds** (e.g. `1.0 / 60.0 = 0.016667`). Store target frame duration for Vita render loop pacing |

---

### 2.6 `com/hippiegame/nevergone/GooglePlayIABPlugin` (3 Static Methods)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes |
|---|---|---|---|---|---|---|
| 62 | `ReqItemInfo` | `(Ljava/lang/String;)V` | `PaymentInterface::ReqItemInfo` (`0x2c33d8`) | `CallStaticVoidMethod` | Yes | Space-separated SKU IDs; called non-blockingly from `ManagementLayer::GoToGameLayer`. Safe offline no-op |
| 63 | `PayStart` | `(Ljava/lang/String;Ljava/lang/String;)V` | `PaymentInterface::PayStart` (`0x2c3464`) | `CallStaticVoidMethod` | Yes | `(itemKey, orderId)`. Safe offline stub (optionally invoke `nativeOnFailed` if shop UI waits) |
| 64 | `PayEnd` | `(Ljava/lang/String;)V` | `PaymentInterface::PayEnd` (`0x2c34cc`) | `CallStaticVoidMethod` | Yes | `(itemKey)` consume receipt. Safe no-op |

---

### 2.7 `com/hippiegame/nevergone/TJ_P_01` (1 Static Method)

| # | Method Name | JNI Signature | `.so` Caller (`VA`) | `JNIEnv` Call | In DEX? | Notes |
|---|---|---|---|---|---|---|
| 65 | `playVideo` | `(Ljava/lang/String;)V` | `GameSceneUI::showVideo(int)` (`0x3d6bc8`) | `CallStaticVoidMethod` | Yes | Hardcoded path `"enemy/enemy_video/enemy10_01.mp4"`. **CRITICAL:** Must invoke `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` on completion so `GameSceneUI::playVideoDone()` clears `m_bIsPlayingVideo`! |

---

### 2.8 Required `JNIEnv` & `JavaVM` Function Table Slots
Verified directly from all indirect calls (`ldr ip, [r3, #off]; blx ip`) in `libcocos2dcpp.so`:

- **`JavaVM` (`JNIInvokeInterface`):** `GetEnv` (`+0x18`, requests `JNI_VERSION_1_4 = 0x00010004`), `AttachCurrentThread` (`+0x10`)
- **`JNIEnv` (`JNINativeInterface`):**
  - Class/Method lookup: `FindClass` (`+0x18`), `GetStaticMethodID` (`+0x1c4`)
  - Exception handling: `ExceptionCheck` (`+0x390`), `ExceptionClear` (`+0x44`), `ExceptionDescribe` (`+0x40`)
  - Local refs: `DeleteLocalRef` (`+0x5c`)
  - Static method calls: `CallStaticObjectMethod` (`+0x1c8`), `CallStaticBooleanMethod` (`+0x1d4`), `CallStaticIntMethod` (`+0x1f8`), `CallStaticFloatMethod` (`+0x210`), `CallStaticDoubleMethod` (`+0x21c`), `CallStaticVoidMethod` (`+0x234`)
  - Strings: `NewStringUTF` (`+0x29c`), `GetStringUTFChars` (`+0x2a4`), `ReleaseStringUTFChars` (`+0x2a8`), `GetStringUTFLength` (`+0x2a0`)
  - Arrays (used by `nativeInitBitmapDC`, `nativeSetEditTextDialogResult`, `nativeTouchesMove`, `nativeTouchesCancel`): `GetArrayLength` (`+0x2ac`), `GetByteArrayRegion` (`+0x320`), `GetIntArrayRegion` (`+0x330`), `GetFloatArrayRegion` (`+0x338`)

---

## 3. Complete Java → C++ Exported JNI Functions (All 22 Exports)

Every exported JNI entry point in `libcocos2dcpp.so` was disassembled and verified for exact argument count, types, softfp/hardfp ABI sensitivity, and internal behavior.

> **Calling Convention Rule (Hard-Float Vita Host → Soft-Float `.so`):**  
> Only **3** of the 22 exports take scalar `float`/`double` parameters (`#17`, `#18`, `#19`). Those **3** MUST be typed with `__attribute__((pcs("aapcs")))` on the Vita host side (passing `float` in `r0..r3`/stack instead of `s0..s3`). All other 19 exports take only pointers/`jint`/`jboolean`/`jobject` (including `nativeTouchesMove` and `nativeTouchesCancel`, which take `jintArray`/`jfloatArray` object pointers — NO scalar floats!).

| # | Exported Symbol | VA | Size | Exact C Prototype | `pcs("aapcs")` Needed? | Internal Behavior & Host Usage |
|---|---|---|---|---|---|---|
| 1 | `JNI_OnLoad` | `0x284698` | `16` | `jint JNI_OnLoad(JavaVM *vm, void *reserved)` | No | Calls `JniHelper::setJavaVM(vm)`; returns `JNI_VERSION_1_4` (`0x10004`). **Call #1 at boot.** |
| 2 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeInit` | `0x2846a8` | `136` | `void ...(JNIEnv *env, jobject thiz, jint w, jint h)` | No | First call (after GL context init): sets `CCEGLView::setFrameSize(w, h)`, allocates `new AppDelegate()`, calls `CCApplication::sharedApplication()->run()`. Subsequent calls reload GL shaders/textures (`CCNotificationCenter` foreground). **Call #3 at boot with `(960, 544)`.** |
| 3 | `Java_com_hippiegame_nevergone_GooglePlayIABPlugin_nativeOnFailed` | `0x2c337c` | `88` | `void ...(JNIEnv *env, jclass cls, jstring itemKey, jstring info)` | No | Calls `PaymentMgr::GetInstance()->OnFailed(itemKey, info)`. Optional callback if `PayStart` fails. |
| 4 | `Java_com_hippiegame_nevergone_GooglePlayIABPlugin_nativeOnPurchased` | `0x2c351c` | `176` | `void ...(JNIEnv *env, jclass cls, jstring jsonPurchaseInfo, jstring sig)` | No | Parses `"productId"` via `rapidjson`, calls `PaymentMgr::OnPurchased(productId, json, sig)`. Unused offline. |
| 5 | `Java_com_hippiegame_nevergone_GooglePlayIABPlugin_nativeOnRestore` | `0x2c35cc` | `176` | `void ...(JNIEnv *env, jclass cls, jstring jsonPurchaseInfo, jstring sig)` | No | Parses `"productId"` via `rapidjson`, calls `PaymentMgr::OnRestore(productId, json, sig)`. Unused offline. |
| 6 | `Java_com_hippiegame_nevergone_GooglePlayIABPlugin_nativeOnReceiveItemInfo` | `0x2c3820` | `40` | `void ...(JNIEnv *env, jclass cls, jstring jsonSkuDetail)` | No | Parses JSON array `[{productId, title, description, price}]` into `PaymentMgr::AddItemInfo`. Unused offline. |
| 7 | `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` | `0x3d9610` | `14` | `void ...(JNIEnv *env, jclass cls, jstring msg)` | No | Ignores `msg`; tail-calls `GameSceneUI::sharedGameSceneUI()->playVideoDone()` (`0x3d8a1a`). **MUST be called by `TJ_P_01.playVideo` shim upon video finish/skip!** |
| 8 | `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC` | `0x5359fc` | `134` | `void ...(JNIEnv *env, jclass cls, jint w, jint h, jbyteArray pixels)` | No | Allocates `w * h * 4` buffer in static `BitmapDC`, copies via `GetByteArrayRegion`, then rotates EVERY 32-bit word via **`ror #24`** (`0x535a6a`). **Called synchronously inside `Cocos2dxBitmap.createTextBitmap`.** |
| 9 | `Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath` | `0x535bdc` | `40` | `void ...(JNIEnv *env, jclass cls, jstring path)` | No | Stores `s_apkPath` (`0x941aec`) opened by `CCFileUtils::sharedFileUtils()` as `ZipFile(s_apkPath, "assets/")`. **Call #2 at boot (BEFORE `nativeInit`!).** |
| 10 | `Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetEditTextDialogResult` | `0x535c04` | `148` | `void ...(JNIEnv *env, jclass cls, jbyteArray utf8Bytes)` | No | Copies `utf8Bytes` via `GetByteArrayRegion` and invokes stored `EditTextCallback(str, ctx)`. Called when `showEditTextDialog` completes. |
| 11 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeRender` | `0x53663c` | `16` | `void ...(JNIEnv *env, jclass cls)` | No | Calls `CCDirector::sharedDirector()->mainLoop()`. **Call once per frame before `eglSwapBuffers`/`vglSwapBuffers`.** |
| 12 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeOnPause` | `0x53664c` | `36` | `void ...(JNIEnv *env, jclass cls)` | No | Calls `CCDirector::pause()` + `CCApplication::applicationDidEnterBackground()`. Call on Vita suspend/background. |
| 13 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeOnResume` | `0x536670` | `22` | `void ...(JNIEnv *env, jclass cls)` | No | Calls `CCDirector::resume()` + `CCApplication::applicationWillEnterForeground()`. Call on Vita resume. |
| 14 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeInsertText` | `0x536686` | `58` | `void ...(JNIEnv *env, jclass cls, jstring text)` | No | Dispatches UTF-8 text to `CCIMEDispatcher::dispatchInsertText`. |
| 15 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeDeleteBackward` | `0x5366c0` | `16` | `void ...(JNIEnv *env, jclass cls)` | No | Dispatches backspace to `CCIMEDispatcher::dispatchDeleteBackward`. |
| 16 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeGetContentText` | `0x5366d0` | `64` | `jstring ...(JNIEnv *env, jclass cls)` | No | Returns current IME text via `JavaVM::GetEnv(1.4)->NewStringUTF`. |
| 17 | `Java_org_cocos2dx_lib_Cocos2dxAccelerometer_onSensorChanged` | `0x536710` | `84` | `void ...(JNIEnv *env, jclass cls, jfloat x, jfloat y, jfloat z, jlong ts)` | **YES (`pcs("aapcs")`)** | Feeds accelerometer `(x, y, z, ts)` to `CCAccelerometer`. Unused on Vita. |
| 18 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesBegin` | `0x5369cc` | `32` | `void ...(JNIEnv *env, jclass cls, jint id, jfloat x, jfloat y)` | **YES (`pcs("aapcs")`)** | Calls `CCEGLView::handleTouchesBegin(1, &id, &x, &y)`. Coordinates in screen pixels (`0..960`, `0..544`, top-left origin). |
| 19 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesEnd` | `0x5369ec` | `32` | `void ...(JNIEnv *env, jclass cls, jint id, jfloat x, jfloat y)` | **YES (`pcs("aapcs")`)** | Calls `CCEGLView::handleTouchesEnd(1, &id, &x, &y)`. |
| 20 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesMove` | `0x536a0c` | `136` | `void ...(JNIEnv *env, jclass cls, jintArray ids, jfloatArray xs, jfloatArray ys)` | No | Reads `n = GetArrayLength(ids)`, extracts via `GetIntArrayRegion`/`GetFloatArrayRegion`, calls `CCEGLView::handleTouchesMove(n, ids, xs, ys)`. |
| 21 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesCancel` | `0x536a94` | `136` | `void ...(JNIEnv *env, jclass cls, jintArray ids, jfloatArray xs, jfloatArray ys)` | No | Same array extraction, calls `CCEGLView::handleTouchesCancel(n, ids, xs, ys)`. |
| 22 | `Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeKeyDown` | `0x536b1c` | `46` | `jboolean ...(JNIEnv *env, jclass cls, jint keyCode)` | No | Dispatches Android `KEYCODE_BACK (4)` → `kTypeBackClicked (1)` and `KEYCODE_MENU (82)` → `kTypeMenuClicked (2)` to `CCKeypadDispatcher`; returns `JNI_FALSE` for all other keyCodes. |

### 3.1 Exact Host Boot & Frame Call Sequence
```text
1. Load libffmpeg.so -> Load libcocos2dcpp.so (apply 66 __kuser_* patches + init_array)
2. Initialize vitaGL / EGL surface (960 x 544)
3. JNI_OnLoad(&g_jvm, NULL)                                    // sets JniHelper::s_psJavaVM
4. Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath(     // sets s_apkPath BEFORE CCFileUtils init!
       &g_env, NULL, jstr("ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb"))
5. Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeInit(          // creates AppDelegate & runs applicationDidFinishLaunching()
       &g_env, NULL, 960, 544)
6. Main loop (every frame):
   a. Poll SceTouchData + SceCtrlData -> dispatch nativeTouchesBegin/Move/End/Cancel + nativeKeyDown
   b. Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeRender(&g_env, NULL)
   c. vglSwapBuffers(GL_FALSE)
```

---

## 4. Detailed PS Vita Implementation Plan (Per JNI Surface)

### 4.1 `Cocos2dxBitmap` (`stb_truetype` Text Rasterizer)

**Critical Asset Fact:** There are **0** `.ttf`/`.otf`/`.fnt` files in `extracted/assets/` or `extracted/assets/obb0`! Android `Cocos2dxBitmap.java` calls `Typeface.create(fontName, Typeface.NORMAL)` using Android system fonts.  
**Solution:** Bundle a free, permissively licensed TTF font (e.g., Liberation Sans / Noto Sans / Droid Sans Fallback — ideally with Latin + basic CJK/Korean fallback if localized strings appear) inside `app0:assets/font.ttf` (or compiled-in C array) and rasterize via **`stb_truetype.h`**.

#### A. `createTextBitmap(text, fontName, fontSize, alignMask, width, height)`
1. **Input Decoding:** Extract UTF-8 `text`, `fontSize` (clamped to `>= 8`), requested box `(width, height)` (`0` means auto-size to measured text bounds), and `alignMask`.
2. **Exact Alignment Mask (`ETextAlign`, verified in `CCTexture2D::initWithString` at `0x543996..0x5439ec`):**
   - Horizontal (`alignMask & 0x0F`): `1 = LEFT`, `2 = RIGHT`, `3 = CENTER`
   - Vertical (`alignMask & 0xF0`): `0x10 = TOP`, `0x20 = BOTTOM`, `0x30 = CENTER`
   - Combined examples: `0x11 = TopLeft`, `0x13 = TopCenter`, `0x12 = TopRight`, `0x31 = CenterLeft`, `0x33 = Center`, `0x32 = CenterRight`, `0x21 = BottomLeft`, `0x23 = BottomCenter`, `0x22 = BottomRight`.
3. **Line Layout & Wrapping:** Split on `'\n'`; if `width > 0`, word-wrap (and break long CJK runs by codepoint width) to `width`. Measure exact pixel dimensions `(outW, outH)` (if `width == 0` use max line width; if `height == 0` use `numLines * lineHeight`; enforce `outW >= 1, outH >= 1`).
4. **CRITICAL Pixel Byte Order Proof (`nativeInitBitmapDC` `ror #24` at `0x535a6a`):**
   - `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC` (`0x5359fc..0x535a7e`) copies `outW * outH * 4` bytes via `GetByteArrayRegion`, then executes on every 32-bit word:
     ```asm
     535a60: ldr.w  sl, [r7]
     535a6a: mov.w  r3, sl, ror #24   ; r3 = (sl >> 24) | (sl << 8) == ROL 8
     535a6e: str.w  r3, [r7], #4
     ```
   - Mapping on little-endian bytes: input `[b0, b1, b2, b3]` → output **`[b3, b0, b1, b2]`**.
   - `CCImage::initWithString` (`0x5359dc..0x5359e0`) marks `m_bHasAlpha = 1` (`+0x20`) and **`m_bPreMulti = 1` (`+0x21`)**.
   - `CCTexture2D::initPremultipliedATextureWithImage` (`0x543764..0x54391c`) reads `m_pData` as standard little-endian RGBA8888 **`[R, G, B, A]`** (`0xAABBGGRR`).
   - **Therefore:**
     - For white text (Cocos2d-x 2.x `CCLabelTTF` always renders white text and applies tint color in the sprite shader), write **premultiplied white RGBA `(a, a, a, a)`** for each pixel where `a` is the 8-bit `stb_truetype` glyph coverage (`0..255`). Because all 4 bytes equal `a`, `[a, a, a, a]` is **both** premultiplied white **and** invariant under `ror #24`!
     - **WARNING:** NEVER write un-premultiplied `[255, 255, 255, a]`! `ror #24` would transform `[255, 255, 255, a]` into `[a, 255, 255, 255]`, making every background pixel solid opaque white (`A = 255`)!
     - If non-white `(r, g, b, a)` premultiplied pixels are ever emitted, pack bytes as `[g, b, a, r]` so `ror #24` yields exact `[r, g, b, a]`.
5. **Callback:** Wrap the `outW * outH * 4` pixel buffer in a FalsoJNI `jbyteArray` and synchronously call:
   `Java_org_cocos2dx_lib_Cocos2dxBitmap_nativeInitBitmapDC(env, NULL, outW, outH, jbytes)`.

#### B. `getFontSizeAccordingHeight(int height)` & `getStringWithEllipsis(str, maxWidth, fontSize)`
- `getFontSizeAccordingHeight(height)`: Mirror `Cocos2dxBitmap.java` — binary/linear search integer font size (`1..height`) whose `stb_truetype` ascent-descent fits `height` (quick approximation: `max(1, (int)(height * 0.75f))` or exact `stbtt_GetFontVMetrics` scaling).
- `getStringWithEllipsis(str, maxWidth, fontSize)`: Measure UTF-8 advance width with `stbtt_GetCodepointHMetrics`; if total width `<= maxWidth`, return `str` unchanged; otherwise trim trailing UTF-8 codepoints until `width + ellipsisWidth <= maxWidth` and append `"..."`.

---

### 4.2 `Cocos2dxHelper` (Paths, Preferences, UUID, Audio, System)

#### A. CRITICAL Path Architecture (`/` Prefix Requirement!)
Disassembly of `CCFileUtilsAndroid` revealed a **mandatory POSIX path contract** that directly dictates Vita path design:
- `CCFileUtilsAndroid::isAbsolutePath` (`0x53476e`), `CCFileUtilsAndroid::isFileExist` (`0x5347dc`), and `CCFileUtilsAndroid::getFileData` (`0x534a60`) **ALL branch on `path[0] == '/'`**!
  - `path[0] == '/'` → direct filesystem `fopen(path, ...)`
  - `path[0] != '/'` → treated as relative and looked up inside `s_pZipFile` (`ZipFile(s_apkPath, "assets/")`)!
- Furthermore, `AppDelegate::AddAllSearchPath()` (`0x2915d8..0x291ab8`) calls `CCFileUtils::getWritablePath()` + `"assets"`, and registers **60 search paths** (`<writable>assets` + 59 subdirectories like `<writable>assets/shader`, `<writable>assets/player`, `<writable>assets/Map`, etc.).
- And `GameSaveData::LoadStandaloneHeroDataList` (`0x33ba90`), `GameSaveData::write` (`0x33be38`), and `GameSaveData::read` (`0x33e690`) all build `getWritablePath() + "DMG_%02d.sData"` (plus `DMG_%02d.sData.back`), calling both `CCFileUtils::isFileExist()` and C++ `std::ifstream`/`std::ofstream`!

**Exact Vita Implementation:**
1. **`getCocos2dxWritablePath()`** returns **`"/nevergone"`** (`CCFileUtilsAndroid::getWritablePath` appends `"/"` → `"/nevergone/"`, which starts with `'/'`!).
2. **`getCocos2dxsExternalFilesDir()`** and **`getCocos2dxExternalStorageDirectory()`** return **`"/nevergone"`** (for consistency).
3. **`dynlib.c` POSIX I/O shim** (`fopen`, `open`, `stat`, `access`, `mkdir`, `remove`, `rename`, `opendir`) translates any path starting with `"/nevergone/"` (or `"/nevergone"`) → **`"ux0:data/nevergone/"`**!
   - Game saves land cleanly at `ux0:data/nevergone/DMG_01.sData` and `DMG_01.sData.back`.
   - Unpacked assets (matching Android post-first-launch layout) live at `ux0:data/nevergone/assets/...` (or if serving directly from `obb0` without unpacking, `dynlib.c` can intercept `/nevergone/assets/*` via a ZIP reader — see `analysis/M0_SYSTEMS.md` §2.5).
4. **`nativeSetApkPath(...)`** MUST still be called at boot with a valid readable ZIP path (e.g., `"ux0:data/nevergone/main.9.com.hippiegame.nevergone.obb"` — `CCFileUtils::sharedFileUtils()` calls `unzOpen`→`fopen` directly, which accepts `ux0:`!), so `s_pZipFile` is never `NULL` when `isFileExist` probes the 4 relative search paths (`Login/ChooseHero`, `Login/LoginScreenUI`, `gamescene_ui`, `gamescene_ui/SingleLogin_UI/actions`).

#### B. SharedPreferences (`CCUserDefault`) & OBB Skip Flag
- Back all 10 `get/set{Bool,Integer,Float,Double,String}ForKey` methods with a simple line-based or binary key-value file at `ux0:data/nevergone/save/prefs.kv` (loaded once into memory at boot, flushed atomically on `set*`).
- **CRITICAL BOOT REQUIREMENT:** For key **`"main.9.com.hippiegame.nevergone.obb"`**, `getBoolForKey` **MUST return `JNI_TRUE`** (pre-seeded or hard-returned when assets are pre-staged/OBB-mounted). Otherwise `TapToStart::init()` (`0x2fcaf8`) spawns an extraction thread that tries to decompress all 8,141 files (647 MiB) onto disk and then `remove()`s the OBB file!

#### C. Persistent Device UUID (`getUDID` / `getCocos2dxUUID`)
- `GameSaveData::write()` (`0x33bf26`) calls `lua_LGGDevice::getDeviceUUID()` → `Cocos2dxHelper.getUDID()` and embeds the UUID inside `DMG_%02d.sData`.
- Implementation: On first run, generate a stable 32-hex / RFC-4122 UUID (e.g., formatted from `sceKernelGetOpenPsId` or random bytes) and persist it in `ux0:data/nevergone/save/device_id.txt`. Return this identical UUID on every subsequent boot for `getUDID()` (and generate/return UUID for `getCocos2dxUUID()`).

#### D. Audio (`SimpleAudioEngine` — 21 JNI Methods)
- Implement in `src/audio/vita_audio.c` backed by `sceAudioOut` (1 BGM streaming port + multi-voice SFX mixer port, 48 kHz / 44.1 kHz stereo S16LE).
- Resolve relative audio paths against `ux0:data/nevergone/assets/` (or `obb0` ZIP) — audio files in OBB are `.mp3`/`.ogg`/`.wav` (use `dr_mp3`/`stb_vorbis`/`dr_wav` or `libffmpeg.so` decoders; note `SimpleAudioEngine` audio files are NOT encrypted by `cocos2d::Decode`, which only decrypts `.png`/`.hpc`/`.csv`/`.lua`).
- Track `bgmVolume` (`float`, default `1.0f`), `sfxVolume` (`float`, default `1.0f`), `bgmPlaying` (`bool`), and active SFX voice IDs (`1..N`) for pause/resume/stop per ID and globally.

#### E. Misc `Cocos2dxHelper` Methods
- `getCocos2dxPackageName()` → `"com.hippiegame.nevergone"`
- `getCocos2dxPackageVersion()` → `"1.0.9"`
- `getDeviceModel()` → `"PSVita"`
- `getDPI()` → `220` (Vita native PPI is 220.6)
- `getCurrentLanguage()` → map `sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG)` to `"en"`, `"zh"`, `"ko"`, `"ja"`, `"fr"`, `"de"`, `"es"`, `"it"`, `"ru"` (default `"en"`)
- `deletePath(path)` → translate `/nevergone/` → `ux0:data/nevergone/`, recursively `unlink`/`rmdir`, return `JNI_TRUE`
- `showDialog(title, msg)` → log to `nevergone.log` (and optionally `sceMsgDialog`)
- `showEditTextDialog(...)` → invoke `SceImeDialog` (or return default text `"Player"` in M2 bringup) and deliver UTF-8 bytes to `Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetEditTextDialogResult`
- `terminateProcess()` → flush prefs & `sceKernelExitProcess(0)`
- `enableAccelerometer` / `disableAccelerometer` / `setAccelerometerInterval(I)V` / `showUmengFeedback` → no-ops
- `getAssetManager()` → return static non-null dummy jobject `(jobject)0x1000` (only needed if dormant OpenSL path is ever triggered)

---

### 4.3 `Cocos2dxLocalStorage`, `Cocos2dxGLSurfaceView`, `Cocos2dxRenderer`
- **`Cocos2dxLocalStorage`:** Back `init(dbName, tableName)` / `destory()` / `setItem(k, v)` / `getItem(k)` / `removeItem(k)` with a persistent key-value file `ux0:data/nevergone/save/localstorage.kv`. Return `JNI_TRUE` from `init`.
- **`Cocos2dxGLSurfaceView`:** `openIMEKeyboard()` / `closeIMEKeyboard()` → log / wire to `SceImeDialog` → `nativeInsertText` / `nativeDeleteBackward`.
- **`Cocos2dxRenderer.setAnimationInterval(double sec)`:** Store `g_target_frame_us = (uint64_t)(sec * 1e6)` (clamp to `16667..100000` µs) for optional frame pacing alongside vsync.

---

### 4.4 `GooglePlayIABPlugin` & `TJ_P_01`
- **`GooglePlayIABPlugin`:**
  - `ReqItemInfo(skus)`: Log and return immediately (non-blocking; never blocks boot or gameplay).
  - `PayStart(itemKey, orderId)`: Log; optionally call `Java_com_hippiegame_nevergone_GooglePlayIABPlugin_nativeOnFailed(env, NULL, itemKey, "Offline")` so any waiting shop dialog dismisses cleanly.
  - `PayEnd(itemKey)`: Log and return.
- **`TJ_P_01.playVideo(path)`:**
  - Plays `assets/enemy/enemy_video/enemy10_01.mp4` (`3.09 MiB`, MPEG-4 Part 2 `mp4v` 1280×576@30fps yuv420p + AAC-LC 44.1 kHz stereo — **NOT H.264**, so Vita `SceAvPlayer` cannot decode the raw stream without transcoding or software decode via `libffmpeg.so`).
  - **M2/M3 Bringup:** Log request and **immediately invoke `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo(env, NULL, jstr("done"))`** (on the GL/main thread, or queued for next frame before `nativeRender`) so `GameSceneUI::playVideoDone()` (`0x3d8a1a`) clears `m_bIsPlayingVideo` (`[this + 0x1f8]`) and gameplay resumes without soft-locking.
  - **M4 Polish:** Either decode `enemy10_01.mp4` via `libffmpeg.so` + GL quad (or pre-transcode to H.264 MP4 in `tools/prepare_data.py` for `SceAvPlayer`, with Cross/Start skip), then invoke `Java_org_cocos2dx_lib_Cocos2dxHelper_SendInfo` upon EOF or skip.

---

### 4.5 PS Vita Input Mapping → Native Cocos2d-x Exports
- **Front Touchscreen (`SceTouchData`, `SCE_TOUCH_PORT_FRONT`):**
  - Scale raw touch `(x / 1920.0f * 960.0f, y / 1088.0f * 544.0f)` directly to the `960 × 544` framebuffer (top-left origin matches Android `MotionEvent` coordinates expected by `CCEGLView`).
  - Track active finger IDs across frames:
    - Newly pressed finger → `nativeTouchesBegin(env, NULL, id, x, y)` (`pcs("aapcs")`)
    - Active moved fingers → batch into `jintArray`/`jfloatArray` → `nativeTouchesMove(env, NULL, ids, xs, ys)`
    - Released finger → `nativeTouchesEnd(env, NULL, id, x, y)` (`pcs("aapcs")`)
- **Physical Buttons & Left Analog Stick (`SceCtrlData`):**
  - `SELECT` / `START` (or `Circle` on menus): map `SELECT` → `nativeKeyDown(env, NULL, 4)` (`KEYCODE_BACK`) and `START` → `nativeKeyDown(env, NULL, 82)` (`KEYCODE_MENU`).
  - **In-Game Action Controls (M4):** Never Gone is a 2D side-scrolling action game with on-screen virtual left/right movement buttons and attack/jump/block/skill buttons. Because `NGGamepadListener` in `libcocos2dcpp.so` is stubbed out (`bx lr`), physical D-pad / Left Stick / Face buttons (`Square`/`Cross`/`Triangle`/`Circle`/`L`/`R`) should synthesize multi-touch events (`id = 100..107`) at the calibrated screen coordinates of the HUD virtual buttons during combat (while keeping real front touch active at `id = 0..5` for menus and UI).
