cmake_minimum_required(VERSION 3.16)
project(orbita_r36s VERSION 0.5.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
find_package(Threads REQUIRED)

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

add_executable(orbita-r36s src/main.c src/orbita_core.c src/catalog/catalog.c src/catalog/stb_image_impl.c)
target_include_directories(orbita-r36s PRIVATE src/catalog)
target_link_libraries(orbita-r36s PRIVATE PkgConfig::SDL2 orbita-portable orbita-linux-platform orbita-auth)
target_compile_options(orbita-r36s PRIVATE -Wall -Wextra -Wpedantic -O2)

add_executable(DARKexec src/darkexec.c)
target_compile_options(DARKexec PRIVATE -Wall -Wextra -Wpedantic -O2)

install(TARGETS orbita-r36s DARKexec RUNTIME DESTINATION orbita/bin)

# Public GPL-3.0 ORBITA source pinned as a git submodule. The original app
# is Xenon/Xenos-specific; only portable logic and Linux platform adapters
# are compiled here. Hardware backends are migrated incrementally.
set(ORBITA_UPSTREAM "${CMAKE_CURRENT_SOURCE_DIR}/vendor/orbita-upstream")
if(NOT EXISTS "${ORBITA_UPSTREAM}/app/h264play/source/session/xs_machine.c")
  message(FATAL_ERROR "Missing upstream source. Run: git submodule update --init --recursive")
endif()

add_library(orbita-upstream-core STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_proto.c
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc/xc_jitter.c)
target_include_directories(orbita-upstream-core PUBLIC
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc)
target_compile_options(orbita-upstream-core PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-upstream-session STATIC
  ${ORBITA_UPSTREAM}/app/h264play/source/session/xc_session.c
  ${ORBITA_UPSTREAM}/app/h264play/source/session/xs_machine.c
  src/platform/arkos/xs_port_posix.c)
target_include_directories(orbita-upstream-session PRIVATE
  ${ORBITA_UPSTREAM}/app/h264play/source
  ${ORBITA_UPSTREAM}/app/h264play/source/session
  ${ORBITA_UPSTREAM}/app/h264play/source/login
  ${ORBITA_UPSTREAM}/app/h264play/source/login/cjson
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc
  ${ORBITA_UPSTREAM}/app/h264play/source/catalog)
target_link_libraries(orbita-upstream-session PRIVATE Threads::Threads)
target_compile_options(orbita-upstream-session PRIVATE -Wall -Wextra -Wpedantic -O2)

add_library(orbita-upstream-webrtc-platform STATIC
  src/platform/arkos/xcw_port_posix.c)
target_include_directories(orbita-upstream-webrtc-platform PUBLIC
  ${ORBITA_UPSTREAM}/app/h264play/source/webrtc)
target_link_libraries(orbita-upstream-webrtc-platform PUBLIC Threads::Threads)
target_compile_options(orbita-upstream-webrtc-platform PRIVATE -Wall -Wextra -Wpedantic -O2)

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
endif()
