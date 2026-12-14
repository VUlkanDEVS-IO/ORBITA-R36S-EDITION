# ORBITA 0.13 — Xbox friends presence

Branch: `build-0.10-account-xcloud`

## Added in 0.13

- The Xbox People profile records now retain each returned contact's XUID.
- The client queries the documented Xbox Presence People group endpoint with the current account's XUID and a separate Xbox Live XSTS token.
- Presence requests use the documented XBL3.0 authorization header, contract version 3, TLS verification and the existing bounded response buffer.
- The Friends page shows Online/Away/Offline state and the active title or rich-presence text when returned.
- If service privacy filters or account settings hide presence, the app displays an explicit unavailable state; it does not guess status.
- Favorites and Recently Played pages from 0.12 remain in the navigation hub.

## Service and privacy limits

- The Presence service may return 200 while filtering target records according to privacy and content-isolation settings.
- The presence group request is optional to the Friends page; if it fails, names and Gamerscore remain visible when the People API succeeded.
- Friends remain limited to the first eight profiles in the UI. Presence subscription/real-time updates, full pagination and avatar rendering are not included.
- The Microsoft account endpoints are not verified with a real personal account in CI.

## Build validation

Build 0.13 must pass ARM64 compilation, all four smoke tests, GLIBC 2.27 compatibility and ZIP packaging. A successful CI run is not a physical-device or live-account test.

Actual xCloud playback, audio, input, GPU rendering and V4L2/MPP hardware decoding remain unverified on the R36S.
