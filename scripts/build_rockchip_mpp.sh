#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${1:-$ROOT/build/deps/mpp}"
BUILD="$ROOT/build/rockchip-mpp"

test -f "$ROOT/vendor/rockchip-mpp/inc/rk_mpi.h" || {
  echo "Rockchip MPP submodule missing. Run git submodule update --init --recursive." >&2
  exit 2
}

mkdir -p "$BUILD" "$PREFIX"
JOBS="${BUILD_JOBS:-2}"

echo "=== Rockchip MPP (RK3326-capable hardware decoder API)"
cmake -S "$ROOT/vendor/rockchip-mpp" -B "$BUILD" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DBUILD_TEST=OFF -DBUILD_SHARED_LIBS=ON \
  -DWARNINGS_AS_ERRORS=OFF
cmake --build "$BUILD" --parallel "$JOBS"
cmake --install "$BUILD"

test -f "$PREFIX/include/rockchip/rk_mpi.h" || {
  echo "MPP headers were not installed into $PREFIX/include/rockchip" >&2
  exit 3
}
find "$PREFIX/lib" -maxdepth 1 \( -name 'librockchip_mpp.so*' -o -name 'librockchip_mpp.a' \) | grep -q . || {
  echo "Rockchip MPP library was not installed into $PREFIX/lib" >&2
  exit 3
}

printf 'ORBITA_MPP_PREFIX=%s\n' "$PREFIX" > "$PREFIX/build.env"
echo "Rockchip MPP built successfully: $PREFIX"
