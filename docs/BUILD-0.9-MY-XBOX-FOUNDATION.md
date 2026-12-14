# ORBITA 0.9 — My Xbox foundation

## Goal

Replace the public Game Pass discovery rows with an account-aware experience. The default authenticated view must not label public catalog entries as owned games.

## Current 0.8 baseline (verified from source)

- Microsoft consumer OAuth device-code flow requests `XboxLive.signin openid profile offline_access`.
- The app exchanges the Microsoft access token for Xbox User and XSTS tokens.
- The refresh token is persisted; Xbox User/XSTS tokens are currently transient and are not exposed to the catalog layer.
- The current catalog is built from public Brazil/pt-BR Game Pass SIGL feeds and public Display Catalog metadata.
- Current rows are Recent, Popular, New, All, Favorites. These are discovery lists, not the user's owned library.
- Game selection does not start a cloud session.

## 0.9 milestones

### A. Identity and token lifecycle
- Add a narrow authenticated-session interface between auth and account services.
- Keep access, refresh, Xbox User and XSTS tokens in memory only where possible; never log tokens or commit them.
- Refresh and expiry handling must be explicit. Preserve the existing refresh-token file and permissions.
- Expose only safe account display data to the UI (gamertag, gamer picture, XUID where allowed).

### B. My Library (ownership-aware)
- Research and use only documented/authorized Microsoft or Xbox interfaces available to this client.
- Distinguish direct ownership, subscription access, cloud-play availability, and public catalog discovery as separate entitlement states.
- Do not infer ownership from presence in a public Game Pass feed.
- If no supported consumer endpoint is available to this client, show a clear unavailable/unsupported state rather than fabricate a personal library.
- Cache results with account identity and expiry; never mix accounts or reuse one account's cached library after sign-out/account change.

### C. Game details and Store handoff
- Add a details view with product metadata, entitlement status, and an external official Xbox/Microsoft Store handoff.
- A QR code must encode only a verified official URL for the selected product. Do not claim a purchase is complete or process payment inside ORBITA.
- Show a purchase/Store action only when a verified official product URL exists.

### D. Xbox profile and social features
- Investigate documented Xbox services capabilities for profile, achievements, friends and presence.
- Some Xbox services features require title registration, partner enrollment, publisher configuration, or approved scopes. Gate each feature on actual authorization.
- Do not show fake chat, presence, friends, or achievement data. Do not implement account-to-account messaging until an approved interface and permissions are confirmed.

### E. Cloud Gaming
- Keep streaming as a separate milestone from sign-in and catalog.
- Investigate official supported Xbox Cloud Gaming client/developer paths and any applicable program requirements.
- Do not reverse engineer private service endpoints, bypass access controls, replay browser credentials, or embed a user's tokens in a server.
- Until an authorized and technically supported client path is available, display Cloud Play availability as informational only and do not show a fake Play/streaming action.

## UI proposal

- Header: gamertag + avatar + account status.
- Main row: **Minha biblioteca** (only positively verified entitlements).
- Secondary row: **Disponíveis para jogar na nuvem** (only when eligibility can be verified).
- Product detail: ownership/subscription/cloud status, official Store/Xbox QR/link.
- Optional discovery row may exist only under a clearly separate **Explorar catálogo** section; never merge it into My Library.

## Acceptance tests

1. An unauthenticated session never displays account-specific data.
2. A signed-in account with no library response sees an explicit unsupported/unavailable message, not public catalog results.
3. Switching accounts clears account-scoped cache and reloads data.
4. No access/refresh/Xbox/XSTS token appears in logs, UI, artifacts, or repository.
5. QR/link target is validated as an official Microsoft/Xbox domain and opens the selected product, not a generic placeholder.
6. Profile/social features are hidden unless their service response and permissions are verified.
7. Cloud Play remains disabled until a supported session handshake, input, audio/video transport and cleanup lifecycle are implemented and tested.

## Source references

- Microsoft GDK Xbox services overview: https://learn.microsoft.com/en-us/gaming/gdk/docs/services/fundamentals/live-xbl-overview?view=gdk-2610
- Xbox services website authentication and authorization: https://learn.microsoft.com/en-us/gaming/gdk/docs/services/fundamentals/s2s-auth-calls/service-authentication/live-website-authentication?view=gdk-2604
- Microsoft Store collections/entitlements (publisher/service-to-service authorization context): https://learn.microsoft.com/en-us/xbox/gdk/docs/store/commerce/service-to-service/xstore-query-user-entitlements?view=gdk-2604
- Xbox Cloud Gaming web content test application and private offering access: https://learn.microsoft.com/en-us/gaming/gdk/docs/features/common/game-streaming/game-streaming-web-content-test-application-xbox-com-play

## Explicit non-goals

- No fake Microsoft/Xbox APIs.
- No storing account secrets in GitHub Actions artifacts or source control.
- No unauthorized purchase flow or payment handling.
- No claim that sign-in alone grants Cloud Gaming access.
