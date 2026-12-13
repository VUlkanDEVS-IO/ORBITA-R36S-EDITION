# ORBITA R36S — Build 0.4

## Implementado
- Tela SDL2 LOGIN, navegação com D-pad/teclado e A para iniciar.
- Microsoft OAuth 2.0 Device Authorization: pedido do código, exibição de URL/código, polling com `authorization_pending`, `slow_down`, expiração e recusa.
- Renovação usando refresh token salvo, com remoção do token salvo se a renovação falhar.
- Xbox User Authentication via `user.auth.xboxlive.com/user/authenticate`.
- XSTS via `xsts.auth.xboxlive.com/xsts/authorize` para relying party `http://gssv.xboxlive.com/`.
- cJSON para parsing e construção segura de JSON.
- libcurl com TLS peer/hostname verification habilitados e redirect desativado.
- Refresh token guardado em arquivo com modo 0600, sem registrar tokens em logs.

## Configuração
- Client ID padrão: o ID público herdado do ORBITA upstream.
- Override: variável de ambiente `ORBITA_CLIENT_ID`.
- Endpoint de contas pessoais: `login.microsoftonline.com/consumers`.
- Escopos: `XboxLive.signin openid profile offline_access`.

## Ainda pendente
- Validar o login completo com conta Microsoft e R36S físico.
- Exibir/gerir detalhes de erro XSTS (XErr) com mensagens amigáveis.
- Persistência mais forte que permissões POSIX (criptografia/keystore não disponível nesta etapa).
- Login xCloud GSSV, endpoint/região e catálogo.
- WebRTC/ICE/DTLS/SRTP, vídeo H.264 e áudio Opus.
- Testar compatibilidade da versão de libcurl/CA bundle com o ArkOS exato.

## Segurança
TLS valida certificado e hostname; redirects não são seguidos. O client ID é público e não é um segredo. O refresh token não é criptografado: somente permissões de arquivo 0600 e ausência de logs de token. Nunca compartilhe o diretório de dados nem logs com tokens.
