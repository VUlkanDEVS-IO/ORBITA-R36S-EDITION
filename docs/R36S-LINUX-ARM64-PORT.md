# ORBITA 0.10 — Linux ARM64 / RK3326 platform adaptation

This branch is the Linux platform adaptation track for the R36S. It does not claim that xCloud streaming is already integrated.

## Hardware target

- CPU: RK3326, quad Cortex-A35, AArch64.
- GPU: Mali-G31MP2. On Linux, use the DRM render node and active Mesa driver (Panfrost where the installed kernel/userspace supports it). Do not link Xbox 360 Xenos shader code into this target.
- Video: RK3326 silicon includes an H.264 decoder. Runtime access depends on the ArkOS kernel, device tree, V4L2 codec driver and userspace. Probe first; the SoC specification alone does not prove that the decoder is exposed.
- Display: 640x480 SDL2 fullscreen; keep logical XUI independent of physical renderer.

## Component mapping

| Original ORBITA component | R36S/Linux replacement |
|---|---|
| libxenon boot, timers, threads | POSIX/Linux, clock_gettime, pthreads |
| Xbox sockets / network | POSIX sockets; preserve nonblocking poll contract |
| Xenos GPU YUV shader | SDL2 accelerated renderer / GLES2 or GLES3 path; software fallback |
| Xenon H.264 decoder | Linux V4L2 M2M/Hantro when exposed; FFmpeg software fallback |
| Xenon Opus output | SDL2 audio device with libopus decode |
| GIP controller | SDL_GameController + SDL_Joystick raw fallback |
| Xenon filesystem | POSIX files under $HOME/.config/orbita |
| WebRTC/libpeer transport | Linux ARM64 build of WebRTC dependencies; same session protocol |

## Streaming port rules

1. Keep protocol/session/auth code platform-neutral; isolate OS calls behind Linux adapters.
2. WebRTC must deliver authenticated SRTP media packets to bounded video/audio queues. Never fake a connected/streaming state.
3. Prefer hardware H.264 decode only after V4L2 capability negotiation confirms the required format/profile. If unavailable, use a measured software path with a conservative resolution/bitrate cap.
4. Decode Opus and send PCM through SDL audio. Keep audio callbacks bounded; no disk or network work in callbacks.
5. Use DRM/Panfrost or SDL accelerated rendering for UI composition when available; Mali-specific shader support must not be a boot requirement.
6. Keep the app at 640x480, pace frames, use bounded queues, and avoid retaining multiple full-resolution decoded frames on the small-memory target.

## Implemented in this commit

orbita_r36s_hw_probe() reports AArch64, RK3326 device-tree identity, DRM render-node availability, Panfrost driver presence, memory size and a candidate V4L2 decoder node. These are diagnostics, not proof of successful GPU rendering or H.264 hardware decode. Actual validation must run on the R36S under its installed ArkOS kernel.

## Next implementation gates

- Add V4L2 format negotiation and a hardware/software decoder interface.
- Add SDL audio + libopus output and latency tests.
- Port/build the upstream WebRTC receiver for Linux ARM64 (ICE, DTLS-SRTP, SCTP/data channels) and connect it to the existing xCloud session state.
- Add real session start/stop/reconnect and end-to-end validation on device.
