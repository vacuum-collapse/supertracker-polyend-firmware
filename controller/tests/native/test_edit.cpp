// Tests of model/StcEdit (editing helpers of the Pattern screen) and formatNoteCell.
#include "TestMain.h"
#include "model/StcEdit.h"
#include "model/StcFormat.h"

using namespace stc;

TEST(edit_jog_note_stock_order) {
    // empty + up = MIDI 60 ("C4"); empty + down = CUT, then OFF (bottom)
    CHECK_EQ(jogNote(Note::NONE, false, 1), 60);
    CHECK_EQ(jogNote(Note::NONE, false, 5), 60);
    CHECK_EQ(jogNote(0, false, -1), Note::CUT);
    CHECK_EQ(jogNote(Note::NONE, false, -2), Note::OFF);
    CHECK_EQ(jogNote(Note::NONE, false, -9), Note::OFF);
    CHECK_EQ(jogNote(Note::OFF, true, -1), Note::OFF);
    CHECK_EQ(jogNote(Note::OFF, true, 1), Note::CUT);
    CHECK_EQ(jogNote(Note::CUT, true, 1), Note::NONE);
    CHECK_EQ(jogNote(Note::CUT, true, 2), 0);
    // notes move and clamp at the top; below 0 they become empty
    CHECK_EQ(jogNote(60, true, 1), 61);
    CHECK_EQ(jogNote(60, true, -12), 48);
    CHECK_EQ(jogNote(126, true, 12), 127);
    CHECK_EQ(jogNote(0, true, -1), Note::NONE);
    CHECK_EQ(jogNote(1, true, -3), Note::CUT);
    CHECK_EQ(jogNote(60, true, 0), 60);
    // transposing a selection moves notes only
    CHECK_EQ(transposeNote(60, 7), 67);
    CHECK_EQ(transposeNote(3, -12), 0);
    CHECK_EQ(transposeNote(120, 12), 127);
    CHECK_EQ(transposeNote(Note::OFF, 1), Note::OFF);
    CHECK_EQ(transposeNote(Note::NONE, 1), Note::NONE);
}

TEST(edit_pads_over_ranges) {
    // wide range: pads 0..47 cover lo..hi
    CHECK_EQ(rangeForPad(0, 0, 100), 0);
    CHECK_EQ(rangeForPad(47, 0, 100), 100);
    CHECK_EQ(rangeForPad(24, 0, 100), 51);
    CHECK_EQ(rangeForPad(24, -50, 50), 1);
    CHECK_EQ(padForRange(0, 0, 100), 0);
    CHECK_EQ(padForRange(100, 0, 100), 47);
    CHECK_EQ(padForRange(50, 0, 100), 24);
    CHECK_EQ(padForRange(101, 0, 100), 0xFF);
    // narrow range: one pad per value, the rest give the maximum
    CHECK_EQ(rangeForPad(0, 1, 8), 1);
    CHECK_EQ(rangeForPad(3, 1, 8), 4);
    CHECK_EQ(rangeForPad(7, 1, 8), 8);
    CHECK_EQ(rangeForPad(40, 1, 8), 8);
    CHECK_EQ(padForRange(4, 1, 8), 3);
    CHECK_EQ(rangeForPad(5, 3, 3), 3);
    CHECK_EQ(padForRange(3, 3, 3), 0);
    // round trip over every value of a few ranges
    const int ranges[][2] = {{0, 100}, {-50, 50}, {-24, 24}, {1, 128}, {0, 255}, {0, 1}, {0, 95}, {1, 127}};
    for (auto& r : ranges) {
        for (int pad = 0; pad < 48; ++pad) {
            int v = rangeForPad(static_cast<uint8_t>(pad), r[0], r[1]);
            CHECK(v >= r[0] && v <= r[1]);
            int last = r[1] - r[0] < 47 ? r[1] - r[0] : 47;
            if (pad <= last) CHECK_EQ(padForRange(v, r[0], r[1]), pad);
        }
    }
    FxInfo fx{};
    fx.min = -24;
    fx.max = 24;
    CHECK_EQ(fxValueForPad(&fx, 0), -24);
    CHECK_EQ(fxValueForPad(&fx, 47), 24);
    CHECK_EQ(padForFxValue(&fx, 24), 47);
    CHECK_EQ(clampFxValue(&fx, 30), 24);
    CHECK_EQ(clampFxValue(&fx, -30), -24);
    CHECK_EQ(fxValueForPad(nullptr, 5), 0);
    CHECK_EQ(padForFxValue(nullptr, 5), 0xFF);
}

TEST(edit_length_and_step_lists) {
    CHECK_EQ(stepPatternLength(64, 1), 96);
    CHECK_EQ(stepPatternLength(64, -1), 48);
    CHECK_EQ(stepPatternLength(65, -1), 64);
    CHECK_EQ(stepPatternLength(65, 1), 96);
    CHECK_EQ(stepPatternLength(256, 1), 256);
    CHECK_EQ(stepPatternLength(1, -1), 1);
    CHECK_EQ(stepPatternLength(128, 1), 192);
    CHECK_EQ(stepPatternLength(200, 1), 256);
    CHECK_EQ(stepEditStep(0, 1), 1);
    CHECK_EQ(stepEditStep(3, 1), 4);
    CHECK_EQ(stepEditStep(3, -1), 2);
    CHECK_EQ(stepEditStep(32, 1), 32);
    CHECK_EQ(stepEditStep(0, -1), 0);
}

TEST(edit_window_start) {
    // inside: unchanged
    CHECK_EQ(windowStartFor(0, 4, 24, 0), 0);
    CHECK_EQ(windowStartFor(12, 4, 24, 0), 0);
    // past track 15: the window moves by 8
    CHECK_EQ(windowStartFor(13, 4, 24, 0), 8);
    CHECK_EQ(windowStartFor(20, 4, 24, 8), 8);
    // back left
    CHECK_EQ(windowStartFor(7, 4, 24, 8), 0);
    // compact view (8 tracks)
    CHECK_EQ(windowStartFor(9, 8, 32, 0), 8);
    CHECK_EQ(windowStartFor(24, 8, 40, 8), 16);
    // never past the end, never negative
    CHECK_EQ(windowStartFor(20, 4, 24, 0), 8);
    CHECK_EQ(windowStartFor(0, 4, 12, 0), 0);
    CHECK_EQ(windowStartFor(8, 4, 12, 0), 0);
    CHECK_EQ(windowStartFor(30, 4, 34, 8), 18);
    // the visible tracks are always inside the result
    for (int total = 1; total <= 128; total += 7) {
        for (int vis : {4, 8}) {
            for (int cur = 0; cur <= 112; cur += 8) {
                for (int f = 0; f + vis <= total || (f == 0); ++f) {
                    uint16_t w = windowStartFor(static_cast<uint16_t>(f), static_cast<uint8_t>(vis),
                                                static_cast<uint16_t>(total), static_cast<uint16_t>(cur));
                    CHECK(w + 16 >= f + vis || total < 16);
                    CHECK(w <= f);
                    CHECK(total <= 16 ? w == 0 : w <= total - 16);
                    if (f + vis > total) break;
                }
            }
        }
    }
}

TEST(format_note_cell_extra) {
    char n[5];
    formatNoteCell(60, true, true, n);
    CHECK_STR(n, "C4+");
    formatNoteCell(61, true, true, n);
    CHECK_STR(n, "C#4");
    formatNoteCell(60, true, false, n);
    CHECK_STR(n, "C4");
    formatNoteCell(120, true, true, n);
    CHECK_STR(n, "C9+");
    formatNoteCell(1, true, true, n);
    CHECK_STR(n, "C#-1");
    formatNoteCell(Note::OFF, true, true, n);
    CHECK_STR(n, "OFF");
    formatNoteCell(0, false, true, n);
    CHECK_STR(n, "---");
}
