# ORBITA R36S Edition — Beta 0.1

## Escopo desta build
- Aplicativo SDL2 nativo para Linux ARM64.
- Interface 640x480 para R36S, navegação por D-pad e confirmação A.
- Detecção de controladores SDL e encerramento pelo botão B.
- Diagnóstico de interface Wi-Fi e conectividade DNS usando a rede configurada no ArkOS4Clone.
- Executor `orbita-exec` que valida ELF64 little-endian AArch64 antes de iniciar um payload nativo do usuário.
- Workflow GitHub Actions em runner ARM64 que compila, verifica a arquitetura ELF e empacota para `/ports`.

## Limites honestos
Esta versão é uma base de execução e diagnóstico. Não contém um recompilador de jogos Xbox 360, não executa XEX/XBE/ISO diretamente e não inclui jogos, BIOS ou firmware. O executor aceita apenas executáveis Linux ELF64 AArch64. Jogos de Xbox 360 exigem um port/recompilação específico por título, com código-fonte ou uma cadeia de recompilação legalmente disponível; não é possível transformar um XEX em ARM64 apenas com um wrapper genérico.

O OldBits descreve seus ports como recompilados para ARM. A página pública do Left 4 Dead confirma o título como Xbox 360 e acesso antecipado, mas não publica a cadeia de recompilação nem os detalhes internos do port. Não copiamos nem tentamos contornar proteções do OldBits; a engenharia reversa aqui se limita a estudar interfaces públicas, formatos documentados e compatibilidade geral.

## Próximas etapas
1. Testar o ZIP em ArkOS4Clone real e validar SDL2/KMSDRM, controles e Wi-Fi OTG.
2. Isolar do ORBITA-PS2 os módulos portáveis: catálogo, JSON, autenticação e protocolo.
3. Substituir os backends PS2 (GSKit, libpad, DEV9/SMAP e sockets PS2) por Linux/SDL2/POSIX.
4. Integrar TLS e WebRTC em ARM64 após validar dependências e licenças.
5. Desenvolver uma cadeia de ports nativos por jogo, separada do cliente ORBITA.

## Instalação
Extraia `orbita.sh` e a pasta `orbita/` para `/roms/ports/` (ou a pasta Ports equivalente do seu ArkOS). O arquivo final é gerado como artifact do workflow.
