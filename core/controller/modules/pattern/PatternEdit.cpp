// Pattern screen: navigation, selection, value edits, pads, step popups, pattern parameters, transport and the
// soft-button actions. Behaviour follows fPatternEdit.cpp / mtSequencer_patternEdit.cpp (STOCK_UI_REFERENCE C.5 -
// C.10); every change is sent to the host (PROTOCOL.md section 5).
#include "PatternModule.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "model/StcEdit.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <string.h>

namespace stc
{

static constexpr uint8_t kAllBits =
  CellBits::NOTE | CellBits::INSTR | CellBits::FX1 | CellBits::FX2 | CellBits::VEL | CellBits::MICRO;
static constexpr uint32_t kGestureMs = 800; // PROTOCOL.md: same gesture within 800 ms = one undo step
static constexpr uint8_t kDefaultVelocity = 100;
static constexpr uint8_t kMaxMicro = 95;
static constexpr uint8_t kMaxVelocity = 127;

static CellWrite cellBuffer[kMaxCellWritesPerMessage];

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

//==================================================================================================
// helpers
uint16_t PatternModule::trackTotal() const
{
    return hostModel().trackCount();
}

uint16_t PatternModule::patternLength() const
{
    const StcModel& m = hostModel();
    return m.window.valid ? m.window.length : 0;
}

bool PatternModule::playing() const
{
    // a STOP sent from here counts at once (the cursor stays on the stop row while the host's TRANSPORT catches up)
    return (hostModel().transport.flags & TransportFlags::PLAYING) != 0 && !stopPending;
}

void PatternModule::stopHere()
{
    // pause: STOP, and the cursor goes to the row playback was on (the shown pattern only), so Play resumes there
    StcModel& m = hostModel();
    const TransportState& t = m.transport;
    m.out.sendTransportOp(TransportOp::STOP, 0);
    if (m.window.valid && t.patternId == m.window.patternId && (patternLength() == 0 || t.row < patternLength()))
    {
        curRow = t.row;
        selecting = false;
        selectColumn = false;
        selectState = 1;
        touchCursor(); // CURSOR: the app's cursor goes there too
    }
    stopRow = curRow;
    stopMs = hostNowMs();
    stopPending = true;
    stopGuard = true;
}

bool PatternModule::isMultiSelectionOnOneLine() const
{
    return isMultiSelection() && !selectColumn && selStartRow == selEndRow;
}

PatternModule::Rect PatternModule::selectionRect() const
{
    Rect r;
    if (isMultiSelection())
    {
        r.t0 = selStartTrack < selEndTrack ? selStartTrack : selEndTrack;
        r.t1 = selStartTrack < selEndTrack ? selEndTrack : selStartTrack;
        if (selectColumn)
        {
            r.r0 = 0;
            r.r1 = patternLength() ? (uint16_t)(patternLength() - 1) : 0;
        }
        else
        {
            r.r0 = selStartRow < selEndRow ? selStartRow : selEndRow;
            r.r1 = selStartRow < selEndRow ? selEndRow : selStartRow;
        }
    }
    else
    {
        r.t0 = r.t1 = curTrack;
        r.r0 = r.r1 = curRow;
    }
    return r;
}

uint8_t PatternModule::columnBits(uint8_t col) const
{
    switch (col)
    {
        case kNote: return CellBits::NOTE;
        case kInstr: return CellBits::INSTR;
        case kFx1: return micVol ? CellBits::MICRO : CellBits::FX1;
        case kFx2: return micVol ? CellBits::VEL : CellBits::FX2;
        default: return 0;
    }
}

// getSelectedElement(): a held column key (or Pattern) restricts Delete / Copy / Invert to that element
uint8_t PatternModule::heldElementBits(bool* held)
{
    *held = true;
    if (ui->isButtonPressed(interfaceButtonNote))
    {
        if (toggledMicVolOnPress)
        {
            micVol = !micVol;
            toggledMicVolOnPress = false;
            gridDirty = true;
        }
        return CellBits::NOTE;
    }
    if (ui->isButtonPressed(interfaceButtonInstr))
    {
        return CellBits::INSTR;
    }
    if (ui->isButtonPressed(interfaceButtonColumnFx1))
    {
        return micVol ? CellBits::MICRO : CellBits::FX1;
    }
    if (ui->isButtonPressed(interfaceButtonColumnFx2))
    {
        return micVol ? CellBits::VEL : CellBits::FX2;
    }
    if (ui->isButtonPressed(interfaceButtonPattern))
    {
        return kAllBits;
    }
    *held = false;
    return kAllBits;
}

const Cell* PatternModule::cursorCell() const
{
    return hostModel().cell(curTrack, curRow);
}

CellWrite PatternModule::cursorWrite(uint8_t setBits, uint8_t clearBits) const
{
    const Cell* c = cursorCell();
    Cell empty;
    memset(&empty, 0, sizeof empty);
    empty.note = Note::NONE;
    return StcModel::cellWriteFrom(curTrack, curRow, c ? *c : empty, setBits, clearBits);
}

uint8_t PatternModule::fxTypeAtCursor(uint8_t fxColumn) const
{
    const Cell* c = cursorCell();
    if (!c)
    {
        return 0;
    }
    if (fxColumn == 0)
    {
        return c->has(CellBits::FX1) ? c->fx1Type : 0;
    }
    return c->has(CellBits::FX2) ? c->fx2Type : 0;
}

uint8_t PatternModule::gesture(uint32_t key)
{
    uint32_t now = hostNowMs();
    if (jogGesture == 0 || key != jogKey || now - jogMs >= kGestureMs)
    {
        jogGesture = hostModel().out.newGesture();
        jogKey = key;
    }
    jogMs = now;
    return jogGesture;
}

void PatternModule::sendRange(RangeOp op, const Rect& r, uint8_t columns, int16_t arg1, int16_t arg2, uint8_t g)
{
    StcModel& m = hostModel();
    RangeOpArgs a;
    a.patternId = m.window.patternId;
    a.op = op;
    a.track0 = r.t0;
    a.row0 = r.r0;
    a.track1 = r.t1;
    a.row1 = r.r1;
    a.columns = columns;
    a.arg1 = arg1;
    a.arg2 = arg2;
    a.gesture = g ? g : m.out.newGesture();
    m.out.sendRangeOp(a);
}

// The same fields into every cell of the selection (for a value the protocol has no RANGE_OP for: notes,
// micro-timing, velocity). A selection larger than one STEP_WRITE goes in several messages with one gesture (one
// undo step on the host), each sent when the link has room for it (pumpSelectionWrite, also from update()).
bool PatternModule::writeSelection(const CellWrite& proto)
{
    StcModel& m = hostModel();
    if (!m.window.valid)
    {
        return false;
    }
    selWrite.active = true;
    selWrite.proto = proto;
    selWrite.rect = selectionRect();
    selWrite.patternId = m.window.patternId;
    selWrite.t = selWrite.rect.t0;
    selWrite.r = selWrite.rect.r0;
    selWrite.gesture = m.out.newGesture();
    pumpSelectionWrite();
    return true;
}

void PatternModule::pumpSelectionWrite()
{
    StcModel& m = hostModel();
    StcLink* link = m.out.link();
    while (selWrite.active)
    {
        if (!m.window.valid || m.window.patternId != selWrite.patternId)
        {
            selWrite.active = false; // the pattern went away: the rest is not sent
            return;
        }
        if (link && !link->canSend((uint16_t)(4 + kMaxCellWritesPerMessage * kCellWriteSize)))
        {
            link->flush();
            if (!link->canSend((uint16_t)(4 + kMaxCellWritesPerMessage * kCellWriteSize)))
            {
                return; // later, from update()
            }
        }
        const CellWrite& proto = selWrite.proto;
        const Rect& r = selWrite.rect;
        size_t n = 0;
        while (n < kMaxCellWritesPerMessage && selWrite.t <= r.t1)
        {
            uint16_t t = selWrite.t, row = selWrite.r;
            if (++selWrite.r > r.r1)
            {
                selWrite.r = r.r0;
                selWrite.t++;
            }
            const Cell* c = m.cell(t, row);
            if (!c)
            {
                continue;
            }
            CellWrite w = StcModel::cellWriteFrom(t, row, *c, proto.setMask, proto.clearMask);
            if (proto.setMask & CellBits::NOTE)
                w.note = proto.note;
            if (proto.setMask & CellBits::INSTR)
                w.instr = proto.instr;
            if (proto.setMask & CellBits::FX1)
                w.fx1Type = proto.fx1Type, w.fx1Value = proto.fx1Value;
            if (proto.setMask & CellBits::FX2)
                w.fx2Type = proto.fx2Type, w.fx2Value = proto.fx2Value;
            if (proto.setMask & CellBits::VEL)
                w.vel = proto.vel;
            if (proto.setMask & CellBits::MICRO)
                w.micro = proto.micro;
            cellBuffer[n++] = w;
        }
        if (n)
        {
            m.writeSteps(cellBuffer, n, selWrite.gesture);
            gridDirty = true;
        }
        if (selWrite.t > r.t1)
        {
            selWrite.active = false;
        }
    }
}

//==================================================================================================
// navigation (fPatternEdit.cpp previousTrack / nextTrack / previousStep / nextStep)
void PatternModule::touchCursor()
{
    cursorDirty = gridDirty = ledsDirty = titleDirty = true;
}

void PatternModule::focusOnActual()
{
    // stock focusOnActual, for 4, 8 or 16 visible tracks (model/StcPatternView)
    firstVisible = firstVisibleFor(curTrack, firstVisible, visibleColumns(), trackTotal());
}

void PatternModule::previousTrack()
{
    bool shift = ui->isShiftPressed();
    uint16_t total = trackTotal();
    if (editMode || !playing())
    {
        if (shift && !selecting)
        {
            selStartRow = curRow;
            selStartTrack = curTrack;
            selecting = true;
        }
        bool edge = true;
        if (curTrack > 0)
        {
            curTrack--;
            edge = false;
        }
        focusOnActual();
        if (shift)
        {
            selEndRow = selectColumn ? (uint16_t)(patternLength() ? patternLength() - 1 : 0) : curRow;
            selEndTrack = curTrack;
            if (edge && total)
            {
                selStartTrack = (uint16_t)(total - 1);
            }
            selectState = 2;
            selecting = true;
        }
        else
        {
            selectState = 1;
            selectColumn = false;
            selecting = false;
        }
    }
    else
    {
        if (curTrack > 0)
        {
            curTrack--;
        }
        focusOnActual();
    }
    touchCursor();
}

void PatternModule::nextTrack()
{
    bool shift = ui->isShiftPressed();
    uint16_t total = trackTotal();
    if (editMode || !playing())
    {
        if (shift && !selecting)
        {
            selStartRow = curRow;
            selStartTrack = curTrack;
            selecting = true;
        }
        bool edge = true;
        if (curTrack + 1 < total)
        {
            curTrack++;
            edge = false;
        }
        focusOnActual();
        reportNextAtEnd(edge, shift);
        if (shift)
        {
            selEndRow = selectColumn ? (uint16_t)(patternLength() ? patternLength() - 1 : 0) : curRow;
            selEndTrack = curTrack;
            if (edge && total)
            {
                selStartTrack = (uint16_t)(total - 1);
            }
            selectState = 2;
            selecting = true;
        }
        else
        {
            selectState = 1;
            selectColumn = false;
            selecting = false;
        }
    }
    else
    {
        bool edge = true;
        if (curTrack + 1 < total)
        {
            curTrack++;
            edge = false;
        }
        focusOnActual();
        reportNextAtEnd(edge, shift);
    }
    touchCursor();
}

// 0.1.4: Right without Shift on the last track (in every mode in which Right moves the cursor) tells the host, which
// may add a lane there and put the cursor on it (CURSOR_SET, accepted despite the local-move guard: StcOut). Once per
// real press: the auto-repeat of a held Right sends nothing more until Right is released.
void PatternModule::reportNextAtEnd(bool edge, bool shift)
{
    if (!edge || shift || trackTotal() == 0 || !nextAtEndArmed)
    {
        return;
    }
    if (hostModel().out.sendNextAtEnd(curTrack))
    {
        nextAtEndArmed = false;
    }
}

void PatternModule::onRightRelease()
{
    nextAtEndArmed = true;
}

void PatternModule::previousStep()
{
    bool shift = ui->isShiftPressed();
    uint16_t len = patternLength();
    if (!editMode && playing())
    {
        return; // the cursor follows the playhead
    }
    if (len == 0)
    {
        return;
    }
    if (shift && curRow == 0)
    {
        if (selectColumn)
        {
            // second Shift+Up at row 0: the whole pattern
            selStartRow = 0;
            selStartTrack = 0;
            selEndRow = (uint16_t)(len - 1);
            selEndTrack = trackTotal() ? (uint16_t)(trackTotal() - 1) : 0;
        }
        else
        {
            // the whole column (track)
            selectColumn = true;
            selStartRow = 0;
            selStartTrack = curTrack;
            selEndRow = (uint16_t)(len - 1);
            selEndTrack = curTrack;
        }
        selectState = 2;
        selecting = true;
    }
    if (shift && !selecting)
    {
        selStartRow = curRow;
        selStartTrack = curTrack;
        selecting = true;
    }
    if (curRow > 0)
    {
        curRow--;
    }
    else if (!shift)
    {
        curRow = (uint16_t)(len - 1);
    }
    if (shift && !selectColumn)
    {
        selEndRow = curRow;
        selEndTrack = curTrack;
        selectState = 2;
    }
    else if (!shift)
    {
        selectColumn = false;
        selectState = 1;
        selecting = false;
    }
    touchCursor();
}

void PatternModule::nextStep()
{
    bool shift = ui->isShiftPressed();
    uint16_t len = patternLength();
    if (!editMode && playing())
    {
        return;
    }
    if (len == 0)
    {
        return;
    }
    if (shift && !selecting)
    {
        selStartRow = curRow;
        selStartTrack = curTrack;
        selecting = true;
    }
    if (curRow + 1 < len)
    {
        curRow++;
    }
    else if (!shift)
    {
        curRow = 0;
    }
    if (shift)
    {
        selEndRow = curRow;
        selEndTrack = curTrack;
        selectState = 2;
        selectColumn = false;
    }
    else
    {
        selectState = 1;
        selectColumn = false;
        selecting = false;
    }
    touchCursor();
}

void PatternModule::moveCursorByStep(int extra)
{
    int step = shownStep() + extra;
    uint16_t len = patternLength();
    if (step <= 0 || len == 0)
    {
        return;
    }
    curRow = (uint16_t)((curRow + step) % len);
    selectState = 1;
    selectColumn = false;
    selecting = false;
    touchCursor();
}

void PatternModule::moveCursorByStepParallel()
{
    if (!isMultiSelectionOnOneLine())
    {
        moveCursorByStep();
        return;
    }
    int step = shownStep();
    uint16_t len = patternLength();
    if (step <= 0 || len == 0)
    {
        return;
    }
    curRow = (uint16_t)((curRow + step) % len);
    selStartRow = selEndRow = curRow;
    selectState = 2;
    selectColumn = false;
    selecting = false;
    touchCursor();
}

//==================================================================================================
// jog in edit mode (changeSelectedStepValue)
void PatternModule::changeValue(int16_t value)
{
    if (isMultiSelection())
    {
        changeRange(value);
    }
    else
    {
        changeSingle(value);
    }
    titleDirty = ledsDirty = true;
}

void PatternModule::changeSingle(int16_t value)
{
    StcModel& m = hostModel();
    const Cell* c = cursorCell();
    if (!c)
    {
        return;
    }
    uint8_t g = gesture(((uint32_t)curTrack << 20) ^ ((uint32_t)curRow << 4) ^ column ^ (micVol ? 8u : 0u));
    CellWrite w = cursorWrite(0);

    switch (column)
    {
        case kNote:
        {
            int v = value == 10 ? 12 : (value == -10 ? -12 : value);
            if (ui->isShiftPressed())
            {
                v *= 12; // Shift = octave
            }
            NoteValue n = jogNote(c->note, c->has(CellBits::NOTE), v);
            if (n == Note::NONE)
            {
                w.clearMask = CellBits::NOTE | CellBits::EXTRA;
            }
            else
            {
                w.setMask = CellBits::NOTE;
                w.note = n;
                if (!c->has(CellBits::NOTE) && n <= Note::MAX && !c->has(CellBits::INSTR))
                {
                    // a new note gets the current instrument (stock lastUsedInstrument)
                    w.setMask |= CellBits::INSTR;
                    w.instr = m.project.currentInstrument;
                }
            }
            break;
        }
        case kInstr:
        {
            uint16_t count = m.instrumentCount();
            if (count == 0)
            {
                return;
            }
            w.setMask = CellBits::INSTR;
            w.instr = c->has(CellBits::INSTR) ? (uint16_t)clampi((int)c->instr + value, 0, count - 1)
                                              : (uint16_t)clampi(m.project.currentInstrument, 0, count - 1);
            break;
        }
        case kFx1:
        case kFx2:
        {
            uint8_t fc = (uint8_t)(column - kFx1);
            if (micVol)
            {
                if (fc == 0)
                {
                    w.setMask = CellBits::MICRO;
                    w.micro = (uint8_t)(c->has(CellBits::MICRO) ? clampi(c->micro + value, 0, kMaxMicro)
                                                                : clampi(value > 0 ? value : 0, 0, kMaxMicro));
                }
                else
                {
                    w.setMask = CellBits::VEL;
                    w.vel = (uint8_t)(c->has(CellBits::VEL) ? clampi(c->vel + value, 1, kMaxVelocity)
                                                            : clampi(kDefaultVelocity + value, 1, kMaxVelocity));
                }
                break;
            }
            uint8_t type = fxTypeAtCursor(fc);
            int16_t val = fc == 0 ? c->fx1Value : c->fx2Value;
            bool typeKey = ui->isButtonPressed(interfaceButtonColumnFx1) || ui->isButtonPressed(interfaceButtonColumnFx2);
            if (type == 0 || !m.fxByType(type))
            {
                // an empty FX: the last-used FX with its default
                type = lastFxType;
                const FxInfo* f = m.fxByType(type);
                if (!f)
                {
                    return;
                }
                val = f->def;
            }
            else if (typeKey)
            {
                int idx = clampi(m.fxIndexByType(type) + (value > 0 ? 1 : -1), 0, m.fxCount() - 1);
                uint8_t nt = m.fxAt((uint8_t)idx)->type;
                if (nt != type)
                {
                    type = nt;
                    val = m.fxByType(type)->def;
                }
            }
            else
            {
                val = clampFxValue(m.fxByType(type), val + value);
            }
            lastFxType = type;
            w.setMask = fc == 0 ? CellBits::FX1 : CellBits::FX2;
            if (fc == 0)
            {
                w.fx1Type = type;
                w.fx1Value = val;
            }
            else
            {
                w.fx2Type = type;
                w.fx2Value = val;
            }
            break;
        }
        default: return;
    }
    m.writeSteps(&w, 1, g);
}

void PatternModule::changeRange(int16_t value)
{
    StcModel& m = hostModel();
    Rect r = selectionRect();
    uint8_t g = gesture(0x80000000u ^ ((uint32_t)r.t0 << 24) ^ ((uint32_t)r.r0 << 12) ^ r.r1 ^ ((uint32_t)r.t1 << 8) ^
                        ((uint32_t)column << 28) ^ (micVol ? 0x40000000u : 0u));
    switch (column)
    {
        case kNote:
        {
            int v = value == 10 ? 12 : (value == -10 ? -12 : value);
            if (ui->isShiftPressed())
            {
                v *= 12;
            }
            sendRange(RangeOp::TRANSPOSE, r, CellBits::NOTE, (int16_t)v, 0, g);
            break;
        }
        case kInstr: sendRange(RangeOp::INSTRUMENT_DELTA, r, CellBits::INSTR, value, 0, g); break;
        case kFx1:
        case kFx2:
        {
            uint8_t fc = (uint8_t)(column - kFx1);
            if (micVol)
            {
                sendRange(fc == 0 ? RangeOp::MICRO_DELTA : RangeOp::VELOCITY_DELTA, r, columnBits(column), value, 0,
                          g);
                break;
            }
            bool typeKey = ui->isButtonPressed(interfaceButtonColumnFx1) || ui->isButtonPressed(interfaceButtonColumnFx2);
            if (typeKey)
            {
                uint8_t type = fxTypeAtCursor(fc);
                if (type == 0 || m.fxIndexByType(type) < 0)
                {
                    type = lastFxType;
                }
                int idx = m.fxIndexByType(type);
                if (idx < 0)
                {
                    return;
                }
                idx = clampi(idx + (value > 0 ? 1 : -1), 0, m.fxCount() - 1);
                lastFxType = m.fxAt((uint8_t)idx)->type;
                sendRange(RangeOp::FX_TYPE_SET, r, columnBits(column), lastFxType, fc, g);
            }
            else
            {
                sendRange(RangeOp::FX_VALUE_DELTA, r, columnBits(column), value, fc, g);
            }
            break;
        }
        default: break;
    }
}

//==================================================================================================
// pads
void PatternModule::releasePadNote(uint8_t pad)
{
    if (pad >= 48 || padNote[pad] == 0xFF)
    {
        return;
    }
    hostModel().out.sendNote(0, pad, padNote[pad], 0, 0xFFFF, padInstr[pad]);
    padNote[pad] = 0xFF;
    padInstr[pad] = 0xFFFF;
}

void PatternModule::auditionPad(uint8_t pad, uint8_t state)
{
    StcModel& m = hostModel();
    if (state == buttonRelease)
    {
        releasePadNote(pad);
        return;
    }
    releasePadNote(pad);
    if (column == kInstr)
    {
        // the pad chooses the instrument and plays the cursor step's note with it
        if (pad < m.instrumentCount())
        {
            m.out.sendInstrumentOp(InstrumentOp::SELECT, pad, 0);
        }
        const Cell* c = cursorCell();
        uint8_t n = (c && c->has(CellBits::NOTE) && c->note <= Note::MAX) ? c->note : kDefaultNote;
        m.out.sendNote(1, pad, n, 100, 0xFFFF, pad);
        padNote[pad] = n;
        padInstr[pad] = pad;
        titleDirty = true;
        return;
    }
    uint8_t n = m.padMap.valid ? m.padMap.notes[pad] : 0xFF;
    m.out.sendNote(1, pad, n, 100, 0xFFFF, 0xFFFF);
    padNote[pad] = n;
    padInstr[pad] = 0xFFFF;
}

void PatternModule::editPad(uint8_t pad, uint8_t state)
{
    StcModel& m = hostModel();
    uint8_t padNoteValue = m.padMap.valid ? m.padMap.notes[pad] : 0xFF;

    if (state == buttonRelease)
    {
        releasePadNote(pad);
        uint64_t bit = 1ull << pad;
        if (stepChordHeld & bit)
        {
            // chord entry on one step: the cursor advances once, when the last pad of the chord is released
            stepChordHeld &= ~bit;
            if (stepChordHeld == 0)
            {
                moveCursorByStep();
                gridDirty = true;
            }
            ledsDirty = titleDirty = true;
            return;
        }
        if (column == kNote && chordActive)
        {
            if (padsHeld)
            {
                padsHeld--;
            }
            if (padsHeld == 0)
            {
                chordActive = false;
                chordIndex = 0;
                moveCursorByStepParallel();
            }
        }
        ledsDirty = titleDirty = true;
        return;
    }

    switch (column)
    {
        case kNote:
        {
            if (padNoteValue > Note::MAX)
            {
                return;
            }
            releasePadNote(pad);
            m.out.sendNote(1, pad, padNoteValue, 100, 0xFFFF, 0xFFFF);
            padNote[pad] = padNoteValue;
            padInstr[pad] = 0xFFFF;
            if (isMultiSelectionOnOneLine())
            {
                // chord entry: each pad goes to the next track of the one-row selection
                Rect r = selectionRect();
                uint16_t t = (uint16_t)(r.t0 + chordIndex);
                if (t <= r.t1)
                {
                    const Cell* c = m.cell(t, r.r0);
                    if (c)
                    {
                        CellWrite w = StcModel::cellWriteFrom(t, r.r0, *c, CellBits::NOTE | CellBits::INSTR, 0);
                        w.note = padNoteValue;
                        w.instr = m.project.currentInstrument;
                        m.writeSteps(&w, 1, m.out.newGesture());
                    }
                }
                chordIndex++;
                padsHeld++;
                chordActive = true;
                ledsDirty = true;
                return;
            }
            if (stepChordHeld != 0 && !isMultiSelection())
            {
                // chord entry (0.1.1, PROTOCOL.md "Chord entry from pads"): a pad pressed while the chord's pads
                // are held adds its note to the same step: STEP_WRITE setMask EXTRA, the chord's gesture
                uint64_t bit = 1ull << pad;
                if (!(stepChordHeld & bit) && m.cell(stepChordTrack, stepChordRow))
                {
                    stepChordHeld |= bit;
                    CellWrite x = StcModel::cellWriteFrom(stepChordTrack, stepChordRow,
                                                          *m.cell(stepChordTrack, stepChordRow), CellBits::EXTRA, 0);
                    x.note = padNoteValue;
                    m.writeSteps(&x, 1, stepChordGesture);
                }
                ledsDirty = titleDirty = gridDirty = true;
                return;
            }
            CellWrite w = cursorWrite(CellBits::NOTE | CellBits::INSTR);
            w.note = padNoteValue;
            w.instr = m.project.currentInstrument;
            if (isMultiSelection())
            {
                writeSelection(w);
            }
            else if (cursorCell())
            {
                stepChordGesture = m.out.newGesture();
                m.writeSteps(&w, 1, stepChordGesture);
                // the first pad of a possible chord: the cursor stays until all its pads are released
                stepChordHeld = 1ull << pad;
                stepChordTrack = w.track;
                stepChordRow = w.row;
                ledsDirty = titleDirty = gridDirty = true;
                return;
            }
            break;
        }
        case kInstr:
        {
            if (pad >= m.instrumentCount())
            {
                return;
            }
            if (isMultiSelection())
            {
                sendRange(RangeOp::SET_INSTRUMENT, selectionRect(), CellBits::INSTR, pad, 0, 0);
            }
            else if (cursorCell())
            {
                CellWrite w = cursorWrite(CellBits::INSTR);
                w.instr = pad;
                m.writeSteps(&w, 1, m.out.newGesture());
            }
            break;
        }
        case kFx1:
        case kFx2:
        {
            uint8_t fc = (uint8_t)(column - kFx1);
            CellWrite w = cursorWrite(0);
            if (micVol)
            {
                if (fc == 0)
                {
                    w.setMask = CellBits::MICRO;
                    w.micro = (uint8_t)rangeForPad(pad, 0, kMaxMicro);
                }
                else
                {
                    w.setMask = CellBits::VEL;
                    w.vel = (uint8_t)rangeForPad(pad, 1, kMaxVelocity);
                }
                if (isMultiSelection())
                {
                    writeSelection(w);
                }
                else if (cursorCell())
                {
                    m.writeSteps(&w, 1, m.out.newGesture());
                }
                break;
            }
            bool typeKey = ui->isButtonPressed(interfaceButtonColumnFx1) || ui->isButtonPressed(interfaceButtonColumnFx2);
            uint8_t type;
            int16_t val;
            if (typeKey)
            {
                // the column key held: the pad picks the FX type (table order)
                const FxInfo* f = m.fxAt(pad);
                if (!f || pad >= m.fxCount())
                {
                    return;
                }
                dontShowPopups = true;
                type = f->type;
                uint8_t old = fxTypeAtCursor(fc);
                const Cell* c = cursorCell();
                val = (old == type && c) ? (fc == 0 ? c->fx1Value : c->fx2Value) : f->def;
                lastFxType = type;
                if (isMultiSelection())
                {
                    sendRange(RangeOp::FX_TYPE_SET, selectionRect(), columnBits(column), type, fc, 0);
                    break;
                }
            }
            else
            {
                type = fxTypeAtCursor(fc);
                if (type == 0 || !m.fxByType(type))
                {
                    type = lastFxType;
                }
                const FxInfo* f = m.fxByType(type);
                if (!f)
                {
                    return;
                }
                val = fxValueForPad(f, pad);
                if (isMultiSelection())
                {
                    sendRange(RangeOp::SET_FX_VALUE, selectionRect(), columnBits(column), val, fc, 0);
                    break;
                }
            }
            if (!cursorCell())
            {
                return;
            }
            w.setMask = fc == 0 ? CellBits::FX1 : CellBits::FX2;
            if (fc == 0)
            {
                w.fx1Type = type;
                w.fx1Value = val;
            }
            else
            {
                w.fx2Type = type;
                w.fx2Value = val;
            }
            m.writeSteps(&w, 1, m.out.newGesture());
            break;
        }
        default: return;
    }

    if (!isMultiSelection())
    {
        moveCursorByStep();
    }
    ledsDirty = titleDirty = gridDirty = true;
}

//==================================================================================================
// step popups (showNotePopup / showInstrumentPopup / showFx1Popup, cancelPopups)
void PatternModule::openPopup(uint8_t col)
{
    StcModel& m = hostModel();
    if (fillOpen)
    {
        return;
    }
    switch (col)
    {
        case kNote:
        {
            if (toggledMicVolOnPress)
            {
                micVol = !micVol;
                toggledMicVolOnPress = false;
                gridDirty = true;
            }
            const Cell* c = cursorCell();
            int8_t pad = (c && c->has(CellBits::NOTE)) ? StepPopup::padForNote(c->note) : -1;
            hideMainScreen();
            popup.showNote(pad);
            break;
        }
        case kInstr:
            patternGrid.popupMode |= 2;
            titleBar->hide(); // the popup draws its own title row (song timer and right label hidden, as stock)
            popup.setScreenTitle(titleText);
            popup.showInstrument(m.project.currentInstrument);
            break;
        case kFx1:
        case kFx2:
        {
            if (micVol)
            {
                return;
            }
            uint8_t type = fxTypeAtCursor((uint8_t)(col - kFx1));
            if (type == 0 || m.fxIndexByType(type) < 0)
            {
                type = lastFxType;
            }
            patternGrid.popupMode |= 2;
            titleBar->hide();
            popup.setScreenTitle(titleText);
            popup.showFx(type);
            break;
        }
        default: return;
    }
    popupColumn = col;
    gridDirty = ledsDirty = true;
    if (col != kNote)
    {
        // the grid in popup mode in the same frame as the list (as closePopup does): a frame with the popup over
        // the full grid can exceed the 8 KB display list on a busy pattern (test_cross.py)
        buildGrid();
        refreshGrid();
    }
    display.synchronizeRefresh();
}

void PatternModule::closePopup(bool commit)
{
    StcModel& m = hostModel();
    if (!popup.visible())
    {
        return;
    }
    StepPopup::Kind kind = popup.kind();
    bool write = commit && editMode && !fillOpen && !isMultiSelection() && cursorCell() != nullptr;

    switch (kind)
    {
        case StepPopup::kNote:
        {
            uint8_t n = popup.note();
            if (write && n <= Note::MAX)
            {
                CellWrite w = cursorWrite(CellBits::NOTE | CellBits::INSTR);
                w.note = n;
                w.instr = m.project.currentInstrument;
                m.writeSteps(&w, 1, m.out.newGesture());
            }
            break;
        }
        case StepPopup::kInstrument:
        {
            uint16_t i = popup.instrument();
            if (commit && i < m.instrumentCount())
            {
                if (write)
                {
                    CellWrite w = cursorWrite(CellBits::INSTR);
                    w.instr = i;
                    m.writeSteps(&w, 1, m.out.newGesture());
                }
                m.out.sendInstrumentOp(InstrumentOp::SELECT, i, 0); // the app's current instrument follows
            }
            break;
        }
        case StepPopup::kFx:
        {
            uint8_t type = popup.fxType();
            if (commit && type)
            {
                lastFxType = type;
                if (write)
                {
                    uint8_t fc = (uint8_t)(popupColumn == kFx2 ? 1 : 0);
                    const Cell* c = cursorCell();
                    const FxInfo* f = m.fxByType(type);
                    int16_t val = f ? f->def : 0;
                    if (fxTypeAtCursor(fc) == type)
                    {
                        val = fc == 0 ? c->fx1Value : c->fx2Value;
                    }
                    CellWrite w = cursorWrite(fc == 0 ? CellBits::FX1 : CellBits::FX2);
                    if (fc == 0)
                    {
                        w.fx1Type = type;
                        w.fx1Value = val;
                    }
                    else
                    {
                        w.fx2Type = type;
                        w.fx2Value = val;
                    }
                    m.writeSteps(&w, 1, m.out.newGesture());
                }
            }
            break;
        }
        default: break;
    }

    for (uint8_t pad = 0; pad < 48; pad++)
    {
        releasePadNote(pad);
    }
    popup.hide();
    patternGrid.popupMode &= (uint8_t) ~(2 | 4);
    if (kind == StepPopup::kNote)
    {
        showDefaultScreen();
    }
    else
    {
        titleBar->show(true);
        refreshTitle(true);
    }
    padsBacklight.clearGlobalPads(1, 1, 1);
    gridDirty = ledsDirty = titleDirty = true;
    buildGrid();
    refreshGrid();
    display.synchronizeRefresh();
}

//==================================================================================================
// keys
void PatternModule::onInsert()
{
    if (fillOpen || popup.visible())
    {
        return;
    }
    if (ui->isShiftPressed())
    {
        // Home
        if (isMultiSelection())
        {
            selectColumn = false;
            selectState = 1;
            selecting = false;
        }
        curRow = 0;
        touchCursor();
        return;
    }
    if (!editMode)
    {
        return;
    }
    Rect r = selectionRect();
    uint16_t len = patternLength();
    r.r1 = len ? (uint16_t)(len - 1) : r.r0;
    sendRange(RangeOp::INSERT_ROWS, r, kAllBits, 1, 0, 0);
}

void PatternModule::onDelete()
{
    if (fillOpen || popup.visible() || !editMode)
    {
        return;
    }
    StcModel& m = hostModel();
    if (ui->isShiftPressed())
    {
        // Backspace: pull the rows below up by one into the row above the selection
        Rect r = selectionRect();
        if (r.r0 < 1)
        {
            return;
        }
        Rect d = r;
        d.r0 = (uint16_t)(r.r0 - 1);
        uint16_t len = patternLength();
        d.r1 = len ? (uint16_t)(len - 1) : d.r0;
        sendRange(RangeOp::DELETE_ROWS, d, kAllBits, 1, 0, 0);
        if (isMultiSelection())
        {
            if (selStartRow > 0 && selEndRow > 0)
            {
                selStartRow--;
                selEndRow--;
                if (curRow > 0)
                {
                    curRow--;
                }
            }
        }
        else if (curRow > 0)
        {
            curRow--;
        }
        touchCursor();
        return;
    }

    bool held = false;
    uint8_t bits = heldElementBits(&held);
    if (held)
    {
        if (bits == CellBits::NOTE)
        {
            bits = kAllBits; // stock ELEMENTS_NOTES: a sample note goes with its instrument and FX
        }
        else if (bits == CellBits::INSTR)
        {
            bits = CellBits::NOTE | CellBits::INSTR;
        }
    }
    else
    {
        switch (column)
        {
            case kNote: bits = kAllBits; break;
            case kInstr: bits = CellBits::NOTE | CellBits::INSTR; break;
            default: bits = columnBits(column); break;
        }
    }
    if (isMultiSelection())
    {
        sendRange(RangeOp::CLEAR, selectionRect(), bits, 0, 0, 0);
    }
    else if (cursorCell())
    {
        CellWrite w = cursorWrite(0, (uint8_t)(bits | ((bits & CellBits::NOTE) ? CellBits::EXTRA : 0)));
        m.writeSteps(&w, 1, m.out.newGesture());
    }
    moveCursorByStep();
    ledsDirty = gridDirty = true;
}

void PatternModule::onCopy()
{
    if (fillOpen || popup.visible() || !editMode)
    {
        return;
    }
    Rect r = selectionRect();
    if (ui->isShiftPressed())
    {
        // Paste at the cursor / selection start, restricted by a held column key; then on by the copied height
        bool held = false;
        uint8_t bits = heldElementBits(&held);
        sendRange(RangeOp::PASTE, r, bits, 0, 0, 0);
        moveCursorByStep(copyHeight - 1);
    }
    else
    {
        sendRange(RangeOp::COPY, r, kAllBits, 0, 0, 0);
        copyHeight = (uint16_t)(r.r1 - r.r0 + 1);
    }
}

void PatternModule::onPlay()
{
    StcModel& m = hostModel();
    bool rec = ui->isButtonPressed(interfaceButtonRec);
    if (!playing())
    {
        if (rec)
        {
            if (fillOpen)
            {
                return;
            }
            m.out.sendTransportOp(TransportOp::LIVE_RECORD, 0); // 0 = start at once (PROTOCOL.md section 9)
            editMode = false;
            liveTake = true; // EDIT_MODE_SET is ignored while it runs (0.1.2)
            liveTakeSeen = false;
            liveTakeMs = hostNowMs();
            showPageLabels();
            cursorDirty = true;
        }
        else if (ui->isShiftPressed())
        {
            if (isMultiSelection())
            {
                Rect r = selectionRect();
                m.out.sendTransportOp(TransportOp::PLAY_SELECTION, r.r0, r.r1);
            }
            else
            {
                m.out.sendTransportOp(TransportOp::PLAY_PATTERN, 0); // Shift + Play: from the start (0.1.1)
            }
        }
        else
        {
            m.out.sendTransportOp(TransportOp::PLAY_PATTERN, curRow); // Play: from the cursor row (0.1.1)
        }
        stopPending = false;
        stopGuard = false;
    }
    else if (rec)
    {
        if (fillOpen)
        {
            return;
        }
        m.out.sendTransportOp(TransportOp::PUNCH_IN, 0);
        editMode = false;
        liveTake = true;
        liveTakeSeen = false;
        liveTakeMs = hostNowMs();
        showPageLabels();
        cursorDirty = true;
    }
    else
    {
        stopHere();
    }
    selectColumn = false;
    focusOnPattern();
    gridDirty = true;
}

//==================================================================================================
// pattern parameters
int PatternModule::patternIndex() const
{
    const StcModel& m = hostModel();
    return m.patternIndexById(m.project.activePattern);
}

uint16_t PatternModule::shownLength() const
{
    const StcModel& m = hostModel();
    if (pendingLength >= 0)
    {
        return (uint16_t)pendingLength;
    }
    if (m.window.valid && m.window.patternId == m.project.activePattern)
    {
        return m.window.length;
    }
    const PatternInfo* p = m.patternById(m.project.activePattern);
    return p ? p->length : m.window.length;
}

uint8_t PatternModule::shownStep() const
{
    return pendingStep >= 0 ? (uint8_t)pendingStep : hostModel().project.editStep;
}

void PatternModule::changePattern(int16_t delta)
{
    if (delta == 0)
    {
        return;
    }
    StcModel& m = hostModel();
    m.out.sendPatternOp(PatternOp::SELECT_DELTA, m.project.activePattern, delta);
    ledsDirty = true;
}

void PatternModule::neighbourPattern(int8_t dir)
{
    StcModel& m = hostModel();
    if (!playing())
    {
        changePattern(dir);
        return;
    }
    // while playing: queue the neighbour of the pattern queued so far (sequencialSwitch_changeNextPattern)
    int base = m.transport.queuedPattern != 0xFFFF ? m.patternIndexById(m.transport.queuedPattern) : patternIndex();
    if (base < 0)
    {
        base = patternIndex();
    }
    int idx = clampi(base + dir, 0, (int)m.patternCount() - 1);
    const PatternInfo* p = m.patternAt((uint16_t)idx);
    if (p)
    {
        m.out.sendPatternOp(PatternOp::QUEUE, p->id, 0);
    }
}

void PatternModule::setLength(int16_t length)
{
    StcModel& m = hostModel();
    length = (int16_t)clampi(length, 1, kMaxPatternLength);
    if (length == (int16_t)shownLength())
    {
        return;
    }
    pendingLength = length;
    pendingMs = hostNowMs();
    uint16_t pid = m.window.valid ? m.window.patternId : m.project.activePattern;
    m.out.sendPatternOp(PatternOp::SET_LENGTH, pid, length);
    if (curRow >= (uint16_t)length)
    {
        curRow = (uint16_t)(length - 1);
        touchCursor();
    }
    labelsDirty = ledsDirty = true;
}

void PatternModule::changeLength(int16_t delta)
{
    setLength((int16_t)(shownLength() + delta));
}

void PatternModule::setStep(int16_t step)
{
    StcModel& m = hostModel();
    step = (int16_t)clampi(step, 0, kMaxEditStep);
    if (step == (int16_t)shownStep())
    {
        return;
    }
    pendingStep = step;
    pendingMs = hostNowMs();
    m.out.sendPatternOp(PatternOp::SET_EDIT_STEP, m.project.activePattern, step);
    labelsDirty = ledsDirty = true;
}

void PatternModule::changeStep(int16_t delta)
{
    setStep((int16_t)(shownStep() + delta));
}

void PatternModule::placePad(uint8_t pad)
{
    StcModel& m = hostModel();
    switch (selectedPlace)
    {
        case 0:
        {
            const PatternInfo* p = m.patternAt(pad);
            if (p)
            {
                m.out.sendPatternOp(PatternOp::SELECT, p->id, 0);
            }
            break;
        }
        case 1: setLength((int16_t)rangeForPad(pad, 4, kMaxPatternLength)); break;
        case 2: setStep(pad); break;
        default: break;
    }
    ledsDirty = true;
}

//==================================================================================================
// soft-button actions (pages 1..3 without the held places)
void PatternModule::undoRedo(bool undo)
{
    hostModel().out.sendCommand(undo ? "undo" : "redo");
}

void PatternModule::pageAction(uint8_t button)
{
    StcModel& m = hostModel();
    uint16_t pid = m.window.valid ? m.window.patternId : m.project.activePattern;
    Rect r = selectionRect();

    if (page == 0)
    {
        switch (button)
        {
            case 3:
                if (editMode)
                {
                    openFill();
                }
                break;
            case 4:
                focusOnPattern();
                m.out.sendTransportOp(TransportOp::PREVIEW_SELECTION, r.r0, r.r1);
                break;
            default: break;
        }
        return;
    }

    if (page == 1)
    {
        if (!editMode)
        {
            return; // stock: page 2 acts in edit mode only
        }
        switch (button)
        {
            case 0: sendRange(RangeOp::RENDER, r, kAllBits, 0, 0, 0); break;
            case 1:
            {
                bool held = false;
                uint8_t bits = heldElementBits(&held);
                sendRange(RangeOp::INVERT_, r, bits, 0, 0, 0);
                break;
            }
            case 2: m.out.sendPatternOp(PatternOp::DOUBLE, pid, 0); break;
            case 3: m.out.sendPatternOp(PatternOp::EXPAND, pid, 0); break;
            case 4: m.out.sendPatternOp(PatternOp::SHRINK, pid, 0); break;
            case 5: m.out.sendPatternOp(PatternOp::COPY_PATTERN, pid, 0); break;
            case 6: m.out.sendPatternOp(PatternOp::PASTE_PATTERN, pid, 0); break;
            default: break;
        }
        return;
    }

    switch (button)
    {
        case 0: m.out.sendPatternOp(PatternOp::RENAME, pid, 0, ""); break; // the host opens TEXT_INPUT
        case 1: m.out.sendTrackOp(TrackOp::RENAME, curTrack, 0, ""); break;
        case 2: m.out.sendTrackOp(TrackOp::ADD, curTrack, 0); break;
        case 3: m.out.sendPatternOp(PatternOp::CREATE, pid, 0); break;
        case 4:
            if (editMode)
            {
                sendRange(RangeOp::INTERPOLATE, r, columnBits(column), 0, 0, 0);
            }
            break;
        case 5:
            if (editMode)
            {
                sendRange(RangeOp::HUMANIZE, r, columnBits(column), 0, 0, 0);
            }
            break;
        default: break;
    }
}

} // namespace stc
