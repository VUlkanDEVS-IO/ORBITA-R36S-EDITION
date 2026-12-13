# ORBITA R36S Edition

Port Linux/ARM64 do ORBITA para R36S e firmwares da família ArkOS.

## Build 0.3 — núcleo portátil
- Importados do upstream ORBITA (GPL-3.0): parser incremental HTTP/1.1, serializador do protocolo xCloud/Gamepad e buffer de jitter/reassembly RTP H.264.
- Criada camada POSIX Linux para DNS/resolução, TCP bloqueante e não bloqueante, relógio monotônico, sincronização de hora, entropia do sistema e armazenamento persistente com gravação atômica.
- Painel ENGINE executa uma verificação real dos três módulos portados.
- Testes automáticos no CI ARM64 e pacote ZIP de Ports.
- Créditos e licenças dos componentes em `THIRD_PARTY.md`.

## Limites desta build
O parser HTTP, protocolo Gamepad e núcleo de jitter H.264 estão compilados e passam por testes locais de CI. Isso ainda não significa que a autenticação Microsoft, o catálogo ou uma sessão xCloud estejam funcionando. A camada POSIX implementa o contrato de transporte/armazenamento necessário para essas etapas, mas o cliente TLS/módulos de login ainda serão integrados e validados nas próximas builds. O buffer H.264 recebe RTP já descriptografado; SRTP/WebRTC e decodificação de vídeo ainda não estão conectados.

DARKexec executa somente ELF64 Linux/AArch64 nativo. Não é emulador de Xbox/PS2 e não converte XEX/ISO.

## Alvo
RK3326/AArch64, Mali-G31, tela 640×480, ArkOS/ArkOS4Clone e Wi-Fi USB OTG configurado pelo próprio sistema.

## Instalação
Baixe `ORBITA-R36S-BETA-0.3-ARM64` no workflow de Actions. Extraia `orbita.sh` e a pasta `orbita` em `/roms/ports/ORBITA/`. O armazenamento persistente fica em `$HOME/.config/orbita` por padrão; pode ser sobrescrito com `ORBITA_DATA_DIR`.

CI verde comprova compilação, testes automatizados e empacotamento ARM64 — não substitui teste físico no R36S.
