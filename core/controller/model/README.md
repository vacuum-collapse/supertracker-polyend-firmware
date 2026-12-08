# core/controller: link and model

Portable C++ (no hardware, no heap, no exceptions, no RTTI) between the USB serial port and the screens.
Protocol: `docs/polyend/PROTOCOL.md` and `protocol.json` in the SuperTracker repository; the constants are
generated into `link/StcProtocolGen.h` (`controller/tools/gen_protocol.py`, never edit by hand).

| Header | What |
|---|---|
| `link/StcProtocolGen.h` | `Msg` ids, enums (`Screen`, `Key`, `RangeOp`, ...), flag constants (`CellBits::NOTE`, `Mods::SHIFT`, ...), limits, every message layout as a comment |
| `link/StcLink.h` | the session: framing, HELLO / PING / BYE, timeout, errors, TX ring |
| `link/StcCodec.h` | `Reader` / `Writer` for the wire types |
| `model/StcModel.h` | the caches the screens read, dirty bits, pattern window, page, overlays, local edits |
| `model/StcOut.h` | one `send*` function per device-to-host message, coalescing senders |
| `model/StcFormat.h` | cell text like the stock firmware (notes, instruments, FX) |
| `model/StcEdit.h` | stock editing rules on wire values: note jog, pad <-> value ranges, length / step lists, window start |
| `model/StcModelConfig.h` | every capacity and timing constant |

Enumerators whose names are macros elsewhere in the firmware tree have a trailing underscore:
`FxFormat::HEX_`, `Caps::DISPLAY_`, `RangeOp::INVERT_`, `ErrorCode::OVERFLOW_`.

## App glue

```cpp
#include "model/StcModel.h"

static stc::StcLink link;                      // plain data: no constructor needed
static stc::StcModel model;                    // ~89 KB; may live in DMAMEM / non-zeroed RAM
static stc::StcModelBridge bridge(&model);     // constexpr constructor: no startup code

static int  usbRead(void*, uint8_t* b, int n)        { /* Serial.read up to n bytes, never block */ }
static int  usbWrite(void*, const uint8_t* b, int n) { /* Serial.write, return bytes accepted   */ }
static int  usbWriteAvailable(void*)                 { /* Serial.availableForWrite()             */ }

void appInit() {
    stc::StcTransport t{usbRead, usbWrite, usbWriteAvailable, nullptr};
    stc::DeviceInfo info{stc::Caps::PADS | stc::Caps::LEDS | stc::Caps::JOG | stc::Caps::DISPLAY_ | stc::Caps::SD,
                         serialNumber, "1.0.0", BUILD_ID};
    link.begin(t, info);
    model.init(&link);
    link.setHandler(&bridge);
}

void appLoop() {
    uint32_t now = millis();
    link.poll(now);      // reads, decodes, answers HELLO/PING, fills the model, drains TX
    model.tick(now);     // coalesced CURSOR / LIST_SELECT, toast expiry
    if (model.takeDirty(stc::Dirty::SESSION)) {
        if (!model.sessionActive()) showStandby(link.versionMismatch());
    }
    if (model.synced() && onStandby()) {        // initial burst (FX_TABLE ... TRANSPORT) arrived
        model.enterScreen(stc::Screen::PATTERN, 0);
        model.viewPattern(0xFFFF, 0, 16);       // follow the active pattern
    }
    currentScreen->update();                    // reads the model, calls model.out.send*()
    link.flush();                               // optional: push what the screens queued right away
}
// Before handing over to the boot loader: link.bye(stc::ByeReason::FIRMWARE_UPDATE); then poll/flush a few times.
```

## 1. Reading the pattern window and reacting to dirty rows

```cpp
void PatternScreen::update() {
    using namespace stc;
    if (model.takeDirty(Dirty::PATTERN_WINDOW)) {
        // new pattern / rev / length / tracks: redraw everything (title: model.window.name)
        redrawAll();
    }
    uint16_t r0, r1;
    if (model.takeDirtyRows(r0, r1)) {
        for (uint16_t row = r0; row <= r1 && row < model.window.length; ++row)
            if (rowVisible(row)) redrawRow(row);
    }
}

void PatternScreen::drawCell(uint16_t track, uint16_t row) {
    const stc::Cell* c = model.cell(track, row);   // nullptr outside the window
    if (!c) return;
    char note[5], instr[3], fx1[5], fx2[5];
    stc::formatNote(c->note, c->has(stc::CellBits::NOTE), note);            // "C#4" (MIDI 61), "OFF", "---"
    stc::formatInstrument(c->instr, c->has(stc::CellBits::INSTR), instr);   // "01".."99", "--"
    model.formatFxCell(c->has(stc::CellBits::FX1) ? c->fx1Type : 0, c->fx1Value, fx1);   // "V100", "----"
    model.formatFxCell(c->has(stc::CellBits::FX2) ? c->fx2Type : 0, c->fx2Value, fx2);
    bool chord = c->has(stc::CellBits::EXTRA);     // draw a '+' after the note
    // ... draw with the stock tracker control
}
```

Scrolling to other tracks: `model.viewPattern(0xFFFF, newTrackStart, 16)`; the host answers with a new
`PATTERN_BEGIN` (the cache is cleared then, `Dirty::PATTERN_WINDOW` set) and the cells.

**Overview (protocol 1.6, firmware 0.1.7).** An `OverviewNote` byte per step of up to 32 tracks of the whole pattern
(the note 0..127, 128 + note for a step with more note columns, OTHER 252, CUT 253, OFF 254, NONE 255), apart from the
16-track window (`model.overview`, 8.2 KB):

```cpp
if (model.overviewSupported())                       // the host spoke 1.6 or later in HELLO
    model.viewOverview(0xFFFF, firstTrack, 32);      // VIEW_OVERVIEW; the host answers with PATTERN_NOTES
if (model.takeDirty(stc::Dirty::OVERVIEW)) redraw(); // rows arrived
int n = model.overviewNoteAt(track, row);            // 0..255, or stc::kOverviewUnknown
model.viewOverview(0xFFFF, 0, 0);                    // closed: the host stops sending
```

`overviewNoteAt()` takes the window's cell (`StcModel::overviewNoteOf`) where the complete window holds that step of
the same pattern, so local edits show before the host's answer; elsewhere the received bytes. A `PATTERN_NOTES` for
another pattern, length or track range than held starts a new set; one for other tracks than asked for is dropped
(`counters.staleNotes`). `PATTERN_HITS` (protocol 1.5's 2-bit codes, sent to firmware 0.1.6) is read and ignored.

## 2. Writing a step

```cpp
// The user pressed a pad in edit mode on the Note column: note + current instrument into the cursor cell.
void PatternScreen::enterNote(uint8_t note) {
    stc::CellWrite w{};
    w.track = cursorTrack;
    w.row = cursorRow;
    w.setMask = stc::CellBits::NOTE | stc::CellBits::INSTR;
    w.note = note;
    w.instr = model.project.currentInstrument;
    model.writeSteps(&w, 1, model.out.newGesture());   // cache first (rows dirty), then STEP_WRITE
    moveCursor(model.project.editStep);
}

// Jog turns on the same cell: reuse one gesture so the host makes one undo step.
void PatternScreen::jogNote(int detents) {
    if (!jogGesture) jogGesture = model.out.newGesture();   // reset jogGesture when the cell or press changes
    const stc::Cell* c = model.cell(cursorTrack, cursorRow);
    stc::CellWrite w = stc::StcModel::cellWriteFrom(cursorTrack, cursorRow, *c, stc::CellBits::NOTE, 0);
    w.note = clampNote(c->has(stc::CellBits::NOTE) ? c->note + detents : 60);
    model.writeSteps(&w, 1, jogGesture);
}

// Delete on a selection: one RANGE_OP instead of many cells.
model.out.sendRangeOp({model.window.patternId, stc::RangeOp::CLEAR, t0, r0, t1, r1,
                       stc::CellBits::NOTE | stc::CellBits::INSTR, 0, 0, model.out.newGesture()});

// The cursor (and selection) for the app, at most 30/s, the last state always sent:
model.out.cursorChanged({model.window.patternId, cursorTrack, cursorRow, column, editMode ? 1 : 0,
                         0xFFFF, 0, 0, 0});
// The app moved the cursor (mouse): model.cursorSet.pending (ignored for 300 ms after a local move).
if (model.cursorSet.pending) { moveCursorTo(model.cursorSet.track, model.cursorSet.row); model.cursorSet.pending = false; }
```

The host answers every edit with `PATTERN_CELLS`, which overwrites the optimistic cache (a refused edit comes
back as the old cells).

## 3. Reading a page and sending a param turn

```cpp
void PageScreen::onModuleKey(stc::Screen s, bool again, bool shift) {
    model.enterScreen(s, (again ? 1 : 0) | (shift ? 2 : 0));   // drops the old page, sends SCREEN
}

void PageScreen::update() {
    using namespace stc;
    const PageState& p = model.page;
    if (!p.valid) { drawEmptyFrame(); return; }                 // until the host's PAGE arrives
    uint32_t d = model.takeDirty(Dirty::PAGE | Dirty::TITLE | Dirty::OPTIONS | Dirty::WAVE | Dirty::MARKERS);
    if (d & Dirty::PAGE) relayout(p.layout);
    if (d & Dirty::TITLE) drawTitle(p.title, p.rightTitle);
    uint8_t slots = model.takeDirtySlots();
    for (uint8_t i = 0; i < kSlots; ++i) {
        if (!(slots & (1u << i))) continue;
        const SlotState& s = p.slots[i];
        drawLabel(i, s.top, s.bottom, s.flags, i == p.focus);
        if (s.kind == uint8_t(SlotKind::BAR)) drawBar(i, s.norm, s.flags & SlotFlags::BIPOLAR);
        if (s.kind == uint8_t(SlotKind::OPTIONS))
            for (uint8_t k = 0; k < s.optCount; ++k) drawOption(i, k, model.slotOption(i, k), k == s.optSelected);
    }
    uint8_t lists = model.takeDirtyLists();
    for (uint8_t l = 0; l < kMaxLists; ++l) {
        if (!(lists & (1u << l)) || !p.lists[l].valid) continue;
        uint32_t top = firstVisibleRow(l);
        model.listEnsure(l, top, kVisibleRows);                // asks the host for missing items
        for (uint32_t i = top; i < top + kVisibleRows && i < p.lists[l].total; ++i) {
            const ListItemState* it = model.listItem(l, i);    // nullptr = not loaded yet: draw blank
            drawItem(l, i, it ? it->text : "", it ? it->right : "", i == p.lists[l].selected);
        }
    }
    if (p.flags & PageFlags::HAS_WAVE) model.requestWaveIfNeeded();
}

void PageScreen::onJog(int detents, uint8_t mods) {
    if (model.page.focus >= stc::kSlots) return;
    const stc::SlotState& s = model.page.slots[model.page.focus];
    if (s.kind == uint8_t(stc::SlotKind::LIST)) {
        stc::ListState& l = model.page.lists[listOfSlot(model.page.focus)];
        model.listSelectLocal(listOfSlot(model.page.focus), clampIndex(l.selected + detents, l.total), mods);
        return;
    }
    if (!turnGesture) turnGesture = model.out.newGesture();   // new gesture per press / focus change
    uint8_t mask = heldSlotsMask ? heldSlotsMask : uint8_t(1u << model.page.focus);
    model.out.sendParamTurn(model.page.pageId, mask, int16_t(detents), mods, turnGesture);
    // the device never changes the label or bar itself: the host answers with SLOT_UPDATE
}
```

Soft buttons: focusable slots (`model.slotFocusable(i)`) get `model.setFocus(i)`; `ACTION` and `METER_BAR`
slots send `model.out.sendSlotPress(pageId, i, KeyState::PRESS / RELEASE, mods)`. Delete on a focused
parameter: `sendParamReset`. Other keys: `sendKey(pageId, key, state, mods)`.

Note: `takeDirty(Dirty::SLOTS | Dirty::LISTS)` clears the slot / list masks too. Take the masks first
(`peekDirty()`, then `takeDirtySlots()` / `takeDirtyLists()`), as `modules/page/PageModule.cpp` does.

Page rules the model implements (PROTOCOL.md section 9):

- **PAGE resets the attachments**: every `PAGE` (also with the same `pageId`) replaces the 8 slots and clears
  every slot's options, `PAGE_TEXT` and the `SLOT_METERS` mapping (`Dirty::OPTIONS | PAGE_TEXT | SLOT_METERS`).
  Lists, wave and markers belong to the `pageId`: kept for the same id, dropped for a new one.
- **Focus**: `page.focus` (a slot) or `page.focusList` (an `OVER_SLOTS` list; `page.focus` is 0xFF then).
  `setFocus(slot)`, `setFocusList(list)`, `moveFocus(-1 / +1)` (Left / Right: `OVER_SLOTS` lists and focusable
  slots in column order, a list before the slot of its first column, no wrap) are the user's moves.
  `focusedList()` is the list the jog moves (the focused `OVER_SLOTS` list, or the list of a focused `LIST` slot:
  `listOfSlot()`). A new `pageId` takes `focusSlot` (or the first focusable slot); `ListFlags::ACTIVE` on a
  list's first `LIST_INFO` of a `pageId` takes the focus unless the user or an explicit `focusSlot` placed it; a
  page with no focusable slot focuses its first `OVER_SLOTS` list. A list that loses `OVER_SLOTS` while focused
  hands the focus back to a slot.
- **Meters**: `SLOT_METERS` (one source per slot: a track index into `METERS`, or `MeterSource`) ->
  `page.meterSources`, `page.metersValid`; `slotMeterLevel(slot)` = 0..255 (0 for NONE / unmapped).
- **Capacities** = the protocol limits: 32 options of 24 characters per slot, 128 per page; list items 40 + 14;
  slot lines 24.
- **Wave**: a partial `WAVE_DATA` answer counts as a request in progress: `requestWaveIfNeeded()` asks again only
  if the rest does not arrive within 500 ms.

## Overlays

`model.toast` (`toastVisible(now)`), `model.dialog` (answer with `out.sendDialogReply(id, slot)`, then set
`dialog.active = false`), `model.textInput` (`out.sendTextResult(id, slot, text)`), `model.screenSet`,
`model.cursorSet`, `model.editModeSet` (protocol 1.2, `on` 0/1; the Pattern screen takes it when shown): each has
`pending`, set when the host asks; clear it when handled. The matching `Dirty::` bit is set as well. The
`CURSOR_SET` guard (dropped within 300 ms of a local cursor move) counts only real local moves:
`out.cursorChanged(c, false)` reports a cursor the host set (or a redraw) without starting it, and a change of
the flags alone (edit mode) does not start it either.

## Project import

`StcProjectReader`, `StcTrackerFormat` and `StcJson` (protocol 1.7) are described in the controller README,
section "Project import". The model only passes the `TP_*` messages on: `model.setTpHandler(&reader)`
(`TpHandler` in `StcProjectReader.h`); without a handler they are ignored. The replies are `StcOut::sendTpList`,
`sendTpStatus` and `sendTpData` (the data is written at `tpDataBuffer()` first).

`StcCardFiles` (card files, controller README "Card files") is attached the same way:
`model.setCardHandler(&cardFiles)` (`CardHandler`), replies `StcOut::sendCardDir` and `sendCardData`.

## Tests

`controller/tests/native/run.sh` (or `make -C controller/tests/native`): generator and protocol-copy checks,
native tests, the same under AddressSanitizer + UBSan, a cross-compile of every file here with the firmware
compiler, and the target `sizeof`s.
