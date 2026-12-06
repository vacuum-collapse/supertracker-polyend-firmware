// Pure helpers for editing pattern cells the way the stock pattern editor does (fPatternEdit.cpp,
// mtSequencer_patternEdit.cpp), on the protocol's value ranges. No model state: screens call these and send the
// result (STEP_WRITE / RANGE_OP). Added for the Pattern screen (FW-C); usable by the Page screen's pickers.
//
//   NoteValue n = jogNote(cell.note, cell.has(CellBits::NOTE), +1);   // empty + up = MIDI 60 ("C4"), see below
//   int16_t v = fxValueForPad(fx, pad);       uint8_t pad = padForFxValue(fx, v);
//   int v = rangeForPad(pad, 0, 95);          uint8_t pad = padForRange(v, 0, 95);
//   uint16_t len = stepPatternLength(len, +1);   uint8_t step = stepEditStep(step, -1);
//   uint16_t start = windowStartFor(firstVisible, visible, total, currentStart);
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model/StcModelTypes.h"

namespace stc {

// A note column value: 0..127, Note::CUT, Note::OFF, or Note::NONE (empty).
using NoteValue = uint8_t;

// The default note the stock editor writes into an empty step (STEP_NOTE_DEFAULT, MIDI 60: the stock firmware's "C5", printed "C4" here).
constexpr uint8_t kDefaultNote = 60;

// Jog on a single step's note (stock changeSelectionNote, single selection):
//   empty + up   -> kDefaultNote
//   empty + down -> CUT, then OFF (the stock list is empty, FAD, CUT, OFF; there is no FAD on the wire)
//   a note       -> note + delta, clamped to 0..127 upwards; below 0 it becomes empty, then CUT, then OFF
//   CUT / OFF    -> walk the same list (OFF is the bottom, up from CUT is empty)
NoteValue jogNote(NoteValue note, bool present, int delta);

// Jog on a note inside a multi-cell selection (stock: only real notes move, clamped 0..127).
NoteValue transposeNote(NoteValue note, int delta);

// Pad -> value spread over [lo, hi] the way the stock editor maps pads onto an FX range
// (setSelectionFxValueByPad): pads 0..min(47, hi - lo) cover lo..hi, higher pads give hi.
int rangeForPad(uint8_t pad, int lo, int hi);
// The pad that shows value v (inverse of rangeForPad, rounded); 0xFF if v is outside [lo, hi].
uint8_t padForRange(int v, int lo, int hi);

// The same for an FX of the host's table (fx == nullptr: 0 / 0xFF).
int16_t fxValueForPad(const FxInfo* fx, uint8_t pad);
uint8_t padForFxValue(const FxInfo* fx, int16_t value);

// Clamp an FX value into the FX's range.
int16_t clampFxValue(const FxInfo* fx, int value);

// Left / Right on the held Length button: the stock jump list, extended to 256 rows
// (1, 2, 4, 8, 16, 32, 48, 64, 96, 128, 192, 256). dir > 0: next larger, dir < 0: next smaller.
uint16_t stepPatternLength(uint16_t length, int dir);
// Left / Right on the held Step jump button: 0, 1, 2, 4, 8, 16, 32.
uint8_t stepEditStep(uint8_t step, int dir);
constexpr uint16_t kMaxPatternLength = 256;
constexpr uint8_t kMaxEditStep = 32;

// First track of the 16-track pattern window the device should ask for so that the visible tracks
// [firstVisible, firstVisible + visible) are inside it. Keeps currentStart if they already are; otherwise moves in
// steps of 8 so that the visible tracks sit inside with a margin. Clamped to [0, max(0, total - 16)].
uint16_t windowStartFor(uint16_t firstVisible, uint8_t visible, uint16_t total, uint16_t currentStart,
                        uint8_t windowTracks = 16);

}  // namespace stc
