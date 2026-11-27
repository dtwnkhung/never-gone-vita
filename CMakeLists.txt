cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain")
  else()
    message(FATAL_ERROR "VITASDK environment variable is not set")
  endif()
endif()

project(never_gone_vita C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Never Gone")
set(VITA_TITLEID  "NVGN00001")
set(VITA_VERSION  "01.09")
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")

option(NG_TEST_HARNESS "Enable replay.txt input injection and glReadPixels capture (test builds only)" OFF)
option(NG_REAL_VITA "Build for real PS Vita hardware (omits NG_VITA3K_BUILD)" OFF)

add_definitions(
  -D_GNU_SOURCE
  -D__POSIX_VISIBLE=999999
  -DFALSOJNI_DEBUGLEVEL=2
  -DDATA_PATH="ux0:data/nevergone/"
)
if(NG_TEST_HARNESS)
  add_definitions(-DNG_TEST_HARNESS=1)
endif()
if(NOT NG_REAL_VITA)
  add_definitions(-DNG_VITA3K_BUILD=1)
endif()

# Hardfp flags matching installed ~/vitasdk; guest softfp ABI bridged via __attribute__((pcs("aapcs")))
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -ffunction-sections -fdata-sections -std=gnu11 -O2 -g -Wall -Wno-unused-function -Wno-unused-parameter -Wno-pointer-sign -Wno-incompatible-pointer-types")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-q -ffunction-sections -fdata-sections -std=gnu++17 -O2 -g -fno-exceptions -Wno-write-strings -Wno-psabi")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-q -Wl,--gc-sections -Wl,-u,sceUserMainThreadStackSize -Wl,-u,_newlib_heap_size_user -Wl,--defsym=__sce_headroom=0x10000")

if(NG_REAL_VITA)
  set(VITAGL_LIB "${CMAKE_SOURCE_DIR}/build_third_party/vitaGL_real/libvitaGL.a")
  set(VITAGL_SETUP_CMD "NG_REAL_VITA=1 bash tools/setup_deps.sh")
else()
  set(VITAGL_LIB "${CMAKE_SOURCE_DIR}/build_third_party/vitaGL/libvitaGL.a")
  set(VITAGL_SETUP_CMD "bash tools/setup_deps.sh")
endif()
set(KUBRIDGE_STUB "${CMAKE_SOURCE_DIR}/build_third_party/kubridge/stubs/libkubridge_stub.a")

if(NOT EXISTS "${VITAGL_LIB}")
  message(FATAL_ERROR "Missing local vitaGL archive (${VITAGL_LIB}). Run `${VITAGL_SETUP_CMD}` first.")
endif()
if(NOT EXISTS "${KUBRIDGE_STUB}")
  message(FATAL_ERROR "Missing kubridge stub (${KUBRIDGE_STUB}). Run `bash tools/setup_deps.sh` first.")
endif()
set(NG_FONT_TTF "${CMAKE_SOURCE_DIR}/third_party/fonts/font.ttf")
if(NOT EXISTS "${NG_FONT_TTF}")
  message(FATAL_ERROR "Missing bundled TTF font (${NG_FONT_TTF}). Run `bash tools/setup_deps.sh` first.")
endif()

set(NG_SOURCES
  src/main.c
  src/loader/so_util.c
  src/reimpl/logger.c
  src/reimpl/bionic_errno.c
  src/reimpl/bionic_io.c
  src/reimpl/bionic_pthread.c
  src/reimpl/bionic_sys.c
  src/reimpl/android_ndk.c
  src/reimpl/audio_vita.c
  src/reimpl/egl_shim.c
  src/reimpl/input_vita.c
  src/reimpl/vita_overlay.c
  src/reimpl/local_storage.c
  src/reimpl/cocos_bitmap.c
  src/reimpl/video_vita.c
  src/reimpl/dynlib.c
  src/jni/ng_jni.c
  third_party/falso_jni/FalsoJNI.c
  third_party/falso_jni/FalsoJNI_ImplBridge.c
  third_party/falso_jni/FalsoJNI_Logger.c
  third_party/falso_jni/converter.c
)
if(NG_TEST_HARNESS)
  list(APPEND NG_SOURCES src/reimpl/test_harness.c)
endif()

add_executable(${PROJECT_NAME} ${NG_SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/third_party/falso_jni
  ${CMAKE_SOURCE_DIR}/third_party/kubridge_inc
  ${CMAKE_SOURCE_DIR}/third_party/vitaGL/source
  ${CMAKE_SOURCE_DIR}/third_party/stb
  ${CMAKE_SOURCE_DIR}/third_party/dr_libs
)

target_link_libraries(${PROJECT_NAME}
  "${VITAGL_LIB}"
  "${KUBRIDGE_STUB}"
  vitashark
  SceShaccCgExt
  mathneon
  stdc++
  z
  -Wl,--whole-archive pthread -Wl,--no-whole-archive
  SceDisplay_stub
  SceCtrl_stub
  SceAudio_stub
  SceAvPlayer_stub
  SceGxm_stub
  SceSysmodule_stub
  SceKernelDmacMgr_stub
  SceTouch_stub
  SceAppMgr_stub
  SceAppUtil_stub
  SceCommonDialog_stub
  ScePower_stub
  SceRtc_stub
  SceNet_stub
  SceNetCtl_stub
  SceLibKernel_stub
  SceShaccCg_stub_weak
  taihen_stub
  m
)

set(LIVEAREA_DIR "${CMAKE_SOURCE_DIR}/sce_sys")
if(NOT EXISTS "${LIVEAREA_DIR}/icon0.png"
   OR NOT EXISTS "${LIVEAREA_DIR}/pic0.png"
   OR NOT EXISTS "${LIVEAREA_DIR}/livearea/contents/bg.png"
   OR NOT EXISTS "${LIVEAREA_DIR}/livearea/contents/startup.png"
   OR NOT EXISTS "${LIVEAREA_DIR}/livearea/contents/template.xml")
  execute_process(
    COMMAND python3 "${CMAKE_SOURCE_DIR}/tools/make_livearea.py"
            --out-dir "${LIVEAREA_DIR}"
    RESULT_VARIABLE LIVEAREA_RC
  )
  if(NOT LIVEAREA_RC EQUAL 0)
    message(FATAL_ERROR "tools/make_livearea.py failed with exit code ${LIVEAREA_RC}")
  endif()
endif()
execute_process(
  COMMAND python3 "${CMAKE_SOURCE_DIR}/tools/make_livearea.py"
          --verify-only
          --out-dir "${LIVEAREA_DIR}"
  RESULT_VARIABLE LIVEAREA_VERIFY_RC
)
if(NOT LIVEAREA_VERIFY_RC EQUAL 0)
  message(FATAL_ERROR "tools/make_livearea.py --verify-only failed with exit code ${LIVEAREA_VERIFY_RC} (all sce_sys PNGs must be 8-bit indexed colormap)")
endif()

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME} UNSAFE NOASLR)
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE "${LIVEAREA_DIR}/icon0.png" sce_sys/icon0.png
  FILE "${LIVEAREA_DIR}/pic0.png" sce_sys/pic0.png
  FILE "${LIVEAREA_DIR}/livearea/contents/bg.png" sce_sys/livearea/contents/bg.png
  FILE "${LIVEAREA_DIR}/livearea/contents/startup.png" sce_sys/livearea/contents/startup.png
  FILE "${LIVEAREA_DIR}/livearea/contents/template.xml" sce_sys/livearea/contents/template.xml
  FILE "${NG_FONT_TTF}" assets/font.ttf
)
