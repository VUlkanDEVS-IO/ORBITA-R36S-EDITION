# ORBITA R36S - runtime directory

This directory contains the Linux/R36S application payload.

- `bin/orbita-r36s` — future native ARM64 executable.
- `config/` — device and application settings.
- `assets/` — UI artwork, fonts and icons.
- `cache/` — disposable catalog and image cache.
- `logs/` — launcher and runtime logs.

The native executable is not included yet. The PS2 ELF targets MIPS R5900 and cannot run on the R36S ARM64 Linux environment. A native port needs its own renderer, input backend, audio/video pipeline and platform integration.
