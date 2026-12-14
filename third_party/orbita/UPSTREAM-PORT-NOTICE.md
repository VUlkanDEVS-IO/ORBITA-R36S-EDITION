# Upstream ORBITA source attribution

The following modules in this directory are copied from the public upstream repository
https://github.com/Ruanzinh/orbita (GPL-3.0):

- `source/login/xbox_auth.c`, `source/login/xbox_auth.h`, `source/login/https.h`
- `source/session/xc_session.c`, `source/session/xc_session.h`
- `source/session/xs_machine.c`, `source/session/xs_machine.h`, `source/session/xs_port.h`

These are the upstream authentication, GSSV session and session-state-machine sources.
The R36S edition adds a POSIX/cURL HTTPS adapter and pthread lock adapter; hardware-specific
video, audio, SDL input, and WebRTC integration remain separate platform layers.
No Microsoft/Xbox affiliation is implied. Preserve the upstream GPL-3.0 terms and notices.
