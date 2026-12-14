# ORBITA 0.14 — Xbox profile and friend avatars

Branch: `build-0.10-account-xcloud`

## Added in 0.14

- The account profile's `GameDisplayPicRaw` and People profile avatar URLs are downloaded in the background.
- Images are retrieved only from HTTPS URLs returned by the authenticated Xbox profile/People APIs. TLS certificate and hostname verification remain enabled; redirects are disabled.
- The account avatar is stored as `account/avatars/profile.jpg`; contact avatars use their numeric XUID as the filename.
- The UI decodes the cached image locally and renders it in the Profile and Friends pages. No generic avatar is substituted when the service provides no image.
- Avatar cache filenames accept only `profile` or numeric XUIDs. A smoke test verifies that a traversal key is rejected.
- Existing Favorites, Recently Played, profile, People, presence and achievement integrations remain included.

## Limits

- Only the profile avatar and the first eight People profiles are cached for now.
- Avatar files are cached after the first successful download; automatic cache expiry and periodic image refresh are not yet implemented.
- Private-account, deleted, malformed or unavailable avatar URLs leave the avatar area empty rather than displaying fabricated art.
- The Microsoft account endpoints have not been tested with a real user account in CI. No physical R36S session or video decode path has yet been verified.

## Build validation

Build 0.14 must pass ARM64 compilation, all four smoke tests, GLIBC 2.27 compatibility and ZIP packaging. A passing build does not establish a playable cloud-gaming release.
