# ORBITA-ARKOS — migração a partir do cliente GPL público

## Fonte-base fixada

- Upstream: https://github.com/Ruanzinh/orbita
- Licença upstream: GPL-3.0 (ver `vendor/orbita-upstream/LICENSE`).
- Commit fixado neste port: `8300c3728c58c8fb7a6b648824006dcb78b08891`.
- O repositório upstream contém o código do cliente Xbox 360; o binário XEX não é usado nem executado no R36S.
- O histórico, avisos e inventário de dependências do upstream ficam disponíveis dentro do submódulo, incluindo `THIRD_PARTY.md`.

O submódulo foi escolhido em vez de copiar arquivos manualmente: isso preserva a origem, o histórico e o commit exato do código GPL. Não substituir a referência por `main` flutuante sem revisão.

## O que pode ser preservado

| Parte do ORBITA original | Estratégia no ArkOS |
|---|---|
| Modelo de menu, catálogo e metadados | Reutilizar os modelos e parsers; apresentar com SDL2 na tela 640×480 |
| OAuth/Xbox auth e parsing HTTP | Portar a camada de transporte para TLS/HTTPS Linux, mantendo validação de certificado e hostname |
| Máquina de estados de sessão | Reutilizar `xc_session.c` e `xs_machine.c`; substituir locks/threads Xenon por pthreads |
| Protocolo do controle | Reutilizar `xc_proto.c`; capturar o controle via SDL2 GameController/evdev |
| WebRTC, RTP, jitter e NACK | Protocolo/jitter originais já compilados; backend POSIX UDP próprio em `src/platform/arkos/xcw_port_posix.c`; ainda falta compilar/integrar libpeer/usrsctp/libsrtp ARM64 |
| Áudio Opus | Preservar o decoder/mixer; substituir xenon_sound por SDL2/ALSA |
| Vídeo H.264 e apresentação | Substituir Xenos/VMX por V4L2/MPP quando disponível, ou FFmpeg/NEON como fallback; medir no RK3326 |
| Armazenamento | Usar filesystem Linux e preservar `/home/ark/.config/orbita` nas atualizações |

## Limite técnico importante

O upstream não é uma aplicação Linux pronta. O executável XEX/ELF do Xbox 360 depende de PowerPC, libxenon, Xenos, framebuffer, áudio e rede específicos do console. O R36S é AArch64/RK3326/Mali; esses backends precisam ser substituídos. O submódulo não é copiado para o cartão SD e nenhum binário Xenon é empacotado.

A interface original também é ligada ao framebuffer/Xenos. A migração preservará primeiro a navegação, os estados e o comportamento; a renderização será adaptada ao SDL2/KMSDRM do ArkOS. Isso evita prometer identidade pixel a pixel antes de existir um backend Linux equivalente.

## Integração feita nesta branch

- Upstream completo fixado como submódulo Git.
- Build CMake compila os módulos portáveis originais `xc_proto.c` e `xc_jitter.c`.
- Build CMake também compila a máquina de estados original (`xc_session.c` + `xs_machine.c`) com backend POSIX de mutex para ArkOS.
- Adaptador POSIX/Linux para `xcw_port.h`: UDP não bloqueante, descoberta do IPv4 pela rota padrão, DNS do sistema, relógio monotônico e aleatoriedade por `getrandom`/`/dev/urandom` (sem fallback previsível).
- Testes smoke cobrem serialização metadata/gamepad, inicialização/liberação do jitter buffer e loopback UDP local.
- CI de host Linux separado para esta migração; a branch não substitui a release estável atual.

## Próximas etapas técnicas

1. Testar login/TLS e catálogo com a camada Linux do upstream, sem expor refresh tokens nos logs.
2. Adaptar a camada de transporte e o worker/threads de sessão para Linux.
3. Portar e compilar a pilha WebRTC ARM64 (libpeer, usrsctp, libsrtp, DTLS).
4. Conectar callbacks de vídeo/áudio aos decoders e saídas Linux do RK3326.
5. Integrar a UI/catalog original ao renderer SDL2 e mapear o gamepad R36S.
6. Empacotar um ZIP único em `/roms/ports/ORBITA`, preservando saves, cache e `/home/ark/.config/orbita`.
7. Só marcar a build como pronta depois de um teste físico de sessão completa no R36S.

## Observação sobre serviços Microsoft

O código upstream implementa um fluxo de sessão baseado em endpoints GSSV e cabeçalhos do cliente web Xbox. Esses endpoints não são uma API pública documentada para launchers de terceiros e podem mudar ou ser limitados pela Microsoft. A presença desse código no projeto não significa aprovação/afiliação da Microsoft nem garante que o serviço aceite o cliente. Esta branch não contorna entitlement, assinatura, região ou controles de acesso da conta.
