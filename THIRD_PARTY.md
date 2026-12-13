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

The imported ORBITA files retain their upstream notices. Changes made for this port are identified in this repository's commit history. The Xbox-specific transport, UI, graphics, storage and threading backends are not copied into the R36S package.

- `app/h264play/source/login/cjson/cJSON.c` and `cJSON.h`: cJSON JSON parser (MIT license; see `third_party/orbita/source/login/cjson/LICENSE`). Imported for Microsoft/Xbox auth response handling.
- Build 0.4 uses libcurl (system-provided) for HTTPS, with peer and hostname verification enabled.

- `src/catalog/stb_image.h` / `src/catalog/stb_image_impl.c`: stb_image v2.30, public domain (JPEG decoder only in this build); upstream notice is retained in the header.
- Build 0.5 catalog integration uses libcurl (system-provided) for public Microsoft Game Pass SIGL, Display Catalog, and store-images HTTPS requests.
