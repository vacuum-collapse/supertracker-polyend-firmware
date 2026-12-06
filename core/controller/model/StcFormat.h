// Text formatting of pattern cells the way the stock firmware prints them. No printf.
//
//   char n[5];  formatNote(cell.note, cell.has(CellBits::NOTE), n);     "C4", "C#4", "G9", "C-1", "OFF", "CUT", "---"
//   formatNoteCell(note, has, extra, n)                                  "C4+" for an EXTRA step
//   char i[3];  formatInstrument(cell.instr, cell.has(CellBits::INSTR), i);   "01".."99", "00", "--"
//   char f[5];  formatFxCell(fxInfo, type, value, f);    letter + 3 chars: "V100", "P-50", "w 1F", "r<<<", "----"
//   char v[12]; formatFxValue(fxInfo, value, v, sizeof v);   long value: "100", "+12", "50%", "1F", "On", "Rev"
//   char t[40]; formatFxLongName(fxInfo, t, sizeof t);       "V - Volume/Velocity"
//   formatMicroCell(micro, has, f) / formatVelocityCell(vel, has, f)    "m 25" / "V100" ("----" when absent)
// fxInfo may be nullptr (type not in the FX table): the letter is '?' and the value printed as an integer.
// Note numbering: the host's, C4 = MIDI 60 (limits.middleCOctave; the stock firmware printed C5).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model/StcModelTypes.h"

namespace stc {

void formatNote(uint8_t note, bool present, char out[5]);
// The note column text of a pattern cell: formatNote(), plus the '+' marker of an EXTRA step (chord / more note
// columns on the host) where it fits in the stock grid's 3 note characters ("C4+"; "C#4" keeps no marker).
void formatNoteCell(uint8_t note, bool present, bool extra, char out[5]);
void formatInstrument(uint16_t instr, bool present, char out[3]);
void formatFxCell(const FxInfo* fx, uint8_t type, int16_t value, char out[5]);
void formatFxValue(const FxInfo* fx, int16_t value, char* out, size_t outSize);
void formatFxLongName(const FxInfo* fx, char* out, size_t outSize);
void formatMicroCell(uint8_t micro, bool present, char out[5]);
void formatVelocityCell(uint8_t vel, bool present, char out[5]);

// Small helpers (also used by screens): decimal integer into buf, returns the length (buf >= 12 bytes).
size_t formatInt(int32_t v, char* buf);
// Right-aligns the decimal value in width characters (clamped to what fits: e.g. width 3 -> -99..999).
void formatIntRight(int32_t v, int width, char* out);

}  // namespace stc
