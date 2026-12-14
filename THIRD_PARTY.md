# Third-party components

## ORBITA upstream
- Project: https://github.com/Ruanzinh/orbita
- License: GNU General Public License v3.0 (see `LICENSE`).
- Imported in Build 0.3:
  - `app/h264play/source/login/http_parse.c` and `http_parse.h`: incremental HTTP/1.1 response parser.
  - `app/h264play/source/login/xc_port.h`: platform transport/storage/time contract.
  - `app/h264play/source/webrtc/xc_proto.c` and `xc_proto.h`: xCloud data-channel and gamepad wire protocol.
  - `app/h264play/source/webrtc/xc_jitter.c` and `xc_jitter.h`: H.264 RTP jitter/reassembly core.
- Linux platform adapter in `src/platform/linux/xc_port_posix.c` implements the portable `xc_port.h` contract using POSIX sockets, monotonic clock, OS entropy, and atomic file replacement.

The imported ORBITA files retain their upstream notices. Changes made for this port are identified in this repository's commit history. The Xbox-specific transport, framebuffer and storage backends are not used by the R36S package. Build 0.8 additionally imports the platform-neutral original XUI drawing and text modules listed below.

- `app/h264play/source/login/cjson/cJSON.c` and `cJSON.h`: cJSON JSON parser (MIT license; see `third_party/orbita/source/login/cjson/LICENSE`). Imported for Microsoft/Xbox auth response handling.
- Build 0.4 uses libcurl (system-provided) for HTTPS, with peer and hostname verification enabled.

- `src/catalog/stb_image.h` / `src/catalog/stb_image_impl.c`: stb_image v2.30, public domain (JPEG decoder only in this build); upstream notice is retained in the header.
- Build 0.5 catalog integration uses libcurl (system-provided) for public Microsoft Game Pass SIGL, Display Catalog, and store-images HTTPS requests.


## Original ORBITA XUI
- Project: https://github.com/Ruanzinh/orbita
- License: GNU General Public License v3.0 (the repository's `LICENSE` applies).
- Imported into `src/ui/original/`: `xui.h`, `xui_gfx.c`, `xui_text.c`, `xui_home.c`, and generated `xui_assets.h` (including the Inter glyph atlas and Orbita logo sprites).
- The C drawing engine is platform-neutral; `src/ui/orbita_xui.c` adapts its XRGB canvas to an SDL2 streaming texture for the R36S display. The Xbox-only tiled framebuffer presenter is not used.
- The local `xc_i18n.h` shim keeps the upstream Portuguese strings as the default language for this port.

## QR Code generator
- Project: https://github.com/nayuki/QR-Code-generator
- Files: `third_party/qrcodegen/qrcodegen.c` and `qrcodegen.h`.
- License: MIT; copyright and permission notice are retained at the top of both source files.
- Used to generate the Microsoft device-login QR on the R36S itself, offline, from the current `verification_uri` returned by the OAuth device-code request.
