# ORBITA 2.2 — Plano técnico e critérios de validação R36S

**Branch de trabalho:** `feature/orbita-2.2-r36s-bench-foundation`  
**Base:** código corretivo 2.0 Update 1 (commit `4570e66b3d2071d8cc0cf47a28bc094e478a56ea`)  
**Alvo:** R36S RK3326 / AArch64 / ArkOS, tela 640×480, 1 GB RAM.

## 1. Regras de engenharia

A 2.2 será otimizada para o hardware real, não para números de marketing nem para um PC de CI.

- Não declarar aceleração de hardware só porque um device node existe ou porque o decoder abriu. O backend só será considerado acelerado depois de publicar quadros decodificados pelo caminho de hardware.
- Não aumentar resolução, FPS ou bitrate sem medir CPU, memória, fila, perda, atraso de decodificação e estabilidade térmica no aparelho.
- Não usar fila ilimitada. Em streaming interativo, descartar conteúdo antigo e recuperar em IDR é preferível a acumular segundos de atraso.
- Nunca fazer I/O, alocação grande, HTTP ou espera bloqueante dentro do callback de áudio.
- Não quebrar o fluxo de autenticação/sessão upstream para “simular” conexão. Estados de sessão precisam corresponder a eventos reais.
- Manter fallback de software funcional, mas identificá-lo claramente nos diagnósticos.
- Manter o port Linux/ArkOS; nada de Android completo ou dependência de um PC intermediário.

## 2. Base técnica confirmada e limites

| Subsistema | Evidência / estado do código | Decisão 2.2 |
|---|---|---|
| CPU / RAM / tela | RK3326: 4× Cortex-A35 até 1,5 GHz; R36S típico: 1 GB RAM e LCD 640×480. | Perfil conservador; medir no aparelho e considerar memória livre real, não só RAM total. |
| GPU | O RK3326 integra Mali-G31 MP2. O driver Linux disponível depende do kernel, device tree e userspace da imagem ArkOS. | Detectar DRM/Panfrost em runtime; não exigir GPU acelerada para iniciar. Validar renderer e composição separadamente. |
| Vídeo | O SoC anuncia decodificação H.264 até 1080p; isso não prova que o kernel/firmware do cartão expõe um caminho utilizável. | Negociar V4L2/MPP, verificar formato e publicar frame real; FFmpeg software é fallback explícito. |
| MPP | O projeto oficial Rockchip MPP lista a família RK332x e fornece API MPI; o próprio guia condiciona suporte à combinação de driver/kernel e plataforma. | Manter versão de MPP fixada e verificar o caminho de saída, strides, buffers e sincronização. |
| WebRTC | O ORBITA usa ICE/DTLS-SRTP e callbacks de mídia. O vídeo passa por fila limitada de access units. | Medir perda, jitter, backlog, tempo de decode e render; preservar máquina de estados upstream. |
| Áudio | O port já decodifica Opus e usa ring buffer PCM para SDL. | Medir underrun, atraso e sincronização A/V; callback permanece sem bloqueio. |
| Catálogo / conta | Catálogo público não equivale a entitlement. A decisão de iniciar deve vir da validação autenticada da sessão/oferta. | Cache melhora UX, mas nunca vira autoridade de compra ou disponibilidade. |

Fontes primárias:
- Rockchip RK3326: https://www.rock-chips.com/a/en/products/RK33_Series/2018/0514/900.html
- Rockchip MPP — guia de desenvolvimento: https://github.com/rockchip-linux/mpp/blob/develop/doc/Rockchip_Developer_Guide_MPP_EN.md
- Rockchip MPP — código e issues: https://github.com/rockchip-linux/mpp
- ORBITA upstream (GPL-3.0): https://github.com/Ruanzinh/orbita

## 3. Implementação inicial desta branch

### Benchmark de cópia YUV420 no próprio R36S

Foi adicionado `orbita-r36s-video-bench`, ferramenta ARM64 que executa o mesmo caminho de cópia/de-interleave usado pelo pipeline de vídeo:

- 640×360 YUV420;
- layouts NV12, NV21 e planar;
- strides com padding (não assume linhas contíguas);
- número de frames configurável;
- throughput em frames/s e MiB/s;
- latência p50, p95 e p99;
- margem do orçamento de 33,3 ms por frame para 30 FPS;
- checksum simples para confirmar que o destino foi escrito.

Exemplos no terminal do R36S:

```sh
./orbita-r36s-video-bench 600 nv12
./orbita-r36s-video-bench 600 nv21
./orbita-r36s-video-bench 600 planar
```

O benchmark mede **somente a cópia/de-interleave YUV**. Não mede decode MPP, WebRTC, GPU, display, áudio nem latência de ponta a ponta. Resultado de CI/PC não substitui execução no R36S.

## 4. Fases da 2.2

### 2.2.0 — Instrumentação e baseline
- [x] Criar benchmark de cópia YUV executável no dispositivo.
- [ ] Executar NV12/NV21/planar no R36S com a mesma build e guardar logs.
- [ ] Capturar baseline com sessão real: input FPS, decoded FPS, rendered FPS, frames dropped, fila, decode p50/p95/p99, underruns de áudio, CPU, RAM e temperatura.
- [ ] Repetir em Wi-Fi USB com sinal bom e sinal congestionado.

### 2.2.1 — Decoder e fila de vídeo
- [ ] Validar MPP no kernel ArkOS real: `/dev/mpp_service`, formato H.264, info-change, stride, tamanho de buffer e sincronização.
- [ ] Confirmar por contadores que quadros MPP reais foram publicados; comparar com V4L2 Request e FFmpeg.
- [ ] Medir atraso por access unit; ajustar limites de fila e recuperação IDR com dados, sem remover o limite de memória.
- [ ] Verificar SPS/PPS, resolução variável e reconfiguração do decoder sem congelar a UI.
- [ ] Adicionar teste de sequência longa e teste de recuperação após perda/IDR.

### 2.2.2 — Renderização e sincronização
- [ ] Medir custo de upload/cópia SDL e apresentação na tela 640×480.
- [ ] Comparar renderer SDL acelerado disponível no ArkOS com caminho software.
- [ ] Não introduzir OpenGL/Vulkan como requisito até confirmar driver funcional no aparelho.
- [ ] Medir sincronização áudio/vídeo e descarte de frames atrasados.

### 2.2.3 — Rede e áudio
- [ ] Expor RTT, jitter, perda RTP, bitrate recebido e variação do buffer.
- [ ] Adaptar bitrate em passos pequenos e com histerese; evitar oscilações rápidas.
- [ ] Medir underruns e ocupação do ring buffer Opus/PCM.
- [ ] Garantir que stop/reconnect não deixe thread, socket, callback ou áudio órfão.

### 2.2.4 — Conta, catálogo e UX
- [ ] Testar títulos OWN, Game Pass, F2P e console-only com respostas reais e sanitizadas.
- [ ] Garantir que QR da Store só apareça quando o resolver autenticado confirmar ausência de entitlement.
- [ ] Catálogo progressivo, cache com validade e cancelamento de downloads quando o usuário sai da tela.
- [ ] Validar todos os botões físicos, sticks, FN e overlay Xbox em jogo real.

## 5. Matriz de validação obrigatória

| Teste | Critério de aprovação |
|---|---|
| Boot no ArkOS | Abre e fecha sem terminal, sem travar EmulationStation. |
| Memória | Sem crescimento contínuo; pico e memória livre registrados durante sessão de 20 min. |
| Decode | Backend identificado por frames reais; sem declarar hardware por mera detecção. |
| 30 FPS | Medir p50/p95/p99; p95 de processamento de frame deve ficar abaixo de 33,3 ms para sustentar 30 FPS. |
| Atraso | Fila limitada; backlog não cresce continuamente quando rede oscila. |
| Áudio | Sem underrun persistente; stop/reconnect libera o dispositivo. |
| Rede | Sessão mantém controle responsivo em Wi-Fi USB estável; falhas exibem causa real. |
| Controles | B físico confirma na UI, A físico volta; mapeamento in-game validado separadamente. |
| Sessão | Login, start, reconnect, stop e saída pelo Xbox Guide sem estado falso ou processo órfão. |

## 6. O que não será prometido

- 1080p60 ou 720p60 só porque o datasheet do SoC anuncia decodificação nessa classe.
- GPU acelerada sem confirmar driver e apresentação no ArkOS instalado.
- FPS ou latência “perfeitos” sem logs coletados no R36S.
- Compatibilidade com toda variante de placa/DTB/clone sem testar.
- Uma build de produção antes de CI ARM64, smoke tests e validação física.

## 7. Como reportar um teste

Anexar o arquivo de log do ORBITA e a saída dos três comandos de benchmark. Remover códigos de dispositivo Microsoft, refresh tokens, XSTS, cookies, e-mails e identificadores de conta antes de compartilhar.

**Status:** fundação de medição implementada nesta branch. Otimizações do decoder/render/rede permanecem bloqueadas até coletar baseline físico, para evitar “otimizações” que só pioram a latência ou estabilidade.
