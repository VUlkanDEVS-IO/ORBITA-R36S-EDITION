# ORBITA R36S — Roadmap de builds até a versão pronta

Objetivo: concentrar o máximo de subsistemas úteis em cada entrega, mantendo CI frequente e evitando builds cosméticas. Alvo: RK3326/AArch64, ArkOS4Clone, tela 640x480, SDL2, OTG Wi-Fi.

## Estado atual — Beta 0.5
- [x] Dashboard SDL2, navegação e painel de diagnóstico.
- [x] DARKexec inicial: valida e inicia ELF64 Linux AArch64.
- [x] Núcleo portátil do ORBITA: HTTP parser, protocolo Gamepad e jitter buffer RTP/H.264.
- [x] Camada Linux/POSIX para sockets, DNS, relógio, entropia e armazenamento.
- [x] OAuth Microsoft Device Code, polling, refresh e persistência privada do refresh token.
- [x] Troca de token Xbox User e XSTS; TLS via libcurl com validação de certificado/hostname.
- [x] Catálogo público SIGL Game Pass Cloud (BR/pt-BR), metadados Display Catalog e capas oficiais.
- [x] Busca com teclado virtual, favoritos, recentes locais e cache offline de metadados/capas.
- [x] CI ARM64 da Beta 0.5 passou: compilação, smoke tests, verificação ELF e ZIP.
- [ ] Teste físico no R36S e validação real das chamadas de catálogo/capas.
- [ ] Login real validado no R36S físico; dependente de teste com conta Microsoft.
- [ ] Catálogo GSSV filtrado por entitlement da conta, MRU oficial, streaming login, sessão xCloud, áudio/vídeo ainda não funcionais.

## Estratégia de código original
O projeto PS2 identifica o upstream público `Ruanzinh/orbita` como GPL-3.0 e atribui a autoria original a Sergio Lima / sergiolimasks. O port PS2 já contém módulos de login, Xbox auth, catálogo, sessão e WebRTC. A migração deve partir do código original e dos módulos portáveis do port PS2, sem copiar os backends MIPS/PS2 para ARM.

Ao importar código GPL-3.0:
- manter cabeçalhos de copyright/licença e avisos;
- marcar arquivos modificados e preservar a licença GPL-3.0 para derivados;
- manter `THIRD_PARTY.md`/inventário de dependências atualizado;
- não incluir tokens, credenciais, dumps de conta ou conteúdo proprietário.

## Build 0.2 — DARKexec ARM + SDL2/input completo
Entregar em uma única build:
- DARKexec como nome oficial do executor nativo Linux ARM64, com validação ELF, arquitetura, permissões, argumentos, diretório de trabalho, logs e códigos de saída.
- Interface SDL2: teclado + SDL_GameController, mapeamento R36S A/B/X/Y, D-pad, Start/Select, L1/R1, gatilhos e analógicos.
- Configuração de controles persistente, deadzone, teste visual dos eixos/botões e fallback para joystick SDL bruto.
- KMSDRM como caminho principal, fallback SDL disponível para diagnóstico; detecção de resolução e encerramento limpo.
- Áudio SDL básico, tela de configurações e painel de diagnóstico de CPU/RAM/rede.
- Testes unitários do executor e testes de input sem hardware.
Saída: ZIP /ports + binários DARKexec e ORBITA ARM64.

## Build 0.3 — Portabilidade do ORBITA original
- Importar/organizar os módulos portáveis: cJSON, parsing HTTP, modelos de catálogo, serialização e máquina de estados de sessão.
- Criar camada de plataforma Linux: armazenamento, relógio, threads, mutexes, sockets e logs; TLS foi integrado na Build 0.4.
- Separar claramente `platform/linux` dos módulos de protocolo.
- Compilar catálogo e login em testes de host; testes com respostas JSON sanitizadas.
- Não portar GSKit, libpad, DEV9/PS2IP, kernel PS2 ou assembly MIPS.
Saída: cliente com catálogo de demonstração/offline e camada de rede preparada.

## Build 0.4 — Conta Microsoft / OAuth
- [x] Fluxo OAuth de dispositivo: mostrar URL e código no R36S; usuário autoriza em celular/PC.
- [x] Polling, expiração, cancelamento, slowdown e refresh.
- [x] Xbox User Authentication e XSTS para o relying party GSSV.
- [x] TLS com validação de certificado/hostname via libcurl.
- [x] Refresh token em arquivo 0600, sem tokens nos logs ou no repositório.
- [x] Tela de login e status de conta.
- [ ] Validar autorização e XSTS com conta real no R36S.
- [ ] Tratar mensagens específicas de XErr e validar compatibilidade de libcurl/CA bundle no ArkOS.
Saída: fluxo de autenticação compilado; login real ainda aguarda validação no hardware.

## Build 0.5 — Catálogo real e biblioteca
- Catálogo da conta, populares/novos/recentes quando suportados pela API.
- Capas/hero images, cache em disco com limites e limpeza LRU.
- Busca, detalhes, favoritos/recentes e estados de disponibilidade.
- Paginação, retentativas com backoff e modo offline para cache.
Saída: navegação real no catálogo e seleção de título.

## Build 0.6 — Sessão xCloud e WebRTC
- Portar state machine de sessão, passport, SDP, ICE e signaling do código original.
- Integrar libpeer/usrsctp/libsrtp/DTLS-SRTP em versões ARM64 compatíveis, revisando licenças.
- Validar DNS, HTTPS, STUN/TURN, UDP, DTLS, SCTP e data channels.
- Reconexão, timeout, telemetria e diagnóstico de latência/perda.
- GamepadFrame do ORBITA ligado ao SDL; testar todos os botões.
Saída: sessão negociada e transporte de mídia recebido; isso ainda não significa imagem/áudio reproduzidos.

## Build 0.7 — Vídeo, áudio e performance
- H.264: testar decodificação por hardware disponível no sistema (Mali/V4L2 quando exposto) e fallback por software somente se desempenho permitir.
- Apresentação SDL2/OpenGL ES ou KMSDRM, sincronização e escala 640x480.
- Opus decode e saída ALSA/SDL, buffer adaptativo e controle de volume.
- Medir FPS, latência, RAM, temperatura, perda de pacotes e estabilidade.
- Reduzir resolução/bitrate quando necessário; perfis de baixa largura de banda.
Saída: primeiro streaming audiovisual ponta a ponta validado no R36S.

## Build 0.8 — Integração, robustez e instalação
- Fluxo completo: boot do port, rede, login, catálogo, jogo, controles, áudio/vídeo e saída.
- UI polida, capas, mensagens, configurações, logs exportáveis e recuperação de falhas.
- Instalador ZIP único para `/roms/ports`, sem exigir terminal.
- Verificação de espaço, atualização segura sem apagar saves/config/token e desinstalação limpa.
- Matriz de testes ArkOS4Clone e ArkOS; validar adaptadores OTG conhecidos.
Saída: release candidate para testes públicos.

## Build 1.0 — Release pronta
Critérios obrigatórios:
- CI ARM64 verde e artefato reproduzível.
- Teste no R36S físico: tela, áudio, controles, Wi-Fi OTG, login/logout e catálogo.
- Pelo menos uma sessão de streaming completa, com vídeo, som e input bidirecional.
- Sessão longa, reconexão e encerramento sem corromper dados.
- Documentação, licenças, hashes, changelog e pacote final.
- Nenhum recurso marcado como funcional sem evidência de teste.

## DARKexec: limite de escopo
DARKexec é o executor oficial de payloads Linux nativos ELF64 AArch64. Ele não converte automaticamente XEX/XBE/ISO de Xbox 360 para ARM64, não é um emulador Xenon e não remove DRM. Executar ports de jogos como os do OldBits exige runtime/recompilação específico por título e análise independente; isso será uma linha de pesquisa separada, não uma promessa do executor.

## Otimização de tempo
- Builds 0.2–0.5 em sequência rápida, com testes unitários e integração paralela onde possível.
- Builds 0.6–0.7 são os maiores riscos técnicos e recebem gates próprios.
- Um único workflow CI com jobs paralelos: lint/testes host, build ARM64, auditoria de licenças e empacotamento.
- Gerar ZIP em cada build para facilitar teste; manter artefatos com versão e SHA-256.
- Não sacrificar validação de segurança de OAuth/TLS para acelerar.
