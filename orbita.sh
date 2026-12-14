#!/bin/sh
# ORBITA R36S Edition - ArkOS / ArkOS4Clone launcher
# Install orbita.sh and the orbita/ directory in /roms/ports/.

set -u
SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
APP_DIR="$SCRIPT_DIR/orbita"
BIN="$APP_DIR/bin/orbita-r36s"
DARKEXEC="$APP_DIR/bin/DARKexec"
LOG_DIR="$APP_DIR/logs"
LOG_FILE="$LOG_DIR/launcher.log"

mkdir -p "$LOG_DIR" "$APP_DIR/cache" "$APP_DIR/config"
log() { printf '[ORBITA] %s\n' "$*" | tee -a "$LOG_FILE"; }
fail() {
    log "ERRO: $*"
    printf '\nORBITA R36S 1.0.0 RC1\n\n%s\n\nLog: %s\n' "$*" "$LOG_FILE"
    if [ -t 0 ]; then printf 'Pressione ENTER para sair...'; IFS= read -r _ || true; fi
    exit 1
}

log "Inicializando ORBITA R36S 1.0.0-rc1"
[ -d "$APP_DIR" ] || fail "Pasta orbita nao encontrada ao lado de orbita.sh."
[ -r "$APP_DIR" ] || fail "Sem permissao de leitura na pasta orbita."
ARCH="$(uname -m 2>/dev/null || printf unknown)"
case "$ARCH" in
  aarch64|arm64) log "Arquitetura ARM64 detectada: $ARCH" ;;
  *) fail "Arquitetura incompatível: $ARCH. Esta build exige ARM64/AArch64." ;;
esac
[ -x "$BIN" ] || fail "Executavel ORBITA ausente. Extraia o ZIP completo mantendo orbita/bin/orbita-r36s."
[ -x "$DARKEXEC" ] || fail "DARKexec ausente. Extraia a pasta orbita/bin completa."
if command -v ldd >/dev/null 2>&1 && ldd "$BIN" 2>/dev/null | grep -q "not found"; then
    fail "Biblioteca de runtime ausente. A Build 0.4 requer libcurl com suporte TLS e SDL2."
fi
export ORBITA_EXEC="$DARKEXEC"

export ORBITA_HOME="$APP_DIR"
export ORBITA_CONFIG_DIR="$APP_DIR/config"
export ORBITA_CACHE_DIR="$APP_DIR/cache"
export ORBITA_DATA_DIR="${ORBITA_DATA_DIR:-${HOME:-$APP_DIR}/.config/orbita}"
if [ -z "${ORBITA_CLIENT_ID:-}" ] && [ -r "$APP_DIR/config/default.ini" ]; then
    ORBITA_CLIENT_ID="$(sed -n 's/^[[:space:]]*client_id[[:space:]]*=[[:space:]]*//p' "$APP_DIR/config/default.ini" | head -n 1)"
fi
export ORBITA_CLIENT_ID
mkdir -p "$ORBITA_DATA_DIR"
export SDL_GAMECONTROLLERCONFIG="${SDL_GAMECONTROLLERCONFIG:-}"
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-kmsdrm}"
cd "$APP_DIR" || fail "Nao foi possivel acessar a pasta orbita."
log "Executando interface SDL2..."
log "Log detalhado: $LOG_DIR/orbita-runtime.log"
"$BIN" >>"$LOG_FILE" 2>&1
STATUS=$?
log "ORBITA finalizado com codigo $STATUS"
exit "$STATUS"
