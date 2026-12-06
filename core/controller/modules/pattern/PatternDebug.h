#ifndef CONTROLLER_MODULES_PATTERN_PATTERNDEBUG_H_
#define CONTROLLER_MODULES_PATTERN_PATTERNDEBUG_H_

#include "StcOverviewGrid.h"
#include "trackerControl.h"

#include <stddef.h>
#include <stdint.h>

namespace stc
{

// Pattern screen state mirrored for the emulator tests (controller/tools/emu/test_pattern.py reads it by symbol:
// stc::patternDebug, stc::patternGrid). Written once per update() pass; the firmware never reads it.
// The offsets below are fixed (static_asserts): keep test_pattern.py in step when changing them.
struct PatternDebug
{
    uint32_t magic;          // 0  'PTRN' once the screen ran
    uint16_t curTrack;       // 4  absolute
    uint16_t curRow;         // 6
    uint16_t firstVisible;   // 8  absolute
    uint16_t gridBase;       // 10 absolute track of patternGrid.track[0]
    uint16_t selT0, selR0;   // 12, 14 (selection, inclusive, absolute; = cursor when none)
    uint16_t selT1, selR1;   // 16, 18
    uint8_t column;          // 20 0 Note, 1 Instr, 2 FX1, 3 FX2
    uint8_t editMode;        // 21
    uint8_t micVol;          // 22
    uint8_t viewMode;        // 23 stock patternViewMode bits
    uint8_t selectState;     // 24 1 cursor, 2 selection
    uint8_t page;            // 25 soft-button page 0..2
    int8_t selectedPlace;    // 26 held soft button 0..7, -1
    uint8_t popup;           // 27 StepPopup::Kind
    int16_t popupValue;      // 28
    uint8_t fillOpen;        // 30
    int8_t fillPlace;        // 31
    uint8_t shiftMode;       // 32 0 normal, 1 mute labels, 2 arm labels
    uint8_t lastFxType;      // 33
    uint16_t pendingLength;  // 34 0xFFFF none
    uint8_t wideView;        // 36 always 0 (the 16-track view of 0.1.5 .. 0.1.7; kept for the layout)
    uint8_t overview;        // 37 the overview (0.1.6; 0.1.7: every track, notes as text)
    uint8_t overviewTier;    // 38 OverviewTier: 0 large, 1 medium, 2 small text, 3 blocks
    uint8_t overviewSlots;   // 39 row slots (slot 0 under the headers)
    uint8_t overviewTracks;  // 40 tracks the overview shows side by side
    uint8_t overviewPitch;   // 41 px per track
    uint8_t overviewCursorSlot; // 42 the slot of the cursor row
    uint8_t overviewRowPitch; // 43 px per row
    uint16_t overviewAskStart; // 44 the last VIEW_OVERVIEW (trackCount 0 = none / closed)
    uint8_t overviewAskCount;  // 46
    uint8_t overviewAtlasWaits; // 47 prepare() refused (the previous atlas not drawn yet), counts up and wraps
};

static_assert(offsetof(PatternDebug, curTrack) == 4, "layout");
static_assert(offsetof(PatternDebug, selT0) == 12, "layout");
static_assert(offsetof(PatternDebug, column) == 20, "layout");
static_assert(offsetof(PatternDebug, popupValue) == 28, "layout");
static_assert(offsetof(PatternDebug, shiftMode) == 32, "layout");
static_assert(offsetof(PatternDebug, pendingLength) == 34, "layout");
static_assert(offsetof(PatternDebug, wideView) == 36, "layout");
static_assert(offsetof(PatternDebug, overview) == 37, "layout");
static_assert(offsetof(PatternDebug, overviewTier) == 38, "layout");
static_assert(offsetof(PatternDebug, overviewTracks) == 40, "layout");
static_assert(offsetof(PatternDebug, overviewAskStart) == 44, "layout");
static_assert(offsetof(PatternDebug, overviewAtlasWaits) == 47, "layout");

// strTrackerPattern (libs/NewDisplay/trackerControl.h) offsets used by the test
static_assert(sizeof(strTrackerPattern::strTracks::strRow) == 19, "layout");
static_assert(offsetof(strTrackerPattern, actualTrack) == 4560, "layout");
static_assert(offsetof(strTrackerPattern, actualStep) == 4562, "layout");
static_assert(offsetof(strTrackerPattern, patternLength) == 4566, "layout");
static_assert(offsetof(strTrackerPattern, firstVisibleTrack) == 4568, "layout");
static_assert(offsetof(strTrackerPattern, stepDevider) == 4569, "layout");
static_assert(offsetof(strTrackerPattern, showPlayhead) == 4570, "layout");
static_assert(offsetof(strTrackerPattern, playheadPosition) == 4572, "layout");
static_assert(offsetof(strTrackerPattern, selectState) == 4576, "layout");
static_assert(offsetof(strTrackerPattern, selectedParam) == 4577, "layout");
static_assert(offsetof(strTrackerPattern, selectColor) == 4578, "layout");
static_assert(offsetof(strTrackerPattern, selectStartTrack) == 4579, "layout");
static_assert(offsetof(strTrackerPattern, selectStartStep) == 4580, "layout");
static_assert(offsetof(strTrackerPattern, selectEndTrack) == 4582, "layout");
static_assert(offsetof(strTrackerPattern, selectEndStep) == 4584, "layout");
static_assert(offsetof(strTrackerPattern, popupMode) == 4587, "layout");
static_assert(offsetof(strTrackerPattern, inactive) == 4588, "layout");
static_assert(offsetof(strTrackerPattern, showTrackNames) == 4604, "layout");
static_assert(offsetof(strTrackerPattern, tracksNames) == 4608, "layout");

// OverviewGridData (StcOverviewGrid.h, stc::overviewGrid) offsets used by the test (0.1.7)
static_assert(sizeof(OverviewLayout) == 11, "layout");
static_assert(offsetof(OverviewGridData, firstTrack) == 12, "layout");
static_assert(offsetof(OverviewGridData, length) == 14, "layout");
static_assert(offsetof(OverviewGridData, cursorRow) == 16, "layout");
static_assert(offsetof(OverviewGridData, cursorCol) == 18, "layout");
static_assert(offsetof(OverviewGridData, selCol0) == 20, "layout");
static_assert(offsetof(OverviewGridData, selRow0) == 24, "layout");
static_assert(offsetof(OverviewGridData, playRow) == 28, "layout");
static_assert(offsetof(OverviewGridData, linesPerBeat) == 30, "layout");
static_assert(offsetof(OverviewGridData, frameColor) == 31, "layout");
static_assert(offsetof(OverviewGridData, muted) == 32, "layout");
static_assert(offsetof(OverviewGridData, head) == 64, "layout");
static_assert(sizeof(((OverviewGridData*)nullptr)->head[0]) == 19, "layout");
static_assert(offsetof(OverviewGridData, note) == 64 + 32 * 19, "layout");
static_assert(offsetof(OverviewGridData, atlasValid) == 64 + 32 * 19 + 19 * 32, "layout");

extern PatternDebug patternDebug;
extern strTrackerPattern patternGrid;

} // namespace stc

#endif /* CONTROLLER_MODULES_PATTERN_PATTERNDEBUG_H_ */
