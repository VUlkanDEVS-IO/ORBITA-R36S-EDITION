#!/bin/sh
# ORBITA R36S Edition - ArkOS launcher
# Install: /ports/orbita.sh and /ports/orbita/

set -u
SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
APP_DIR="$SCRIPT_DIR/orbita"
BIN="$APP_DIR/bin/orbita-r36s"
LOG_DIR="$APP_DIR/logs"
LOG_FILE="$LOG_DIR/launcher.log"

mkdir -p "$LOG_DIR" "$APP_DIR/cache" "$APP_DIR/config"
log() { printf '[ORBITA] %s\n' "$*" | tee -a "$LOG_FILE"; }
fail() {
    log "ERRO: $*"
    printf '\nORBITA R36S\n\n%s\n\nLog: %s\n' "$*" "$LOG_FILE"
    if [ -t 0 ]; then printf 'Pressione qualquer tecla para sair...'; IFS= read -r _ || true; fi
    exit 1
}

log "Inicializando ORBITA R36S"
log "Diretorio: $APP_DIR"
[ -d "$APP_DIR" ] || fail "Pasta orbita nao encontrada ao lado de orbita.sh."
[ -r "$APP_DIR" ] || fail "Sem permissao de leitura na pasta orbita."

ARCH="$(uname -m 2>/dev/null || printf unknown)"
case "$ARCH" in
  aarch64|arm64) log "Arquitetura detectada: $ARCH" ;;
  *) log "Aviso: arquitetura '$ARCH'; alvo esperado: aarch64." ;;
esac

[ -x "$BIN" ] || fail "Executavel ausente: orbita/bin/orbita-r36s. O port Linux ainda esta em desenvolvimento; este launcher e o esqueleto inicial."

export ORBITA_HOME="$APP_DIR"
export ORBITA_CONFIG_DIR="$APP_DIR/config"
export ORBITA_CACHE_DIR="$APP_DIR/cache"
export SDL_GAMECONTROLLERCONFIG="${SDL_GAMECONTROLLERCONFIG:-}"
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-kmsdrm}"

cd "$APP_DIR" || fail "Nao foi possivel acessar a pasta orbita."
log "Executando binario nativo..."
"$BIN" >>"$LOG_FILE" 2>&1
STATUS=$?
log "ORBITA finalizado com codigo $STATUS"
exit "$STATUS"
