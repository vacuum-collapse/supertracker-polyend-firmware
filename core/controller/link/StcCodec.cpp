#include "link/StcCodec.h"

namespace stc {

size_t Reader::strImpl(char* dst, size_t dstSize, bool keepLf) {
    const char* s = nullptr;
    size_t n = strView(s);
    if (dstSize == 0) return 0;
    if (err_) {
        dst[0] = 0;
        return 0;
    }
    size_t c = n < dstSize - 1 ? n : dstSize - 1;
    for (size_t i = 0; i < c; ++i) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        dst[i] = ((ch >= 0x20 && ch <= 0x7E) || (keepLf && ch == 0x0A)) ? static_cast<char>(ch) : '?';
    }
    dst[c] = 0;
    return c;
}

size_t Reader::strView(const char*& p) {
    uint8_t n = u8();
    const uint8_t* r = raw(n);
    if (!r) {
        p = "";
        return 0;
    }
    p = reinterpret_cast<const char*>(r);
    return n;
}

void Writer::str(const char* s) {
    size_t n = 0;
    if (s)
        while (s[n] && n < 255) ++n;
    str(s, n);
}

void Writer::str(const char* s, size_t len) {
    if (len > 255) len = 255;
    if (!s) len = 0;
    u8(static_cast<uint8_t>(len));
    bytes(reinterpret_cast<const uint8_t*>(s), len);
}

void copyText(char* dst, size_t dstSize, const char* src) {
    if (dstSize == 0) return;
    size_t i = 0;
    if (src)
        for (; i + 1 < dstSize && src[i]; ++i) dst[i] = src[i];
    dst[i] = 0;
}

}  // namespace stc
