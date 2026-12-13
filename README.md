# ORBITA R36S Edition

Native Linux port of ORBITA, targeting the R36S handheld and ArkOS-family firmware.

## Initial structure

```
ORBITA-R36S-EDITION/
├── orbita.sh
└── orbita/
    ├── README.md
    ├── bin/
    ├── assets/
    ├── cache/
    ├── config/
    │   └── default.ini
    └── logs/
```

## Target

- Rockchip RK3326, ARM64/AArch64
- Mali-G31 GPU
- 640x480 display
- ArkOS / ArkOS4Clone
- Install: copy `orbita.sh` and the `orbita/` directory into the ports folder.

## Technical note

The existing ORBITA PS2 Edition targets MIPS R5900 and PlayStation 2 GSKit. Its ELF cannot execute directly on the ARM64 R36S. This is a native Linux port, not an emulator wrapper. The next steps are to isolate portable ORBITA logic and implement Linux backends for graphics, controls, audio, networking and video.

## Status

- [x] ArkOS launcher skeleton
- [x] Runtime directory structure
- [x] Initial 640x480 configuration
- [ ] Native ARM64 application
- [ ] SDL2 input and display backend
- [ ] Mali-G31 rendering validation
- [ ] Audio and video playback
- [ ] End-to-end validation on the handheld

The launcher reports a clear error while the native executable is absent. A successful packaging workflow alone will not count as proof of working streaming.
