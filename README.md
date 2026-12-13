# ORBITA R36S Edition

Port Linux/ARM64 do ORBITA para R36S e firmwares da família ArkOS.

## Build 0.4 — Microsoft OAuth e Xbox authentication
- Tela LOGIN na interface SDL2 com código e endereço de verificação do Microsoft Device Code Flow.
- OAuth 2.0 Device Authorization para contas Microsoft pessoais (`/consumers`), com polling, intervalo/slow_down, expiração e cancelamento.
- Refresh token persistido em `$ORBITA_DATA_DIR/auth/refresh-token.dat`; arquivo criado com permissões privadas do usuário (0600). Tokens não são gravados nos logs.
- Troca do access token por Xbox User Token e depois XSTS para o relying party xCloud GSSV.
- HTTPS feito por libcurl com validação do certificado e hostname habilitada; redirecionamentos HTTP desativados.
- Client ID público herdado do projeto ORBITA original; pode ser substituído com `ORBITA_CLIENT_ID`.
- cJSON importado com licença própria preservada.

## Requisitos de execução
A build exige SDL2 e libcurl com backend TLS disponível no sistema ArkOS. O pacote/launcher verifica bibliotecas dinâmicas ausentes. O sistema precisa ter certificados raiz atualizados e relógio correto. Não há client secret embutido.

## Limites desta build
O fluxo Microsoft e a troca Xbox User/XSTS estão implementados, mas precisam ser validados com uma conta real e no R36S físico. Esta build ainda não conecta o resultado XSTS ao catálogo, GSSV streaming login, WebRTC, vídeo ou áudio. Não afirmar que o xCloud está jogável até completar essas etapas. O refresh token é protegido por permissões de arquivo, mas não criptografado; em um dispositivo compartilhado, proteja o acesso ao usuário/SD.

DARKexec executa somente ELF64 Linux/AArch64 nativo. Não é emulador Xbox/PS2 e não converte XEX/ISO.

## Instalação
Baixe `ORBITA-R36S-BETA-0.4-ARM64` no workflow de Actions. Extraia `orbita.sh` e a pasta `orbita` em `/roms/ports/ORBITA/`. O armazenamento persistente fica em `$HOME/.config/orbita` por padrão; pode ser sobrescrito com `ORBITA_DATA_DIR`.

CI verde comprova compilação e testes automatizados ARM64, não substitui login real nem teste físico.
