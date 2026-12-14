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

- H.264 decoding now uses a pinned FFmpeg V4L2 Request API build (Kwiboo
  v4l2-request-n8.0.1, commit 8066a27619dc2abafb00f532e3f2e3d6e3cdd022).
  The decoder opens /dev/mediaN, requests DRM_PRIME frames, transfers them to
  system memory and scales to 640x360 YUV420 for the SDL renderer. If the
  kernel has no usable Request API node, it falls back to FFmpeg software
  H.264; status reports which path was selected.
- A bounded two-access-unit decode queue is IDR-gated and drops queued
  reference-dependent video after overflow until the next IDR, avoiding
  unbounded cloud latency.
- The SDL XUI now has a 640x360 IYUV video texture, letterboxed at 640x480.
  The selected game's A action starts the cloud coordinator; B stops it.
  WebRTC access units feed the decoder worker, and the main thread presents
  the newest completed frame.
- Build/CI and physical RK3326 validation are still pending. Hardware
  acceleration is not claimed until the target kernel exposes a compatible
  V4L2 Request API media node and the runtime reports hardware=1.
- Account-aware catalog/entitlement filtering is separate from the public
  catalog currently shown by the UI.
- No R36S hardware session has been validated yet. CI must complete before
  creating an installable artifact.

Do not distribute this branch as a playable cloud-gaming release until the
H.264 decode/render path, controller wiring, CI, and a real eligible-game
session have passed on the physical R36S.
