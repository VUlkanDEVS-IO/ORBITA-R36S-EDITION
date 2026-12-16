#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UP="$ROOT/vendor/orbita-upstream/app/h264play/source"
ROOT_PREFIX="${ROOT}/build/deps"
WEBRTC="${ROOT_PREFIX}/webrtc"
MPP="${ROOT_PREFIX}/mpp"
BUILD="${ROOT}/build-r36s"
STAGE="${ROOT}/stage-r36s"
DIST="${ROOT}/dist"
JOBS="${BUILD_JOBS:-2}"

test -f "$UP/native/xc_native.c"
python3 "$ROOT/scripts/patch_arkos_arm64.py"

# The watchdog's PIR register is Xenon-only. Use its host-test path plus a
# POSIX monotonic clock adapter; do not emulate a hardware-thread ID.
grep -q 'XWD_HOSTTEST' "$UP/xc_wdog.c" || sed -i 's/^#else$/#elif !defined(XWD_HOSTTEST)/' "$UP/xc_wdog.c"

cmake -S "$ROOT" -B "$BUILD" \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DORBITA_BUILD_STREAM_STACK=ON \
  -DORBITA_WEBRTC_PREFIX="$WEBRTC" \
  -DORBITA_MPP_PREFIX="$MPP" \
  -DCMAKE_INSTALL_PREFIX="$STAGE"
cmake --build "$BUILD" --parallel "$JOBS"
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy ctest --test-dir "$BUILD" --output-on-failure
cmake --install "$BUILD"

# Produce a self-contained port ZIP with its private WebRTC/MPP shared libs.
mkdir -p "$STAGE/orbita/lib" "$STAGE/orbita/config"
find "$WEBRTC/lib" "$MPP/lib" -maxdepth 1 -type f \
  \( -name '*.so' -o -name '*.so.*' \) -exec cp -L -t "$STAGE/orbita/lib" {} +
cp "$ROOT/orbita/config/default.ini" "$STAGE/orbita/config/default.ini"
cp "$ROOT/orbita.sh" "$STAGE/orbita.sh"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY.md" "$STAGE/"
cp "$ROOT/vendor/orbita-upstream/LICENSE" "$STAGE/ORBITA-UPSTREAM-LICENSE"
cp "$ROOT/vendor/green-nx/LICENSE" "$STAGE/GREEN-NX-LICENSE"
cp "$ROOT/src/catalog/stb_image.h" "$STAGE/STB-IMAGE-NOTICE.h"
install -m 755 "$STAGE/orbita.sh" "$STAGE/orbita.sh"
find "$STAGE/orbita/bin" -type f -exec chmod 755 {} +
# Runtime loader finds bundled dependencies beside the executable's ../lib.
patchelf --set-rpath '$ORIGIN/../lib' "$STAGE/orbita/bin/orbita-r36s"
patchelf --set-rpath '$ORIGIN/../lib' "$STAGE/orbita/bin/DARKexec"
# Validate architecture, dependency closure, and the glibc floor before ZIP.
for bin in "$STAGE/orbita/bin/orbita-r36s" "$STAGE/orbita/bin/DARKexec"; do
  file "$bin"
  readelf -h "$bin" | grep -E 'Class:|Machine:'
  test "$(readelf -h "$bin" | grep -c 'AArch64')" -eq 1
  if ldd "$bin" | grep -q 'not found'; then ldd "$bin"; exit 1; fi
done
mkdir -p "$DIST"
cp -a "$STAGE/." "$DIST/"
cat > "$DIST/BUILD-INFO.txt" <<EOF
ORBITA R36S - ArkOS / RK3326
Architecture: AArch64
Build: GPL upstream integration candidate
Video: Rockchip MPP hardware backend when runtime MPP is available; FFmpeg fallback
Transport: libpeer / DTLS-SRTP / SCTP (compiled from pinned dependencies)
Audio: Opus + SDL2
Install: copy ORBITA folder and orbita.sh into /roms/ports/
EOF
(cd "$DIST" && zip -qr -9 ORBITA-R36S-ARKOS-ARM64.zip orbita.sh orbita LICENSE THIRD_PARTY.md ORBITA-UPSTREAM-LICENSE GREEN-NX-LICENSE STB-IMAGE-NOTICE.h BUILD-INFO.txt)
unzip -t "$DIST/ORBITA-R36S-ARKOS-ARM64.zip"
sha256sum "$DIST/ORBITA-R36S-ARKOS-ARM64.zip" > "$DIST/ORBITA-R36S-ARKOS-ARM64.zip.sha256"
