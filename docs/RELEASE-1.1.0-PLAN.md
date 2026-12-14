# ORBITA R36S — Release 1.1.0 Plan

## Release objective

Deliver a polished native ArkOS/R36S client with a verified Xbox Cloud Gaming session flow. A successful CI build is not evidence of a working cloud session; stable release status requires a physical R36S test with a real account and an eligible title.

## Non-negotiable constraints

- Native R36S/ArkOS port installed under `/roms/ports`; no Android OS.
- Preserve the user's account, refresh token, catalog, favorites, recent games, themes, and settings across upgrades.
- Never log or expose OAuth, XSTS, GSSV, Passport, or session credentials.
- Keep TLS peer and hostname verification enabled.
- Do not fabricate queue position, wait estimates, purchase entitlements, friends, presence, chat, or platform support.
- Preserve upstream license and attribution. This is an independent, unofficial client and is not endorsed by Microsoft.
- Do not call the release commercial/stable until licensing, rights, packaging, and physical validation are reviewed.

## Workstream A — Cloud session correctness (release blocker)

1. Audit the full Microsoft OAuth -> Xbox User Auth -> cloud XSTS -> GSSV login chain.
2. Validate the selected offering, region base URI, token audience, and device headers.
3. Compare the current request contract with documented Microsoft material and reproducible community implementations; treat undocumented GSSV behavior as unstable.
4. Add the GSSV wait-time query where supported and parse only fields actually returned by the service.
5. Implement explicit launch stages: checking eligibility, requesting capacity, waiting for resources, provisioning, ready to connect, negotiating WebRTC, streaming, and failure.
6. Track elapsed time locally with a monotonic clock. Display a service estimate only when a valid response supplies one; never invent queue position.
7. Poll session state with bounded backoff, cancellation, timeout, and structured error details.
8. Verify connect/Passport token, SDP, ICE, audio, video, input, keepalive, and session teardown.
9. Retry an HTTP 401 at most once after a validated credential refresh. Preserve old credentials on failed refresh and distinguish a rejected session from a transport failure.

## Workstream B — Credential storage and lifecycle (release blocker)

- Complete the atomic storage implementation and syscall injection seam on the hardening branch.
- Validate temporary-file contents before rename; sync the file and parent directory.
- Distinguish pre-commit failure from post-rename durability uncertainty.
- Serialize refresh operations and publish a complete credential set atomically.
- Add unit, failure-injection, concurrency, ASan, and TSan coverage.
- Keep all existing user data in place during installation and upgrade.

## Workstream C — Interface and controls

- Establish a consistent 640x480 layout, focus states, typography, spacing, and animation timing.
- Assign and document every physical control: D-pad, A/B/X/Y, Start, Select/FN, L1/R1, L2/R2, both analog sticks, and stick clicks where hardware reports them.
- Avoid conflicting shortcuts; show contextual hints and provide a remapping/test screen.
- Add optional navigation sounds and music with independent volume controls, mute, and safe defaults.
- Add responsive loading, empty, offline, stale-cache, and error states.

## Workstream D — Account and social

- Profile: use only authenticated Xbox profile data and the returned official profile image URL.
- Friends: use only contacts returned by the Xbox service; show returned avatars and presence when permitted.
- Pagination, refresh, privacy/unavailable states, and cache expiry.
- Groups and chat are separate capabilities and must not be represented as implemented until a supported service contract and end-to-end tests exist.

## Workstream E — Catalog and discovery

- Cloud catalog with official title metadata and artwork, search, favorites, recent games, synopsis, and supported platform/availability badges.
- Distinguish cloud-playable, console, PC, mobile, free-to-play, and owned/purchased only when the source provides verified entitlement/platform data.
- Store remains informational unless an authorized purchase flow exists; do not simulate checkout.
- Gameplay trailers/clips load on demand, use bounded cache sizes, and never block navigation or streaming.

## Workstream F — Release validation

### CI
- Unit and integration tests for storage, auth stages, GSSV request/response parsing, queue states, and session lifecycle.
- Sanitizer jobs on host.
- ARM64 build against the target-compatible sysroot.
- Binary dependency and GLIBC checks.
- Package layout, executable permissions, checksums, and clean-install/upgrade tests.

### Physical R36S acceptance
- Install over an existing Build 142/143 data directory without losing account or settings.
- Microsoft login and token refresh.
- Open the catalog and select an eligible cloud title.
- Observe real service states and elapsed time.
- Complete session provisioning, WebRTC, H.264 video, Opus audio, and controller input.
- Test queue/capacity wait, rejected title, network loss, reconnect, stop, and clean exit.
- Confirm no secrets appear in logs.

## Feature truth labels

Every screen and release note must distinguish:
- Implemented and verified on R36S.
- Implemented but only host/CI tested.
- Available only when the Xbox service/account returns the data.
- Planned/not implemented.

## Current baseline at plan creation

- Existing UI already contains Home, Games, Catalog, XP, Profile, Social, and theme areas.
- Existing code includes profile/friends/avatar/presence/achievement queries, but does not establish that every social feature is available for every account.
- Existing cloud session code has GSSV login, `cloud/play`, state polling, connect, SDP, ICE, keepalive, and stop paths.
- The current `cloud/play` path does not yet implement the wait-time preflight/elapsed-time presentation requested for 1.1.
- The storage hardening branch currently contains the syscall interface/header scaffolding; the new storage implementation and test suite are not complete.
- Build 143 is a CI artifact, not a verified xCloud success on the physical R36S.

## Release gate

Do not publish 1.1.0 as stable or claim “xCloud working” until all physical R36S acceptance checks pass. Until then, use a clearly labeled preview/RC build.
