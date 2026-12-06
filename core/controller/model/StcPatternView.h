// The Pattern screen's view modes, the geometry of its 16-track view (firmware 0.1.5) and of its overview (0.1.7).
// Pure: no model or display state, so the native tests cover it (controller/tests/native/test_view.cpp).
//
// Views (the stock setPatternViewMode / changePatternViewMode, gPatternEdit.cpp, plus one step):
//   mode 0                      4 tracks, Note / Instr / FX1 / FX2 (stock)
//   mode = 1 or 2 column bits    8 tracks, the chosen columns (stock "compact" view: Pattern held + column keys)
//   wide (mode = 1 column bit)   16 tracks, that one column (0.1.5: Pattern held + the shown column's key again)
//   overview (mode = 1 column)   every track (up to 32) side by side in the look of the 16-track view, the notes as
//                                text in a font that fits the track width (0.1.7; 0.1.6 drew blocks: the same key
//                                once more; once more = the 8-track view again). Needs protocol 1.6 (PATTERN_NOTES):
//                                without it (overviewAllowed false) the cycle stays 8 <-> 16 as in 0.1.5.
//
//   PatternView v;
//   v.patternColumn(column + 1, firstKeyHeld);   // Pattern held + a column key
//   v.column(column + 1, previousColumn);        // a column key alone
//   if (v.patternReleased()) focus...            // Pattern released: true = back to 4 tracks
//   v.tracks();  v.shows(column);  v.gridValue();  // 4 / 8 / 16 / 32, editable?, the cTracker control value
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stc {

constexpr uint8_t kViewColumnBits = 0x0F;  // stock patternViewMode: 1 Note, 2 Instr, 4 FX1, 8 FX2
constexpr uint8_t kViewWideBit = 0x10;     // cTracker value bit of the controller build: the 16-track view

struct PatternView {
    uint8_t mode = 0;               // stock patternViewMode column bits; 0 = the 4-track view
    bool wide = false;              // the 16-track view; only ever with exactly one column bit in mode
    bool overview = false;          // the overview (0.1.6); only with one column bit in mode, never with wide
    bool overviewAllowed = true;    // the host speaks protocol 1.6 (set by the screen before patternColumn())
    uint8_t selected[2] = {0, 0};   // stock selectedParams: columns (1-based) picked while Pattern is held
    bool changed = false;           // stock viewChanged: a column key went with the held Pattern key

    // Tracks drawn side by side: 4, 8, 16, or at most 32 in the overview (fewer when the project has fewer).
    uint8_t tracks() const;
    // The column (0 Note .. 3 FX2) is drawn (and so can be edited). The overview edits like the 16-track view of its
    // one column.
    bool shows(uint8_t column) const { return mode == 0 || (column < 4 && (mode & (1u << column))); }
    // The value for the grid control (cTracker): the column bits, plus kViewWideBit for 16 tracks. The overview hides
    // cTracker and draws its own control.
    uint8_t gridValue() const { return static_cast<uint8_t>(mode | (wide ? kViewWideBit : 0)); }

    // Pattern held + column key (param = column + 1, 1..4). firstHeld: the key of selected[0] is held right now.
    // The stock logic picks 1 or 2 columns for 8 tracks; the key of the one column already shown alone toggles
    // 8 <-> 16 tracks (0.1.5).
    void patternColumn(uint8_t param, bool firstHeld);
    // A column key without Pattern (stock changePatternViewMode): in a one-column view (8, 16 tracks or the overview)
    // the shown column follows the key; with two columns the new one replaces the other of previousColumn (0..3).
    void column(uint8_t param, uint8_t previousColumn);
    // The Pattern key released. Without a column key during the hold: back to the 4-track view (returns true).
    bool patternReleased();
};

constexpr uint8_t kOverviewMaxTracks = 32;  // tracks the overview shows side by side (protocol kOverviewTracks)

// ---- geometry of the 16-track grid (libs/NewDisplay/tracker.cpp, CONTROLLER_FW) ----
// The grid is 800 px wide with a 27 px row-number column on each side, as stock.
constexpr uint16_t kGridWidth = 800;
constexpr uint8_t kGridRowNumbers = 27;
constexpr uint8_t kWideTracks = 16;
constexpr uint8_t kWideTrackWidth = (kGridWidth - 2 * kGridRowNumbers) / kWideTracks;  // 46 px

// Where one column sits inside a 46 px track (the stock grid font: 10 px per character): text x from the track's
// left line; the cursor / selection fill from the cursor frame's left edge (track x + 2) and its width.
struct WideColumn {
    uint8_t textX;
    uint8_t selX;
    uint8_t selW;
    uint8_t chars;  // characters drawn: Note 3, Instr 2, FX 4
};
WideColumn wideColumn(uint8_t column);

// Track header text of the 16-track view, at most maxChars characters (out has outSize bytes): the name when it
// fits; else spaces and lower-case vowels after the first letter dropped ("Chords" -> "Chrds"); still too long:
// trailing digits kept and the rest cut ("Track 13" -> "Trck13" -> "Trc13"), or just cut.
void shortTrackName(const char* name, char* out, size_t outSize, uint8_t maxChars);
constexpr uint8_t kWideNameChars = 5;  // 44 px of header / 8 px per character of the 12 px header font

// The leftmost visible track (stock focusOnActual): the cursor track is inside [first, first + visible), and the
// view does not go past the last track (fewer tracks than visible: 0).
uint16_t firstVisibleFor(uint16_t cursor, uint16_t first, uint8_t visible, uint16_t total);

// ---- geometry of the overview (0.1.7; modules/pattern/StcOverviewGrid draws it) ----
// The 16-track view with every track: the grid control's area (x 0..799, y 28..422) with the stock 27 px row-number
// column on each side, the 746 px between them shared by the tracks (pitch = 746 / tracks, at most the 8-track
// view's 93 px), a header tag per track over the first row slot, and the rows scrolling under a cursor row that
// stays in the middle slot, as in the stock grid. The cell text is the note in the largest of three fonts whose
// three characters ("C#4") fit the track; narrower tracks than any text fits get a block per step (not reached with
// 32 tracks, the most the overview shows: 746 / 32 = 23 px).
constexpr uint16_t kOverviewWidth = kGridWidth - 2 * kGridRowNumbers;  // 746
constexpr uint8_t kOverviewMaxPitch = (kGridWidth - 2 * kGridRowNumbers) / 8;  // 93 px: the 8-track view's tracks
constexpr uint8_t kOverviewMaxSlots = 19;   // row slots at most (slot 0 lies under the headers)
constexpr uint8_t kOverviewHeadChars = 12;  // header text per line at most (93 px tracks: 12 characters of the 12 px font)
constexpr uint8_t kOverviewHeadText = 5 + 1 + kOverviewHeadChars;  // "128", a space or line break, the name
constexpr uint8_t kOverviewHeadAdvance = 7; // px per character of the header font (the 12 px one)
constexpr uint8_t kOverviewNoteChars = 3;   // "C#4", "C-1", "OFF"

enum OverviewHead : uint8_t {
    kOverviewHeadLine = 0,      // "12 Bass" on one line
    kOverviewHeadTwoLines = 1,  // the number over the name ("12\nBass" in the text)
    kOverviewHeadNumber = 2,    // the number alone, in the middle of a tag as wide as the track
};

enum OverviewTier : uint8_t {
    kOverviewLarge = 0,   // the grid font of the other views (17 px, 10 px per character), rows of 26 px
    kOverviewMedium = 1,  // the 14 px font (8 px per character), rows of 23 px
    kOverviewSmall = 2,   // the 12 px font (7 px per character), rows of 20 px
    kOverviewBlocks = 3,  // no text fits: a block per step, rows of 20 px
};

struct OverviewLayout {
    uint8_t tracks;     // tracks drawn side by side (min(total, 32), at least 1)
    uint8_t pitch;      // px per track: 746 / tracks, 23 (32 tracks) .. 93
    uint8_t tier;       // OverviewTier
    uint8_t font;       // fonts[] index of the cell text (libs/NewDisplay: 1 Light 17, 0 Light 14, 4 Regular 12)
    uint8_t advance;    // px per character of that font
    uint8_t textX;      // x of the cell text / block from the track's left line
    uint8_t rowPitch;   // px per row
    uint8_t slots;      // row slots drawn from the top of the control; slot 0 is covered by the headers
    uint8_t cursorSlot; // the slot of the cursor row (the middle one)
    uint8_t headChars;  // header characters per line that fit (12 px font)
    uint8_t headMode;   // OverviewHead
};
OverviewLayout overviewLayout(uint16_t totalTracks);

// Header text of an overview track (out: kOverviewHeadText + 1 bytes hold every case). One line: the 1-based number,
// then as much of the name as fits in maxChars ("3 Hats", "12 Bss"; shortTrackName's rules), the number alone when
// fewer than 3 characters of the name would fit. Two lines: "12\nBass" with up to maxChars of the name. The number
// alone in the number mode and when the name is the default one of that track ("Track 12").
void overviewHeader(uint16_t number, const char* name, char* out, size_t outSize, uint8_t maxChars, uint8_t mode);

}  // namespace stc
