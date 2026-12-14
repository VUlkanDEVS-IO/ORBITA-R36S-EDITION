# ORBITA R36S Edition

## 1.0.0-rc3 — Performance and Controls Candidate

RC3 starts from the working RC2 baseline. It fixes gamepad event routing during an active Cloud session: controller buttons are forwarded to the Xbox Cloud gamepad without also being interpreted by the launcher UI. Guide is reserved as the local stop-session control. This prevents the physical B button (mapped to Xbox A on this R36S layout) from accidentally triggering the launcher's B=stop action.

Performance work remains measurement-led: collect device logs for session startup/ad gating, WebRTC state and packet-loss/jitter, decoder backend and dropped frames, and display cadence before changing bitrate, buffering or decoder behavior. Do not claim a latency improvement until measured on the physical R36S.

# ORBITA R36S Edition

## 1.0.0-rc1 — Release Candidate

This branch adds the first release-candidate packaging and UI pass for the R36S edition:
- Three live Cloud catalog rows on the dashboard: featured titles, popular titles and recently added titles.
- Seven bottom tabs: Home, Games, Catalog, XP, Profile, Social and Personalize.
- A navigable Cloud catalog with official cover art and honest status labels (Cloud, Popular, New and locally Favorited).
- XP page showing the account's real Xbox Gamerscore alongside unlocked achievements.
- Persistent accent-color personalization; the selected color is saved in the private ORBITA data directory.
- Improved gamepad transport: button releases are forwarded, and a neutral frame is sent when the controller is disconnected.
- Preserves the existing Microsoft account/token storage outside the port folder, so an app update does not need to erase login data.

**Important limits before a stable 1.0 release:** The current public catalog does not expose account purchase entitlements or verified per-game language metadata. Therefore this RC does not invent "COMPRADO" or game-language "PT" badges. The Catalog tab does not buy games. Chat is not implemented. A green CI build is not proof of live xCloud playback: a physical R36S test of Microsoft login, catalog, video, audio, controller input, disconnect/reconnect and clean exit is still required. Do not label this build as final/stable 1.0 until those gates pass.

## Build 0.14.1 — Xbox Profile Avatars

- Build 0.14.1 adds the missing standard size header include required by the new avatar reader API after CI identified the compile error.

## Build 0.14 — Xbox Profile Avatars

- Profile and People avatar URLs are downloaded over verified HTTPS and cached under ORBITA account data.
- The profile screen shows the authenticated account avatar; the Friends screen shows avatars for contacts returned by Xbox People.
- Avatar cache keys are restricted to the literal `profile` key or numeric XUID strings; image files remain inside the private ORBITA data directory.

## Build 0.13 — Xbox Friends Presence

- The Friends page now attempts to show online/away/offline and active game text using the Xbox Presence People group. Privacy-filtered data is shown as unavailable rather than inferred.

## Build 0.12 — Favorites and Recent Games

- Added separate Favorites and Recently Played pages with cover cards, D-pad navigation, A to request launch and X to toggle favorites.
- Settings now has separate actions to refresh the Cloud catalogue and Xbox account data.

## Build 0.11.1 — Xbox account services

- Build 0.11.1 fixes the CMake source list for the Xbox services module after CI caught unresolved symbols in the application link.

## Build 0.11 — Xbox account services

- Microsoft device-code login continues to use the refresh token saved outside the port directory. Passwords are never collected.
- Authentication now requests separate XSTS tokens for the cloud-streaming service and Xbox Live REST services. The Xbox token, user hash and XUID are kept in memory; the REST token is never written to logs or files.
- The Profile page requests the signed-in user's Xbox profile settings, including Gamertag, display name and Gamerscore.
- The Friends page requests the Xbox People profile list and displays names that the service actually returns.
- The Achievements page requests the most recently unlocked achievements (up to eight in this build).
- Profile, People and Achievements requests run on a worker thread. The UI remains responsive and shows an explicit unavailable/error state when the service rejects a request or returns no data.
- The app continues to show Fortnite and Stumble Guys on Home only if those titles are actually present in the Cloud catalogue.
- Search uses the fetched Cloud catalogue and supports the controller on-screen keyboard or a USB keyboard. Covers are cached at 256x384 for fetched entries (catalogue cap: 120).

**Validation limits:** CI compilation and smoke tests do not prove that a personal Microsoft account will be accepted by every Xbox service, that friends/achievements will be visible under the account's privacy settings, or that xCloud video/audio streaming works. No physical R36S session or hardware decoder has yet been verified. The Store page is informational only; ORBITA does not sell or purchase games.

## Catalog and offline behavior

- Popular and recently added entries are loaded from Microsoft's Game Pass SIGL endpoints for Brazil/pt-BR.
- Display Catalog metadata, product IDs and official artwork URLs are cached locally.
- Favorites, recent selections, metadata and downloaded artwork persist under the ORBITA data directory.
- Network requests use TLS peer and hostname verification.

## Controls

- D-pad: navigate menus and game rows.
- A: open/select the focused item.
- X: toggle a favorite while browsing search results.
- Y: refresh the current account page or catalog, depending on the open page.
- Start: open the navigation hub while browsing; during a Cloud session it is forwarded to the game.
- During active Cloud gameplay, A/B/Start/Back and sticks are sent to Xbox only; Guide is reserved to stop the session. This prevents the launcher from interpreting the game's B input as a local stop command.
- In the login screen, A retries after a failure and Y cancels an active device-code request.

## Install

Extract `ORBITA.sh` and the `ORBITA/` directory into `/roms/ports/`. This is a native ArkOS port; it does not replace the operating system or install Android.

CI checks ARM64 compilation, smoke tests, GLIBC 2.27 compatibility and ZIP packaging. A successful CI build is not a substitute for testing on the physical R36S.
