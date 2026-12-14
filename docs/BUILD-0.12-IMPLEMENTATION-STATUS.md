# ORBITA 0.12 — Favorites, recent games and Xbox account services

Branch: `build-0.10-account-xcloud`

## Added in 0.12

- Added dedicated Favorites and Recently Played pages to the navigation hub.
- Both pages use the actual persistent catalog state and locally cached Microsoft game cover art; no synthetic game entries are created.
- Four cover cards are displayed at a time. D-pad left/right selects an item; up/down moves between groups of four.
- A requests the existing game-launch callback for the selected item. X toggles its favorite state; removing a favorite updates the visible list.
- Settings now provides separate actions: A/Y refresh the Cloud catalogue and covers; X refreshes Profile, People and Achievements data.
- The main Home row stays focused on Fortnite and Stumble Guys when the official Cloud catalogue returns those entries.
- Build 0.11.1 fixed the missing Xbox services source in the main executable's CMake target.

## Xbox account services

- Microsoft authentication requests separate XSTS relying parties for GSSV and Xbox Live REST services.
- The app requests profile settings, People profiles, and recently unlocked achievements in a background worker.
- The Xbox Live XSTS token is held in memory only and is not written to files or logs.
- The UI shows returned data when the services accept the token; unavailable/error states remain explicit.
- Friends are limited to the first eight returned profiles; avatar rendering and full pagination remain pending.
- Achievements are limited to eight recently unlocked results; full game breakdown, paging, and locked/in-progress items remain pending.

## Still pending / limitations

- Build 0.12 must pass the ARM64 compile, four smoke tests, GLIBC 2.27 compatibility gate and ZIP packaging.
- Passing CI does not mean Microsoft accepted an actual user account or that privacy settings permit every People/Achievements result.
- Account locale synchronization, store price lookup, entitlements and account-aware Cloud filtering remain pending. Store checkout is not implemented.
- GSSV session negotiation, WebRTC, Opus and H.264 code compile in CI, but actual xCloud playback has not been verified.
- No physical R36S RK3326 test has been completed; decoder, GPU, audio and controller behavior during a real stream still need hardware validation.

Do not label this as a validated playable cloud-gaming release until a real eligible-game session, controller input, audio/video output and hardware decoding have been tested on the physical R36S.
