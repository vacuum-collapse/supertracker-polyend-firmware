// Frame layer: COBS( msgId | seq | payload | crc16 LE ) 0x00, CRC over msgId, seq, payload.
//
//   uint8_t wire[stc::kMaxFrameWire];
//   size_t n = stc::frameEncode(id, seq, payload, len, wire, sizeof wire);   // incl. trailing 0x00; 0 = error
//
//   stc::FrameView f;
//   switch (stc::frameParse(decoder.data(), decoder.size(), f)) {   // body after COBS decoding
//     case FrameStatus::OK:        f.id, f.seq, f.payload, f.len
//     case FrameStatus::TOO_SHORT: fewer than 4 bytes
//     case FrameStatus::BAD_CRC:   CRC mismatch
//   }
//
//   stc::frameWrite(sink, id, seq, payload, len)    // the same into any CobsEncoder sink (used by the TX ring)
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcCobs.h"
#include "link/StcCrc.h"
#include "link/StcProtocolGen.h"

namespace stc {

constexpr size_t kFrameOverhead = 4;  // msgId, seq, crc16
constexpr size_t kMaxFrameBody = kMaxPayload + kFrameOverhead;
constexpr size_t frameMaxWire(size_t payloadLen) { return cobsMaxEncoded(payloadLen + kFrameOverhead) + 1; }
constexpr size_t kMaxFrameWire = frameMaxWire(kMaxPayload);

struct FrameView {
    uint8_t id;
    uint8_t seq;
    const uint8_t* payload;
    uint16_t len;
};

enum class FrameStatus : uint8_t { OK = 0, TOO_SHORT, BAD_CRC };

FrameStatus frameParse(const uint8_t* body, size_t len, FrameView& out);

size_t frameEncode(uint8_t id, uint8_t seq, const uint8_t* payload, size_t len, uint8_t* out, size_t outMax);

// Writes a complete frame including the 0x00 delimiter into sink. Returns false if the payload is too long or
// the sink overflowed (the sink is then in a failed state; the caller discards what was written).
template <class Sink>
bool frameWrite(Sink& sink, uint8_t id, uint8_t seq, const uint8_t* payload, size_t len) {
    if (len > kMaxPayload) return false;
    uint16_t crc = crc16Update(crc16Update(kCrcInit, id), seq);
    crc = crc16(payload, len, crc);
    CobsEncoder<Sink> enc(sink);
    enc.put(id);
    enc.put(seq);
    enc.put(payload, len);
    enc.put(static_cast<uint8_t>(crc & 0xFF));
    enc.put(static_cast<uint8_t>(crc >> 8));
    enc.finish();
    return sink.put(0);
}

}  // namespace stc
