# ORBITA R36S Edition

<p align="center">
  <img src="assets/orbita-cover.jpg" alt="ORBITA 2.0 — Xbox Cloud Gaming" width="640">
</p>

**Port nativo Linux/ARM64 do ORBITA para R36S (RK3326) e ArkOS.** O projeto adapta a interface e o fluxo de Xbox Cloud Gaming para o portátil; não instala Android e não substitui o firmware do aparelho.

- **Repositório:** https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION
- **Downloads públicos:** https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases
- **Todas as execuções de CI/build:** https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions
- **Correções atuais 2.0 (PR #4):** https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/pull/4

## Versão recomendada: 2.0 Update 1

<sup>Build ARM64 #258 · 14/12/2026 · prerelease · CI concluído com sucesso</sup>

- [Baixar ZIP ARM64 — ORBITA-R36S-2.0-dev-ARM64.zip](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases/download/v2.0.0-update1/ORBITA-R36S-2.0-dev-ARM64.zip)
- [Baixar checksum SHA-256](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases/download/v2.0.0-update1/ORBITA-R36S-2.0-dev-ARM64.zip.sha256)
- [Notas completas da Release 2.0 Update 1](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases/tag/v2.0.0-update1)
- [Log da Build #258](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49423100628)

### O que mudou na 2.0 Update 1

1. **Inicialização de jogos / QR da Microsoft Store:** o cache local de jogos da conta deixou de ser usado como bloqueio definitivo. Títulos do catálogo Cloud podem seguir para a validação de entitlement/oferta em tempo real pelo fluxo GSSV. Isso evita mandar automaticamente para o QR um jogo que só não apareceu no cache local. A Microsoft ainda decide se a conta, região e assinatura têm direito de iniciar aquele jogo.
2. **Controles físicos do R36S:** no menu do ORBITA, **B físico confirma/seleciona** e **A físico volta**. O mapeamento dos botões durante a sessão Xbox Cloud permanece separado para não alterar os comandos enviados ao jogo.
3. **Catálogo mais rápido:** a interface recebe os títulos em lotes progressivos, prioriza jogos populares e recém-adicionados, e não precisa esperar toda a hidratação do catálogo para começar a desenhar as linhas.
4. **Menos pressão de memória/rede:** cache de capas decodificadas reduzido e downloads de arte mais leves, evitando trabalho duplicado em segundo plano.

### Validação importante

A Build #258 passou pela compilação ARM64, empacotamento e etapa de publicação automática. **Isso não equivale a um teste completo de streaming no hardware.** Ainda é necessário validar no R36S real: login, abertura de jogos com diferentes tipos de entitlement, vídeo, áudio, latência, botões e saída da sessão. A Release está marcada como prerelease por esse motivo.

## Histórico das builds principais

A página de Actions contém o histórico completo de execuções, inclusive tentativas canceladas e builds de desenvolvimento. Abaixo estão os marcos e execuções importantes que têm links diretos:

| Versão / marco | Build / execução | Resultado | Link |
|---|---:|---|---|
| 2.0 Update 1 — correção de QR, controles e catálogo | #258 | **Sucesso** | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49423100628) |
| 2.0 — ajustes anteriores de interface | #254 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49410985594) |
| 2.0 DEV — recursos sociais e painel | #251 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49410658221) |
| 2.0 DEV — correção de foco/configurações | #239 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49409733418) |
| 2.0 DEV — controles sociais | #234 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49408703984) |
| 2.0 DEV — validação de integração | #221 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49406954580) |
| 1.4.1 — Store handoff / fluxo de títulos não possuídos | #220 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49406051566) |
| 1.4.0 — correção de recursos da tela de detalhes | #216 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49396709896) |
| 1.3.2 — controles e mapeamento FN | #203 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49390283044) |
| 1.3.2 — correção do Guide/Nexus | #197 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49389251665) |
| 1.3.1 — recuperação do pipeline de vídeo | #192 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49384629080) |
| 1.3 — recuperação de frames V4L2 | #190 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49378460436) |
| RC4 — candidato térmico/adaptativo | #182 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49367028779) |
| RC3 — diagnóstico de streaming/controles | #173 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49364233753) |
| RC2 — ajustes de entitlement | #168 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49359590574) |
| Catálogo/entitlements — etapa anterior | #161 | Sucesso | [Abrir build](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions/runs/49354200595) |

### Releases para download

- **[2.0 Update 1 — ARM64](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases/tag/v2.0.0-update1):** versão corretiva mais recente.
- **[1.0.0 RC1 — ARM64](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases/tag/v1.0.0-rc1):** release candidate anterior, mantida apenas para histórico; não contém as correções da 2.0 Update 1.
- **[Todas as releases](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/releases):** lista pública de pacotes e checksums.
- **[Todas as builds e tentativas de CI](https://github.com/VUlkanDEVS-IO/ORBITA-R36S-EDITION/actions):** histórico completo; builds canceladas/falhas não devem ser tratadas como downloads válidos.

## Instalação no ArkOS / R36S

1. Baixe o ZIP ARM64 da release desejada.
2. Extraia o conteúdo do pacote na estrutura de ports do cartão SD, preservando a pasta e os arquivos internos do ZIP.
3. Inicie o ORBITA pelo EmulationStation/Ports.
4. Mantenha os dados de conta e configurações na área de dados do ORBITA; não apague essa pasta ao atualizar se quiser preservar login e preferências.

O ORBITA é um port Linux nativo. **Não é um Android completo, emulador de Xbox, conversor de XEX/ISO nem substituto do ArkOS.**

## Requisitos e limites técnicos

- R36S com SoC Rockchip RK3326, arquitetura ARM64 e ArkOS compatível.
- Rede funcional para autenticação, catálogo e streaming.
- Serviços Microsoft/Xbox podem limitar catálogo, entitlement, região, assinatura e privacidade da conta.
- Capas e metadados em cache podem aparecer offline; iniciar ou atualizar o catálogo exige rede.
- CI verde comprova o que foi executado no pipeline, não desempenho, estabilidade térmica, FPS ou latência em cada unidade física.

## Privacidade

O projeto não deve solicitar a senha Microsoft diretamente. O fluxo de autenticação usa o mecanismo de login por dispositivo; tokens e dados privados da conta devem permanecer na área de dados local do ORBITA, fora da pasta do port. Não publique logs contendo tokens, códigos de autenticação ou identificadores privados.

## Desenvolvimento e licença

O código deste repositório está sob **GNU GPL-3.0**. Consulte [LICENSE](LICENSE) e [THIRD_PARTY.md](THIRD_PARTY.md) para os termos e avisos de componentes de terceiros. Alterações e redistribuições devem respeitar a licença aplicável.

---

*ORBITA R36S Edition · VUlkanDEVS-IO · atualização documental: 14/12/2026*
