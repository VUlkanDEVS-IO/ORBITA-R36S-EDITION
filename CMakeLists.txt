cmake_minimum_required(VERSION 3.16)
project(orbita_r36s VERSION 0.3.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)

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

add_executable(orbita-r36s src/main.c src/orbita_core.c)
target_link_libraries(orbita-r36s PRIVATE PkgConfig::SDL2 orbita-portable orbita-linux-platform)
target_compile_options(orbita-r36s PRIVATE -Wall -Wextra -Wpedantic -O2)

add_executable(DARKexec src/darkexec.c)
target_compile_options(DARKexec PRIVATE -Wall -Wextra -Wpedantic -O2)

install(TARGETS orbita-r36s DARKexec RUNTIME DESTINATION orbita/bin)
if(BUILD_TESTING)
  add_executable(orbita-core-smoke tests/core_smoke.c)
  target_link_libraries(orbita-core-smoke PRIVATE orbita-portable orbita-linux-platform)
  add_test(NAME orbita-core-smoke COMMAND orbita-core-smoke)
endif()
