# ORBITA R36S — Build 0.3

## Integrado do upstream ORBITA
- `http_parse.c/.h`: parser incremental HTTP/1.1, incluindo Content-Length/chunked e limite de corpo.
- `xc_proto.c/.h`: serialização de metadados de cliente e pacote Gamepad xCloud.
- `xc_jitter.c/.h`: buffer fixo RTP/H.264, ordenação/reassembly, NACK e estatísticas de recepção.
- `xc_port.h` e implementação POSIX Linux: DNS por resolver do sistema, TCP bloqueante/não bloqueante, monotonic clock, cancelamento, entropia, hora e armazenamento persistente com gravação atômica.
- Painel ENGINE chama verificações reais do parser, serializador e alocação/liberação do jitter buffer.

## Testes CI
- Parser HTTP: resposta HTTP fragmentada com Content-Length.
- Protocolo: tamanho do pacote de metadados e Gamepad.
- Jitter: inicialização e liberação do pool.
- Verificação de arquitetura ELF AArch64 e criação do ZIP.

## Ainda pendente
- Integração real de `xbox_auth.c`, `https.c` e cadeia de certificados mbedTLS.
- OAuth device-code, Xbox User Auth e XSTS.
- Catálogo e download de capas.
- WebRTC/libpeer, ICE/DTLS/SRTP, decodificação H.264 e áudio Opus.
- Teste físico de controles, áudio, rede e renderização no R36S.

## Segurança e compatibilidade
O armazenamento usa `ORBITA_DATA_DIR` e gravação atômica; tokens ainda não são gerados nesta build. A resolução DNS usa o resolvedor configurado no ArkOS. O caminho de transporte não-bloqueante usa sockets POSIX.
