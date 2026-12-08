// JsonOut: a compact JSON writer that keeps only a window of its output.
//
// Project import (README "Project import"): the host reads a JSON item in slices of kImportChunk bytes, by offset.
// The item is generated again for every slice: the writer counts every byte and stores those that fall into
// [offset, offset + cap). The same input gives the same bytes, so the slices fit together, and no RAM is needed
// for the whole text.
//
//   uint8_t buf[1024]; JsonOut j(buf, sizeof buf, offset);
//   j.beginObject(); j.key("bpm"); j.fixed(130.0f, 2); j.key("song"); j.beginArray(); j.num(1); j.endArray();
//   j.endObject();
//   j.total()    size of the whole text      j.stored()   bytes of it now in buf
//
// Commas are placed by the writer. Text is ASCII: a byte outside 0x20..0x7E becomes '?', '"' and '\' are escaped.
// Numbers are plain decimals (no exponent); fixed() rounds to the given decimals and drops trailing zeros.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stc {

class JsonOut {
public:
    JsonOut(uint8_t* window, size_t cap, uint32_t offset)
        : buf_(window), cap_(cap), offset_(offset), pos_(0), stored_(0), first_(1), afterKey_(false) {}

    uint32_t total() const { return pos_; }
    size_t stored() const { return stored_; }

    void beginObject() { open('{'); }
    void endObject() { close('}'); }
    void beginArray() { open('['); }
    void endArray() { close(']'); }

    void key(const char* k);
    void str(const char* s);                 // nullptr = ""
    void strN(const char* s, size_t maxLen); // stops at a NUL or after maxLen bytes
    void num(int32_t v);
    void unum(uint32_t v);
    void fixed(float v, uint8_t decimals);   // not finite: 0
    void boolean(bool v);

    // key + value
    void kv(const char* k, const char* s) { key(k); str(s); }
    void kvNum(const char* k, int32_t v) { key(k); num(v); }
    void kvFixed(const char* k, float v, uint8_t decimals) { key(k); fixed(v, decimals); }
    void kvBool(const char* k, bool v) { key(k); boolean(v); }

private:
    void put(char c) {
        if (pos_ >= offset_ && pos_ - offset_ < cap_) {
            buf_[pos_ - offset_] = static_cast<uint8_t>(c);
            ++stored_;
        }
        ++pos_;
    }
    void raw(const char* s) {
        while (*s) put(*s++);
    }
    void value();  // the comma before a value, if one is due
    void open(char c);
    void close(char c);
    void quoted(const char* s, size_t maxLen);

    uint8_t* buf_;
    size_t cap_;
    uint32_t offset_, pos_;
    size_t stored_;
    uint32_t first_;   // bit 0: the innermost container has no element yet; shifted per level
    bool afterKey_;
};

}  // namespace stc
