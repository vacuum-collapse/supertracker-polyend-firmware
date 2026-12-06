#include "model/StcFormat.h"

#include <string.h>

#include "link/StcCodec.h"

namespace stc {

namespace {

const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// The host's numbering (PROTOCOL.md section 9, limits.middleCOctave): MIDI 60 = "C4", 0 = "C-1", 127 = "G9".
// The one place that decides the octave of a printed note.
constexpr int kMidiOctaveOffset = static_cast<int>(kMiddleCOctave) - 5;

void put4(char out[5], char a, char b, char c, char d) {
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = d;
    out[4] = 0;
}

void appendText(char* out, size_t outSize, size_t& n, const char* s) {
    while (*s && n + 1 < outSize) out[n++] = *s++;
    if (outSize) out[n < outSize ? n : outSize - 1] = 0;
}

}  // namespace

size_t formatInt(int32_t v, char* buf) {
    char tmp[12];
    size_t n = 0;
    uint32_t u = v < 0 ? static_cast<uint32_t>(-(v + 1)) + 1u : static_cast<uint32_t>(v);
    do {
        tmp[n++] = static_cast<char>('0' + u % 10);
        u /= 10;
    } while (u);
    size_t len = 0;
    if (v < 0) buf[len++] = '-';
    while (n) buf[len++] = tmp[--n];
    buf[len] = 0;
    return len;
}

void formatIntRight(int32_t v, int width, char* out) {
    int32_t maxv = 1;
    for (int i = 0; i < width; ++i) maxv *= 10;
    maxv -= 1;
    int32_t minv = -(maxv / 10);
    if (v > maxv) v = maxv;
    if (v < minv) v = minv;
    char tmp[12];
    int len = static_cast<int>(formatInt(v, tmp));
    int pad = width - len;
    int k = 0;
    for (; k < pad; ++k) out[k] = ' ';
    for (int i = 0; i < len; ++i) out[k++] = tmp[i];
    out[k] = 0;
}

void formatNote(uint8_t note, bool present, char out[5]) {
    if (!present || note == Note::NONE) {
        put4(out, '-', '-', '-', 0);
        return;
    }
    if (note == Note::OFF) {
        put4(out, 'O', 'F', 'F', 0);
        return;
    }
    if (note == Note::CUT) {
        put4(out, 'C', 'U', 'T', 0);
        return;
    }
    if (note > Note::MAX) {
        put4(out, '?', '?', '?', 0);
        return;
    }
    size_t n = 0;
    appendText(out, 5, n, kNoteNames[note % 12]);
    char oct[4];
    formatInt(note / 12 + kMidiOctaveOffset, oct);
    appendText(out, 5, n, oct);
}

void formatNoteCell(uint8_t note, bool present, bool extra, char out[5]) {
    formatNote(note, present, out);
    if (extra && present && note <= Note::MAX && out[2] == 0) {
        out[2] = '+';
        out[3] = 0;
    }
}

void formatInstrument(uint16_t instr, bool present, char out[3]) {
    if (!present) {
        out[0] = out[1] = '-';
        out[2] = 0;
        return;
    }
    unsigned v = (static_cast<unsigned>(instr) + 1u) % 100u;
    out[0] = static_cast<char>('0' + v / 10);
    out[1] = static_cast<char>('0' + v % 10);
    out[2] = 0;
}

void formatFxCell(const FxInfo* fx, uint8_t type, int16_t value, char out[5]) {
    if (type == 0) {
        put4(out, '-', '-', '-', '-');
        return;
    }
    char letter = fx && fx->letter >= 0x20 && fx->letter <= 0x7E ? static_cast<char>(fx->letter) : '?';
    out[0] = letter;
    uint8_t format = fx ? fx->format : static_cast<uint8_t>(FxFormat::INT);
    char* v = out + 1;
    switch (static_cast<FxFormat>(format)) {
    case FxFormat::DIRECTION:
        memcpy(v, value > 0 ? "<<<" : ">>>", 4);
        break;
    case FxFormat::ONOFF:
        memcpy(v, value != 0 ? " ON" : "OFF", 4);
        break;
    case FxFormat::HEX_: {
        static const char hex[] = "0123456789ABCDEF";
        unsigned u = value < 0 ? 0u : static_cast<unsigned>(value);
        if (u > 0xFFF) u = 0xFFF;
        v[0] = u > 0xFF ? hex[(u >> 8) & 0xF] : ' ';
        v[1] = hex[(u >> 4) & 0xF];
        v[2] = hex[u & 0xF];
        v[3] = 0;
        break;
    }
    case FxFormat::INT:
    case FxFormat::SIGNED:
    case FxFormat::PERCENT:
    default:
        formatIntRight(value, 3, v);
        break;
    }
}

void formatFxValue(const FxInfo* fx, int16_t value, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    char tmp[16];
    size_t n = 0;
    uint8_t format = fx ? fx->format : static_cast<uint8_t>(FxFormat::INT);
    switch (static_cast<FxFormat>(format)) {
    case FxFormat::SIGNED:
        if (value > 0) tmp[n++] = '+';
        n += formatInt(value, tmp + n);
        break;
    case FxFormat::PERCENT:
        n = formatInt(value, tmp);
        tmp[n++] = '%';
        tmp[n] = 0;
        break;
    case FxFormat::HEX_: {
        static const char hex[] = "0123456789ABCDEF";
        unsigned u = value < 0 ? 0u : static_cast<unsigned>(value);
        char d[4];
        size_t k = 0;
        do {
            d[k++] = hex[u & 0xF];
            u >>= 4;
        } while (u && k < 4);
        if (k < 2) d[k++] = '0';
        while (k) tmp[n++] = d[--k];
        tmp[n] = 0;
        break;
    }
    case FxFormat::DIRECTION: copyText(tmp, sizeof tmp, value > 0 ? "Reverse" : "Forward"); break;
    case FxFormat::ONOFF: copyText(tmp, sizeof tmp, value != 0 ? "On" : "Off"); break;
    case FxFormat::INT:
    default: formatInt(value, tmp); break;
    }
    copyText(out, outSize, tmp);
}

void formatFxLongName(const FxInfo* fx, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    if (!fx) {
        copyText(out, outSize, "-");
        return;
    }
    size_t n = 0;
    char l[2] = {fx->letter >= 0x20 && fx->letter <= 0x7E ? static_cast<char>(fx->letter) : '?', 0};
    out[0] = 0;
    appendText(out, outSize, n, l);
    appendText(out, outSize, n, " - ");
    appendText(out, outSize, n, fx->name);
}

void formatMicroCell(uint8_t micro, bool present, char out[5]) {
    if (!present) {
        put4(out, '-', '-', '-', '-');
        return;
    }
    out[0] = 'm';
    formatIntRight(micro, 3, out + 1);
}

void formatVelocityCell(uint8_t vel, bool present, char out[5]) {
    if (!present) {
        put4(out, '-', '-', '-', '-');
        return;
    }
    out[0] = 'V';
    formatIntRight(vel, 3, out + 1);
}

}  // namespace stc
