// StcModel: the device's cache of what SuperTracker sends, the device-side view state the protocol needs, and
// the outbound senders (member `out`). Plain data: no constructor, no heap; call init() once (the object may sit
// in memory that is neither zeroed nor constructed). See model/README.md for examples.
//
// App glue (once, then every main-loop pass):
//   static stc::StcLink link;  static stc::StcModel model;
//   static stc::StcModelBridge bridge(&model);           // constexpr: no static constructor code
//   link.begin(transport, deviceInfo);
//   model.init(&link);  link.setHandler(&bridge);
//   loop: link.poll(now); model.tick(now); ...screens...; link.flush();
//
// Reading: public members (project, tracks..., window, page, toast, dialog, ...) are read-only for screens,
// except the request structs' `pending` flags, which the UI clears when it has handled them. Use the accessor
// functions where they exist; they do the bounds checks.
//
// Change tracking: every received message sets Dirty bits.
//   uint32_t d = model.takeDirty(Dirty::PROJECT | Dirty::TRANSPORT);  // returns and clears those bits
//   uint16_t r0, r1; if (model.takeDirtyRows(r0, r1)) redraw rows r0..r1  (clears PATTERN_ROWS)
//   uint8_t slots = model.takeDirtySlots();  uint8_t lists = model.takeDirtyLists();
// Each bit should have one consumer (the screen showing it). takeDirty() with PATTERN_ROWS / SLOTS / LISTS
// also resets the row range / slot mask / list mask.
//
// Session: on HELLO the caches are cleared (Dirty::SESSION and everything else set). synced() becomes true once
// every message of the initial burst (FX_TABLE, PROJECT, TRACKS, INSTRUMENTS, PATTERNS, SONG, PAD_MAP, TRANSPORT)
// arrived, in any order (Dirty::SESSION is set again then): then leave Standby, enterScreen(Screen::PATTERN) and viewPattern().
//
// Pattern window (16 tracks x 256 rows of the pattern shown):
//   viewPattern(0xFFFF, trackStart, 16)       ask for the active pattern (sends VIEW_PATTERN)
//   window.valid / complete / patternId / rev / length / trackStart / trackCount / name
//   const Cell* c = cell(absTrack, row);       nullptr outside the window
//   Local optimistic edits (cache first, then send): writeSteps(writes, n, gesture), or the single-field
//   helpers setNote/setInstrument/setFx/setVelocity/setMicro/clearFields + out.sendStepWrite. All mark rows dirty.
//   The host's PATTERN_CELLS answer overwrites the cache; cells of an old rev are dropped.
//
// Overview (protocol 1.6): the note of every step for up to 32 tracks of the whole pattern (the Pattern screen's
// overview view, firmware 0.1.7):
//   if (overviewSupported()) viewOverview(0xFFFF, trackStart, 32)   sends VIEW_OVERVIEW; trackCount 0 = stop
//   int n = overviewNoteAt(absTrack, row);   an OverviewNote byte, or kOverviewUnknown (not received / outside)
//   PATTERN_NOTES answers set Dirty::OVERVIEW. overviewNoteAt() prefers the 16-track window's cell where the window
//   holds the step (it carries local edits at once), else the overview data.
//
// Pages: enterScreen(screen, flags) when a module key is pressed (sends SCREEN, drops the page of the previous
//   screen). page.valid says whether a PAGE for it arrived. Messages for another pageId are dropped.
//   Focus is the device's: setFocus(slot), page.focus. Options: slotOption(slot, i). Lists: listItem(list, i)
//   (nullptr if not loaded), listEnsure(list, first, count) moves the window and asks for missing items,
//   OVER_SLOTS lists: setFocusList / moveFocus / focusedList. SLOT_METERS: slotMeterLevel(slot). Every PAGE
//   clears options, PAGE_TEXT and the meter mapping (section 9); lists / wave stay with the same pageId.
//   listSelectLocal(list, index, mods) moves the selection and reports it (coalesced). Wave: page.wave,
//   requestWaveIfNeeded().
//
// Lookups: patternById(id), patternIndexById(id), patternAt(index), track(i), instrument(i), fxByType(type),
//   songSlot(i), meterPeak(absTrack), toastVisible(now).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcCodec.h"
#include "link/StcLink.h"
#include "link/StcProtocolGen.h"
#include "model/StcFormat.h"
#include "model/StcModelConfig.h"
#include "model/StcModelTypes.h"
#include "model/StcOut.h"

namespace stc {

struct StcModelCounters {
    uint32_t messages;       // handled messages
    uint32_t malformed;      // payloads rejected as malformed
    uint32_t staleCells;     // PATTERN_CELLS / PATTERN_END dropped for an old id or rev
    uint32_t otherPage;      // page messages dropped for another pageId / screen
    uint32_t cursorSetDropped;  // CURSOR_SET ignored because of a recent local move
    uint32_t staleNotes;     // PATTERN_NOTES dropped: no overview asked for, or for other tracks / another pattern
};

constexpr int kOverviewUnknown = -1;  // overviewNoteAt(): nothing known for that step

class StcModel {
public:
    // ---- life cycle ----
    void init(StcLink* link);  // clears everything and binds `out` to the link
    void clear();              // clears every host cache (device view state: screen and focus are kept)
    void tick(uint32_t nowMs); // drives the coalescing senders and toast expiry

    // StcMessageHandler entry points (StcModelBridge forwards here).
    void handleSessionStart();
    void handleSessionEnd(SessionEndReason reason);
    void handleMessage(Msg id, Reader& r);

    bool sessionActive() const { return link_ && link_->sessionActive(); }
    bool synced() const { return synced_; }
    uint32_t nowMs() const { return now_; }

    // ---- change tracking ----
    uint32_t takeDirty(uint32_t mask);
    uint32_t peekDirty() const { return dirty_; }
    bool takeDirtyRows(uint16_t& first, uint16_t& last);
    uint8_t takeDirtySlots();
    uint8_t takeDirtyLists();
    void markDirty(uint32_t bits) { dirty_ |= bits; }
    void markRowsDirty(uint16_t first, uint16_t last);

    // ---- global lookups ----
    uint16_t trackCount() const { return tracksTotal_ < kMaxTracks ? tracksTotal_ : kMaxTracks; }
    uint16_t tracksTotal() const { return tracksTotal_; }
    const TrackInfo* track(uint16_t i) const { return i < trackCount() ? &tracks[i] : nullptr; }
    uint16_t instrumentCount() const { return instrumentsTotal_ < kMaxInstruments ? instrumentsTotal_ : kMaxInstruments; }
    const InstrumentInfo* instrument(uint16_t i) const { return i < instrumentCount() ? &instruments[i] : nullptr; }
    uint16_t patternCount() const { return patternsTotal_ < kMaxPatterns ? patternsTotal_ : kMaxPatterns; }
    const PatternInfo* patternAt(uint16_t index) const { return index < patternCount() ? &patterns[index] : nullptr; }
    int patternIndexById(uint16_t id) const;  // -1 if unknown; the on-screen number is index + 1
    const PatternInfo* patternById(uint16_t id) const;
    uint8_t fxCount() const { return fxTotal_ < kMaxFx ? fxTotal_ : static_cast<uint8_t>(kMaxFx); }
    const FxInfo* fxAt(uint8_t index) const { return index < fxCount() ? &fx[index] : nullptr; }
    const FxInfo* fxByType(uint8_t type) const;
    // SCALES: names kept (0 until the host sent the list); a name not received yet is ""
    uint8_t scaleCount() const { return scales.total < kMaxScaleNames ? scales.total : static_cast<uint8_t>(kMaxScaleNames); }
    const char* scaleName(uint8_t i) const { return i < scaleCount() ? scales.names[i] : nullptr; }
    int fxIndexByType(uint8_t type) const;  // popup / pad order; -1 if unknown
    uint16_t songLength() const { return song.total < kMaxSongSlots ? song.total : kMaxSongSlots; }
    uint16_t songSlot(uint16_t i) const { return i < songLength() ? song.slots[i] : 0xFFFF; }
    uint8_t meterPeak(uint16_t absTrack) const;

    // FX cell / name text by the FX table (see StcFormat.h)
    void formatFxCell(uint8_t type, int16_t value, char text[5]) const { stc::formatFxCell(fxByType(type), type, value, text); }
    void formatFxLongName(uint8_t type, char* text, size_t n) const { stc::formatFxLongName(fxByType(type), text, n); }
    void formatFxValue(uint8_t type, int16_t value, char* text, size_t n) const { stc::formatFxValue(fxByType(type), value, text, n); }

    // ---- pattern window ----
    bool viewPattern(uint16_t patternId, uint16_t trackStart, uint8_t trackCount);
    bool inWindow(uint16_t absTrack, uint16_t row) const;
    const Cell* cell(uint16_t absTrack, uint16_t row) const;
    // Local optimistic edits: change the cache and mark the row dirty; false outside the window. They do not send.
    bool applyLocal(const CellWrite& w);
    bool setNote(uint16_t track, uint16_t row, uint8_t note);
    bool setInstrument(uint16_t track, uint16_t row, uint16_t instr);
    bool setFx(uint16_t track, uint16_t row, uint8_t column /*0 = FX1, 1 = FX2*/, uint8_t type, int16_t value);
    bool setVelocity(uint16_t track, uint16_t row, uint8_t vel);
    bool setMicro(uint16_t track, uint16_t row, uint8_t micro);
    bool clearFields(uint16_t track, uint16_t row, uint8_t cellBits);
    // applyLocal() for each write, then STEP_WRITE for the window's pattern. Returns false if not queued.
    bool writeSteps(const CellWrite* writes, size_t count, uint8_t gesture);
    // ---- overview (protocol 1.6; a host of 1.5 answers VIEW_OVERVIEW with PATTERN_HITS, which has no notes) ----
    bool overviewSupported() const { return link_ && link_->hostProtoMinor() >= 6; }
    // VIEW_OVERVIEW: the notes of tracks [trackStart, trackStart + trackCount) (at most kOverviewTracks) of the
    // pattern (0xFFFF = follow the active one); trackCount 0 = the overview closed. False if not queued or the host
    // speaks a protocol before 1.6 (nothing sent then).
    bool viewOverview(uint16_t patternId, uint16_t trackStart, uint8_t trackCount);
    // The OverviewNote byte of a step (0..255), or kOverviewUnknown.
    int overviewNoteAt(uint16_t absTrack, uint16_t row) const;
    // The OverviewNote byte a cell shows: the note (+ 128 with EXTRA, except notes above 123), OFF, CUT, OTHER for
    // other fields only, NONE for an empty cell.
    static uint8_t overviewNoteOf(const Cell& c);

    // A CellWrite that sets the fields of `bits` from c (track/row as given).
    static CellWrite cellWriteFrom(uint16_t track, uint16_t row, const Cell& c, uint8_t setBits, uint8_t clearBits);

    // ---- screens and pages ----
    // The user switched to a screen: drops the page cache if the screen changed, sends SCREEN.
    bool enterScreen(Screen s, uint8_t flags);
    Screen screen() const { return static_cast<Screen>(screen_); }
    uint16_t lastPageId(Screen s) const;  // 0xFFFF if none seen in this session
    bool pageShowing() const { return page.valid; }
    // Focus (PROTOCOL.md section 9): a focusable slot (page.focus) or an OVER_SLOTS list (page.focusList).
    // setFocus / setFocusList / moveFocus are the user's moves (they mark page.focusTouched).
    void setFocus(uint8_t slot);
    bool setFocusList(uint8_t list);  // an OVER_SLOTS list; false if it is not one
    // Left / Right: one step (dir -1 / +1) through the OVER_SLOTS lists and focusable slots in column order
    // (a list sits at its slotStart, before a slot of the same column). No wrap. True if the focus moved.
    bool moveFocus(int dir);
    // The list the jog moves: the focused OVER_SLOTS list, or the list of a focused LIST slot; 0xFF = none.
    uint8_t focusedList() const;
    bool listOverSlots(uint8_t list) const;  // valid and ListFlags::OVER_SLOTS
    uint8_t listOfSlot(uint8_t slot) const;  // the (non-OVER_SLOTS) list whose slotStart is this LIST slot; 0xFF
    uint8_t defaultFocus() const;  // first focusable slot, 0xFF if none
    bool slotFocusable(uint8_t slot) const;
    // Meter level 0..255 of a METER_BAR slot through SLOT_METERS (0 when unmapped / NONE).
    uint8_t slotMeterLevel(uint8_t slot) const;
    const char* slotOption(uint8_t slot, uint8_t i) const;  // nullptr if out of range
    const ListItemState* listItem(uint8_t list, uint32_t index) const;
    bool listItemLoaded(uint8_t list, uint32_t index) const { return listItem(list, index) != nullptr; }
    // Moves list `list`'s window so that [first, first+count) is inside it and requests what is missing.
    bool listEnsure(uint8_t list, uint32_t first, uint8_t count);
    // The user moved a list selection: updates the cache and reports it (coalesced, 20/s).
    void listSelectLocal(uint8_t list, uint32_t index, uint8_t mods);
    // Sends WAVE_REQ (current view) if the page has HAS_WAVE and no complete wave data. Returns true if sent.
    bool requestWaveIfNeeded();

    // ---- overlays ----
    bool toastVisible(uint32_t nowMs) const;

    // ---- data (read-only for screens) ----
    ProjectState project;
    TransportState transport;
    MeterState meters;
    TrackInfo tracks[kMaxTracks];
    InstrumentInfo instruments[kMaxInstruments];
    PatternInfo patterns[kMaxPatterns];
    FxInfo fx[kMaxFx];
    ScaleList scales;
    SongState song;
    PadMapState padMap;
    PatternWindow window;
    OverviewNotes overview;
    PageState page;
    ToastState toast;
    DialogState dialog;
    TextInputState textInput;
    CursorSetRequest cursorSet;
    ScreenSetRequest screenSet;
    EditModeSetRequest editModeSet;
    StcModelCounters counters;

    StcOut out;  // outbound messages (see StcOut.h)

    // FILE_BEGIN / FILE_DATA / FILE_END / FILE_ABORT go to this receiver (protocol 1.1); without one they are
    // ignored. A session start or end drops a transfer in progress (sessionLost()).
    void setFileReceiver(class FileReceiver* r) { files_ = r; }
    // TP_LIST_REQ / TP_OPEN / TP_READ / TP_CLOSE go to this handler (protocol 1.7, project import); without
    // one they are ignored, as a device without the PROJECT_IMPORT capability must. A session start or end
    // closes the project (tpSessionLost()).
    void setTpHandler(class TpHandler* h) { tp_ = h; }
    // CARD_DIR_REQ / CARD_READ go to this handler (protocol 1.7, card files); ignored without one.
    void setCardHandler(class CardHandler* h) { card_ = h; }

private:
    class FileReceiver* files_ = nullptr;
    class TpHandler* tp_ = nullptr;
    class CardHandler* card_ = nullptr;
    void onFileBegin(Reader& r);
    void onFileData(Reader& r);
    void onProject(Reader& r);
    void onTracks(Reader& r);
    void onInstruments(Reader& r);
    void onPatterns(Reader& r);
    void onFxTable(Reader& r);
    void onScales(Reader& r);
    void onPadMap(Reader& r);
    void onTransport(Reader& r);
    void onMeters(Reader& r);
    void onSong(Reader& r);
    void onCursorSet(Reader& r);
    void onToast(Reader& r);
    void onDialog(Reader& r);
    void onDialogClose(Reader& r);
    void onTextInput(Reader& r);
    void onScreenSet(Reader& r);
    void onEditModeSet(Reader& r);
    void onPatternBegin(Reader& r);
    void onPatternCells(Reader& r);
    void onPatternEnd(Reader& r);
    void onPatternNotes(Reader& r);
    void onPage(Reader& r);
    void onSlotUpdate(Reader& r);
    void onSlotOptions(Reader& r);
    void onListInfo(Reader& r);
    void onListItems(Reader& r);
    void onWaveData(Reader& r);
    void onWaveMarkers(Reader& r);
    void onPageText(Reader& r);
    void onTitle(Reader& r);
    void onSlotMeters(Reader& r);

    bool pageMessageFor(uint16_t pageId);
    void fixFocus();  // after a slot / list change: keep the focus on something focusable
    void resetPage(uint8_t screen);
    void resetList(ListState& l);
    void removeSlotOptions(uint8_t slot);
    Cell* cellMut(uint16_t absTrack, uint16_t row);
    void clearWindowCells();

    StcLink* link_;
    uint32_t now_;
    uint32_t dirty_;
    uint16_t dirtyRow0_, dirtyRow1_;
    uint8_t dirtySlots_, dirtyLists_;
    bool synced_;
    uint8_t syncSeen_;  // bit per message of the initial burst received (FX_TABLE .. TRANSPORT)
    uint8_t screen_;
    uint16_t tracksTotal_, instrumentsTotal_, patternsTotal_;
    uint8_t fxTotal_;
    uint8_t fxIndex_[256];  // wire type -> index into fx + 1 (0 = unknown)
    uint16_t lastPageId_[kScreenCount];
    uint16_t lastPageKnown_;  // bit per screen
    uint16_t requestedPatternId_, requestedTrackStart_;
    uint8_t requestedTrackCount_;
    uint16_t overviewPatternId_, overviewTrackStart_;  // the last VIEW_OVERVIEW
    uint8_t overviewTrackCount_;                       // 0 = none asked for
};

// Adapter from the link's virtual handler interface to the model. constexpr constructor: a global instance is
// constant-initialised (8 bytes in .data, no startup code), unlike a polymorphic model would be.
class StcModelBridge final : public StcMessageHandler {
public:
    constexpr explicit StcModelBridge(StcModel* m) : m_(m) {}
    void onSessionStart() override { m_->handleSessionStart(); }
    void onSessionEnd(SessionEndReason reason) override { m_->handleSessionEnd(reason); }
    void onMessage(Msg id, Reader& r) override { m_->handleMessage(id, r); }

private:
    StcModel* m_;
};

}  // namespace stc
