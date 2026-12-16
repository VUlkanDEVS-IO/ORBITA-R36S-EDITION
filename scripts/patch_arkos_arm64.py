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

# ORBITA reports the live inbound SRTP/SRTCP failure counter. The matching
# getter is implemented by scripts/patches/libpeer-srtp-errors.patch; never
# replace a missing counter with a fabricated constant.
ws = webrtc.read_text()
if "peer_connection_get_srtp_errors(x->pc)" not in ws:
    raise SystemExit("Expected live libpeer SRTP error counter use not found; refusing to fabricate stats.")
print("WebRTC: preserving the real libpeer SRTP/SRTCP error counter.")

# The pinned usrsctp API takes elapsed milliseconds; preserve ORBITA's real
# timer delta and include the public header that declares that exact function.
if "sctp_usrsctp_handle_timers(" in ws:
    ws = ws.replace("sctp_usrsctp_handle_timers(", "usrsctp_handle_timers(")
elif "usrsctp_handle_timers(" not in ws:
    raise SystemExit("Could not locate ORBITA SCTP timer call; refusing to skip timer servicing.")

if '#include <usrsctp.h>' not in ws:
    anchor = '#include "peer_connection.h"'
    if anchor not in ws:
        raise SystemExit("Could not find peer_connection.h include for usrsctp declaration.")
    ws = ws.replace(anchor, anchor + chr(10) + '#include <usrsctp.h>', 1)

webrtc.write_text(ws)
print("WebRTC: using usrsctp_handle_timers(elapsed_ms) from the pinned public API.")
