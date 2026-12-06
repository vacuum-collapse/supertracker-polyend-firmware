// Plain data types of the controller model (all trivially copyable, no constructors).
// Field names follow protocol.json. Strings are NUL-terminated char arrays.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model/StcModelConfig.h"

namespace stc {

// ---- dirty bits: one per resource, see StcModel::takeDirty() ----
namespace Dirty {
constexpr uint32_t PROJECT = 1u << 0;
constexpr uint32_t TRACKS = 1u << 1;
constexpr uint32_t INSTRUMENTS = 1u << 2;
constexpr uint32_t PATTERNS = 1u << 3;
constexpr uint32_t FX = 1u << 4;
constexpr uint32_t SONG = 1u << 5;
constexpr uint32_t PADMAP = 1u << 6;
constexpr uint32_t TRANSPORT = 1u << 7;
constexpr uint32_t METERS = 1u << 8;
constexpr uint32_t PATTERN_WINDOW = 1u << 9;  // BEGIN (new id/rev/length/tracks/name) or END (complete)
constexpr uint32_t PATTERN_ROWS = 1u << 10;   // cells changed; range: takeDirtyRows()
constexpr uint32_t PAGE = 1u << 11;           // a PAGE arrived (header: layout, flags, dots, focus)
constexpr uint32_t SLOTS = 1u << 12;          // slot contents; which: takeDirtySlots()
constexpr uint32_t OPTIONS = 1u << 13;        // SLOT_OPTIONS
constexpr uint32_t LISTS = 1u << 14;          // list info or items; which: takeDirtyLists()
constexpr uint32_t WAVE = 1u << 15;
constexpr uint32_t MARKERS = 1u << 16;
constexpr uint32_t PAGE_TEXT = 1u << 17;
constexpr uint32_t TITLE = 1u << 18;          // page title / right title (PAGE or TITLE)
constexpr uint32_t TOAST = 1u << 19;
constexpr uint32_t DIALOG = 1u << 20;
constexpr uint32_t TEXT_INPUT = 1u << 21;
constexpr uint32_t CURSOR_SET = 1u << 22;
constexpr uint32_t SCREEN_SET = 1u << 23;
constexpr uint32_t SESSION = 1u << 24;        // session started or ended
constexpr uint32_t SLOT_METERS = 1u << 25;    // SLOT_METERS (or a PAGE, which clears the mapping)
constexpr uint32_t SCALES = 1u << 26;         // SCALES (the host's scale names)
constexpr uint32_t EDIT_MODE_SET = 1u << 27;  // EDIT_MODE_SET (protocol 1.2); the request: editModeSet.pending
constexpr uint32_t OVERVIEW = 1u << 28;       // PATTERN_NOTES (protocol 1.6): overview rows arrived
constexpr uint32_t ALL = (1u << 29) - 1;
}  // namespace Dirty

// ---- global state ----
struct ProjectState {
    bool valid;  // a PROJECT arrived in this session
    uint16_t flags;  // ProjectFlags
    uint32_t bpm100;
    uint8_t swing100, linesPerBeat, tsNum, tsDen;
    uint16_t trackCount, instrumentCount, patternCount;
    uint16_t activePattern;  // pattern id
    uint16_t currentInstrument;
    uint8_t octave, editStep;
    char name[kProjectNameLen + 1];
};

// SCALES (PROTOCOL.md section 9): the host's scale list, index 0 = "no scale". Not part of the synced burst.
struct ScaleList {
    uint8_t total;  // entries the host has (may exceed kMaxScaleNames: the rest is not kept)
    char names[kMaxScaleNames][kScaleNameLen + 1];
};

struct TransportState {
    bool valid;
    uint8_t flags;  // TransportFlags
    uint16_t patternId, row, songSlot;
    uint16_t queuedPattern;  // 0xFFFF = none
    uint32_t bpm100, seconds10;
};

struct MeterState {
    uint8_t masterL, masterR;  // 0..255 linear peak
    uint16_t trackStart;       // absolute track of peaks[0]
    uint8_t count;             // valid entries in peaks
    uint8_t peaks[kMaxMeterTracks];
};

struct TrackInfo {
    uint8_t flags;  // TrackFlags
    uint8_t noteColumns;
    uint16_t instrument;
    char name[kTrackNameLen + 1];
};

struct InstrumentInfo {
    uint8_t kind;  // InstrumentKind
    uint8_t flags;
    char name[kInstrumentNameLen + 1];
};

struct PatternInfo {
    uint16_t id;
    uint16_t length;
    uint32_t usedMask;  // bit n: track n has a step
    uint8_t flags;      // PatternFlags
    char name[kPatternNameLen + 1];
};

struct FxInfo {
    uint8_t type;    // wire type 1..255
    uint8_t letter;  // display letter (ASCII)
    uint8_t format;  // FxFormat
    int16_t min, max, def;
    char name[kFxNameLen + 1];
};

struct SongState {
    uint16_t total;      // entries on the host (only the first kMaxSongSlots are kept)
    uint16_t loopStart;  // 0xFFFF = none
    uint16_t loopEnd;
    uint16_t selected;   // the host's selected slot
    uint16_t slots[kMaxSongSlots];  // pattern ids
};

struct PadMapState {
    bool valid;
    uint8_t mode;  // PadMode
    uint8_t rev;
    uint8_t notes[kPads];  // 0xFF = no note
    uint8_t leds[kPads];   // 0..31
};

// ---- pattern window ----
// One step of the window. `bits` = CellBits of the fields present (NOTE, INSTR, FX1, FX2, VEL, MICRO, EXTRA).
// Absent fields hold: note = Note::NONE, the others 0.
struct Cell {
    uint8_t note;  // 0..127, Note::OFF, Note::CUT
    uint8_t fx1Type, fx2Type;
    uint8_t vel, micro;
    uint8_t bits;
    uint16_t instr;
    int16_t fx1Value, fx2Value;

    bool has(uint8_t bit) const { return (bits & bit) != 0; }
    bool empty() const { return bits == 0; }
};

// The wire struct CellWrite (STEP_WRITE). setMask: fields written from this struct; clearMask: fields cleared.
struct CellWrite {
    uint16_t track;  // absolute track index
    uint16_t row;
    uint8_t setMask, clearMask;  // CellBits
    uint8_t note;
    uint16_t instr;
    uint8_t fx1Type;
    int16_t fx1Value;
    uint8_t fx2Type;
    int16_t fx2Value;
    uint8_t vel, micro;
};

struct PatternWindow {
    bool valid;     // a PATTERN_BEGIN arrived in this session
    bool complete;  // PATTERN_END for this rev arrived
    uint16_t patternId, rev, length, trackStart;
    uint8_t trackCount;  // <= kWindowTracks
    char name[kPatternNameLen + 1];
    Cell cells[kWindowTracks][kWindowRows];  // [track - trackStart][row]
};

// The Pattern screen's overview (protocol 1.6, PATTERN_NOTES): an OverviewNote byte per track and row for up to
// kOverviewTracks tracks of the whole pattern, for the tracks the last VIEW_OVERVIEW asked for: the note 0..127,
// 128 + note for a step with more note columns (EXTRA), OTHER (content but no note), CUT, OFF, NONE. Reset when a
// PATTERN_NOTES of another pattern, length or track range arrives; rows not received yet are unknown (rowKnown).
struct OverviewNotes {
    bool valid;  // a PATTERN_NOTES for the requested tracks arrived (patternId .. trackCount describe it)
    uint16_t patternId, length, trackStart;
    uint8_t trackCount;
    uint8_t rowKnown[kWindowRows / 8];           // bit per row
    uint8_t data[kWindowRows][kOverviewTracks];  // [row][track - trackStart]
};

// ---- page ----
struct SlotState {
    uint8_t kind;   // SlotKind
    uint8_t flags;  // SlotFlags
    uint8_t span;
    uint16_t norm;  // 0..65535
    char top[kSlotTextLen + 1];
    char bottom[kSlotTextLen + 1];
    uint8_t optFirst, optCount;  // options in PageState::options (OPTIONS slots)
    uint8_t optSelected;
};

struct ListItemState {
    uint8_t flags;  // ItemFlags
    char text[kListItemTextLen + 1];
    char right[kListItemRightLen + 1];
};

struct ListState {
    bool valid;  // a LIST_INFO arrived for this page
    uint8_t slotStart, slotSpan, flags;  // ListFlags
    uint32_t total, selected;
    char title[kListTitleLen + 1];
    uint32_t winStart;  // index of items[0]
    uint64_t loaded;    // bit i: items[i] holds item winStart + i
    uint32_t localMoveMs;  // time of the last local selection move (listSelectLocal)
    bool localMoved;
    bool requested;        // a LIST_WINDOW for reqStart/reqCount is outstanding (re-asked after 500 ms)
    uint8_t reqCount;
    uint32_t reqStart, reqMs;
    ListItemState items[kListWindowItems];
};

struct WaveState {
    bool valid;           // every point of the current view arrived
    bool hasView;         // some WAVE_DATA for this page arrived (start/end/points are set)
    bool requested;       // a WAVE_REQ is outstanding (re-asked after 500 ms)
    uint32_t reqMs;
    uint32_t start, end;  // view, 0..16777216 of the sample
    uint16_t points;      // points in the view (<= kWavePoints are kept)
    uint16_t received;    // distinct points received
    int8_t minv[kWavePoints];
    int8_t maxv[kWavePoints];
    uint8_t got[(kWavePoints + 7) / 8];
};

struct MarkerState {
    uint8_t kind;  // MarkerKind
    uint32_t pos;  // 0..16777216
};

struct PageState {
    bool valid;      // a PAGE for the current screen arrived (otherwise show an empty frame)
    uint8_t screen;  // Screen of this page
    uint16_t pageId;
    uint8_t layout;  // Layout
    uint8_t flags;   // PageFlags
    uint8_t pageIndex, pageCount;
    uint8_t focus;   // device-owned focused slot (0xFF = none, or a list is focused: focusList)
    uint8_t focusList;  // focused OVER_SLOTS list (0xFF = none); page.focus is 0xFF then
    bool focusTouched;  // the user moved the focus on this pageId (LIST_INFO ACTIVE no longer takes it)
    char title[kTitleLen + 1];
    char rightTitle[kTitleLen + 1];
    SlotState slots[kSlots];
    uint8_t optionCount;
    bool optionsTruncated;
    char options[kMaxOptions][kOptionLen + 1];
    ListState lists[kMaxLists];
    WaveState wave;
    uint8_t markerCount;
    MarkerState markers[kMaxMarkers];
    char text[kPageTextLen + 1];
    char text2[kPageTextLen + 1];
    bool metersValid;                // a SLOT_METERS arrived after the last PAGE
    uint16_t meterSources[kSlots];   // per slot: track index into METERS, or a MeterSource value
};

// ---- overlays ----
// Each request has `pending`: set when the host asks; the UI handles it and clears it.
struct ToastState {
    bool active;
    bool pending;
    uint8_t kind;  // ToastKind
    uint8_t percent;
    uint32_t expiresMs;  // 0 = until replaced
    char text[kToastLen + 1];
};

struct ButtonState {
    uint8_t slot;
    char label[kButtonLabelLen + 1];
};

struct DialogState {
    bool active;   // shown until answered or DIALOG_CLOSE
    bool pending;  // a new DIALOG or a DIALOG_CLOSE arrived
    uint16_t id;
    uint8_t kind;  // DialogKind
    char title[kDialogTitleLen + 1];
    char text[kDialogTextLen + 1];
    uint8_t buttonCount;
    ButtonState buttons[kMaxDialogButtons];
};

struct TextInputState {
    bool active;
    bool pending;
    uint16_t id;
    uint8_t maxLen;  // clamped to kTextInputLen
    char title[kTextInputTitleLen + 1];
    char initial[kTextInputLen + 1];
    uint8_t buttonCount;
    ButtonState buttons[kMaxDialogButtons];
};

struct CursorSetRequest {
    bool pending;
    uint16_t patternId, track, row;
    uint8_t column;  // Column
};

struct ScreenSetRequest {
    bool pending;
    uint8_t screen;  // Screen
};

// EDIT_MODE_SET (protocol 1.2): the host asks for the Pattern screen's edit mode (the Rec state). The Pattern
// screen takes it when it is shown, or when it is shown next (the request stays pending across screens).
struct EditModeSetRequest {
    bool pending;
    uint8_t on;  // 0 / 1
};

}  // namespace stc
