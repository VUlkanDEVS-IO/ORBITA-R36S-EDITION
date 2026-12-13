# ORBITA R36S — Estado Beta 0.5

## Implementado
- Dashboard SDL2 e autenticação Microsoft/Xbox da Build 0.4 preservados.
- Catálogo público Game Pass Cloud SIGL v3 para Brasil/pt-BR: populares e adicionados recentemente.
- Hidratação Display Catalog em lotes de até 20 IDs.
- Nome localizado e arte oficial (Poster/BoxArt/BrandedKeyArt).
- Capas JPEG oficiais com resolução 176x264 e cache persistente.
- Busca por nome com teclado virtual no controle (L1 abre; D-pad/A digitam) e suporte a teclado USB.\n- Favoritos persistentes e lista dos 12 jogos recentemente selecionados.
- Cache offline de metadados, favoritos, recentes e até 36 capas em destaque.
- Worker em thread separada; validação TLS peer/hostname.
- Teste smoke para leitura do cache e API de busca.

## Limitações
- SIGL é catálogo público: não confirma entitlement/possibilidade de streaming para a conta.
- Não há ainda consulta GSSV autenticada a `/v2/titles` nem filtro de jogos disponíveis por conta.
- A lista de recentes é local (jogos selecionados no menu), não o MRU oficial da conta Xbox.
- A busca por texto nesta etapa usa teclado USB; teclado virtual de controle fica para uma revisão posterior.
- A capa só fica disponível offline depois de baixada; esta build prioriza as primeiras 36 entradas.
- A seleção de jogo não inicia streaming. GSSV session, ICE/DTLS/SRTP, WebRTC, H.264 e Opus continuam pendentes.
- CI ARM64 da Build 0.5 passou (compilação, testes smoke, verificação ELF e ZIP).\n- Teste físico no R36S/ArkOS e validação de catálogo/capas pela rede ainda pendentes.

## Segurança
- Catálogo e imagens são obtidos por HTTPS com validação de certificado e hostname.
- Nenhuma credencial Microsoft é gravada no cache do catálogo.
- Endpoints SIGL/Display Catalog são interfaces públicas não documentadas como API de terceiros; podem mudar.
