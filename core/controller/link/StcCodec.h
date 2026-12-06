// Little-endian wire primitives over a byte buffer. No exceptions: a read past the end or a write past the
// capacity sets an error flag, returns 0 / does nothing, and every later call keeps failing.
//
// Reader (payload of a received message; the bytes are NOT copied, they live in the link's RX buffer and are
// only valid during the onMessage() call):
//   stc::Reader r(payload, len);
//   uint16_t id = r.u16();  int16_t v = r.i16();
//   char name[13]; r.str(name, sizeof name);       // copies, truncates, NUL-terminates, maps non-printable to '?'
//   r.strMultiline(text, sizeof text);             // the same, but keeps LF (the 4 multi-line text fields)
//   uint8_t n = r.count();                         // element count of a T[] field
//   size_t m = r.bytes(p);                         // a 'bytes' field: all remaining bytes
//   if (!r.ok()) ...                               // anything was missing
//   r.fail();                                      // mark the payload as malformed (semantic check failed)
//
// Writer (payload being built):
//   uint8_t buf[64]; stc::Writer w(buf, sizeof buf);
//   w.u8(1); w.u16(0x1234); w.str("text"); w.bytes(p, n);
//   if (w.ok()) link.send(Msg::X, buf, w.size());
//   Writer::str writes at most 255 bytes (the u8 length) and never more than fits.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stc {

class Reader {
public:
    Reader(const uint8_t* data, size_t len) : p_(data), len_(len), pos_(0), err_(false) {}

    bool ok() const { return !err_; }
    bool error() const { return err_; }
    void fail() { err_ = true; }
    size_t remaining() const { return err_ ? 0 : len_ - pos_; }
    size_t position() const { return pos_; }
    size_t length() const { return len_; }

    uint8_t u8() {
        if (!need(1)) return 0;
        return p_[pos_++];
    }
    int8_t i8() { return static_cast<int8_t>(u8()); }
    uint16_t u16() {
        if (!need(2)) return 0;
        uint16_t v = static_cast<uint16_t>(p_[pos_] | (p_[pos_ + 1] << 8));
        pos_ += 2;
        return v;
    }
    int16_t i16() { return static_cast<int16_t>(u16()); }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = static_cast<uint32_t>(p_[pos_]) | (static_cast<uint32_t>(p_[pos_ + 1]) << 8) |
                     (static_cast<uint32_t>(p_[pos_ + 2]) << 16) | (static_cast<uint32_t>(p_[pos_ + 3]) << 24);
        pos_ += 4;
        return v;
    }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    uint8_t count() { return u8(); }

    // Reads a str field into dst (dstSize >= 1): copies at most dstSize-1 bytes, NUL-terminates, skips the rest
    // of the string. Bytes outside 0x20..0x7E become '?'. Returns the number of characters stored. On error dst
    // is set to "" (when dstSize > 0).
    size_t str(char* dst, size_t dstSize) { return strImpl(dst, dstSize, false); }
    // The same for the fields that may contain line breaks (PROTOCOL.md section 9: DIALOG.text, PAGE_TEXT.text,
    // PAGE_TEXT.text2, TOAST.text): LF (0x0A) is kept, every other non-printable byte becomes '?'.
    size_t strMultiline(char* dst, size_t dstSize) { return strImpl(dst, dstSize, true); }
    // A str field without copying: p points into the payload (not NUL-terminated). Returns the length.
    size_t strView(const char*& p);
    void skipStr() {
        uint8_t n = u8();
        skip(n);
    }

    // A 'bytes' field: all remaining bytes. Returns their count (0 on error).
    size_t bytes(const uint8_t*& p) {
        size_t n = remaining();
        p = p_ + pos_;
        pos_ = len_;
        return n;
    }

    // Raw bytes of known length.
    const uint8_t* raw(size_t n) {
        if (!need(n)) return nullptr;
        const uint8_t* r = p_ + pos_;
        pos_ += n;
        return r;
    }
    void skip(size_t n) { raw(n); }

private:
    size_t strImpl(char* dst, size_t dstSize, bool keepLf);
    bool need(size_t n) {
        if (err_ || n > len_ - pos_) {
            err_ = true;
            return false;
        }
        return true;
    }

    const uint8_t* p_;
    size_t len_;
    size_t pos_;
    bool err_;
};

class Writer {
public:
    Writer(uint8_t* buf, size_t cap) : p_(buf), cap_(cap), pos_(0), err_(false) {}

    bool ok() const { return !err_; }
    size_t size() const { return pos_; }
    const uint8_t* data() const { return p_; }
    size_t remaining() const { return err_ ? 0 : cap_ - pos_; }

    void u8(uint8_t v) {
        if (need(1)) p_[pos_++] = v;
    }
    void i8(int8_t v) { u8(static_cast<uint8_t>(v)); }
    void u16(uint16_t v) {
        if (!need(2)) return;
        p_[pos_++] = static_cast<uint8_t>(v);
        p_[pos_++] = static_cast<uint8_t>(v >> 8);
    }
    void i16(int16_t v) { u16(static_cast<uint16_t>(v)); }
    void u32(uint32_t v) {
        if (!need(4)) return;
        p_[pos_++] = static_cast<uint8_t>(v);
        p_[pos_++] = static_cast<uint8_t>(v >> 8);
        p_[pos_++] = static_cast<uint8_t>(v >> 16);
        p_[pos_++] = static_cast<uint8_t>(v >> 24);
    }
    void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }

    // str: u8 length then the bytes. s may be nullptr (= ""). Strings longer than 255 bytes are cut.
    void str(const char* s);
    void str(const char* s, size_t len);
    void bytes(const uint8_t* b, size_t n) {
        if (!need(n)) return;
        for (size_t i = 0; i < n; ++i) p_[pos_++] = b[i];
    }

    // Reserve a byte to patch later (e.g. an element count): returns its offset.
    size_t reserve8() {
        size_t at = pos_;
        u8(0);
        return at;
    }
    void patch8(size_t at, uint8_t v) {
        if (!err_ && at < pos_) p_[at] = v;
    }

private:
    bool need(size_t n) {
        if (err_ || n > cap_ - pos_) {
            err_ = true;
            return false;
        }
        return true;
    }

    uint8_t* p_;
    size_t cap_;
    size_t pos_;
    bool err_;
};

// Copies src (NUL-terminated, may be nullptr) into dst of dstSize with truncation and NUL termination.
void copyText(char* dst, size_t dstSize, const char* src);

}  // namespace stc
