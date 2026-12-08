// StcModel: life cycle, change tracking, global state and overlays.
// Pattern window: StcModelPattern.cpp. Pages: StcModelPage.cpp.
//
// Decoding rule used everywhere: fixed fields are read into locals and committed only when the Reader is still
// ok; array entries are committed one by one as they decode. A read past the end sets the Reader's error flag,
// which the link reports as ERROR BAD_PAYLOAD. Nothing is ever written outside the fixed arrays.
#include "model/StcModel.h"
#include "model/StcFileReceiver.h"
#include "model/StcCardFiles.h"
#include "model/StcProjectReader.h"

#include <string.h>

namespace stc {

// ---------------------------------------------------------------- life cycle

void StcModel::init(StcLink* link) {
    link_ = link;
    files_ = nullptr;  // init() must be enough (the object may be unconstructed): setFileReceiver() after init()
    tp_ = nullptr;
    card_ = nullptr;
    now_ = 0;
    screen_ = static_cast<uint8_t>(Screen::STANDBY);
    out.init(link);
    memset(&counters, 0, sizeof counters);
    clear();
}

void StcModel::clear() {
    memset(&project, 0, sizeof project);
    memset(&transport, 0, sizeof transport);
    transport.queuedPattern = 0xFFFF;
    memset(&meters, 0, sizeof meters);
    memset(tracks, 0, sizeof tracks);
    memset(instruments, 0, sizeof instruments);
    memset(patterns, 0, sizeof patterns);
    memset(fx, 0, sizeof fx);
    memset(&song, 0, sizeof song);
    song.loopStart = song.loopEnd = 0xFFFF;
    memset(&padMap, 0, sizeof padMap);
    memset(padMap.notes, 0xFF, sizeof padMap.notes);
    window.valid = false;
    window.complete = false;
    window.patternId = window.rev = window.length = window.trackStart = 0;
    window.trackCount = 0;
    window.name[0] = 0;
    clearWindowCells();
    memset(&overview, 0, sizeof overview);
    overviewPatternId_ = 0xFFFF;
    overviewTrackStart_ = 0;
    overviewTrackCount_ = 0;
    resetPage(screen_);
    memset(&toast, 0, sizeof toast);
    memset(&dialog, 0, sizeof dialog);
    memset(&textInput, 0, sizeof textInput);
    memset(&cursorSet, 0, sizeof cursorSet);
    memset(&screenSet, 0, sizeof screenSet);
    memset(&editModeSet, 0, sizeof editModeSet);
    tracksTotal_ = instrumentsTotal_ = patternsTotal_ = 0;
    fxTotal_ = 0;
    memset(&scales, 0, sizeof scales);
    memset(fxIndex_, 0, sizeof fxIndex_);
    for (uint16_t i = 0; i < kScreenCount; ++i) lastPageId_[i] = 0xFFFF;
    lastPageKnown_ = 0;
    requestedPatternId_ = 0xFFFF;
    requestedTrackStart_ = 0;
    requestedTrackCount_ = 0;
    synced_ = false;
    syncSeen_ = 0;
    dirty_ = Dirty::ALL;
    dirtyRow0_ = 0;
    dirtyRow1_ = kWindowRows - 1;
    dirtySlots_ = 0xFF;
    dirtyLists_ = 0x0F;
}

void StcModel::tick(uint32_t nowMs) {
    now_ = nowMs;
    out.tick(nowMs);
    if (toast.active && toast.expiresMs != 0 && static_cast<int32_t>(nowMs - toast.expiresMs) >= 0) {
        toast.active = false;
        dirty_ |= Dirty::TOAST;
    }
}

void StcModel::onFileBegin(Reader& r) {
    uint8_t kind = r.u8();
    uint32_t size = r.u32();
    uint32_t crc = r.u32();
    char name[64];  // longer than the 31 a name may have: an over-long name is refused, not cut to a valid one
    r.str(name, sizeof name);
    if (!r.ok()) return;  // malformed: nothing started (the host times out on READY)
    if (files_) files_->begin(kind, size, crc, name);
}

void StcModel::onFileData(Reader& r) {
    uint32_t offset = r.u32();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    if (files_) files_->data(offset, d, n);
}

void StcModel::handleSessionStart() {
    if (files_) files_->sessionLost();
    if (tp_) tp_->tpSessionLost();
    if (card_) card_->cardSessionLost();
    clear();
    out.reset();
    dirty_ |= Dirty::SESSION;
}

void StcModel::handleSessionEnd(SessionEndReason) {
    if (files_) files_->sessionLost();
    if (tp_) tp_->tpSessionLost();
    if (card_) card_->cardSessionLost();
    synced_ = false;
    syncSeen_ = 0;
    out.reset();
    dirty_ |= Dirty::SESSION;
}

void StcModel::handleMessage(Msg id, Reader& r) {
    if (link_) now_ = link_->nowMs();
    ++counters.messages;
    switch (id) {
    case Msg::PROJECT: onProject(r); break;
    case Msg::TRACKS: onTracks(r); break;
    case Msg::INSTRUMENTS: onInstruments(r); break;
    case Msg::PATTERNS: onPatterns(r); break;
    case Msg::FX_TABLE: onFxTable(r); break;
    case Msg::SCALES: onScales(r); break;
    case Msg::PAD_MAP: onPadMap(r); break;
    case Msg::TRANSPORT: onTransport(r); break;
    case Msg::METERS: onMeters(r); break;
    case Msg::SONG: onSong(r); break;
    case Msg::CURSOR_SET: onCursorSet(r); break;
    case Msg::TOAST: onToast(r); break;
    case Msg::DIALOG: onDialog(r); break;
    case Msg::DIALOG_CLOSE: onDialogClose(r); break;
    case Msg::TEXT_INPUT: onTextInput(r); break;
    case Msg::SCREEN_SET: onScreenSet(r); break;
    case Msg::EDIT_MODE_SET: onEditModeSet(r); break;
    case Msg::PATTERN_BEGIN: onPatternBegin(r); break;
    case Msg::PATTERN_CELLS: onPatternCells(r); break;
    case Msg::PATTERN_END: onPatternEnd(r); break;
    case Msg::PATTERN_HITS:  // protocol 1.5's overview codes; a 1.6 host sends PATTERN_NOTES to this firmware: read, not kept
        r.skip(msgFixedSize(static_cast<uint8_t>(Msg::PATTERN_HITS)));
        break;
    case Msg::PATTERN_NOTES: onPatternNotes(r); break;
    case Msg::PAGE: onPage(r); break;
    case Msg::SLOT_UPDATE: onSlotUpdate(r); break;
    case Msg::SLOT_OPTIONS: onSlotOptions(r); break;
    case Msg::LIST_INFO: onListInfo(r); break;
    case Msg::LIST_ITEMS: onListItems(r); break;
    case Msg::WAVE_DATA: onWaveData(r); break;
    case Msg::WAVE_MARKERS: onWaveMarkers(r); break;
    case Msg::PAGE_TEXT: onPageText(r); break;
    case Msg::TITLE: onTitle(r); break;
    case Msg::SLOT_METERS: onSlotMeters(r); break;
    case Msg::FILE_BEGIN: onFileBegin(r); break;
    case Msg::FILE_DATA: onFileData(r); break;
    case Msg::FILE_END: {
        uint8_t action = r.u8();
        if (r.ok() && files_) files_->end(action);
        break;
    }
    case Msg::FILE_ABORT:
        if (files_) files_->abort();
        break;
    case Msg::TP_LIST_REQ: {
        uint16_t start = r.u16();
        if (r.ok() && tp_) tp_->tpListReq(start);
        break;
    }
    case Msg::TP_OPEN: {
        char name[64];  // longer than a project name may be: an over-long name is not found, not cut to another
        r.str(name, sizeof name);
        if (r.ok() && tp_) tp_->tpOpen(name);
        break;
    }
    case Msg::TP_READ: {
        uint16_t req = r.u16();
        uint8_t kind = r.u8();
        uint16_t index = r.u16();
        uint32_t offset = r.u32();
        if (r.ok() && tp_) tp_->tpRead(req, kind, index, offset);
        break;
    }
    case Msg::TP_CLOSE:
        if (tp_) tp_->tpClose();
        break;
    case Msg::CARD_DIR_REQ: {
        uint16_t req = r.u16();
        uint16_t start = r.u16();
        char path[256];  // longer than a path may be: an over-long path is answered NOT_FOUND, not cut
        r.str(path, sizeof path);
        if (r.ok() && card_) card_->cardDirReq(req, start, path);
        break;
    }
    case Msg::CARD_READ: {
        uint16_t req = r.u16();
        uint32_t offset = r.u32();
        char path[256];
        r.str(path, sizeof path);
        if (r.ok() && card_) card_->cardRead(req, offset, path);
        break;
    }
    default: break;  // session messages are handled by the link; d2h ids never get here
    }
    if (r.error()) {
        ++counters.malformed;
        return;
    }
    // synced(): every message of the initial burst (PROTOCOL.md section 3) arrived at least once, in any order.
    // TRANSPORT (and METERS) may come at any time, also before FX_TABLE (section 9), so TRANSPORT alone does not
    // end the burst; nor does the burst's own TRANSPORT have to come last (the host skips a byte-identical one).
    uint8_t bit = 0;
    switch (id) {
    case Msg::FX_TABLE: bit = 1u << 0; break;
    case Msg::PROJECT: bit = 1u << 1; break;
    case Msg::TRACKS: bit = 1u << 2; break;
    case Msg::INSTRUMENTS: bit = 1u << 3; break;
    case Msg::PATTERNS: bit = 1u << 4; break;
    case Msg::SONG: bit = 1u << 5; break;
    case Msg::PAD_MAP: bit = 1u << 6; break;
    case Msg::TRANSPORT: bit = 1u << 7; break;
    default: break;
    }
    if (bit) {
        syncSeen_ |= bit;
        if (syncSeen_ == 0xFF && !synced_) {
            synced_ = true;
            dirty_ |= Dirty::SESSION;
        }
    }
}

// ---------------------------------------------------------------- change tracking

uint32_t StcModel::takeDirty(uint32_t mask) {
    uint32_t d = dirty_ & mask;
    dirty_ &= ~mask;
    if (d & Dirty::PATTERN_ROWS) {
        dirtyRow0_ = 0xFFFF;
        dirtyRow1_ = 0;
    }
    if (d & Dirty::SLOTS) dirtySlots_ = 0;
    if (d & Dirty::LISTS) dirtyLists_ = 0;
    return d;
}

bool StcModel::takeDirtyRows(uint16_t& first, uint16_t& last) {
    if (!(dirty_ & Dirty::PATTERN_ROWS)) return false;
    first = dirtyRow0_;
    last = dirtyRow1_;
    dirty_ &= ~Dirty::PATTERN_ROWS;
    dirtyRow0_ = 0xFFFF;
    dirtyRow1_ = 0;
    return first <= last;
}

uint8_t StcModel::takeDirtySlots() {
    uint8_t m = dirtySlots_;
    dirtySlots_ = 0;
    dirty_ &= ~Dirty::SLOTS;
    return m;
}

uint8_t StcModel::takeDirtyLists() {
    uint8_t m = dirtyLists_;
    dirtyLists_ = 0;
    dirty_ &= ~Dirty::LISTS;
    return m;
}

void StcModel::markRowsDirty(uint16_t first, uint16_t last) {
    if (first > last) return;
    if (last >= kWindowRows) last = kWindowRows - 1;
    if (first >= kWindowRows) return;
    if (!(dirty_ & Dirty::PATTERN_ROWS)) {
        dirtyRow0_ = first;
        dirtyRow1_ = last;
    } else {
        if (first < dirtyRow0_) dirtyRow0_ = first;
        if (last > dirtyRow1_) dirtyRow1_ = last;
    }
    dirty_ |= Dirty::PATTERN_ROWS;
}

// ---------------------------------------------------------------- lookups

int StcModel::patternIndexById(uint16_t id) const {
    uint16_t n = patternCount();
    for (uint16_t i = 0; i < n; ++i)
        if (patterns[i].id == id) return i;
    return -1;
}

const PatternInfo* StcModel::patternById(uint16_t id) const {
    int i = patternIndexById(id);
    return i < 0 ? nullptr : &patterns[i];
}

int StcModel::fxIndexByType(uint8_t type) const {
    if (type == 0) return -1;
    int i = static_cast<int>(fxIndex_[type]) - 1;
    if (i < 0 || i >= fxCount() || fx[i].type != type) return -1;
    return i;
}

const FxInfo* StcModel::fxByType(uint8_t type) const {
    int i = fxIndexByType(type);
    return i < 0 ? nullptr : &fx[i];
}

uint8_t StcModel::meterPeak(uint16_t absTrack) const {
    if (absTrack < meters.trackStart) return 0;
    uint32_t i = static_cast<uint32_t>(absTrack - meters.trackStart);
    return i < meters.count ? meters.peaks[i] : 0;
}

bool StcModel::toastVisible(uint32_t nowMs) const {
    if (!toast.active) return false;
    if (toast.expiresMs == 0) return true;
    return static_cast<int32_t>(nowMs - toast.expiresMs) < 0;
}

// ---------------------------------------------------------------- global state

void StcModel::onProject(Reader& r) {
    ProjectState p;
    p.flags = r.u16();
    p.bpm100 = r.u32();
    p.swing100 = r.u8();
    p.linesPerBeat = r.u8();
    p.tsNum = r.u8();
    p.tsDen = r.u8();
    p.trackCount = r.u16();
    p.instrumentCount = r.u16();
    p.patternCount = r.u16();
    p.activePattern = r.u16();
    p.currentInstrument = r.u16();
    p.octave = r.u8();
    p.editStep = r.u8();
    r.str(p.name, sizeof p.name);
    if (!r.ok()) return;
    p.valid = true;
    project = p;
    dirty_ |= Dirty::PROJECT;
}

void StcModel::onTracks(Reader& r) {
    uint16_t start = r.u16();
    uint16_t total = r.u16();
    uint8_t n = r.count();
    if (!r.ok()) return;
    tracksTotal_ = total;
    for (uint8_t i = 0; i < n; ++i) {
        TrackInfo t;
        t.flags = r.u8();
        t.instrument = r.u16();
        t.noteColumns = r.u8();
        r.str(t.name, sizeof t.name);
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx < kMaxTracks) tracks[idx] = t;
    }
    dirty_ |= Dirty::TRACKS;
}

void StcModel::onInstruments(Reader& r) {
    uint16_t start = r.u16();
    uint16_t total = r.u16();
    uint8_t n = r.count();
    if (!r.ok()) return;
    instrumentsTotal_ = total;
    for (uint8_t i = 0; i < n; ++i) {
        InstrumentInfo e;
        e.kind = r.u8();
        e.flags = r.u8();
        r.str(e.name, sizeof e.name);
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx < kMaxInstruments) instruments[idx] = e;
    }
    dirty_ |= Dirty::INSTRUMENTS;
}

void StcModel::onPatterns(Reader& r) {
    uint16_t start = r.u16();
    uint16_t total = r.u16();
    uint8_t n = r.count();
    if (!r.ok()) return;
    patternsTotal_ = total;
    for (uint8_t i = 0; i < n; ++i) {
        PatternInfo e;
        e.id = r.u16();
        e.length = r.u16();
        e.flags = r.u8();
        e.usedMask = r.u32();
        r.str(e.name, sizeof e.name);
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx < kMaxPatterns) patterns[idx] = e;
    }
    dirty_ |= Dirty::PATTERNS;
}

void StcModel::onFxTable(Reader& r) {
    uint8_t start = r.u8();
    uint8_t total = r.u8();
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (start == 0) memset(fxIndex_, 0, sizeof fxIndex_);
    fxTotal_ = total;
    for (uint8_t i = 0; i < n; ++i) {
        FxInfo e;
        e.type = r.u8();
        e.letter = r.u8();
        e.format = r.u8();
        e.min = r.i16();
        e.max = r.i16();
        e.def = r.i16();
        r.str(e.name, sizeof e.name);
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx >= kMaxFx) continue;
        uint8_t old = fx[idx].type;
        if (old && fxIndex_[old] == idx + 1) fxIndex_[old] = 0;
        fx[idx] = e;
        if (e.type) fxIndex_[e.type] = static_cast<uint8_t>(idx + 1);
    }
    dirty_ |= Dirty::FX;
}

// SCALES: chunks like FX_TABLE (start, total, names); entries beyond kMaxScaleNames are read and dropped
void StcModel::onScales(Reader& r) {
    uint8_t start = r.u8();
    uint8_t total = r.u8();
    uint8_t n = r.count();
    if (!r.ok()) return;
    if (start == 0) memset(scales.names, 0, sizeof scales.names);  // a new list: later chunks fill the rest
    scales.total = total;
    for (uint8_t i = 0; i < n; ++i) {
        char name[kScaleNameLen + 1];
        r.str(name, sizeof name);
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx >= kMaxScaleNames || idx >= total) continue;
        memcpy(scales.names[idx], name, sizeof name);
    }
    dirty_ |= Dirty::SCALES;
}

void StcModel::onPadMap(Reader& r) {
    uint8_t mode = r.u8();
    uint8_t rev = r.u8();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    padMap.valid = true;
    padMap.mode = mode;
    padMap.rev = rev;
    for (uint16_t i = 0; i < kPads; ++i) {
        padMap.notes[i] = i < n ? d[i] : 0xFF;
        padMap.leds[i] = static_cast<size_t>(kPads + i) < n ? d[kPads + i] : 0;
    }
    dirty_ |= Dirty::PADMAP;
}

void StcModel::onTransport(Reader& r) {
    TransportState t;
    t.flags = r.u8();
    t.patternId = r.u16();
    t.row = r.u16();
    t.songSlot = r.u16();
    t.queuedPattern = r.u16();
    t.bpm100 = r.u32();
    t.seconds10 = r.u32();
    if (!r.ok()) return;
    t.valid = true;
    transport = t;
    dirty_ |= Dirty::TRANSPORT;
}

void StcModel::onMeters(Reader& r) {
    uint8_t l = r.u8();
    uint8_t rr = r.u8();
    uint16_t start = r.u16();
    const uint8_t* d = nullptr;
    size_t n = r.bytes(d);
    if (!r.ok()) return;
    meters.masterL = l;
    meters.masterR = rr;
    meters.trackStart = start;
    meters.count = static_cast<uint8_t>(n < kMaxMeterTracks ? n : kMaxMeterTracks);
    if (meters.count) memcpy(meters.peaks, d, meters.count);
    dirty_ |= Dirty::METERS;
}

void StcModel::onSong(Reader& r) {
    uint16_t start = r.u16();
    uint16_t total = r.u16();
    uint16_t loopStart = r.u16();
    uint16_t loopEnd = r.u16();
    uint16_t selected = r.u16();
    uint8_t n = r.count();
    if (!r.ok()) return;
    song.total = total;
    song.loopStart = loopStart;
    song.loopEnd = loopEnd;
    song.selected = selected;
    for (uint8_t i = 0; i < n; ++i) {
        uint16_t v = r.u16();
        if (!r.ok()) break;
        uint32_t idx = static_cast<uint32_t>(start) + i;
        if (idx < kMaxSongSlots) song.slots[idx] = v;
    }
    dirty_ |= Dirty::SONG;
}

// ---------------------------------------------------------------- overlays and requests

void StcModel::onCursorSet(Reader& r) {
    CursorSetRequest c;
    c.patternId = r.u16();
    c.track = r.u16();
    c.row = r.u16();
    c.column = r.u8();
    if (!r.ok()) return;
    // the host's answer to NEXT_AT_END (the cursor onto the lane it added) is not a stale cursor: no guard for it
    bool invited = out.takeCursorSetInvite(c.track);
    if (!invited && out.hasLocalCursorMove() &&
        static_cast<uint32_t>(now_ - out.lastLocalCursorMs()) < kLocalMoveGuardMs) {
        ++counters.cursorSetDropped;
        return;
    }
    c.pending = true;
    cursorSet = c;
    dirty_ |= Dirty::CURSOR_SET;
}

void StcModel::onToast(Reader& r) {
    uint8_t kind = r.u8();
    uint16_t duration = r.u16();
    uint8_t percent = r.u8();
    char text[kToastLen + 1];
    r.strMultiline(text, sizeof text);
    if (!r.ok()) return;
    if (kind == static_cast<uint8_t>(ToastKind::HIDE)) {
        toast.active = false;
    } else {
        toast.active = true;
        toast.kind = kind;
        toast.percent = percent > 100 ? 100 : percent;
        memcpy(toast.text, text, sizeof text);
        if (duration == 0) {
            toast.expiresMs = 0;
        } else {
            toast.expiresMs = now_ + duration;
            if (toast.expiresMs == 0) toast.expiresMs = 1;
        }
    }
    toast.pending = true;
    dirty_ |= Dirty::TOAST;
}

static bool readButtons(Reader& r, ButtonState* buttons, uint8_t& count) {
    uint8_t n = r.count();
    count = 0;
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t slot = r.u8();
        char label[kButtonLabelLen + 1];
        r.str(label, sizeof label);
        if (!r.ok()) return false;
        if (count < kMaxDialogButtons) {
            buttons[count].slot = slot;
            memcpy(buttons[count].label, label, sizeof label);
            ++count;
        }
    }
    return r.ok();
}

void StcModel::onDialog(Reader& r) {
    DialogState d;
    d.id = r.u16();
    d.kind = r.u8();
    r.str(d.title, sizeof d.title);
    r.strMultiline(d.text, sizeof d.text);
    if (!r.ok() || !readButtons(r, d.buttons, d.buttonCount)) return;
    d.active = true;
    d.pending = true;
    dialog = d;
    dirty_ |= Dirty::DIALOG;
}

void StcModel::onDialogClose(Reader& r) {
    uint16_t id = r.u16();
    if (!r.ok()) return;
    if (dialog.active && dialog.id == id) {
        dialog.active = false;
        dialog.pending = true;
        dirty_ |= Dirty::DIALOG;
    }
}

void StcModel::onTextInput(Reader& r) {
    TextInputState t;
    t.id = r.u16();
    t.maxLen = r.u8();
    r.str(t.title, sizeof t.title);
    r.str(t.initial, sizeof t.initial);
    if (!r.ok() || !readButtons(r, t.buttons, t.buttonCount)) return;
    if (t.maxLen == 0 || t.maxLen > kTextInputLen) t.maxLen = static_cast<uint8_t>(kTextInputLen);
    t.initial[t.maxLen] = 0;
    t.active = true;
    t.pending = true;
    textInput = t;
    dirty_ |= Dirty::TEXT_INPUT;
}

void StcModel::onScreenSet(Reader& r) {
    uint8_t s = r.u8();
    if (!r.ok()) return;
    if (s >= kScreenCount) return;  // unknown screen of a newer host: ignored
    screenSet.screen = s;
    screenSet.pending = true;
    dirty_ |= Dirty::SCREEN_SET;
}

void StcModel::onEditModeSet(Reader& r) {
    uint8_t on = r.u8();
    if (!r.ok()) return;
    editModeSet.on = on ? 1 : 0;  // the latest request wins
    editModeSet.pending = true;
    dirty_ |= Dirty::EDIT_MODE_SET;
}

}  // namespace stc
