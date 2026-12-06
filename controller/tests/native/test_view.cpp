// Tests of model/StcPatternView: the Pattern screen's view cycle (stock compact view + the 16-track view of 0.1.5 + the
// overview of 0.1.6 / 0.1.7), the leftmost visible track, the 16-track and overview geometry and the shortened track headers.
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
    CHECK(!v.wide);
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
    CHECK(!v.wide);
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

TEST(view_wide_step) {
    // 0.1.5's cycle 8 <-> 16, unchanged with a host before protocol 1.5 (no overview)
    PatternView v;
    v.overviewAllowed = false;
    // Pattern + Note: 8 tracks; Pattern + Note again: 16 tracks, still notes only
    patternTap(v, 0);
    CHECK_EQ(v.tracks(), 8);
    patternTap(v, 0);
    CHECK(v.wide);
    CHECK_EQ(v.mode, 1);
    CHECK_EQ(v.tracks(), 16);
    CHECK_EQ(v.gridValue(), kViewWideBit | 1);
    CHECK(v.shows(0));
    CHECK(!v.shows(1) && !v.shows(2) && !v.shows(3));
    // and again: back to 8
    patternTap(v, 0);
    CHECK(!v.wide);
    CHECK_EQ(v.tracks(), 8);
    // Note tapped twice while Pattern stays held does the same
    v.patternColumn(1, true);
    CHECK(v.wide);
    v.patternColumn(1, true);
    CHECK(!v.wide);
    v.patternColumn(1, true);
    CHECK(v.wide);
    CHECK(!v.patternReleased());  // a column key went with the hold: the view stays
    CHECK_EQ(v.tracks(), 16);
    // a column key alone in the 16-track view: that column, still 16 tracks
    v.column(2, 0);
    CHECK(v.wide);
    CHECK_EQ(v.mode, 2);
    CHECK(v.shows(1) && !v.shows(0));
    v.column(4, 1);
    CHECK_EQ(v.gridValue(), kViewWideBit | 8);
    v.column(1, 3);
    CHECK_EQ(v.gridValue(), kViewWideBit | 1);
    // Pattern + another column: the stock 8-track view of that column
    patternTap(v, 1);
    CHECK(!v.wide);
    CHECK_EQ(v.mode, 2);
    CHECK_EQ(v.tracks(), 8);
    // Pattern + Instr again: 16 tracks of instruments
    patternTap(v, 1);
    CHECK(v.wide);
    CHECK_EQ(v.mode, 2);
    // Pattern alone: back to the 4-track view, the 16-track flag gone
    CHECK(v.patternReleased());
    CHECK(!v.wide);
    CHECK_EQ(v.gridValue(), 0);
    // from the 4-track view one Pattern + column is the 8-track view, never 16 at once
    patternTap(v, 0);
    CHECK(!v.wide);
    // Pattern held: Note (16 tracks), then Instr with Note still held: the stock two-column 8-track view
    v.patternColumn(1, false);
    CHECK(v.wide);
    v.patternColumn(2, true);
    CHECK(!v.wide);
    CHECK_EQ(v.mode, 3);
    CHECK_EQ(v.tracks(), 8);
    // two columns are never 16 tracks
    v.patternColumn(1, true);
    CHECK(!v.wide);
    CHECK_EQ(v.mode, 3);
}

TEST(view_overview_step) {
    // 0.1.6: 8 -> 16 -> overview -> 8 with Pattern + the shown column's key
    PatternView v;
    CHECK(v.overviewAllowed);
    patternTap(v, 0);
    CHECK_EQ(v.tracks(), 8);
    patternTap(v, 0);
    CHECK(v.wide && !v.overview);
    CHECK_EQ(v.tracks(), 16);
    patternTap(v, 0);
    CHECK(v.overview && !v.wide);
    CHECK_EQ(v.mode, 1);
    CHECK_EQ(v.tracks(), kOverviewMaxTracks);
    CHECK(v.shows(0) && !v.shows(1));  // edits as the 16-track view of its column
    CHECK_EQ(v.gridValue(), 1);         // cTracker is hidden: no wide bit
    patternTap(v, 0);
    CHECK(!v.overview && !v.wide);
    CHECK_EQ(v.tracks(), 8);
    // held Pattern, the key four times: 16, overview, 8, 16
    v.patternColumn(1, true);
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
    CHECK(!v.overview && !v.wide);
    CHECK_EQ(v.mode, 4);
    // back to the overview of FX1, then Pattern alone: the 4-track view, overview gone
    patternTap(v, 2);
    patternTap(v, 2);
    CHECK(v.overview);
    CHECK_EQ(v.mode, 4);
    CHECK(v.patternReleased());
    CHECK(!v.overview && !v.wide);
    CHECK_EQ(v.tracks(), 4);
    // a second held column in the overview: the stock two-column 8-track view
    patternTap(v, 0);
    patternTap(v, 0);
    v.patternColumn(1, false);
    CHECK(v.overview);
    v.patternColumn(2, true);
    CHECK(!v.overview);
    CHECK_EQ(v.mode, 3);
    v.patternReleased();
    // the host drops to 1.4 while the overview shows: the screen turns it off; the cycle is 8 <-> 16 again
    PatternView w;
    patternTap(w, 0);
    patternTap(w, 0);
    w.overviewAllowed = false;
    patternTap(w, 0);
    CHECK(!w.overview && !w.wide);
    patternTap(w, 0);
    CHECK(w.wide);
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
    // the 16-track view's place of the text with 16 tracks, and text for every track count the overview shows
    CHECK_EQ(overviewLayout(16).textX, wideColumn(0).textX);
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
        if (l.headMode == kOverviewHeadTwoLines) CHECK(l.headChars >= kWideNameChars);  // as the 16-track view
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
    // 16 tracks: fewer tracks than that = 0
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

TEST(view_wide_geometry) {
    CHECK_EQ(kWideTrackWidth, 46);
    // 16 tracks fit between the row numbers
    CHECK(kGridRowNumbers + kWideTracks * kWideTrackWidth <= kGridWidth - kGridRowNumbers);
    const uint8_t chars[4] = {3, 2, 4, 4};
    for (uint8_t c = 0; c < 4; ++c) {
        WideColumn w = wideColumn(c);
        CHECK_EQ(w.chars, chars[c]);
        // the text (10 px per character) inside the track, right of its line
        CHECK(w.textX >= 2);
        CHECK(w.textX + 10 * w.chars <= kWideTrackWidth);
        // the fill (from track x + 2) covers the text and stays inside the track
        CHECK(2 + w.selX <= w.textX);
        CHECK(2 + w.selX + w.selW >= w.textX + 10 * w.chars);
        CHECK(2 + w.selX + w.selW <= kWideTrackWidth);
    }
    // the shortened headers fit 44 px of 8 px characters
    CHECK(kWideNameChars * 8 <= kWideTrackWidth - 2);
}

TEST(view_short_track_names) {
    char out[kWideNameChars + 1];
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
        shortTrackName(k.in, out, sizeof out, kWideNameChars);
        CHECK_STR(out, k.want);
    }
    // small buffers are respected
    char small[3];
    shortTrackName("Chords", small, sizeof small, kWideNameChars);
    CHECK_STR(small, "Ch");
    shortTrackName(nullptr, out, sizeof out, kWideNameChars);
    CHECK_STR(out, "");
}
