# ORBITA R36S Edition

Native Linux/ARM64 port of ORBITA for the R36S and ArkOS-family firmware.

## Target hardware
- Rockchip RK3326, AArch64
- Mali-G31 GPU (render path still requires device validation)
- 640x480 display
- ArkOS / ArkOS4Clone
- USB Wi-Fi adapter through OTG: use the network configured by the host OS.

## Beta 0.1
The first ARM64 build adds:
- SDL2 640x480 dashboard and controller navigation.
- Wi-Fi interface and DNS connectivity diagnostics.
- `orbita-exec`, a small launcher that validates and executes native Linux ELF64 AArch64 payloads.
- GitHub Actions ARM64 build and a ZIP installer for the ArkOS Ports folder.

See [BETA-0.1-STATUS.md](BETA-0.1-STATUS.md) for exact scope and limitations.

## Important distinction: ORBITA vs. OldBits game ports
ORBITA is the Xbox Cloud Gaming client project; its PS2 edition ports authentication, catalog and session logic. OldBits publishes separate native recompilations of individual games for ARM handhelds. A generic wrapper cannot convert Xbox 360 XEX files into AArch64 programs. Each game needs its own lawful native port/recompiler path and platform-specific graphics, audio, input and filesystem work.

The OldBits public site says its titles are recompiled for ARM. Its public Left 4 Dead page identifies the title as an Xbox 360 game in early access, but does not disclose the internal compiler or runtime implementation. We will use public documentation and independent compatibility research, not copy proprietary binaries or bypass protections.

## Build
GitHub Actions workflow: `.github/workflows/beta-0.1-arm64.yml`.
The workflow builds on an ARM64 runner, checks the ELF machine type and uploads `ORBITA-R36S-BETA-0.1.zip` as an artifact.

A successful CI build proves compilation and packaging only. It does not prove operation on the physical R36S, Microsoft sign-in, game execution, audio/video playback or cloud streaming.
