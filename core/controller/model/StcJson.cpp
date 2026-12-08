#include "StcJson.h"

namespace stc {

void JsonOut::value() {
    if (afterKey_) {
        afterKey_ = false;
        return;
    }
    if (first_ & 1u)
        first_ &= ~1u;
    else
        put(',');
}

void JsonOut::open(char c) {
    value();
    put(c);
    first_ = (first_ << 1) | 1u;
}

void JsonOut::close(char c) {
    put(c);
    first_ >>= 1;
    afterKey_ = false;
}

void JsonOut::quoted(const char* s, size_t maxLen) {
    put('"');
    if (s) {
        for (size_t i = 0; i < maxLen && s[i]; ++i) {
            char c = s[i];
            if (c == '"' || c == '\\') {
                put('\\');
                put(c);
            } else if (c < 0x20 || c > 0x7E) {
                put('?');
            } else {
                put(c);
            }
        }
    }
    put('"');
}

void JsonOut::key(const char* k) {
    value();
    quoted(k, 64);
    put(':');
    afterKey_ = true;
}

void JsonOut::str(const char* s) {
    value();
    quoted(s, 0xFFFF);
}

void JsonOut::strN(const char* s, size_t maxLen) {
    value();
    quoted(s, maxLen);
}

void JsonOut::unum(uint32_t v) {
    value();
    char d[10];
    int n = 0;
    do {
        d[n++] = static_cast<char>('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n) put(d[--n]);
}

void JsonOut::num(int32_t v) {
    if (v < 0) {
        value();
        put('-');
        afterKey_ = true;  // the digits follow without a comma
        unum(0u - static_cast<uint32_t>(v));
    } else {
        unum(static_cast<uint32_t>(v));
    }
}

void JsonOut::boolean(bool v) {
    value();
    raw(v ? "true" : "false");
}

void JsonOut::fixed(float v, uint8_t decimals) {
    value();
    if (!(v == v) || v > 4.0e9f || v < -4.0e9f) {  // NaN or out of range
        put('0');
        return;
    }
    if (decimals > 6) decimals = 6;
    bool neg = v < 0;
    double a = neg ? -static_cast<double>(v) : static_cast<double>(v);
    uint32_t scale = 1;
    for (uint8_t i = 0; i < decimals; ++i) scale *= 10u;
    uint32_t whole = static_cast<uint32_t>(a);
    uint32_t frac = static_cast<uint32_t>((a - whole) * scale + 0.5);
    if (frac >= scale) {
        frac -= scale;
        ++whole;
    }
    if (neg && (whole || frac)) put('-');
    afterKey_ = true;
    unum(whole);
    if (frac) {
        // digits of the fraction, without trailing zeros
        char d[6];
        int n = 0;
        for (uint8_t i = 0; i < decimals; ++i) {
            d[n++] = static_cast<char>('0' + frac % 10u);
            frac /= 10u;
        }
        int lastNonZero = 0;
        while (lastNonZero < n && d[lastNonZero] == '0') ++lastNonZero;
        put('.');
        for (int i = n - 1; i >= lastNonZero; --i) put(d[i]);
    }
}

}  // namespace stc
