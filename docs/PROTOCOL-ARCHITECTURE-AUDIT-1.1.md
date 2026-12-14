# ORBITA 1.1 — Independent client protocol and architecture audit

Date: 2026-12-14
Target: native ArkOS / R36S (RK3326, AArch64, 640x480)
Working branch: `release/orbita-1.1.0`

## Reference projects and license boundaries

| Project | Implementation | License/status observed | What we reuse |
|---|---|---|---|
| Ruanzinh/orbita | Native Xbox 360 client, C/Xenon toolchain, H.264/Opus/WebRTC | GPL-3.0; independent/unofficial | Our existing fork/base, architecture ideas, UI/flow, protocol code subject to GPL obligations |
| OpenXCloud | Rust, egui/eframe, wgpu, webrtc-rs | GPL-3.0-only; Linux/macOS/Windows | Separation of auth, protocol, transport, media decode, rendering and input; test strategy |
| Greenlight | TypeScript/JavaScript desktop app around xbox-xcloud-player | MIT | Feature/UI behavior, controller/social concepts, protocol research; preserve MIT notices if code is copied |
| OpenXbox xcloud-python | Python reference client | See upstream license before copying | Observable request sequence and response parsing as protocol research; do not copy blindly |

This R36S client remains C/SDL2/WebRTC. A Rust desktop stack or Electron/TypeScript UI is not an appropriate direct replacement for the embedded target.

## Current R36S code findings

### Authentication

Current `src/auth/msa_auth.c` does:
1. Microsoft OAuth refresh/device-code flow.
2. Xbox User Authenticate with RPS ticket `d=<access_token>`.
3. Cloud XSTS authorize with relying party `http://gssv.xboxlive.com/`.
4. A separate `http://xboxlive.com` XSTS call for profile/People data.
5. GSSV login at `https://xgpuweb.gssv-play-prod.xboxlive.com/v2/login/user`, JSON `token` + `offeringId: xgpuweb`.
6. Extracts `gsToken` and default region `baseUri`.

The current code's separate XSTS relying parties are intentional; do not collapse them without a test proving equivalence.

### GSSV session

Current `src/session/cloud_session.c` does:
- GSSV `/v5/sessions/cloud/play` with titleId and settings.
- `/state` polling and states New, Provisioning, WaitingForResources, ReadyToConnect, Provisioned, Failed/Error.
- `/connect` with a Passport userToken.
- SDP offer/answer, ICE, keepalive and DELETE/stop.
- At most one credential refresh/retry for an HTTP 401.

### Concrete gap from protocol reference

The OpenXbox `xcloud-python` source explicitly performs:
- GSSV login,
- chooses the default region base URI,
- fetches `/v1/waittime/{title_id}`,
- then requests `/v5/sessions/cloud/play`,
- polls state and connects using its session token flow.

Our current `orbita_cloud_session_play()` skips the wait-time preflight and directly creates the session. This is the first concrete behavior to add, with a bounded timeout and a schema-tolerant parser.

### Differences that must be experimentally validated, not copied as constants

- Our offering currently is `xgpuweb`; xcloud-python's visible implementation uses `xgpubeta` and a `publicpreview` host. These may be different service environments, not interchangeable values.
- The current GSSV request headers include `X-Gssv-Client: XboxComBrowser`, `X-MS-Device-Info`, Authorization Bearer gsToken and content type. The reference also uses an MS-CV correlation vector on requests. We must inspect the exact current protocol/region behavior before adding or changing headers.
- Our current GSSV login response parser selects the default region's baseUri and strips scheme/path to a host. We need confirm whether the returned baseUri path, scheme, and any per-region metadata must be retained; do not silently discard a required path.
- Current `cloud/play` failure logs HTTP status and response code/message. The last physical test reported HTTP 401 / “xCloud rejected session start”; this does not by itself prove which credential, audience, offering or request field is wrong.

## Immediate implementation sequence

1. Implement wait-time preflight using the exact selected region base URI; capture the raw schema safely in diagnostics with secrets removed.
2. Add structured GSSV request/response diagnostics: stage, method, path, HTTP, transport result, safe service error code, elapsed ms, correlation vector. Never log tokens or authorization headers.
3. Verify offeringId, login host, XSTS relying party, region URI and request headers as one coherent profile; do not mix preview and production endpoints.
4. Add a session state machine with monotonic elapsed timer, service-provided queue/wait estimate only when present, cancellation and bounded polling/backoff.
5. Complete storage hardening and serialized token refresh before broad auth changes.
6. Build mock HTTP fixtures for OAuth, Xbox User Auth, XSTS, GSSV login, waittime, cloud/play, state, connect, SDP and ICE.
7. Validate on the R36S with a real account and eligible title; no stable/release claim before successful streaming.

## UI/feature direction

The existing R36S UI already has Home, Games, Catalog, XP, Profile, Social and theme areas, plus cached Xbox profile avatars and friend avatars. The first polish pass should improve visual consistency and 640x480 ergonomics, loading/failure/empty states, contextual controls, and navigation sound settings. Do not label chat, parties/groups, full purchase checkout, or live gameplay video as working until the respective supported data/API and device tests exist.

## Release truth

A successful ARM64 compile, CI test, mock GSSV flow, or HTTP login is not proof of an actual xCloud game session. The release gate is a complete physical R36S test: wait-time query, cloud/play, state progression, connect, WebRTC, H.264 video, Opus audio, controller input, keepalive and teardown.
