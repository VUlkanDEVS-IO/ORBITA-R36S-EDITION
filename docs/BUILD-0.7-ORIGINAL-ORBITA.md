# ORBITA R36S — Build 0.7: reconstrução fiel do cliente ORBITA

## Objetivo

Esta linha de desenvolvimento deixa de tratar a interface de diagnóstico da Beta 0.5/0.6 como se fosse o produto final. O objetivo é portar para Linux ARM64/RK3326 a experiência e os subsistemas do cliente ORBITA de Xbox 360 RGH/JTAG, preservando a identidade visual e as funções reais sempre que a arquitetura permitir.

O R36S não executa o ELF libxenon do Xbox 360. O port precisa compilar nativamente para AArch64 e implementar/adaptar a camada de plataforma Linux. Não renomear binários nem telas de diagnóstico para sugerir que o cliente original já foi portado.

## Referência funcional

O projeto upstream ORBITA descreve:
- login Microsoft/Xbox no próprio dispositivo;
- catálogo de jogos em nuvem com capas e seções de recentes, populares e novidades;
- início de sessões Xbox Cloud Gaming;
- transporte WebRTC e decodificação H.264;
- áudio Opus;
- entrada de controle e manutenção de sessão.

Referência pública de código e documentação: https://github.com/Ruanzinh/orbita (GPL-3.0). A implementação de Xbox 360 usa libxenon e pressupõe hardware/serviços específicos do Xbox 360. O código não pode ser copiado como se fosse um binário Linux ARM64. Cada módulo deve ser avaliado quanto à portabilidade, dependências e licença.

## Regras de produto

1. A tela principal deve ser a interface ORBITA, não um painel genérico de diagnóstico.
2. O catálogo deve distinguir jogos listados publicamente de jogos realmente disponíveis para a conta.
3. Selecionar um jogo não pode ser apresentado como iniciar streaming.
4. Não exibir indicadores "OK" para subsistemas que só passaram por teste de compilação.
5. Toda função ausente deve aparecer como indisponível/em desenvolvimento, sem simulação enganosa.
6. Manter compatibilidade com 640×480, ArkOS/ArkOS4Clone e controles integrados do R36S.
7. Não alterar saves, configuração do sistema, Wi-Fi ou arquivos fora da pasta do port durante instalação.

## Plano de implementação

### 0.7.1 — Entrada e navegação (primeiro bloqueio)
- Instrumentar eventos SDL de GameController e joystick bruto, registrando índice, nome, GUID, botão físico e evento lógico.
- Corrigir o mapeamento real do controle interno do R36S. O relato de hardware atual é: pressionar A está sendo interpretado como movimento para cima; não assumir que o mapeamento padrão SDL corresponde ao layout físico.
- Criar teste visual de cada botão e eixo, incluindo A/B/X/Y, D-pad, Start/Select, L1/R1 e sticks.
- Separar ações de navegação, voltar, confirmar e ação contextual; não usar A para apenas marcar um jogo como recente.
- Permitir configuração persistente do mapeamento depois que o diagnóstico identificar os índices reais.

Critério de aceite: cada botão aciona somente a ação indicada na tela; A confirma; D-pad move uma única posição; B volta; Start abre o menu definido. Testar no R36S físico, não apenas em CI.

### 0.7.2 — Interface ORBITA
- Remover o painel de diagnóstico como tela inicial.
- Recriar a hierarquia visual do cliente ORBITA: marca, conta/perfil, biblioteca/catálogo com capas, estados de carregamento e mensagens de rede.
- Navegação por seções de catálogo, populares, novidades, recentes e favoritos, com foco e seleção legíveis em 640×480.
- Cartões/capas com proporção consistente, carregamento assíncrono, cache e fallback visual.
- Tela de detalhes com título, arte, disponibilidade e ação de jogar somente quando sessão estiver implementada.
- Animações e transições leves, respeitando o orçamento de CPU/GPU do RK3326.

Critério de aceite: screenshots e vídeo capturados no R36S mostram a interface principal de produto, não telas de engenharia.

### 0.7.3 — Conta e catálogo real
- Revisar OAuth, Xbox User Authentication e XSTS com respostas de teste sanitizadas.
- Implementar consulta de entitlement/serviço da conta; catálogo público sozinho não é prova de disponibilidade.
- Paginação, estados vazios, erros recuperáveis e cache offline.
- Nunca gravar access/refresh tokens em logs, screenshots ou artefatos de CI.

### 0.8 — Sessão e transporte
- Portar/adaptar a máquina de estados de sessão do upstream.
- Implementar signaling, SDP, ICE, STUN/TURN e transporte WebRTC conforme dependências compatíveis com ARM64.
- Testar DNS, HTTPS, UDP, DTLS-SRTP e SCTP separadamente.
- Ligar o protocolo de gamepad do ORBITA aos eventos SDL já calibrados.

### 0.9 — Vídeo, áudio e desempenho
- Decoder H.264 viável no RK3326 (hardware quando suportado e fallback documentado).
- Áudio Opus com sincronização A/V.
- Medir latência, perda, uso de RAM, temperatura e estabilidade.
- Não anunciar 720p60 antes de demonstrar essa taxa no hardware; resolução e frame rate devem ser adaptativos ao desempenho real do R36S.

## Estado honesto da Build 0.6

- Interface SDL2 abre no R36S.
- Renderer de fallback e diagnóstico foram adicionados.
- Login Microsoft e catálogo foram compilados, mas não equivalem a sessão xCloud funcional.
- Streaming xCloud, WebRTC de produção, decoder H.264 integrado e áudio de streaming não estão entregues.
- O usuário confirmou vídeo e controles, mas reportou que o botão A está deslocando a seleção para cima. O próximo teste físico deve capturar o evento bruto para identificar a origem antes de alterar o mapa.

## Testes obrigatórios por build

- CI: build ARM64, testes unitários, verificação ELF/dependências, empacotamento ZIP e verificação de conteúdo.
- Host: teste automatizado do mapeador de eventos e da máquina de estados da UI.
- R36S: vídeo de boot, captura de tela, matriz de botões, rede real e log de runtime.
- Publicar artefato com número de build, commit SHA, lista de módulos realmente funcionais e limitações conhecidas.

## Licença e atribuição

A referência pública Ruanzinh/orbita declara GPL-3.0. Antes de incorporar qualquer arquivo upstream, preservar cabeçalhos e avisos, registrar origem e modificações, revisar dependências e manter a distribuição derivada compatível com GPL-3.0. Não incorporar segredos, tokens, dados de conta ou conteúdo proprietário.
