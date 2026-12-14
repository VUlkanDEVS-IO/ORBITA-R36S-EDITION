# ORBITA R36S Edition

## Build 0.6 — SDL2 diagnostics + Microsoft sign-in
- SDL2 initialization and renderer selection are logged; tries accelerated+vsync, accelerated without vsync, then software rendering.
- Safe startup failure handling when SDL cannot create a window or renderer.
- Runtime report at `ORBITA/orbita/logs/orbita-runtime.log`: kernel, memory, graphics nodes, SDL video driver, display mode, renderer capabilities, audio, controllers, first frames and shutdown.
- Microsoft OAuth device-code flow, Xbox Live token exchange and XSTS validation are exposed in the Login screen. Refresh tokens are stored under the user data directory with file permissions `0600`; no passwords are collected.
- Complete ArkOS package layout: `ORBITA.sh` at `/roms/ports/` plus `ORBITA/orbita.sh` and the runtime directory.

**Limit:** successful Microsoft/Xbox authentication is not proof that xCloud streaming works. This build still does not establish a playable GSSV/WebRTC streaming session. A successful CI build also does not replace a real R36S hardware test.


Port Linux/ARM64 do ORBITA para R36S e firmwares da família ArkOS.

## Build 0.6 — Catálogo Game Pass / xCloud
- Consulta as listas públicas de jogos em nuvem da Microsoft (SIGL v3, Brasil/pt-BR): populares e adicionados recentemente.
- Hidrata os IDs em lotes com o Display Catalog e obtém título e arte oficial.
- Interface SDL2 com até 120 entradas em destaque, busca pelo teclado virtual ou USB, favoritos e lista local dos 12 jogos recentemente selecionados.
- Baixa capas JPEG oficiais e guarda em `$ORBITA_DATA_DIR/catalog/covers`.
- Cache offline de metadados, favoritos, recentes e até 36 capas em destaque.
- Worker em thread separada para não bloquear a interface; HTTPS valida certificado e hostname.

## Importante: catálogo vs. disponibilidade para a conta
Esta etapa usa as listas públicas do catálogo Game Pass Cloud. Ela ainda não consulta a lista privada de títulos realmente jogáveis da conta por meio de uma sessão GSSV autenticada. Portanto, a presença de um título na lista pública não garante que a conta/plano/região possa iniciá-lo. A disponibilidade varia por região e assinatura.

## Controles
- D-pad: navegar pelos jogos e menus.
- A: registrar o jogo como recentemente selecionado.
- X: adicionar/remover dos favoritos.
- Y: atualizar o catálogo.
- L1 abre o teclado virtual: D-pad move, A digita, BACK apaga, CLEAR limpa e DONE fecha. Teclado USB também funciona; Backspace apaga e Esc volta ao menu.

O botão A ainda não inicia streaming. A integração de sessão xCloud/GSSV e WebRTC permanece como etapa posterior.

## Cache e privacidade
Os dados persistem em `$HOME/.config/orbita` por padrão (ou `ORBITA_DATA_DIR`). O cache guarda IDs, nomes, URLs de arte, favoritos e seleção recente; não guarda credenciais Microsoft. O catálogo e as capas já armazenadas podem ser exibidos sem rede. Atualizar exige internet.

## Requisitos
SDL2, libcurl com TLS, certificados raiz do sistema e relógio correto. DARKexec executa ELF64 Linux/AArch64 nativo; não é emulador Xbox/PS2 nem conversor XEX/ISO.

## Instalação
Baixe `ORBITA-R36S-BETA-0.5-ARM64` no workflow de Actions. Extraia `orbita.sh` e a pasta `orbita` em `/roms/ports/ORBITA/`.

CI verde comprova compilação, testes automatizados e empacotamento ARM64. Não substitui teste físico no R36S.
