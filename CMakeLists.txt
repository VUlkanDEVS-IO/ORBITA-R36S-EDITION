cmake_minimum_required(VERSION 3.16)
project(orbita_r36s VERSION 3.0.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavutil libswscale)
find_package(Threads REQUIRED)

set(ORBITA_UPSTREAM "${CMAKE_CURRENT_SOURCE_DIR}/vendor/orbita-upstream")
set(ORBITA_LIBPEER "${CMAKE_CURRENT_SOURCE_DIR}/vendor/libpeer")
set(ORBITA_WEBRTC_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/build/deps/webrtc" CACHE PATH "Prefix containing pinned libpeer/usrsctp/libsrtp/mbedTLS")
set(ORBITA_MPP_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/build/deps/mpp" CACHE PATH "Prefix containing Rockchip MPP")
option(ORBITA_BUILD_STREAM_STACK "Build original ORBITA WebRTC/media stack" ON)

if(NOT EXISTS "${ORBITA_UPSTREAM}/app/h264play/source/session/xs_machine.c")
  message(FATAL_ERROR "Missing ORBITA GPL source submodule. Run git submodule update --init --recursive.")
endif()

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

add_library(orbita-linux-platform STATIC src/platform/linux/xc_port_posix.c)
target_include_directories(orbita-linux-platform PUBLIC third_party/orbita/source/login)
target_compile_options(orbita-linux-platform PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-auth STATIC src/auth/msa_auth.c)
target_include_directories(orbita-auth PUBLIC src/auth PRIVATE third_party/orbita/source/login/cjson third_party/orbita/source/login)
target_link_libraries(orbita-auth PUBLIC PkgConfig::CURL Threads::Threads orbita-json orbita-linux-platform)
target_compile_options(orbita-auth PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-upstream-core STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_proto.c
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_jitter.c)
target_include_directories(orbita-upstream-core PUBLIC
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc)
target_compile_options(orbita-upstream-core PRIVATE -Wall -Wextra -Wpedantic -O2)

if(ORBITA_BUILD_STREAM_STACK)
  find_library(ORBITA_PEER_LIBRARY NAMES peer PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  find_library(ORBITA_SRTP_LIBRARY NAMES srtp2 PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  find_library(ORBITA_USRSCTP_LIBRARY NAMES usrsctp PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  find_library(ORBITA_MBEDTLS_LIBRARY NAMES mbedtls PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  find_library(ORBITA_MBEDX509_LIBRARY NAMES mbedx509 PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  find_library(ORBITA_MBEDCRYPTO_LIBRARY NAMES mbedcrypto PATHS "${ORBITA_WEBRTC_PREFIX}/lib" NO_DEFAULT_PATH)
  foreach(name PEER SRTP USRSCTP MBEDTLS MBEDX509 MBEDCRYPTO)
    if(NOT ORBITA_${name}_LIBRARY)
      message(FATAL_ERROR "Missing WebRTC library ORBITA_${name}_LIBRARY in ${ORBITA_WEBRTC_PREFIX}/lib. Run scripts/build_webrtc_linux.sh.")
    endif()
  endforeach()
endif()

add_library(orbita-upstream-session STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/session/xc_session.c
  ${ORBITA_UPSTREAM}/app/h264play/source/session/xs_machine.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/xbox_auth.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/https.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/http_parse.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/dns_msg.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/ca_roots.c
  ${ORBITA_UPSTREAM}/app/h264play/source/login/cjson/cJSON.c
  src/platform/arkos/xs_port_posix.c
  src/platform/arkos/xs_task_posix.c)
target_include_directories(orbita-upstream-session PRIVATE
  ${ORBITA_UPSTREAM}/app/h264play/source
  ${ORBITA_UPSTREAM}/app/h264play/source/session
  ${ORBITA_UPSTREAM}/app/h264play/source/login
  ${ORBITA_UPSTREAM}/app/h264play/source/login/cjson
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog
  ${ORBITA_UPSTREAM}/deps/webrtc-xenon/mbedtls
  ${ORBITA_WEBRTC_PREFIX}/include)
target_compile_definitions(orbita-upstream-session PRIVATE
  MBEDTLS_CONFIG_FILE="xc360_mbedtls_webrtc_config.h")
target_link_libraries(orbita-upstream-session PRIVATE
  orbita-linux-platform
  Threads::Threads
  ${ORBITA_MBEDTLS_LIBRARY}
  ${ORBITA_MBEDX509_LIBRARY}
  ${ORBITA_MBEDCRYPTO_LIBRARY})
target_compile_options(orbita-upstream-session PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-upstream-catalog STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/login/login_flow.c
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog/xc_catalog.c
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog/xcc_parse.c
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog/xcc_image.c
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog/xcc_net.c
  ${ORBITA_UPSTREAM}/app/h264play/source/xc_wdog.c
  src/platform/arkos/xwd_port_posix.c
  src/platform/arkos/login_task_posix.c
  src/platform/arkos/xcc_port_posix.c)
target_include_directories(orbita-upstream-catalog PUBLIC
  ${ORBITA_UPSTREAM}/app/h264play/source
  ${ORBITA_UPSTREAM}/app/h264play/source/login
  ${ORBITA_UPSTREAM}/app/h264play/source/login/cjson
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog
  ${ORBITA_UPSTREAM}/app/h264play/source/session
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc
  ${ORBITA_UPSTREAM}/deps/webrtc-xenon/mbedtls
  ${ORBITA_UPSTREAM}/deps/webrtc-xenon/port
  ${ORBITA_WEBRTC_PREFIX}/include)
target_compile_definitions(orbita-upstream-catalog PRIVATE
  XWD_HOSTTEST=1
  MBEDTLS_CONFIG_FILE="xc360_mbedtls_webrtc_config.h")
target_link_libraries(orbita-upstream-catalog PUBLIC
  orbita-upstream-session
  Threads::Threads m)
target_compile_options(orbita-upstream-catalog PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-upstream-webrtc-platform STATIC
  src/platform/arkos/xcw_port_posix.c
  src/platform/arkos/xcw_mbedtls_port.c)
target_include_directories(orbita-upstream-webrtc-platform PUBLIC
  ${ORBITA_UPSTREAM}/deps/webrtc-xenon/port
  ${ORBITA_WEBRTC_PREFIX}/include)
target_link_libraries(orbita-upstream-webrtc-platform PUBLIC Threads::Threads)
target_compile_definitions(orbita-upstream-webrtc-platform PRIVATE
  MBEDTLS_CONFIG_FILE="xc360_mbedtls_webrtc_config.h")
target_include_directories(orbita-upstream-webrtc-platform PRIVATE
  ${ORBITA_UPSTREAM}/deps/webrtc-xenon/mbedtls)
target_compile_options(orbita-upstream-webrtc-platform PRIVATE -Wall -Wextra -Wpedantic -O2)

# Original ORBITA XUI is a pure-RAM canvas renderer; only its Xenon framebuffer
# transfer is replaced by an SDL2 texture presenter on ArkOS.
add_library(orbita-original-ui STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/ui/xui_gfx.c
  ${ORBITA_UPSTREAM}/app/h264play/source/ui/xui_text.c
  ${ORBITA_UPSTREAM}/app/h264play/source/ui/xui_home.c
  ${ORBITA_UPSTREAM}/app/h264play/source/ui/xc_i18n.c)
target_include_directories(orbita-original-ui PUBLIC
  ${ORBITA_UPSTREAM}/app/h264play/source/ui)
target_link_libraries(orbita-original-ui PUBLIC m)
target_compile_options(orbita-original-ui PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-ui-sdl STATIC src/ui/orbita_ui_sdl.c)
target_include_directories(orbita-ui-sdl PUBLIC
  src/ui
  ${ORBITA_UPSTREAM}/app/h264play/source/ui)
target_link_libraries(orbita-ui-sdl PUBLIC PkgConfig::SDL2 orbita-original-ui)
target_compile_options(orbita-ui-sdl PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-input STATIC src/input/gamepad_sdl.c)
target_include_directories(orbita-input PUBLIC src/input
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc)
target_link_libraries(orbita-input PUBLIC PkgConfig::SDL2 orbita-upstream-core m)
target_compile_options(orbita-input PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-audio STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/audio/aud_core.c
  src/audio/orbita_audio_sdl.c)
target_include_directories(orbita-audio PUBLIC src/audio
  ${ORBITA_UPSTREAM}/app/h264play/source/audio)
target_link_libraries(orbita-audio PUBLIC PkgConfig::SDL2 PkgConfig::OPUS Threads::Threads)
target_compile_options(orbita-audio PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-video STATIC src/video/h264_decoder.c)
target_include_directories(orbita-video PUBLIC src/video)
target_link_libraries(orbita-video PUBLIC PkgConfig::FFMPEG Threads::Threads)
target_compile_options(orbita-video PRIVATE -Wall -Wextra -Wpedantic -O2)

set(ORBITA_HAVE_MPP FALSE)
if(EXISTS "${ORBITA_MPP_PREFIX}/include/rockchip/rk_mpi.h")
  find_library(ORBITA_MPP_LIBRARY NAMES rockchip_mpp mpp
    PATHS "${ORBITA_MPP_PREFIX}/lib" "${ORBITA_MPP_PREFIX}/lib64" NO_DEFAULT_PATH)
  if(ORBITA_MPP_LIBRARY)
    set(ORBITA_HAVE_MPP TRUE)
    target_include_directories(orbita-video PRIVATE "${ORBITA_MPP_PREFIX}/include/rockchip")
    target_compile_definitions(orbita-video PRIVATE ORBITA_HAVE_MPP=1)
    target_link_libraries(orbita-video PUBLIC "${ORBITA_MPP_LIBRARY}")
    message(STATUS "Rockchip MPP enabled: ${ORBITA_MPP_LIBRARY}")
  endif()
endif()
if(NOT ORBITA_HAVE_MPP)
  message(WARNING "Rockchip MPP library not found: this build will use FFmpeg software H.264 only")
endif()

if(ORBITA_BUILD_STREAM_STACK)
  add_library(orbita-upstream-webrtc STATIC
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_webrtc.c
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_webrtc_mt.c
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_webrtc_xsm.c
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_proto.c
    ${ORBITA_UPSTREAM}/app/h264play/source/login/cjson/cJSON.c)
  target_include_directories(orbita-upstream-webrtc PUBLIC
    ${ORBITA_UPSTREAM}/app/h264play/source
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc
    ${ORBITA_UPSTREAM}/app/h264play/source/session
    ${ORBITA_UPSTREAM}/app/h264play/source/login
    ${ORBITA_UPSTREAM}/deps/webrtc-xenon/port
    ${ORBITA_LIBPEER}/src
    ${ORBITA_WEBRTC_PREFIX}/include
    ${ORBITA_WEBRTC_PREFIX}/include/srtp2)
  target_link_libraries(orbita-upstream-webrtc PUBLIC
    orbita-upstream-session
    orbita-upstream-core
    ${ORBITA_PEER_LIBRARY}
    ${ORBITA_SRTP_LIBRARY}
    ${ORBITA_USRSCTP_LIBRARY}
    ${ORBITA_MBEDTLS_LIBRARY}
    ${ORBITA_MBEDX509_LIBRARY}
    ${ORBITA_MBEDCRYPTO_LIBRARY}
    # Platform callbacks must follow the static libraries that reference them.
    orbita-upstream-webrtc-platform
    Threads::Threads m)
  target_compile_definitions(orbita-upstream-webrtc PRIVATE
    MBEDTLS_CONFIG_FILE="xc360_mbedtls_webrtc_config.h")
  target_include_directories(orbita-upstream-webrtc PRIVATE
    ${ORBITA_UPSTREAM}/deps/webrtc-xenon/mbedtls)
  target_compile_options(orbita-upstream-webrtc PRIVATE -Wall -Wextra -Wpedantic -O2)

  add_library(orbita-upstream-native STATIC
    ${ORBITA_UPSTREAM}/app/h264play/source/native/xc_native.c
    src/platform/arkos/xc_perf_posix.c)
  target_include_directories(orbita-upstream-native PUBLIC
    ${ORBITA_UPSTREAM}/app/h264play/source
    ${ORBITA_UPSTREAM}/app/h264play/source/native
    ${ORBITA_UPSTREAM}/app/h264play/source/session
    ${ORBITA_UPSTREAM}/app/h264play/source/login
    ${ORBITA_UPSTREAM}/app/h264play/source/webrtc
    ${ORBITA_UPSTREAM}/deps/webrtc-xenon/port
    ${ORBITA_UPSTREAM}/deps/webrtc-xenon/mbedtls
    ${ORBITA_WEBRTC_PREFIX}/include)
  target_link_libraries(orbita-upstream-native PUBLIC
    orbita-upstream-webrtc
    orbita-upstream-session)
  target_compile_options(orbita-upstream-native PRIVATE -Wall -Wextra -Wpedantic -O2)

  add_library(orbita-native-runtime STATIC src/runtime/orbita_runtime.c)
  target_include_directories(orbita-native-runtime PUBLIC src/runtime)
  target_link_libraries(orbita-native-runtime PUBLIC
    orbita-upstream-native
    orbita-video
    orbita-audio
    orbita-input
    orbita-upstream-webrtc)
  target_compile_options(orbita-native-runtime PRIVATE -Wall -Wextra -Wpedantic -O2)
endif()

add_executable(orbita-r36s src/main.c)
target_link_libraries(orbita-r36s PRIVATE
  PkgConfig::SDL2
  orbita-ui-sdl
  orbita-upstream-catalog
  orbita-video
  orbita-audio
  orbita-input
  orbita-upstream-session
  orbita-upstream-core)
if(ORBITA_BUILD_STREAM_STACK)
  target_link_libraries(orbita-r36s PRIVATE orbita-native-runtime)
endif()
target_compile_options(orbita-r36s PRIVATE -Wall -Wextra -Wpedantic -O2)
set_target_properties(orbita-r36s PROPERTIES
  INSTALL_RPATH "$ORIGIN/../lib"
  BUILD_RPATH "${ORBITA_WEBRTC_PREFIX}/lib;${ORBITA_MPP_PREFIX}/lib")

add_executable(DARKexec src/darkexec.c)
target_compile_options(DARKexec PRIVATE -Wall -Wextra -Wpedantic -O2)

install(TARGETS orbita-r36s DARKexec RUNTIME DESTINATION orbita/bin)

if(BUILD_TESTING)
  add_executable(orbita-core-smoke tests/core_smoke.c)
  target_link_libraries(orbita-core-smoke PRIVATE orbita-portable orbita-linux-platform)
  add_test(NAME orbita-core-smoke COMMAND orbita-core-smoke)

  add_executable(orbita-catalog-smoke tests/catalog_smoke.c src/catalog/catalog.c)
  target_include_directories(orbita-catalog-smoke PRIVATE src src/catalog third_party/orbita/source/login/cjson third_party/orbita/source/login)
  target_link_libraries(orbita-catalog-smoke PRIVATE PkgConfig::CURL Threads::Threads orbita-json orbita-linux-platform)
  add_test(NAME orbita-catalog-smoke COMMAND orbita-catalog-smoke)

  add_executable(orbita-upstream-core-smoke tests/upstream_core_smoke.c)
  target_link_libraries(orbita-upstream-core-smoke PRIVATE orbita-upstream-core)
  add_test(NAME orbita-upstream-core-smoke COMMAND orbita-upstream-core-smoke)

  add_executable(orbita-webrtc-platform-smoke tests/webrtc_platform_smoke.c)
  target_link_libraries(orbita-webrtc-platform-smoke PRIVATE orbita-upstream-webrtc-platform)
  add_test(NAME orbita-webrtc-platform-smoke COMMAND orbita-webrtc-platform-smoke)

  add_executable(orbita-h264-backend-smoke tests/h264_backend_smoke.c)
  target_link_libraries(orbita-h264-backend-smoke PRIVATE orbita-video)
  add_test(NAME orbita-h264-backend-smoke COMMAND orbita-h264-backend-smoke)

  add_executable(orbita-audio-backend-smoke tests/audio_backend_smoke.c)
  target_link_libraries(orbita-audio-backend-smoke PRIVATE orbita-audio)
  add_test(NAME orbita-audio-backend-smoke COMMAND orbita-audio-backend-smoke)
  set_tests_properties(orbita-audio-backend-smoke PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

  add_executable(orbita-input-mapping-smoke tests/input_mapping_smoke.c)
  target_link_libraries(orbita-input-mapping-smoke PRIVATE orbita-input)
  add_test(NAME orbita-input-mapping-smoke COMMAND orbita-input-mapping-smoke)

  add_executable(orbita-original-ui-smoke tests/original_ui_smoke.c)
  target_link_libraries(orbita-original-ui-smoke PRIVATE orbita-ui-sdl)
  add_test(NAME orbita-original-ui-smoke COMMAND orbita-original-ui-smoke)
  set_tests_properties(orbita-original-ui-smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

  if(ORBITA_BUILD_STREAM_STACK)
    add_executable(orbita-webrtc-link-smoke tests/webrtc_link_smoke.c)
    target_link_libraries(orbita-webrtc-link-smoke PRIVATE orbita-upstream-webrtc)
    add_test(NAME orbita-webrtc-link-smoke COMMAND orbita-webrtc-link-smoke)

    add_executable(orbita-runtime-smoke tests/runtime_smoke.c)
    target_link_libraries(orbita-runtime-smoke PRIVATE orbita-native-runtime)
    add_test(NAME orbita-runtime-smoke COMMAND orbita-runtime-smoke)
    set_tests_properties(orbita-runtime-smoke PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;SDL_VIDEODRIVER=dummy")
  endif()
endif()
