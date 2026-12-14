# ORBITA 0.10 — Account Library + Cloud Gaming Port
## Preparation for ORBITA 1.0 Final

Target: R36S / ArkOS4Clone, RK3326 ARM64, Mali-G31, 640x480, SDL2.
Baseline: 0.8.1 (Microsoft device login + XUI catalog working on the user's R36S).
This is a development branch and plan, not a claim that 0.10 already streams games.

## Product behavior requested

The app must behave as the signed-in user's Xbox Cloud Gaming client, not as a generic public Game Pass browser.

- Authenticate the user's own Microsoft/Xbox account.
- Load the cloud-play catalog available to that account and distinguish featured/discoverable games from playable titles.
- Display entitlement/availability status from the actual service response; never infer ownership merely because a game appears in a public catalog.
- Fortnite and Stumble Guys may appear as free-to-play/featured entries, but the Play action must follow the same real account/service eligibility checks as ORBITA. If the account/service says the title is unavailable, show the reason and a legitimate obtain/subscribe/store handoff where one exists.
- Do not equate an Xbox console purchase with cloud-play entitlement. Cloud play requires the service to report eligibility for that account, region, subscription and title.
- No payment handling inside ORBITA. QR codes and links are only official product/obtain destinations verified for the selected title.

## Findings from the current R36S source

- `msa_auth.c` performs Microsoft device-code OAuth, Xbox User authentication and XSTS exchange.
- The current auth module persists the Microsoft refresh token, but its public interface exposes only a limited status structure; Xbox/XSTS session credentials are not yet available to the catalog/session layer.
- `catalog.c` currently fetches public Brazil/pt-BR Game Pass SIGL lists and Display Catalog metadata. Its lists are Recent, Popular, New, All and Favorites; these are not a personal ownership list.
- `third_party/orbita/source/webrtc` currently contains only protocol and jitter helper files. The current R36S build does not yet have the complete session negotiation, WebRTC transport, video/audio pipeline or input bridge required for playable xCloud.
- Existing 0.8 UI is original XUI at 960x720 logical resolution rendered to the R36S 640x480 output.

## Upstream ORBITA reference

The upstream Ruanzinh/orbita project documents a complete Xbox 360 xCloud client: Microsoft login, catalog, session, WebRTC, H.264 + Opus and controller input. Its README identifies GPL-3.0 and says the client is unofficial and requires an account/subscription with cloud-play access.
The upstream project's hardware and toolchain differ from R36S, so code cannot be assumed to compile or perform on RK3326. Port components deliberately, preserve GPL-3.0 notices, and validate each subsystem on ARM64.

Reference: https://github.com/Ruanzinh/orbita
Reference help: https://x360.pistatrack.com/ajuda?lang=pt-BR

## 0.10 implementation gates

### 1. Account session contract
- Introduce an opaque account-session object shared by auth, catalog and session manager.
- Keep refresh token encrypted/permission-restricted at rest as current platform allows; keep short-lived Xbox/XSTS credentials in memory and never log them.
- Expose safe account identity (gamertag, avatar, XUID only when present in a verified response).
- On sign-out/account switch, clear account-scoped catalog and entitlement cache.

### 2. Account-aware cloud catalog
- Separate public discovery feeds from account-specific cloud-play availability.
- Parse service responses into explicit states: playable-now, requires-subscription, unavailable-in-region, not-in-cloud, sign-in-required, unknown.
- A title must never be marked playable unless the authenticated service/session response confirms it.
- Keep Fortnite and Stumble Guys as normal catalog products only when they appear in the current regional feed; gate Play on actual service eligibility. Do not hardcode them as universally playable.
- Add tests with synthetic fixtures for every state and malformed/empty responses.

### 3. Session and stream port
- Audit upstream GPL-3.0 source and dependencies; preserve copyright/license notices and attribution.
- Port session creation/handshake and lifecycle to Linux ARM64 using the upstream protocol implementation as the source of truth.
- Port WebRTC signaling/transport and required dependencies (ICE/STUN/TURN, DTLS-SRTP, SCTP/data channel as required by the upstream implementation).
- Port H.264 decode path using available RK3326/Mali/V4L2 or software fallback only after checking actual ArkOS libraries and performance.
- Port Opus audio decode/output through SDL audio.
- Bridge SDL game-controller events to the session's expected Xbox input protocol.
- Implement reconnect, keepalive, suspend/resume, cancellation, session teardown and memory-pressure handling.
- Never ship a Play button that only changes the selected item or shows a fake launch success.

### 4. Store / obtain handoff
- Validate official product URL and region before generating a QR.
- Separate owned/subscription/cloud-play status from store acquisition.
- Never ask for card details or claim a purchase was made.

### 5. R36S performance and controls
- Target 640x480 display, stable frame pacing, low memory use and hardware decode if actually available.
- Add controller mapping test screen and verify physical A/B, D-pad, Start/Select, triggers and analog behavior on the device.
- Add network quality diagnostics that do not expose credentials.

## 0.10 release acceptance criteria

A 0.10 release candidate is allowed only when:
1. The logged-in identity matches the user's Xbox account and no token appears in logs/artifacts.
2. Account-scoped cache is isolated across account changes.
3. Catalog entries show verified cloud-play eligibility; public catalog entries are never presented as owned.
4. Fortnite and Stumble Guys correctly show playable/obtain/unavailable based on real account/service responses, not hardcoded assumptions.
5. At least one eligible game starts a real cloud session on R36S, receives H.264 video and Opus audio, and accepts controller input.
6. Session termination/reconnect works without corrupting saves or account data.
7. ARM64 CI, host tests and on-device tests pass.

## 1.0 final target

- Stable account login/refresh/logout and profile.
- Correct account-aware cloud catalog and entitlement/availability messaging.
- Reliable cloud session start/stop/reconnect.
- H.264 video, Opus audio, controller input and responsive 640x480 UI.
- QR/store handoff for unavailable titles.
- Robust logs, diagnostics, cache isolation, privacy and upgrade/rollback.
- Release package for ArkOS / R36S `/roms/ports`, with install/update scripts and no Android OS dependency.

## Safety and scope

This is an independent, unofficial client. Use the user's own account and only service access the account is entitled to. Do not bypass subscription, regional restrictions, account security or service access controls. Do not embed user credentials in source, CI logs or artifacts.
