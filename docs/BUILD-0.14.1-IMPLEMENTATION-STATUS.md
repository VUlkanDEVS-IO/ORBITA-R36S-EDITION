# ORBITA 0.14.1 — Xbox profile and friend avatars

Build 0.14.1 is a compile fix for the 0.14 avatar work.

- Adds `<stddef.h>` to the public Xbox services header so its exported `size_t` parameter is declared in every translation unit.
- Keeps the HTTPS avatar downloader, private local cache, profile/friend avatar rendering and XUID key validation.
- CI must pass the ARM64 build, four smoke tests, GLIBC 2.27 check and artifact packaging.

The first 0.14 attempt failed because of the missing include; it did not produce a ZIP. This revision is not a physical R36S test and does not establish live xCloud playback.
