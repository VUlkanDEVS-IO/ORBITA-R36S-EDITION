#!/bin/sh
# ArkOS root-level port entry
SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
exec "$SCRIPT_DIR/ORBITA/orbita.sh" "$@"
