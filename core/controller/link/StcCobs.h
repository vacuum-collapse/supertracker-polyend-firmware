// COBS (Consistent Overhead Byte Stuffing) encoder and streaming decoder.
//
// Encoding: removes every 0x00 from a block of bytes; the caller appends the 0x00 delimiter.
//   size_t n = stc::cobsEncode(in, len, out, outMax);    // encoded length (no delimiter), 0 if it does not fit
//   stc::cobsMaxEncoded(len)                             // worst-case encoded size of len bytes
//   stc::CobsEncoder<Sink>                               // incremental encoder into any sink (used by framing)
//
// Decoding, streaming: feed received bytes one at a time; a 0x00 ends a frame.
//   stc::CobsDecoder dec; dec.reset();
//   switch (dec.push(byte)) {
//     case CobsDecoder::FRAME:    use dec.data(), dec.size()  (valid until the next push)
//     case CobsDecoder::ERROR:    framing error (block ran into the delimiter); already resynced
//     case CobsDecoder::OVERLONG: more than kCapacity decoded bytes; the rest up to the next 0x00 was dropped
//     case CobsDecoder::NONE:     nothing yet
//   }
// Empty frames (two delimiters in a row) are ignored silently. After an error the decoder waits for the next
// 0x00, i.e. it resyncs on the delimiter.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcProtocolGen.h"

namespace stc {

constexpr size_t cobsMaxEncoded(size_t n) { return n + n / 254 + 1; }

// Sink concept for CobsEncoder:
//   size_t pos() const;            current write position (opaque, passed back to patch)
//   bool   put(uint8_t b);         append, false when full (the sink then stays failed)
//   void   patch(size_t at, uint8_t b);   overwrite a byte written earlier
template <class Sink>
class CobsEncoder {
public:
    explicit CobsEncoder(Sink& s) : sink_(s) { open(); }

    void put(uint8_t b) {
        if (needOpen_) {
            open();
            needOpen_ = false;
        }
        if (b == 0) {
            close();
            open();
            return;
        }
        sink_.put(b);
        if (++code_ == 0xFF) {
            close();
            needOpen_ = true;  // only open the next block if more data follows (canonical COBS)
        }
    }

    void put(const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; ++i) put(p[i]);
    }

    // Ends the encoding (does not write the 0x00 delimiter).
    void finish() {
        if (!needOpen_) close();
        needOpen_ = true;
    }

private:
    void open() {
        codePos_ = sink_.pos();
        sink_.put(0);  // placeholder for the code byte
        code_ = 1;
    }
    void close() { sink_.patch(codePos_, code_); }

    Sink& sink_;
    size_t codePos_ = 0;
    uint8_t code_ = 1;
    bool needOpen_ = false;
};

// Linear buffer sink.
struct LinearSink {
    uint8_t* buf;
    size_t cap;
    size_t n;
    bool overflow;

    size_t pos() const { return n; }
    bool put(uint8_t b) {
        if (n >= cap) {
            overflow = true;
            return false;
        }
        buf[n++] = b;
        return true;
    }
    void patch(size_t at, uint8_t b) {
        if (at < n) buf[at] = b;
    }
};

// Encodes len bytes into out (no delimiter). Returns the encoded length, or 0 if it does not fit in outMax.
size_t cobsEncode(const uint8_t* in, size_t len, uint8_t* out, size_t outMax);

// Decodes one complete COBS block (without the delimiter) into out. Returns the decoded length, or -1 on a
// framing error, a zero byte inside the input, or when the result does not fit in outMax.
int cobsDecode(const uint8_t* in, size_t len, uint8_t* out, size_t outMax);

// Streaming decoder with a fixed buffer for one frame body (msgId, seq, payload, crc).
class CobsDecoder {
public:
    static constexpr size_t kCapacity = kMaxPayload + 4;

    enum Result : uint8_t { NONE = 0, FRAME, ERROR, OVERLONG };

    void reset();
    Result push(uint8_t b);

    const uint8_t* data() const { return buf_; }
    size_t size() const { return len_; }
    // Bytes received for the frame in progress (including dropped ones of an overlong frame).
    size_t rawCount() const { return raw_; }

private:
    uint8_t buf_[kCapacity];
    size_t len_;
    size_t raw_;
    uint8_t remaining_;  // data bytes left in the current block
    bool pendingZero_;   // a block ended with code < 0xFF: a zero goes in before the next block
    bool overflow_;
    bool done_;          // the last push returned a result; start fresh on the next byte
};

}  // namespace stc
