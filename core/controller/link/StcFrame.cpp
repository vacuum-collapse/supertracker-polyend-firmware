#include "link/StcFrame.h"

namespace stc {

FrameStatus frameParse(const uint8_t* body, size_t len, FrameView& out) {
    if (len < kFrameOverhead) return FrameStatus::TOO_SHORT;
    size_t plen = len - kFrameOverhead;
    uint16_t want = static_cast<uint16_t>(body[len - 2] | (body[len - 1] << 8));
    if (crc16(body, len - 2) != want) return FrameStatus::BAD_CRC;
    out.id = body[0];
    out.seq = body[1];
    out.payload = body + 2;
    out.len = static_cast<uint16_t>(plen);
    return FrameStatus::OK;
}

size_t frameEncode(uint8_t id, uint8_t seq, const uint8_t* payload, size_t len, uint8_t* out, size_t outMax) {
    LinearSink s{out, outMax, 0, false};
    if (!frameWrite(s, id, seq, payload, len) || s.overflow) return 0;
    return s.n;
}

}  // namespace stc
