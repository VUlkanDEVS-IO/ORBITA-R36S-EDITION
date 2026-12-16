#!/usr/bin/env python3
"""Apply auditable SRTP error accounting to the pinned libpeer source tree."""
from pathlib import Path
import sys

if len(sys.argv) != 2:
    raise SystemExit("usage: patch_libpeer_srtp_errors.py <libpeer-root>")

root = Path(sys.argv[1]).resolve()
dtls_h = root / "src/dtls_srtp.h"
dtls_c = root / "src/dtls_srtp.c"
peer_h = root / "src/peer_connection.h"
peer_c = root / "src/peer_connection.c"
for path in (dtls_h, dtls_c, peer_h, peer_c):
    if not path.is_file():
        raise SystemExit(f"Missing pinned libpeer source: {path}")

def replace_once(path: Path, old: str, new: str, label: str) -> None:
    src = path.read_text()
    if new in src:
        print(f"[libpeer] already applied: {label}")
        return
    count = src.count(old)
    if count != 1:
        raise SystemExit(f"Expected exactly one match for {label} in {path}; got {count}.")
    path.write_text(src.replace(old, new, 1))
    print(f"[libpeer] applied: {label}")

replace_once(
    dtls_h,
    "#include <stdlib.h>\n",
    "#include <stdlib.h>\n#include <stdint.h>\n",
    "stdint include",
)
replace_once(
    dtls_h,
    "  srtp_t srtp_in;\n  srtp_t srtp_out;\n",
    "  srtp_t srtp_in;\n  srtp_t srtp_out;\n"
    "  /* Failed inbound SRTP/SRTCP authentication, replay or format checks. */\n"
    "  uint32_t srtp_errors;\n",
    "live SRTP error counter",
)
replace_once(
    dtls_c,
    "void dtls_srtp_decrypt_rtp_packet(DtlsSrtp* dtls_srtp, uint8_t* packet, int* bytes) {\n"
    "  srtp_unprotect(dtls_srtp->srtp_in, packet, bytes);\n"
    "}\n",
    "void dtls_srtp_decrypt_rtp_packet(DtlsSrtp* dtls_srtp, uint8_t* packet, int* bytes) {\n"
    "  srtp_err_status_t status = srtp_unprotect(dtls_srtp->srtp_in, packet, bytes);\n"
    "  if (status != srtp_err_status_ok) {\n"
    "    __atomic_fetch_add(&dtls_srtp->srtp_errors, 1u, __ATOMIC_RELAXED);\n"
    "    if (bytes != NULL) *bytes = 0;\n"
    "  }\n"
    "}\n",
    "RTP authentication/replay error accounting",
)
replace_once(
    dtls_c,
    "void dtls_srtp_decrypt_rtcp_packet(DtlsSrtp* dtls_srtp, uint8_t* packet, int* bytes) {\n"
    "  srtp_unprotect_rtcp(dtls_srtp->srtp_in, packet, bytes);\n"
    "}\n",
    "void dtls_srtp_decrypt_rtcp_packet(DtlsSrtp* dtls_srtp, uint8_t* packet, int* bytes) {\n"
    "  srtp_err_status_t status = srtp_unprotect_rtcp(dtls_srtp->srtp_in, packet, bytes);\n"
    "  if (status != srtp_err_status_ok) {\n"
    "    __atomic_fetch_add(&dtls_srtp->srtp_errors, 1u, __ATOMIC_RELAXED);\n"
    "    if (bytes != NULL) *bytes = 0;\n"
    "  }\n"
    "}\n",
    "SRTCP authentication/replay error accounting",
)
replace_once(
    peer_h,
    "PeerConnectionState peer_connection_get_state(PeerConnection* pc);\n",
    "PeerConnectionState peer_connection_get_state(PeerConnection* pc);\n"
    "/* Number of failed inbound SRTP/SRTCP authentication/replay checks. */\n"
    "uint32_t peer_connection_get_srtp_errors(PeerConnection* pc);\n",
    "public SRTP counter getter",
)
replace_once(
    peer_c,
    "PeerConnectionState peer_connection_get_state(PeerConnection* pc) {\n"
    "  return pc->state;\n"
    "}\n",
    "PeerConnectionState peer_connection_get_state(PeerConnection* pc) {\n"
    "  return pc->state;\n"
    "}\n\n"
    "uint32_t peer_connection_get_srtp_errors(PeerConnection* pc) {\n"
    "  if (pc == NULL) return 0;\n"
    "  return __atomic_load_n(&pc->dtls_srtp.srtp_errors, __ATOMIC_RELAXED);\n"
    "}\n",
    "SRTP counter getter implementation",
)
replace_once(
    peer_c,
    "          dtls_srtp_decrypt_rtcp_packet(&pc->dtls_srtp, pc->agent_buf, &pc->agent_ret);\n"
    "          peer_connection_incoming_rtcp(pc, pc->agent_buf, pc->agent_ret);\n",
    "          dtls_srtp_decrypt_rtcp_packet(&pc->dtls_srtp, pc->agent_buf, &pc->agent_ret);\n"
    "          if (pc->agent_ret > 0)\n"
    "            peer_connection_incoming_rtcp(pc, pc->agent_buf, pc->agent_ret);\n",
    "drop unauthenticated RTCP packets",
)
replace_once(
    peer_c,
    "          dtls_srtp_decrypt_rtp_packet(&pc->dtls_srtp, pc->agent_buf, &pc->agent_ret);\n\n"
    "          ssrc = rtp_get_ssrc(pc->agent_buf);\n"
    "          if (ssrc == pc->remote_assrc) {\n"
    "            rtp_decoder_decode(&pc->artp_decoder, pc->agent_buf, pc->agent_ret);\n"
    "          } else if (ssrc == pc->remote_vssrc) {\n"
    "            rtp_decoder_decode(&pc->vrtp_decoder, pc->agent_buf, pc->agent_ret);\n"
    "          }\n",
    "          dtls_srtp_decrypt_rtp_packet(&pc->dtls_srtp, pc->agent_buf, &pc->agent_ret);\n"
    "          if (pc->agent_ret > 0) {\n"
    "            ssrc = rtp_get_ssrc(pc->agent_buf);\n"
    "            if (ssrc == pc->remote_assrc) {\n"
    "              rtp_decoder_decode(&pc->artp_decoder, pc->agent_buf, pc->agent_ret);\n"
    "            } else if (ssrc == pc->remote_vssrc) {\n"
    "              rtp_decoder_decode(&pc->vrtp_decoder, pc->agent_buf, pc->agent_ret);\n"
    "            }\n"
    "          }\n",
    "discard unauthenticated RTP before decoding",
)
print("[libpeer] SRTP/SRTCP counter integration complete.")
