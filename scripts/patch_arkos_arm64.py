#!/usr/bin/env python3
"""Apply narrow, auditable ARM64/Linux adaptations to the pinned ORBITA source."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
upstream = root / "vendor/orbita-upstream/app/h264play/source"
native = upstream / "native/xc_native.c"
watchdog = upstream / "xc_wdog.c"

if not native.is_file() or not watchdog.is_file():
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
