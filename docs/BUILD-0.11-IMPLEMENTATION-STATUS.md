# ORBITA 0.11.1 — Xbox account and Cloud implementation status

Branch: `build-0.10-account-xcloud`

## Added in 0.11

- Build 0.11.1 fixes the main executable link by including the Xbox services module in the application target (the first 0.11 CI run compiled the module and test target but exposed missing service symbols at final link).

- Xbox authentication now requests two distinct XSTS relying parties: the existing GSSV token for cloud-streaming signalling and `http://xboxlive.com` for Xbox Live REST calls.
- The Xbox Live token, user hash and XUID are retained in memory and exposed through a copying API. Secrets are cleared on reauthentication and shutdown; the token is not persisted or logged.
- New asynchronous Xbox service client:
  - Profile settings from `profile.xboxlive.com/users/me/profile/settings`.
  - People profile data from `profile.xboxlive.com/users/me/profile/settings/people/people`.
  - Unlocked achievements from `achievements.xboxlive.com/users/xuid(...)/achievements`.
- Requests use the XBL3.0 authorization header, contract version 2, TLS peer/hostname verification and bounded response buffers.
- Profile, Friends and Achievements pages now render returned service data instead of generic placeholder descriptions. Y refreshes the current account page. The UI shows a clear error/unavailable state when data cannot be retrieved.
- Added an Xbox service smoke test for the no-session path. This test does not make external account requests.

## Still pending / limitations

- A successful CI build does not guarantee Microsoft's service accepts a real user's token, or that account privacy settings allow profile, People and achievements data.
- Friends are limited to the first eight returned profiles on this screen; full pagination and avatar image rendering are not included yet.
- Achievement display is limited to up to eight recently unlocked items; full title/game breakdown, pagination and progress for locked/in-progress achievements are pending.
- Account locale synchronization, purchase catalogue/price lookup, entitlements and account-aware game filtering remain pending. Store checkout is not implemented.
- GSSV session negotiation, WebRTC, Opus and H.264 code compile in CI, but an actual xCloud session is not yet verified.
- No physical R36S RK3326 test has been completed. The target kernel's V4L2/MPP path and controller behavior during a real stream still need hardware validation.

## Build validation

Build 0.11.1 CI must pass all four smoke tests, the GLIBC 2.27 compatibility gate and ZIP packaging. This validates compilation and the covered no-session paths only; it does not verify a Microsoft account session or playable streaming.

Do not label this as a validated playable cloud-gaming release until a real eligible-game session, controller input, audio/video output and hardware decoding have been tested on the R36S.
