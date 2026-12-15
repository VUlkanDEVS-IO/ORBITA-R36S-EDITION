cmake_minimum_required(VERSION 3.16)
project(orbita_r36s VERSION 2.3.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
find_package(Threads REQUIRED)
set(ORBITA_WEBRTC_ROOT "$ENV{HOME}/webrtc-arm64/host" CACHE PATH "ARM64 WebRTC static dependency prefix")
set(FFMPEG_PREFIX "$ENV{HOME}/ffmpeg-v4l2" CACHE PATH "FFmpeg V4L2 Request API prefix")
set(MPP_PREFIX "$ENV{HOME}/rockchip-mpp" CACHE PATH "Rockchip MPP legacy decoder prefix")
set(ENV{PKG_CONFIG_PATH} "${FFMPEG_PREFIX}/lib/pkgconfig:${MPP_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
set(PKG_CONFIG_ARGN "--static")
pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec)
pkg_check_modules(AVUTIL REQUIRED IMPORTED_TARGET libavutil)
pkg_check_modules(SWSCALE REQUIRED IMPORTED_TARGET libswscale)
pkg_check_modules(MPP REQUIRED IMPORTED_TARGET rockchip_mpp)

add_library(orbita-json STATIC third_party/orbita/source/login/cjson/cJSON.c)
target_include_directories(orbita-json PUBLIC third_party/orbita/source/login/cjson)
target_compile_options(orbita-json PRIVATE -Wall -Wextra -O2)

add_library(orbita-portable STATIC
  third_party/orbita/source/login/http_parse.c
  third_party/orbita/source/webrtc/xc_proto.c
  third_party/orbita/source/webrtc/xc_jitter.c)
target_include_directories(orbita-portable PUBLIC
  third_party/orbita/source/login
  third_party/orbita/source/webrtc)
target_compile_options(orbita-portable PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-linux-platform STATIC
  src/platform/linux/xc_port_posix.c
  src/platform/linux/r36s_hw.c)
target_include_directories(orbita-linux-platform PUBLIC
  third_party/orbita/source/login
  src/platform/linux)
target_compile_options(orbita-linux-platform PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-audio STATIC src/audio/audio_output.c)
target_include_directories(orbita-audio PUBLIC src/audio)
target_link_libraries(orbita-audio PUBLIC PkgConfig::SDL2 PkgConfig::OPUS)
target_compile_options(orbita-audio PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-video STATIC src/video/v4l2_h264.c src/video/h264_decoder.c src/video/yuv420_fast.c)
target_include_directories(orbita-video PUBLIC src/video "${FFMPEG_PREFIX}/include" "${MPP_PREFIX}/include/rockchip")
target_link_libraries(orbita-video PUBLIC PkgConfig::AVCODEC PkgConfig::AVUTIL PkgConfig::SWSCALE PkgConfig::MPP Threads::Threads dl)
target_compile_options(orbita-video PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-auth STATIC src/auth/msa_auth.c)
target_include_directories(orbita-auth PUBLIC src/auth PRIVATE third_party/orbita/source/login/cjson third_party/orbita/source/login)
target_link_libraries(orbita-auth PUBLIC PkgConfig::CURL Threads::Threads orbita-json orbita-linux-platform)
target_compile_options(orbita-auth PRIVATE -Wall -Wextra -Wpedantic -O2)
# Xbox sign-in requires an ORBITA-owned Microsoft registration and approved backend.
target_compile_definitions(orbita-auth PRIVATE ORBITA_HAS_APPROVED_XBOX_AUTH_BACKEND=0)

add_library(orbita-upstream-engine STATIC
  third_party/orbita/source/login/xbox_auth.c
  third_party/orbita/source/session/xc_session.c
  third_party/orbita/source/session/xs_machine.c
  src/platform/linux/https_curl.c
  src/platform/linux/xs_port_posix.c)
target_include_directories(orbita-upstream-engine PUBLIC
  third_party/orbita/source/login
  third_party/orbita/source/login/cjson
  third_party/orbita/source/session
  src/platform/linux)
target_link_libraries(orbita-upstream-engine PUBLIC
  PkgConfig::CURL Threads::Threads orbita-json orbita-linux-platform)
target_compile_options(orbita-upstream-engine PRIVATE -Wall -Wextra -Wpedantic -O2)

add_executable(orbita-r36s
  src/main.c
  src/session/cloud_session.c
  src/session/cloud_stream.c
  src/webrtc/xc_webrtc.c
  src/webrtc/orbita_webrtc.c
  src/webrtc/xc_jitter.c
  src/webrtc/xc_proto.c
  src/webrtc/xc_udp_posix.c
  src/runtime_log.c
  src/orbita_core.c
  src/catalog/catalog.c
  src/catalog/stb_image_impl.c
  src/xbox/xbox_services.c
  src/ui/orbita_xui.c
  src/ui/original/xui_gfx.c
  src/ui/original/xui_text.c
  src/ui/original/xui_home.c
  third_party/qrcodegen/qrcodegen.c)
target_include_directories(orbita-r36s PRIVATE
  src/catalog
  src/xbox
  src/video
  src/ui
  src/ui/original
  third_party/qrcodegen
  src/webrtc
  src/auth
  src/session
  third_party/orbita/source/login/cjson
  "${ORBITA_WEBRTC_ROOT}/include")
target_link_libraries(orbita-r36s PRIVATE
  PkgConfig::SDL2 orbita-portable orbita-linux-platform orbita-auth orbita-upstream-engine orbita-audio orbita-video m)
target_compile_options(orbita-r36s PRIVATE -Wall -Wextra -Wpedantic -O2)
# Native third-party Xbox Cloud launch remains disabled without an approved provider.
target_compile_definitions(orbita-r36s PRIVATE ORBITA_HAS_APPROVED_CLOUD_PROVIDER=0 ORBITA_HAS_APPROVED_XBOX_SERVICES_PROVIDER=0)
if(EXISTS "${ORBITA_WEBRTC_ROOT}/lib/libpeer-xc.a")
  target_compile_definitions(orbita-r36s PRIVATE MBEDTLS_CONFIG_FILE=\"xc360_mbedtls_webrtc_config.h\")
  target_link_libraries(orbita-r36s PRIVATE
    -Wl,--start-group
    "${ORBITA_WEBRTC_ROOT}/lib/libpeer-xc.a"
    "${ORBITA_WEBRTC_ROOT}/lib/libusrsctp-xc.a"
    "${ORBITA_WEBRTC_ROOT}/lib/libsrtp2-xc.a"
    "${ORBITA_WEBRTC_ROOT}/lib/libmbedtls-xcwebrtc.a"
    -Wl,--end-group)
else()
  message(FATAL_ERROR "Missing ARM64 WebRTC stack at ${ORBITA_WEBRTC_ROOT}; run deps/webrtc-arm64/build.sh host first")
endif()

add_executable(DARKexec src/darkexec.c)
target_compile_options(DARKexec PRIVATE -Wall -Wextra -Wpedantic -O2)

install(TARGETS orbita-r36s DARKexec RUNTIME DESTINATION orbita/bin)
if(BUILD_TESTING)
  add_executable(orbita-upstream-session-regression
    third_party/orbita/hosttest/session/session_test.c
    third_party/orbita/hosttest/session/mock_port.c
    third_party/orbita/source/session/xc_session.c
    third_party/orbita/source/session/xs_machine.c
    third_party/orbita/source/login/xbox_auth.c
    third_party/orbita/source/login/cjson/cJSON.c)
  target_include_directories(orbita-upstream-session-regression PRIVATE
    third_party/orbita/source/login
    third_party/orbita/source/login/cjson
    third_party/orbita/source/session
    third_party/orbita/hosttest/session)
  target_link_libraries(orbita-upstream-session-regression PRIVATE Threads::Threads)
  target_compile_definitions(orbita-upstream-session-regression PRIVATE ORBITA_TEST_EN)
  target_compile_options(orbita-upstream-session-regression PRIVATE
    -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare)
  add_test(NAME orbita-upstream-session-regression COMMAND orbita-upstream-session-regression)
  add_executable(orbita-upstream-session-smoke tests/orbita_upstream_session_smoke.c)
  target_link_libraries(orbita-upstream-session-smoke PRIVATE orbita-upstream-engine)
  add_test(NAME orbita-upstream-session-smoke COMMAND orbita-upstream-session-smoke)
  add_executable(orbita-core-smoke tests/core_smoke.c)
  target_link_libraries(orbita-core-smoke PRIVATE orbita-portable orbita-linux-platform)
  add_test(NAME orbita-core-smoke COMMAND orbita-core-smoke)
  add_executable(orbita-catalog-smoke tests/catalog_smoke.c src/catalog/catalog.c)
  target_include_directories(orbita-catalog-smoke PRIVATE src src/catalog third_party/orbita/source/login/cjson third_party/orbita/source/login)
  target_link_libraries(orbita-catalog-smoke PRIVATE PkgConfig::CURL Threads::Threads orbita-json orbita-linux-platform)
  add_test(NAME orbita-catalog-smoke COMMAND orbita-catalog-smoke)
  add_executable(orbita-video-smoke tests/video_decoder_smoke.c)
  target_link_libraries(orbita-video-smoke PRIVATE orbita-video)
  add_test(NAME orbita-video-smoke COMMAND orbita-video-smoke)
  add_executable(orbita-yuv420-fast-smoke tests/yuv420_fast_smoke.c src/video/yuv420_fast.c)
  target_include_directories(orbita-yuv420-fast-smoke PRIVATE src/video)
  add_test(NAME orbita-yuv420-fast-smoke COMMAND orbita-yuv420-fast-smoke)
  add_executable(orbita-r36s-input-smoke tests/r36s_input_smoke.c)
  target_include_directories(orbita-r36s-input-smoke PRIVATE src/platform/linux third_party/orbita/source/webrtc)
  target_link_libraries(orbita-r36s-input-smoke PRIVATE orbita-portable PkgConfig::SDL2)
  add_test(NAME orbita-r36s-input-smoke COMMAND orbita-r36s-input-smoke)
  add_executable(orbita-msa-auth-smoke tests/msa_auth_smoke.c)
  target_link_libraries(orbita-msa-auth-smoke PRIVATE orbita-auth)
  add_test(NAME orbita-msa-auth-smoke COMMAND orbita-msa-auth-smoke)

  add_executable(orbita-xbox-services-smoke tests/xbox_services_smoke.c src/xbox/xbox_services.c)
  target_include_directories(orbita-xbox-services-smoke PRIVATE src/xbox third_party/orbita/source/login/cjson)
  target_link_libraries(orbita-xbox-services-smoke PRIVATE orbita-auth orbita-upstream-engine Threads::Threads)
  add_executable(orbita-cloud-entitlement-smoke tests/cloud_entitlement_smoke.c)
  target_link_libraries(orbita-cloud-entitlement-smoke PRIVATE orbita-upstream-engine)
  add_test(NAME orbita-cloud-entitlement-smoke COMMAND orbita-cloud-entitlement-smoke)
  add_test(NAME orbita-xbox-services-smoke COMMAND orbita-xbox-services-smoke)
endif()
