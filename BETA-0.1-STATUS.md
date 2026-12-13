# ORBITA R36S - Build 0.2 status

## Implementado nesta build
- DARKexec oficial: valida ELF64 little-endian, AArch64, ET_EXEC/ET_DYN e limites da tabela de program headers antes de executar.
- Painel SDL2 de controles com contagem de controles conectados e telemetria dos eixos dos dois analógicos.
- Detecção de hotplug SDL GameController.
- Inicialização opcional do subsistema SDL2 Audio e tentativa de abrir o dispositivo padrão.
- Configuração de deadzone 12000 para ambos os analógicos.
- Workflow ARM64 dedicado com verificações de arquitetura, códigos de erro do DARKexec e criação do ZIP para Ports.

## Ainda não implementado
- Não há login Microsoft, OAuth, Xbox User Auth ou XSTS nesta build.
- Não há catálogo online real.
- Não há sessão xCloud, WebRTC, decodificação H.264 ou áudio Opus.
- A detecção SDL Audio não equivale a reprodução de áudio.
- A telemetria SDL não confirma o mapeamento real do controle interno do R36S; precisa de teste físico.
- A aceleração Mali/KMSDRM ainda precisa de validação no aparelho.

## Critério de validação
O workflow deve compilar em runner ARM64, verificar que ambos os executáveis são AArch64, confirmar que DARKexec rejeita chamada sem argumento e arquivo inválido, e empacotar ORBITA-R36S-BETA-0.2.zip.
