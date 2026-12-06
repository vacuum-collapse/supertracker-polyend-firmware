#include "model/StcEdit.h"

#include "link/StcProtocolGen.h"

namespace stc {

namespace {

// The stock note list below 0, as ordinals: 0..127 notes, -1 empty, -2 CUT, -3 OFF.
int noteOrdinal(NoteValue note, bool present) {
    if (!present || note == Note::NONE) return -1;
    if (note == Note::CUT) return -2;
    if (note == Note::OFF) return -3;
    return note > Note::MAX ? Note::MAX : note;
}

NoteValue fromOrdinal(int v) {
    if (v >= 0) return static_cast<NoteValue>(v > Note::MAX ? Note::MAX : v);
    if (v == -1) return Note::NONE;
    if (v == -2) return Note::CUT;
    return Note::OFF;
}

int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

const uint16_t kLengths[] = {1, 2, 4, 8, 16, 32, 48, 64, 96, 128, 192, 256};
const uint8_t kSteps[] = {0, 1, 2, 4, 8, 16, 32};

}  // namespace

NoteValue jogNote(NoteValue note, bool present, int delta) {
    int v = noteOrdinal(note, present);
    if (delta == 0) return fromOrdinal(v);
    if (v == -1 && delta > 0) return kDefaultNote;
    return fromOrdinal(clampInt(v + delta, -3, Note::MAX));
}

NoteValue transposeNote(NoteValue note, int delta) {
    if (note > Note::MAX) return note;
    return static_cast<NoteValue>(clampInt(note + delta, 0, Note::MAX));
}

int rangeForPad(uint8_t pad, int lo, int hi) {
    if (hi <= lo) return lo;
    int last = hi - lo < 47 ? hi - lo : 47;
    if (pad >= last) return hi;
    // round(lo + pad * (hi - lo) / last)
    long num = static_cast<long>(pad) * (hi - lo);
    return lo + static_cast<int>((num + last / 2) / last);
}

uint8_t padForRange(int v, int lo, int hi) {
    if (v < lo || v > hi) return 0xFF;
    if (hi <= lo) return 0;
    int last = hi - lo < 47 ? hi - lo : 47;
    long num = static_cast<long>(v - lo) * last;
    return static_cast<uint8_t>((num + (hi - lo) / 2) / (hi - lo));
}

int16_t fxValueForPad(const FxInfo* fx, uint8_t pad) {
    if (!fx) return 0;
    return static_cast<int16_t>(rangeForPad(pad, fx->min, fx->max));
}

uint8_t padForFxValue(const FxInfo* fx, int16_t value) {
    if (!fx) return 0xFF;
    return padForRange(value, fx->min, fx->max);
}

int16_t clampFxValue(const FxInfo* fx, int value) {
    if (!fx) return static_cast<int16_t>(clampInt(value, -32768, 32767));
    return static_cast<int16_t>(clampInt(value, fx->min, fx->max));
}

uint16_t stepPatternLength(uint16_t length, int dir) {
    const int n = static_cast<int>(sizeof kLengths / sizeof kLengths[0]);
    if (dir > 0) {
        for (int i = 0; i < n; ++i)
            if (length < kLengths[i]) return kLengths[i];
        return kLengths[n - 1];
    }
    if (dir < 0) {
        for (int i = n - 1; i >= 0; --i)
            if (length > kLengths[i]) return kLengths[i];
        return kLengths[0];
    }
    return length;
}

uint8_t stepEditStep(uint8_t step, int dir) {
    const int n = static_cast<int>(sizeof kSteps / sizeof kSteps[0]);
    if (dir > 0) {
        for (int i = 0; i < n; ++i)
            if (step < kSteps[i]) return kSteps[i];
        return kSteps[n - 1];
    }
    if (dir < 0) {
        for (int i = n - 1; i >= 0; --i)
            if (step > kSteps[i]) return kSteps[i];
        return kSteps[0];
    }
    return step;
}

uint16_t windowStartFor(uint16_t firstVisible, uint8_t visible, uint16_t total, uint16_t currentStart,
                        uint8_t windowTracks) {
    int maxStart = static_cast<int>(total) - windowTracks;
    if (maxStart < 0) maxStart = 0;
    int f = firstVisible;
    int end = f + visible;  // exclusive
    int cur = currentStart;
    if (cur <= maxStart && f >= cur && end <= cur + windowTracks) return static_cast<uint16_t>(cur);
    // centre the visible tracks, snapped to the nearest multiple of 8
    int want = f + visible / 2 - windowTracks / 2;
    int start = ((want + 3) / 8) * 8;  // nearest multiple of 8, halves rounded down
    if (want < 0) start = 0;
    if (start > f) start = f;
    if (end > start + windowTracks) start = end - windowTracks;
    return static_cast<uint16_t>(clampInt(start, 0, maxStart));
}

}  // namespace stc
