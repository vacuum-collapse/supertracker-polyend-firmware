#include "model/StcPatternView.h"

#include <string.h>

#include "link/StcProtocolGen.h"

namespace stc {

static_assert(kOverviewMaxTracks == kOverviewTracks, "the overview shows what PATTERN_NOTES carries");

namespace {

uint8_t bitOf(uint8_t param) { return static_cast<uint8_t>(1u << (param - 1)); }

uint8_t bitCount(uint8_t mode) {
    return static_cast<uint8_t>((mode & 1) + ((mode >> 1) & 1) + ((mode >> 2) & 1) + ((mode >> 3) & 1));
}

bool isLowerVowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

}  // namespace

uint8_t PatternView::tracks() const {
    if (overview) return kOverviewMaxTracks;
    return wide ? 16 : (mode ? 8 : 4);
}

void PatternView::patternColumn(uint8_t param, bool firstHeld) {
    if (param < 1 || param > 4) return;
    if (mode == bitOf(param)) {
        // 0.1.5: the column shown alone, its key again with Pattern held: 8 -> 16 tracks; 0.1.6: 16 -> overview -> 8
        // (a host before protocol 1.5: 16 -> 8). The stock logic below would leave the view as it is here, so
        // nothing it did is lost.
        if (overview) {
            overview = false;
            wide = false;
        } else if (wide) {
            wide = false;
            overview = overviewAllowed;
        } else {
            wide = true;
        }
        selected[0] = param;
        selected[1] = 0;
        changed = true;
        return;
    }
    wide = false;
    overview = false;
    // stock setPatternViewMode(param)
    if (selected[0] == 0 || !firstHeld) {
        selected[0] = param;
        selected[1] = 0;
    } else if (selected[1] == 0 && selected[0] != param) {
        selected[1] = param;
    } else if (selected[1] != param) {
        selected[0] = selected[1];
        selected[1] = param;
    }
    mode = 0;
    if (selected[0] > 0) mode = bitOf(selected[0]);
    if (selected[1] > 0) mode = static_cast<uint8_t>(mode | bitOf(selected[1]));
    changed = true;
}

void PatternView::column(uint8_t param, uint8_t previousColumn) {
    // stock changePatternViewMode(param)
    if (mode == 0 || param < 1 || param > 4) return;
    if (mode & bitOf(param)) return;
    uint8_t count = bitCount(mode);
    if (count > 1) {
        mode = static_cast<uint8_t>(bitOf(param) | (1u << (previousColumn & 3)));
        wide = false;  // never set with two columns; kept so for safety
        overview = false;
    } else if (count == 1) {
        mode = bitOf(param);  // one column: 8, 16 tracks or the overview of the new one
    }
}

bool PatternView::patternReleased() {
    // stock setPatternViewMode(0)
    bool reset = false;
    if (!changed) {
        mode = 0;
        wide = false;
        overview = false;
        reset = true;
    } else {
        changed = false;
    }
    selected[0] = 0;
    selected[1] = 0;
    return reset;
}

WideColumn wideColumn(uint8_t column) {
    // track 46 px; the cursor frame is track x + 2 .. + 43 (stock: tracksWidth - 5 wide)
    switch (column) {
    case 0: return WideColumn{8, 1, 40, 3};    // "C#4" 30 px at 8..38, fill 3..43
    case 1: return WideColumn{13, 6, 30, 2};   // "01" 20 px at 13..33, fill 8..38
    default: return WideColumn{2, 0, 42, 4};   // "V100" 40 px at 2..42 ("----" 44 px), fill 2..44
    }
}

void shortTrackName(const char* name, char* out, size_t outSize, uint8_t maxChars) {
    if (!out || outSize == 0) return;
    out[0] = 0;
    if (!name) return;
    size_t cap = outSize - 1 < maxChars ? outSize - 1 : maxChars;
    size_t len = strlen(name);
    if (len <= cap) {
        memcpy(out, name, len + 1);
        return;
    }
    char tmp[40];
    size_t n = 0;
    for (size_t i = 0; i < len && n < sizeof tmp - 1; ++i) {
        char c = name[i];
        if (n > 0 && (c == ' ' || isLowerVowel(c))) continue;
        tmp[n++] = c;
    }
    tmp[n] = 0;
    if (n <= cap) {
        memcpy(out, tmp, n + 1);
        return;
    }
    size_t digits = 0;
    while (digits < n && tmp[n - 1 - digits] >= '0' && tmp[n - 1 - digits] <= '9') ++digits;
    if (digits > 0 && digits < cap) {
        size_t head = cap - digits;
        memcpy(out, tmp, head);
        memcpy(out + head, tmp + n - digits, digits);
        out[cap] = 0;
        return;
    }
    memcpy(out, tmp, cap);
    out[cap] = 0;
}

uint16_t firstVisibleFor(uint16_t cursor, uint16_t first, uint8_t visible, uint16_t total) {
    int f = first;
    int cols = visible ? visible : 1;
    if (cursor >= f + cols) {
        f = cursor - (cols - 1);
    } else if (cursor < f) {
        f = cursor;
    }
    int maxFirst = static_cast<int>(total) - cols;
    if (maxFirst < 0) maxFirst = 0;
    if (f > maxFirst) f = maxFirst;
    return static_cast<uint16_t>(f);
}

namespace {

struct TierSpec {
    uint8_t minPitch;  // narrowest track this tier is used for
    uint8_t font, advance, rowPitch, slots;
};
// Text needs its 3 characters and at least 2 px to the next track's line; the larger fonts keep more air (the
// 16-track view: 30 px of text in 46 px).
constexpr TierSpec kTiers[] = {
    {40, 1, 10, 26, 15},  // large: up to 18 tracks; the stock grid's rows
    {31, 0, 8, 23, 17},   // medium: 19 .. 24 tracks
    {23, 4, 7, 20, 19},   // small: 25 .. 32 tracks
    {0, 4, 7, 20, 19},    // blocks
};
static_assert(kOverviewWidth / kOverviewMaxTracks >= kTiers[kOverviewSmall].minPitch, "text at 32 tracks");
static_assert(kTiers[kOverviewSmall].minPitch >= kOverviewNoteChars * kTiers[kOverviewSmall].advance + 2, "small text fits");
static_assert(kTiers[kOverviewSmall].slots == kOverviewMaxSlots, "slots");

}  // namespace

OverviewLayout overviewLayout(uint16_t totalTracks) {
    OverviewLayout l;
    l.tracks = static_cast<uint8_t>(totalTracks == 0 ? 1 : (totalTracks > kOverviewMaxTracks ? kOverviewMaxTracks : totalTracks));
    uint16_t p = static_cast<uint16_t>(kOverviewWidth / l.tracks);
    l.pitch = static_cast<uint8_t>(p > kOverviewMaxPitch ? kOverviewMaxPitch : p);
    uint8_t tier = kOverviewLarge;
    while (tier < kOverviewBlocks && l.pitch < kTiers[tier].minPitch) ++tier;
    const TierSpec& t = kTiers[tier];
    l.tier = tier;
    l.font = t.font;
    l.advance = t.advance;
    // the text block (3 characters) in the middle of the track, 1 px right of it for the track's line at x 0
    const uint8_t textW = static_cast<uint8_t>(kOverviewNoteChars * t.advance);
    // (the small tier draws a sharp note 2 px narrower, StcOverviewGrid: 1 px further right keeps both sides apart)
    l.textX = static_cast<uint8_t>(tier == kOverviewBlocks ? 2 : (l.pitch - textW + 1) / 2 + (tier == kOverviewSmall ? 1 : 0));
    l.rowPitch = t.rowPitch;
    l.slots = t.slots;
    l.cursorSlot = static_cast<uint8_t>(t.slots / 2);
    // headers: "12 Bass" on one line where 8 characters fit (2 digits, a space, 5 of the name: up to 12 tracks);
    // narrower large tracks: the number over the name, 5 or more characters as in the 16-track view; the smaller
    // tiers: the number alone
    uint8_t chars = static_cast<uint8_t>((l.pitch - 5) / kOverviewHeadAdvance);
    if (chars > kOverviewHeadChars) chars = kOverviewHeadChars;
    if (chars >= 8) {
        l.headMode = kOverviewHeadLine;
    } else if (tier == kOverviewLarge) {
        l.headMode = kOverviewHeadTwoLines;
    } else {
        l.headMode = kOverviewHeadNumber;
        chars = 3;
    }
    l.headChars = chars;
    return l;
}

void overviewHeader(uint16_t number, const char* name, char* out, size_t outSize, uint8_t maxChars, uint8_t mode) {
    if (!out || outSize == 0) return;
    char num[6];
    size_t n = 0;
    {
        char rev[6];
        uint16_t v = number;
        do {
            rev[n++] = static_cast<char>('0' + v % 10);
            v = static_cast<uint16_t>(v / 10);
        } while (v && n < 5);
        for (size_t i = 0; i < n; ++i) num[i] = rev[n - 1 - i];
        num[n] = 0;
    }
    size_t cap = outSize - 1 < maxChars ? outSize - 1 : maxChars;
    if (n > cap) n = cap;
    memcpy(out, num, n);
    out[n] = 0;
    if (mode == kOverviewHeadNumber || !name || !name[0]) return;
    // the default name of this track says nothing more than the number
    if (strncmp(name, "Track ", 6) == 0 && strcmp(name + 6, num) == 0) return;
    if (mode == kOverviewHeadTwoLines) {
        // the number, a line break, the name in the full width
        if (outSize < n + 3) return;
        out[n] = '\n';
        shortTrackName(name, out + n + 1, outSize - n - 1, maxChars);
    } else {
        if (cap < n + 1 + 3) return;
        out[n] = ' ';
        shortTrackName(name, out + n + 1, outSize - n - 1, static_cast<uint8_t>(cap - n - 1));
    }
    if (out[n + 1] == 0) out[n] = 0;
}

}  // namespace stc
