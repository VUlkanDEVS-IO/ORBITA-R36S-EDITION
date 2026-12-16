#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${1:-$ROOT/build/deps/webrtc}"
BUILD="$ROOT/build/webrtc-deps"
LIBPEER="$ROOT/vendor/libpeer"
PATCHES="$ROOT/vendor/green-nx/deps/patches"
MBEDTLS_CONFIG_DIR="$ROOT/vendor/orbita-upstream/deps/webrtc-xenon/mbedtls"
MBEDTLS_CONFIG_NAME="xc360_mbedtls_webrtc_config.h"

for path in "$LIBPEER/CMakeLists.txt" "$LIBPEER/third_party/mbedtls/CMakeLists.txt" \
            "$LIBPEER/third_party/usrsctp/CMakeLists.txt" "$LIBPEER/third_party/libsrtp/CMakeLists.txt"; do
  test -f "$path" || { echo "Missing recursive libpeer submodule: $path" >&2; exit 2; }
done
test -f "$MBEDTLS_CONFIG_DIR/$MBEDTLS_CONFIG_NAME" || {
  echo "Missing unified ORBITA mbedTLS config: $MBEDTLS_CONFIG_DIR/$MBEDTLS_CONFIG_NAME" >&2
  exit 2
}
# All mbedTLS objects and consumers MUST use this same config. It defines the
# project's platform time/entropy hooks and the DTLS-SRTP feature set. Mixing
# the default library config with the ORBITA consumer config creates duplicate
# gmtime symbols and missing platform_time symbols at final link.
TLS_CONFIG_CFLAGS="-DMBEDTLS_CONFIG_FILE=\\\"$MBEDTLS_CONFIG_NAME\\\" -I$MBEDTLS_CONFIG_DIR"

apply_patch_once() {
  local repo="$1" patch="$2"
  if git -C "$repo" apply --reverse --check "$patch" >/dev/null 2>&1; then
    echo "[deps] already applied: $(basename "$patch")"
  else
    git -C "$repo" apply --check "$patch"
    git -C "$repo" apply "$patch"
    echo "[deps] applied: $(basename "$patch")"
  fi
}

mkdir -p "$BUILD" "$PREFIX"
apply_patch_once "$LIBPEER" "$PATCHES/libpeer-switch.patch"
apply_patch_once "$LIBPEER" "$ROOT/scripts/patches/libpeer-srtp-errors.patch"
apply_patch_once "$LIBPEER/third_party/mbedtls" "$PATCHES/mbedtls-switch.patch"
apply_patch_once "$LIBPEER/third_party/usrsctp" "$PATCHES/usrsctp-switch.patch"

JOBS="${BUILD_JOBS:-2}"
COMMON="-O2 -fPIC"
export CMAKE_BUILD_PARALLEL_LEVEL="$JOBS"

echo "=== mbedTLS 3.4.0 (single ORBITA TLS/DTLS-SRTP configuration)"
cmake -S "$LIBPEER/third_party/mbedtls" -B "$BUILD/mbedtls" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_C_FLAGS="$COMMON $TLS_CONFIG_CFLAGS" \
  -DUSE_STATIC_MBEDTLS_LIBRARY=ON -DUSE_SHARED_MBEDTLS_LIBRARY=OFF \
  -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DGEN_FILES=OFF
cmake --build "$BUILD/mbedtls" --parallel "$JOBS"
cmake --install "$BUILD/mbedtls"

echo "=== usrsctp (SCTP data channels)"
cmake -S "$LIBPEER/third_party/usrsctp" -B "$BUILD/usrsctp" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -Dsctp_build_programs=OFF -Dsctp_build_shared_lib=OFF \
  -Dsctp_build_tests=OFF -Dsctp_debug=OFF -Dsctp_inet6=OFF
cmake --build "$BUILD/usrsctp" --parallel "$JOBS"
cmake --install "$BUILD/usrsctp"

echo "=== libsrtp (mbedTLS crypto backend, unified config)"
cmake -S "$LIBPEER/third_party/libsrtp" -B "$BUILD/libsrtp" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_C_FLAGS="$COMMON $TLS_CONFIG_CFLAGS -I$PREFIX/include -I$PREFIX/include/srtp2" \
  -DBUILD_SHARED_LIBS=OFF -DENABLE_MBEDTLS=ON -DTEST_APPS=OFF \
  -DMBEDTLS_ROOT_DIR="$PREFIX" -DCMAKE_PREFIX_PATH="$PREFIX"
cmake --build "$BUILD/libsrtp" --parallel "$JOBS"
cmake --install "$BUILD/libsrtp"

echo "=== libpeer (ICE + DTLS-SRTP + SCTP + data channels)"
cmake -S "$LIBPEER" -B "$BUILD/libpeer" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_PREFIX_PATH="$PREFIX" -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCMAKE_C_FLAGS="$COMMON $TLS_CONFIG_CFLAGS -I$PREFIX/include -I$PREFIX/include/srtp2" \
  -DCMAKE_EXE_LINKER_FLAGS="-L$PREFIX/lib" \
  -DDISABLE_PEER_SIGNALING=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF
cmake --build "$BUILD/libpeer" --parallel "$JOBS"
cmake --install "$BUILD/libpeer"

echo "=== verify static WebRTC dependency set"
for lib in libpeer.a libsrtp2.a libusrsctp.a libmbedtls.a libmbedx509.a libmbedcrypto.a; do
  test -f "$PREFIX/lib/$lib" || {
    echo "Missing WebRTC library: $PREFIX/lib/$lib" >&2
    find "$PREFIX" -maxdepth 3 -type f -name '*.a' -print >&2
    exit 3
  }
done

printf 'ORBITA_WEBRTC_PREFIX=%s\n' "$PREFIX" > "$PREFIX/build.env"
echo "WebRTC dependencies built successfully: $PREFIX"
