#include "link/StcCrc.h"

namespace stc {

namespace {

struct CrcTable {
    uint16_t v[256];
};

constexpr CrcTable makeCrcTable() {
    CrcTable t{};
    for (int i = 0; i < 256; ++i) {
        uint16_t c = static_cast<uint16_t>(i << 8);
        for (int b = 0; b < 8; ++b)
            c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1);
        t.v[i] = c;
    }
    return t;
}

// Computed at compile time; lives in flash (.rodata), no constructor.
constexpr CrcTable kCrcTable = makeCrcTable();

}  // namespace

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc) {
    for (size_t i = 0; i < len; ++i)
        crc = static_cast<uint16_t>((crc << 8) ^ kCrcTable.v[((crc >> 8) ^ data[i]) & 0xFF]);
    return crc;
}

}  // namespace stc
