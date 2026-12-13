# ORBITA R36S Edition

Port nativo Linux/ARM64 do ORBITA para R36S e firmwares da família ArkOS.

## Build 0.2
- DARKexec: validador/launcher de ELF64 Linux AArch64, com checagem de cabeçalho, tipo ELF e limites da tabela de segmentos.
- Interface SDL2: painel de controles, leitura dos dois analógicos, hotplug de controles e detecção de dispositivo de áudio.
- Configuração inicial de deadzone para os dois sticks e mapeamento SDL2.
- Workflow ARM64 dedicado, validação básica do DARKexec e pacote ZIP para /roms/ports.

**Limites importantes:** DARKexec executa apenas programas Linux nativos ELF64/AArch64. Não é emulador de Xbox 360/PS2 e não converte XEX/ISO para ARM64. A tela de áudio nesta etapa detecta/abre o dispositivo SDL2; ainda não há reprodução de áudio de streaming. Os valores dos analógicos são expostos no painel para validar o mapeamento no R36S; a calibração física depende de teste no aparelho.

## Próximas etapas
- 0.3: camada de plataforma Linux e integração dos módulos portáveis do ORBITA original.
- 0.4: OAuth Microsoft por fluxo de dispositivo, armazenamento seguro e autenticação Xbox.
- 0.5: catálogo real, capas, pesquisa e favoritos.
- 0.6–0.7: sessão xCloud, WebRTC, vídeo H.264, áudio Opus e controles no streaming.
- 0.8–1.0: integração, pacote final, testes físicos e lançamento.

## Hardware alvo
- Rockchip RK3326 / AArch64
- Mali-G31 (aceleração gráfica ainda precisa ser validada no R36S)
- Tela 640×480
- ArkOS / ArkOS4Clone
- Adaptador Wi-Fi USB via OTG, usando a rede configurada no sistema.

## Instalação
Baixe o artefato ORBITA-R36S-BETA-0.2-ARM64 do workflow de Actions e extraia orbita.sh e a pasta orbita em /roms/ports/ORBITA/. Execute orbita.sh pelo menu Ports.

Uma compilação CI bem-sucedida valida compilação e empacotamento, não substitui o teste no R36S físico.
