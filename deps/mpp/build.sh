#!/usr/bin/env bash
set -euo pipefail
PREFIX="${1:-$HOME/rockchip-mpp}"
SRC="${MPP_SRC:-$HOME/rockchip-mpp-src}"
REF="develop"
EXPECTED="9b56348cc61393c84662e6d6dd78feae67773a36"

if [[ ! -d "$SRC/.git" ]]; then
  git clone --filter=blob:none --depth 1 --branch "$REF" https://github.com/rockchip-linux/mpp.git "$SRC"
fi
actual="$(git -C "$SRC" rev-parse HEAD)"
if [[ "$actual" != "$EXPECTED" ]]; then
  echo "Rockchip MPP source mismatch: expected $EXPECTED, got $actual" >&2
  exit 1
fi
cmake -S "$SRC" -B "$SRC/build-orbita" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DMPP_PROJECT_NAME=rockchip_mpp \
  -DBUILD_TEST=OFF
cmake --build "$SRC/build-orbita" --parallel 2
cmake --install "$SRC/build-orbita"
# The port links MPP statically so no extra MPP shared object is needed on ArkOS.
rm -f "$PREFIX"/lib/librockchip_mpp.so* "$PREFIX"/lib/librockchip_vpu.so*
test -f "$PREFIX/lib/librockchip_mpp.a"
test -f "$PREFIX/include/rockchip/rk_mpi.h"
test -f "$PREFIX/lib/pkgconfig/rockchip_mpp.pc"
echo "Rockchip MPP static decoder library installed in $PREFIX"
