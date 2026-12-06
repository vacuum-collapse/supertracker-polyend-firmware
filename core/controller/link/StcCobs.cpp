#include "link/StcCobs.h"

namespace stc {

size_t cobsEncode(const uint8_t* in, size_t len, uint8_t* out, size_t outMax) {
    LinearSink s{out, outMax, 0, false};
    {
        CobsEncoder<LinearSink> enc(s);
        enc.put(in, len);
        enc.finish();
    }
    return s.overflow ? 0 : s.n;
}

int cobsDecode(const uint8_t* in, size_t len, uint8_t* out, size_t outMax) {
    size_t n = 0;
    size_t i = 0;
    while (i < len) {
        uint8_t code = in[i++];
        if (code == 0) return -1;
        size_t blk = static_cast<size_t>(code) - 1;
        if (blk > len - i) return -1;
        for (size_t k = 0; k < blk; ++k) {
            uint8_t b = in[i++];
            if (b == 0) return -1;
            if (n >= outMax) return -1;
            out[n++] = b;
        }
        if (code != 0xFF && i < len) {
            if (n >= outMax) return -1;
            out[n++] = 0;
        }
    }
    return static_cast<int>(n);
}

void CobsDecoder::reset() {
    len_ = 0;
    raw_ = 0;
    remaining_ = 0;
    pendingZero_ = false;
    overflow_ = false;
    done_ = false;
}

CobsDecoder::Result CobsDecoder::push(uint8_t b) {
    if (done_) reset();
    if (b == 0) {
        done_ = true;
        if (raw_ == 0) return NONE;  // empty frame: ignored
        if (overflow_) return OVERLONG;
        if (remaining_ != 0) return ERROR;  // the last block was cut by the delimiter
        return FRAME;
    }
    if (raw_ < 0xFFFFFFFFu) ++raw_;
    if (remaining_ == 0) {
        // code byte of a new block
        if (pendingZero_) {
            if (len_ < kCapacity)
                buf_[len_++] = 0;
            else
                overflow_ = true;
        }
        remaining_ = static_cast<uint8_t>(b - 1);
        pendingZero_ = (b != 0xFF);
    } else {
        if (len_ < kCapacity)
            buf_[len_++] = b;
        else
            overflow_ = true;
        --remaining_;
    }
    return NONE;
}

}  // namespace stc
