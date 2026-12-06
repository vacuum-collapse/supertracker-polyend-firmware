// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflection, xorout 0).
// Check value: stcCrc16("123456789", 9) == 0x29B1.
//
//   uint16_t c = stc::crc16(data, len);                 // one shot
//   uint16_t c = stc::crc16Update(stc::kCrcInit, b);    // byte by byte, start from kCrcInit
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stc {

constexpr uint16_t kCrcInit = 0xFFFF;

inline uint16_t crc16Update(uint16_t crc, uint8_t b) {
    crc ^= static_cast<uint16_t>(b) << 8;
    for (int i = 0; i < 8; ++i)
        crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
    return crc;
}

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = kCrcInit);

}  // namespace stc
