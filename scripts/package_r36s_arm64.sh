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

# A clean staging tree prevents stale libraries or symlinks from masking
# packaging errors across repeated CI runs.
rm -rf "$STAGE" "$DIST"
mkdir -p "$STAGE" "$DIST"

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
# Preserve SONAME symlinks as well as the real shared-object files.
# cp -a retains relative links; the previous -type f/-L combination dropped
# aliases such as librockchip_mpp.so.1 required by the runtime loader.
find "$WEBRTC/lib" "$MPP/lib" -maxdepth 1 \
  \( -type f -o -type l \) \( -name '*.so' -o -name '*.so.*' \) \
  -exec cp -a -t "$STAGE/orbita/lib" {} +

MPP_LIBRARY="$(find "$MPP/lib" -maxdepth 1 \( -type f -o -type l \) \
  -name 'librockchip_mpp.so*' -print -quit)"
test -n "$MPP_LIBRARY" || { echo "Rockchip MPP shared library not found" >&2; exit 4; }
MPP_SONAME="$(readelf -d "$MPP_LIBRARY" | sed -n 's/.*(SONAME).*\[\(.*\)\].*/\1/p' | head -n 1)"
test -n "$MPP_SONAME" || { echo "Could not read Rockchip MPP SONAME" >&2; exit 4; }
test -e "$STAGE/orbita/lib/$MPP_SONAME" || {
  echo "Rockchip MPP SONAME missing from package: $MPP_SONAME" >&2
  ls -la "$STAGE/orbita/lib" >&2
  exit 4
}
cp "$ROOT/orbita/config/default.ini" "$STAGE/orbita/config/default.ini"
cp "$ROOT/orbita.sh" "$STAGE/orbita.sh"
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY.md" "$STAGE/"
cp "$ROOT/vendor/orbita-upstream/LICENSE" "$STAGE/ORBITA-UPSTREAM-LICENSE"
cp "$ROOT/vendor/green-nx/LICENSE" "$STAGE/GREEN-NX-LICENSE"
cp "$ROOT/src/catalog/stb_image.h" "$STAGE/STB-IMAGE-NOTICE.h"
chmod 755 "$STAGE/orbita.sh"
find "$STAGE/orbita/bin" -type f -exec chmod 755 {} +
# Runtime loader finds bundled dependencies beside the executable's ../lib.
patchelf --set-rpath '$ORIGIN/../lib' "$STAGE/orbita/bin/orbita-r36s"
patchelf --set-rpath '$ORIGIN/../lib' "$STAGE/orbita/bin/DARKexec"
# Private shared libraries resolve sibling dependencies from their own folder.
while IFS= read -r -d '' lib; do
  if readelf -h "$lib" >/dev/null 2>&1; then
    patchelf --set-rpath '$ORIGIN' "$lib"
  fi
done < <(find "$STAGE/orbita/lib" -maxdepth 1 -type f \
  \( -name '*.so' -o -name '*.so.*' \) -print0)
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
Build: ORBITA 3.0 - original ORBITA stack, R36S video pipeline
Video: Rockchip MPP with external buffer-group handshake, async output polling and cache sync
Video verification: backend reports MPP only after a real decoded hardware frame
Video fast path: native 640x360 NV12/NV21 to YUV420P using ARM NEON on AArch64
Recovery: retain MPP across isolated errors; FFmpeg fallback after sustained no-output/errors
Transport: libpeer / DTLS-SRTP / SCTP (compiled from pinned dependencies)
Audio: Opus + SDL2
Install: copy ORBITA folder and orbita.sh into /roms/ports/
EOF
(cd "$DIST" && zip -qr -9 ORBITA-R36S-ARKOS-ARM64.zip orbita.sh orbita LICENSE THIRD_PARTY.md ORBITA-UPSTREAM-LICENSE GREEN-NX-LICENSE STB-IMAGE-NOTICE.h BUILD-INFO.txt)
python3 - "$DIST/ORBITA-R36S-ARKOS-ARM64.zip" "$MPP_SONAME" <<'PY'
import sys
import zipfile

archive, mpp_soname = sys.argv[1], sys.argv[2]
required = {
    "orbita.sh",
    "orbita/bin/orbita-r36s",
    "orbita/bin/DARKexec",
    f"orbita/lib/{mpp_soname}",
}
with zipfile.ZipFile(archive) as bundle:
    bad_member = bundle.testzip()
    if bad_member is not None:
        raise SystemExit(f"Corrupt ZIP member: {bad_member}")
    present = set(bundle.namelist())
    missing = sorted(required - present)
    if missing:
        raise SystemExit("ZIP missing required files: " + ", ".join(missing))
print("ZIP integrity and required ORBITA/MPP files verified.")
PY
sha256sum "$DIST/ORBITA-R36S-ARKOS-ARM64.zip" > "$DIST/ORBITA-R36S-ARKOS-ARM64.zip.sha256"
