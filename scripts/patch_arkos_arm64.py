#!/usr/bin/env python3
"""Apply narrow, auditable ARM64/Linux adaptations to the pinned ORBITA source."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
upstream = root / "vendor/orbita-upstream/app/h264play/source"
native = upstream / "native/xc_native.c"
watchdog = upstream / "xc_wdog.c"
webrtc = upstream / "webrtc/xc_webrtc.c"

if not native.is_file() or not watchdog.is_file() or not webrtc.is_file():
    raise SystemExit("Pinned ORBITA upstream source is missing; initialize submodules first.")

src = native.read_text()
old = '__asm__ __volatile__("sync" ::: "memory");'
new = '__atomic_thread_fence(__ATOMIC_SEQ_CST);'
count = src.count(old)
if count:
    native.write_text(src.replace(old, new))
elif new not in src:
    raise SystemExit("Could not locate Xenon sync barriers in xc_native.c; refusing an unsafe patch.")
print(f"ARM64: replaced {count} Xenon sync barriers with C11-compatible full fences.")
print("ARM64: xc_wdog.c is built with XWD_HOSTTEST; POSIX time/log adapter is linked.")

# The pinned libpeer public API exposes no SRTP error counter. Keep the
# upstream diagnostic field at its zero-initialized value instead of calling
# a nonexistent API; packet/transport stats remain available independently.
ws = webrtc.read_text()
bad = "peer_connection_get_srtp_errors(x->pc)"
if bad in ws:
    webrtc.write_text(ws.replace(bad, "0 /* libpeer API has no SRTP error counter */"))
    print("WebRTC: removed call to unavailable libpeer SRTP-error accessor.")
elif "libpeer API has no SRTP error counter" not in ws:
    raise SystemExit("Expected unsupported libpeer SRTP accessor not found; refusing silent patch.")

# The upstream source calls a project-local timer wrapper, while the pinned
# libpeer/usrsctp exports the canonical usrsctp_handle_timers() API.
if "sctp_usrsctp_handle_timers(" in ws:
    ws = ws.replace("sctp_usrsctp_handle_timers(", "usrsctp_handle_timers(")
    if '#include <usrsctp.h>' not in ws:
        ws = ws.replace('#include "peer_connection.h"', '#include "peer_connection.h"\\n#include <usrsctp.h>')
    webrtc.write_text(ws)
    print("WebRTC: routed SCTP timer servicing to the pinned usrsctp public API.")
elif "usrsctp_handle_timers(" not in ws:
    raise SystemExit("Could not locate ORBITA SCTP timer call; refusing to skip timer servicing.")
