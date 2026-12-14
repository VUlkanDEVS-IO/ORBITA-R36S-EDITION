# ORBITA 0.10 — streaming implementation status

Branch: build-0.10-account-xcloud

## Implemented in source

- Microsoft/Xbox sign-in now attempts the GSSV user login for the xgpuweb offering
  after the existing XSTS exchange. The GSSV token, refresh token and selected
  region host are kept in memory and exposed only through a copying API that
  returns heap-owned secrets. Tokens are never written to build logs.
- GSSV session API: create cloud play session, read state, obtain Passport
  transfer token, connect, exchange SDP, send/poll ICE, keepalive and DELETE.
- Upstream ORBITA WebRTC receiver sources are ported into src/webrtc, with a
  POSIX UDP adapter and a runtime wrapper. The CI recipe pins libpeer and its
  mbedTLS/libsrtp/usrsctp submodules, then applies the green-nx and ORBITA
  compatibility patches before compiling for native ARM64.
- Stream coordinator joins GSSV session signaling to the WebRTC receiver,
  performs pre-SRD ICE candidate exchange, maintains keepalive and forwards
  gamepad state to the WebRTC input channel.
- Opus decode/output uses libopus and SDL audio at 48 kHz stereo. The WebRTC
  audio callback feeds a bounded PCM ring; the SDL callback only consumes PCM.
- V4L2 capability negotiation checks H.264 stateful vs stateless OUTPUT formats
  and NV12 CAPTURE. It does not mislabel a stateless Hantro node as a stateful
  decoder.

## Not yet complete / release blockers

- H.264 decoding and SDL video presentation are not implemented. The current
  V4L2 code is capability negotiation only. RK3326 Hantro commonly exposes a
  stateless request-API path, which needs per-frame SPS/PPS, slice, DPB and
  reference-frame controls. A stateful M2M decoder cannot be assumed.
- The stream coordinator's video callback is an integration point; it is not
  yet connected to a working decoder/texture renderer.
- The XUI Play button and SDL controller event loop are not yet wired to the
  cloud stream coordinator. The coordinator API accepts gamepad state, but
  the app does not yet feed it from physical R36S events.
- Account-aware catalog/entitlement filtering is separate from the public
  catalog currently shown by the UI.
- No R36S hardware session has been validated yet. CI must complete before
  creating an installable artifact.

Do not distribute this branch as a playable cloud-gaming release until the
H.264 decode/render path, controller wiring, CI, and a real eligible-game
session have passed on the physical R36S.
