# ORBITA R36S Edition

## Build 0.8 — original ORBITA XUI port for R36S

- The first screen is Microsoft sign-in. The device-code flow starts automatically at boot.
- A QR code is generated locally from the exact `verification_uri` returned by Microsoft; the real device code is shown beside it. Nothing is hardcoded as a sample QR/code.
- The original ORBITA XUI drawing engine, Inter glyph atlas, logo, rounded-card rendering, animated focus and horizontal cover rows are ported from the upstream C implementation to SDL2.
- A 960×720 logical canvas is adapted proportionally to the R36S 640×480 (4:3) display.
- Catalog rows are organized as “Voltar a jogar”, “Mais populares na nuvem”, “Adicionados recentemente”, “Todos os jogos” and “Favoritos”.
- Catalog hydration stores official Microsoft poster art and, when present, wide hero artwork. The XUI falls back to the original blurred-cover treatment when a hero is not available.
- Microsoft refresh tokens remain stored outside the port's installation directory with restrictive file permissions; passwords are never collected.
- Logical SDL controller events and raw joystick events continue to be logged for mapping verification.

**Limit:** Build 0.8 improves the login and menu presentation; it does not yet establish a playable xCloud session. Selecting a game only records it as recent and displays an explicit notice. Microsoft/Xbox authentication and catalog access are not proof of streaming support.

## Existing catalog and offline behavior

- Popular and recently added lists are loaded from Microsoft's public Game Pass SIGL endpoints for Brazil/pt-BR.
- Display Catalog metadata is hydrated in batches; the app stores names, product IDs, official cover URLs and local image caches.
- Favorites, recent selections, metadata and downloaded artwork persist under the ORBITA data directory.
- Network requests run on a worker thread; TLS peer and hostname verification remain enabled.

## Controls

- D-pad: navigate the XUI rows and cards.
- A: show the selected game's details/selection notice (not a streaming launch in this build).
- X: toggle favorite.
- Y: refresh the catalog.
- In the login screen, A retries after a failure and Y cancels an active device-code request.

## Install

Extract `ORBITA.sh` and the `ORBITA/` directory into `/roms/ports/`. The build does not replace ArkOS or install Android.

CI validates ARM64 compilation, tests, GLIBC 2.27 compatibility and ZIP packaging. A successful CI build is not a substitute for testing on the physical R36S.
