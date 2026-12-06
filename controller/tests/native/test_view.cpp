// Tests of model/StcPatternView: the Pattern screen's view cycle (stock compact view + the overview; the 16-track
// view of 0.1.5 .. 0.1.7 is gone in 0.1.8), the leftmost visible track, the overview geometry and the shortened
// track headers.
#include "TestMain.h"
#include "model/StcEdit.h"
#include "model/StcPatternView.h"

#include <cstring>

using namespace stc;

namespace {

// Pattern held, one column key tapped (pressed and released) while it is held, Pattern released.
void patternTap(PatternView& v, uint8_t column) {
    v.patternColumn(static_cast<uint8_t>(column + 1), false);
    v.patternReleased();
}

}  // namespace

TEST(view_stock_cycle_unchanged) {
    PatternView v;
    CHECK_EQ(v.tracks(), 4);
    CHECK_EQ(v.gridValue(), 0);
    for (uint8_t c = 0; c < 4; ++c) CHECK(v.shows(c));
    // Pattern + Note: 8 tracks, notes only; releasing Pattern keeps it
    v.patternColumn(1, false);
    CHECK_EQ(v.mode, 1);
    CHECK(!v.overview);
    CHECK_EQ(v.tracks(), 8);
    CHECK(!v.patternReleased());
    CHECK_EQ(v.mode, 1);
    CHECK(v.shows(0));
    CHECK(!v.shows(1));
    // Pattern alone: back to 4 tracks
    CHECK(v.patternReleased());
    CHECK_EQ(v.mode, 0);
    CHECK_EQ(v.tracks(), 4);
    // Pattern + Note held + Instr: two columns, 8 tracks
    v.patternColumn(1, false);
    v.patternColumn(2, true);
    CHECK_EQ(v.mode, 3);
    CHECK(!v.overview);
    CHECK_EQ(v.tracks(), 8);
    // Note held again (Instr still held): stock keeps the pair
    v.patternColumn(1, true);
    CHECK_EQ(v.mode, 3);
    v.patternReleased();
    // two columns: a column key alone replaces the other one of the previous column (stock)
    v.column(3, 1);  // FX1 pressed, previous column Instr
    CHECK_EQ(v.mode, 4 | 2);
    v.column(3, 1);  // shown already: nothing
    CHECK_EQ(v.mode, 6);
    CHECK(v.patternReleased());
    // Pattern + FX1 then FX2 not held together: one column, the second replaces the first
    v.patternColumn(3, false);
    v.patternColumn(4, false);
    CHECK_EQ(v.mode, 8);
    v.patternReleased();
    // 4-track view: column keys alone change nothing
    v.patternReleased();
    v.column(2, 0);
    CHECK_EQ(v.mode, 0);
}

TEST(view_without_overview) {
    // a host before protocol 1.6 (no overview): Pattern + the shown column's key again leaves the 8-track view
    PatternView v;
    v.overviewAllowed = false;
    patternTap(v, 0);
    CHECK_EQ(v.tracks(), 8);
    patternTap(v, 0);
    CHECK(!v.overview);
    CHECK_EQ(v.mode, 1);
    CHECK_EQ(v.tracks(), 8);
    CHECK_EQ(v.gridValue(), 1);
    CHECK(v.shows(0));
    CHECK(!v.shows(1) && !v.shows(2) && !v.shows(3));
    // Note tapped while Pattern stays held: still 8, and the view stays after the release
    v.patternColumn(1, true);
    v.patternColumn(1, true);
    CHECK(!v.patternReleased());
    CHECK_EQ(v.tracks(), 8);
    // a column key alone: that column on 8 tracks
    v.column(2, 0);
    CHECK_EQ(v.mode, 2);
    CHECK(v.shows(1) && !v.shows(0));
    v.column(4, 1);
    CHECK_EQ(v.gridValue(), 8);
    // Pattern alone: back to the 4-track view
    CHECK(v.patternReleased());
    CHECK_EQ(v.gridValue(), 0);
    CHECK_EQ(v.tracks(), 4);
    // two columns: the stock 8-track view
    v.patternColumn(1, false);
    v.patternColumn(2, true);
    CHECK_EQ(v.mode, 3);
    CHECK_EQ(v.tracks(), 8);
    v.patternColumn(1, true);
    CHECK_EQ(v.mode, 3);
}

TEST(view_overview_step) {
    // 0.1.8: 8 -> overview -> 8 with Pattern + the shown column's key (no 16-track view in between)
    PatternView v;
    CHECK(v.overviewAllowed);
    // from the 4-track view one Pattern + column is the 8-track view, never the overview at once
    patternTap(v, 0);
    CHECK(!v.overview);
    CHECK_EQ(v.tracks(), 8);
    patternTap(v, 0);
    CHECK(v.overview);
    CHECK_EQ(v.mode, 1);
    CHECK_EQ(v.tracks(), kOverviewMaxTracks);
    CHECK(v.shows(0) && !v.shows(1));  // edits as the 8-track view of its column
    CHECK_EQ(v.gridValue(), 1);         // the stock value: nothing but column bits ever reaches cTracker
    patternTap(v, 0);
    CHECK(!v.overview);
    CHECK_EQ(v.tracks(), 8);
    // no view has any other track count
    for (int i = 0; i < 6; ++i) {
        patternTap(v, 0);
        CHECK(v.tracks() == 8 || v.tracks() == kOverviewMaxTracks);
        CHECK_EQ(v.overview, i % 2 == 0);
    }
    // held Pattern, the key three times: overview, 8, overview
    v.patternColumn(1, true);
    CHECK(v.overview);
    v.patternColumn(1, true);
    CHECK(!v.overview);
    v.patternColumn(1, true);
    CHECK(v.overview);
    CHECK(!v.patternReleased());  // the view stays after the release
    CHECK(v.overview);
    // a column key alone: the overview stays, of that column
    v.column(2, 0);
    CHECK(v.overview);
    CHECK_EQ(v.mode, 2);
    CHECK(v.shows(1) && !v.shows(0));
    v.column(1, 1);
    CHECK(v.overview && v.mode == 1);
    // Pattern + another column: the stock 8-track view of it
    patternTap(v, 2);
    CHECK(!v.overview);
    CHECK_EQ(v.mode, 4);
    CHECK_EQ(v.tracks(), 8);
    // the overview of FX1, then Pattern alone: the 4-track view, overview gone
    patternTap(v, 2);
    CHECK(v.overview);
    CHECK_EQ(v.mode, 4);
    CHECK(v.patternReleased());
    CHECK(!v.overview);
    CHECK_EQ(v.tracks(), 4);
    CHECK_EQ(v.gridValue(), 0);
    // a second held column in the overview: the stock two-column 8-track view
    patternTap(v, 0);
    patternTap(v, 0);
    v.patternColumn(1, false);
    CHECK(!v.overview);          // (the key again: 8 tracks)
    v.patternColumn(1, true);
    CHECK(v.overview);
    v.patternColumn(2, true);
    CHECK(!v.overview);
    CHECK_EQ(v.mode, 3);
    CHECK_EQ(v.tracks(), 8);
    v.patternReleased();
    // the host drops below 1.6 while the overview shows: the next key press leaves it, and it does not come back
    PatternView w;
    patternTap(w, 0);
    patternTap(w, 0);
    CHECK(w.overview);
    w.overviewAllowed = false;
    patternTap(w, 0);
    CHECK(!w.overview);
    patternTap(w, 0);
    CHECK(!w.overview);
    CHECK_EQ(w.tracks(), 8);
}

TEST(view_overview_layout) {
    struct Case {
        uint16_t tracks;
        uint8_t shown, pitch, tier, font, advance, rowPitch, slots;
    } cases[] = {
        {0, 1, 93, kOverviewLarge, 1, 10, 26, 15},   {1, 1, 93, kOverviewLarge, 1, 10, 26, 15},
        {8, 8, 93, kOverviewLarge, 1, 10, 26, 15},   {12, 12, 62, kOverviewLarge, 1, 10, 26, 15},
        {16, 16, 46, kOverviewLarge, 1, 10, 26, 15}, {18, 18, 41, kOverviewLarge, 1, 10, 26, 15},
        {19, 19, 39, kOverviewMedium, 0, 8, 23, 17}, {24, 24, 31, kOverviewMedium, 0, 8, 23, 17},
        {25, 25, 29, kOverviewSmall, 4, 7, 20, 19},  {28, 28, 26, kOverviewSmall, 4, 7, 20, 19},
        {32, 32, 23, kOverviewSmall, 4, 7, 20, 19},  {33, 32, 23, kOverviewSmall, 4, 7, 20, 19},
        {100, 32, 23, kOverviewSmall, 4, 7, 20, 19},
    };
    for (const Case& k : cases) {
        OverviewLayout l = overviewLayout(k.tracks);
        CHECK_EQ(l.tracks, k.shown);
        CHECK_EQ(l.pitch, k.pitch);
        CHECK_EQ(l.tier, k.tier);
        CHECK_EQ(l.font, k.font);
        CHECK_EQ(l.advance, k.advance);
        CHECK_EQ(l.rowPitch, k.rowPitch);
        CHECK_EQ(l.slots, k.slots);
        CHECK_EQ(l.cursorSlot, k.slots / 2);
        CHECK(l.tracks * l.pitch <= kOverviewWidth);                 // between the row-number columns
        CHECK(l.slots * l.rowPitch <= 395);                          // inside the control (y 28 .. 422)
        CHECK(l.slots <= kOverviewMaxSlots);
        // the three characters of a note inside the track, at least 1 px from the lines on both sides
        CHECK(l.textX >= 1);
        // (the small tier draws a sharp note in 19 px: StcOverviewGrid's tight '#')
        CHECK(l.textX + (l.tier == kOverviewSmall ? 19 : kOverviewNoteChars * l.advance) <= l.pitch - 1);
        CHECK(l.headChars >= 3 && l.headChars <= kOverviewHeadChars);
        CHECK(l.headChars * kOverviewHeadAdvance <= l.pitch - 2);    // the header tag inside the track
    }
    // 16 tracks of 46 px: the text 8 px from the track's line; text for every track count the overview shows
    CHECK_EQ(overviewLayout(16).pitch, 46);
    CHECK_EQ(overviewLayout(16).textX, 8);
    for (uint16_t n = 1; n <= kOverviewMaxTracks; ++n) CHECK(overviewLayout(n).tier != kOverviewBlocks);
}

TEST(view_overview_header) {
    char h[kOverviewHeadText + 1];
    const uint8_t L = kOverviewHeadLine, T = kOverviewHeadTwoLines, N = kOverviewHeadNumber;
    overviewHeader(3, "Hats", h, sizeof h, 12, L);
    CHECK_STR(h, "3 Hats");
    overviewHeader(12, "Bass", h, sizeof h, 8, L);
    CHECK_STR(h, "12 Bass");
    overviewHeader(12, "Chords", h, sizeof h, 8, L);  // 5 characters left for the name
    CHECK_STR(h, "12 Chrds");
    overviewHeader(12, "Bass", h, sizeof h, 5, L);    // 2 left: the number alone
    CHECK_STR(h, "12");
    overviewHeader(7, "", h, sizeof h, 12, L);
    CHECK_STR(h, "7");
    overviewHeader(7, nullptr, h, sizeof h, 12, L);
    CHECK_STR(h, "7");
    // the default name of the track itself adds nothing; another track's default name is a name
    overviewHeader(13, "Track 13", h, sizeof h, 12, L);
    CHECK_STR(h, "13");
    overviewHeader(13, "Track 13", h, sizeof h, 5, T);
    CHECK_STR(h, "13");
    overviewHeader(13, "Track 4", h, sizeof h, 12, L);
    CHECK_STR(h, "13 Track 4");
    overviewHeader(128, "Sub Bass Long", h, sizeof h, 12, L);
    CHECK_STR(h, "128 SbBssLng");
    // two lines: the name has the whole width
    overviewHeader(6, "Chords", h, sizeof h, 5, T);
    CHECK_STR(h, "6\nChrds");
    overviewHeader(16, "Sub", h, sizeof h, 5, T);
    CHECK_STR(h, "16\nSub");
    overviewHeader(128, "Sub Bass Long", h, sizeof h, 12, T);
    CHECK_STR(h, "128\nSbBssLng");
    // the number alone
    overviewHeader(32, "Lead", h, sizeof h, 3, N);
    CHECK_STR(h, "32");
    char small[4];
    overviewHeader(128, "Sub", small, sizeof small, 12, L);
    CHECK_STR(small, "128");
    // header modes by track count
    for (uint16_t n = 1; n <= 32; ++n) {
        OverviewLayout l = overviewLayout(n);
        CHECK_EQ(l.headMode, n <= 12 ? kOverviewHeadLine : (n <= 18 ? kOverviewHeadTwoLines : kOverviewHeadNumber));
        if (l.headMode == kOverviewHeadTwoLines) CHECK(l.headChars >= 5);
    }
    // the overview's tracks: the stock leftmost-visible rule with 32 (scrolls by one at the edges)
    CHECK_EQ(firstVisibleFor(31, 0, 32, 40), 0);
    CHECK_EQ(firstVisibleFor(32, 0, 32, 40), 1);
    CHECK_EQ(firstVisibleFor(39, 1, 32, 40), 8);
    CHECK_EQ(firstVisibleFor(20, 0, 32, 24), 0);
}

TEST(view_first_visible) {
    // 4 tracks (stock)
    CHECK_EQ(firstVisibleFor(0, 0, 4, 24), 0);
    CHECK_EQ(firstVisibleFor(4, 0, 4, 24), 1);
    CHECK_EQ(firstVisibleFor(2, 5, 4, 24), 2);
    CHECK_EQ(firstVisibleFor(23, 0, 4, 24), 20);
    // 16 visible (the pattern window's width): fewer tracks than that = 0
    for (uint16_t total : {1, 5, 12, 16}) {
        for (uint16_t c = 0; c < total; ++c) CHECK_EQ(firstVisibleFor(c, 0, 16, total), 0);
        CHECK_EQ(firstVisibleFor(0, 7, 16, total), 0);  // a first track left from a narrower view
    }
    // more: the view scrolls by one track at the edges and never past the last track
    CHECK_EQ(firstVisibleFor(15, 0, 16, 24), 0);
    CHECK_EQ(firstVisibleFor(16, 0, 16, 24), 1);
    CHECK_EQ(firstVisibleFor(23, 1, 16, 24), 8);
    CHECK_EQ(firstVisibleFor(8, 8, 16, 24), 8);
    CHECK_EQ(firstVisibleFor(7, 8, 16, 24), 7);
    CHECK_EQ(firstVisibleFor(20, 20, 16, 24), 8);  // from the 4-track view at the end: clamped
    CHECK_EQ(firstVisibleFor(99, 90, 16, 100), 84);
    // every cursor of every total is visible, and the window of 16 (windowStartFor) holds every visible track
    for (int total = 1; total <= 70; total += 3) {
        for (uint8_t vis : {4, 8, 16}) {
            uint16_t first = 0, base = 0;
            // walk right then left over all tracks as Right / Left do
            for (int pass = 0; pass < 2; ++pass) {
                for (int i = 0; i < total; ++i) {
                    uint16_t c = static_cast<uint16_t>(pass == 0 ? i : total - 1 - i);
                    first = firstVisibleFor(c, first, vis, static_cast<uint16_t>(total));
                    CHECK(c >= first && c < first + vis);
                    CHECK(total <= vis ? first == 0 : first + vis <= total);
                    base = windowStartFor(first, vis, static_cast<uint16_t>(total), base);
                    int shown = total < vis ? total : vis;
                    CHECK(base <= first && first + shown <= base + 16);
                    if (vis == 16 && total >= 16) CHECK_EQ(base, first);
                }
            }
        }
    }
}

TEST(view_short_track_names) {
    constexpr uint8_t kNameChars = 5;
    char out[kNameChars + 1];
    struct Case {
        const char* in;
        const char* want;
    } cases[] = {
        {"Kick", "Kick"},      {"Snare", "Snare"},   {"Chords", "Chrds"},  {"Track 13", "Trc13"},
        {"Track 1", "Trck1"},  {"Bass 2", "Bss2"},   {"Hi-hat", "H-ht"},   {"Lead synth", "Ldsyn"},
        {"", ""},              {"Vox", "Vox"},       {"Track 100", "Tr100"}, {"123456", "12345"},
        {"Audio", "Audio"},    {"Outro FX", "OtrFX"}, {"A B C D E F", "ABCDE"},
    };
    for (auto& k : cases) {
        shortTrackName(k.in, out, sizeof out, kNameChars);
        CHECK_STR(out, k.want);
    }
    // small buffers are respected
    char small[3];
    shortTrackName("Chords", small, sizeof small, kNameChars);
    CHECK_STR(small, "Ch");
    shortTrackName(nullptr, out, sizeof out, kNameChars);
    CHECK_STR(out, "");
}
