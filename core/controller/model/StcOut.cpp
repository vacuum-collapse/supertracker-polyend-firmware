#include "model/StcCardFiles.h"
#include "model/StcOut.h"

#include <string.h>

#include "link/StcCodec.h"

#ifdef STC_ASSERTS
#include <stdio.h>
#include <stdlib.h>
#endif

namespace stc {

void StcOut::init(StcLink* link) {
    link_ = link;
    now_ = 0;
    gesture_ = 0;
    scratchConflicts_ = 0;
    reset();
}

void StcOut::reset() {
    memset(&cursor_, 0, sizeof cursor_);
    memset(&invite_, 0, sizeof invite_);
    memset(lists_, 0, sizeof lists_);
    scratchHeld_ = 0;
}

uint8_t StcOut::newGesture() {
    if (++gesture_ == 0) gesture_ = 1;
    return gesture_;
}

bool StcOut::queue(Msg id, const uint8_t* p, size_t n) {
    if (scratchHeld_) {
        if (scratchHeld_ != static_cast<uint8_t>(id)) {
            // a message between tpDataBuffer() / cardDataBuffer() and its send: the slice's bytes may be gone
            ++scratchConflicts_;
#ifdef STC_ASSERTS
            fprintf(stderr, "StcOut: message %u sent while the scratch holds data for message %u\n",
                    static_cast<unsigned>(id), static_cast<unsigned>(scratchHeld_));
            abort();
#endif
        } else {
            scratchHeld_ = 0;
        }
    }
    if (!link_ || n > kMaxPayload) return false;
    if (!link_->canSend(static_cast<uint16_t>(n))) link_->flush();  // make room if the port takes bytes now
    return link_->send(id, p, static_cast<uint16_t>(n));
}

void StcOut::tick(uint32_t nowMs) {
    now_ = nowMs;
    trySendCursor();
    for (uint8_t i = 0; i < kMaxLists; ++i) trySendList(i);
}

// ---- pattern ----

bool StcOut::sendScreen(Screen screen, uint8_t flags) {
    uint8_t b[2];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(screen));
    w.u8(flags);
    return queue(Msg::SCREEN, b, w.size());
}

bool StcOut::sendViewPattern(uint16_t patternId, uint16_t trackStart, uint8_t trackCount) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u16(patternId);
    w.u16(trackStart);
    w.u8(trackCount);
    return queue(Msg::VIEW_PATTERN, b, w.size());
}

bool StcOut::sendViewOverview(uint16_t patternId, uint16_t trackStart, uint8_t trackCount) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u16(patternId);
    w.u16(trackStart);
    w.u8(trackCount);
    return queue(Msg::VIEW_OVERVIEW, b, w.size());
}

bool StcOut::sendCursor(const CursorState& c) {
    uint8_t b[16];
    Writer w(b, sizeof b);
    w.u16(c.patternId);
    w.u16(c.track);
    w.u16(c.row);
    w.u8(c.column);
    w.u8(c.flags);
    w.u16(c.selTrack0);
    w.u16(c.selRow0);
    w.u16(c.selTrack1);
    w.u16(c.selRow1);
    return w.ok() && queue(Msg::CURSOR, b, w.size());
}

bool StcOut::sendStepWrite(uint16_t patternId, uint8_t gesture, const CellWrite* cells, size_t count) {
    if (!cells && count) return false;
    bool all = true;
    size_t done = 0;
    do {
        size_t n = count - done;
        if (n > kMaxCellWritesPerMessage) n = kMaxCellWritesPerMessage;
        Writer w(scratch_, sizeof scratch_);
        w.u16(patternId);
        w.u8(gesture);
        w.u8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const CellWrite& c = cells[done + i];
            w.u16(c.track);
            w.u16(c.row);
            w.u8(c.setMask);
            w.u8(c.clearMask);
            w.u8(c.note);
            w.u16(c.instr);
            w.u8(c.fx1Type);
            w.i16(c.fx1Value);
            w.u8(c.fx2Type);
            w.i16(c.fx2Value);
            w.u8(c.vel);
            w.u8(c.micro);
        }
        if (!w.ok() || !queue(Msg::STEP_WRITE, scratch_, w.size())) all = false;
        done += n;
    } while (done < count);
    return all;
}

bool StcOut::sendRangeOp(const RangeOpArgs& a) {
    uint8_t b[18];
    Writer w(b, sizeof b);
    w.u16(a.patternId);
    w.u8(static_cast<uint8_t>(a.op));
    w.u16(a.track0);
    w.u16(a.row0);
    w.u16(a.track1);
    w.u16(a.row1);
    w.u8(a.columns);
    w.i16(a.arg1);
    w.i16(a.arg2);
    w.u8(a.gesture);
    return w.ok() && queue(Msg::RANGE_OP, b, w.size());
}

bool StcOut::sendPatternOp(PatternOp op, uint16_t patternId, int16_t arg, const char* text) {
    uint8_t b[6 + 255];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.u16(patternId);
    w.i16(arg);
    w.str(text);
    return w.ok() && queue(Msg::PATTERN_OP, b, w.size());
}

bool StcOut::sendTrackOp(TrackOp op, uint16_t track, int16_t arg, const char* text) {
    uint8_t b[6 + 255];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.u16(track);
    w.i16(arg);
    w.str(text);
    return w.ok() && queue(Msg::TRACK_OP, b, w.size());
}

bool StcOut::sendNextAtEnd(uint16_t track) {
    if (cursor_.pending && sendCursor(cursor_.state)) {
        cursor_.pending = false;
        cursor_.everSent = true;
        cursor_.lastSentMs = now_;
    }
    if (!sendTrackOp(TrackOp::NEXT_AT_END, track, 0)) return false;
    invite_.active = track < 0xFFFF;
    invite_.track = static_cast<uint16_t>(track + 1);
    invite_.sinceMs = now_;
    return true;
}

bool StcOut::takeCursorSetInvite(uint16_t track) {
    if (!invite_.active) return false;
    if (static_cast<uint32_t>(now_ - invite_.sinceMs) >= kNextAtEndInviteMs) {
        invite_.active = false;
        return false;
    }
    if (track != invite_.track) return false;
    invite_.active = false;
    return true;
}

bool StcOut::sendFill(const FillArgs& a) {
    uint8_t b[20];
    Writer w(b, sizeof b);
    w.u16(a.patternId);
    w.u16(a.track0);
    w.u16(a.row0);
    w.u16(a.track1);
    w.u16(a.row1);
    w.u8(static_cast<uint8_t>(a.column));
    w.u8(static_cast<uint8_t>(a.where));
    w.u8(a.density);
    w.u8(a.param);
    w.u8(static_cast<uint8_t>(a.type));
    w.i16(a.from);
    w.i16(a.to);
    return w.ok() && queue(Msg::FILL, b, w.size());
}

// ---- transport, notes, song, instruments, commands ----

bool StcOut::sendTransportOp(TransportOp op, int32_t arg, int32_t arg2) {
    uint8_t b[9];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.i32(arg);
    w.i32(arg2);
    return w.ok() && queue(Msg::TRANSPORT_OP, b, w.size());
}

bool StcOut::sendNote(uint8_t on, uint8_t pad, uint8_t note, uint8_t velocity, uint16_t track, uint16_t instrument) {
    uint8_t b[8];
    Writer w(b, sizeof b);
    w.u8(on);
    w.u8(pad);
    w.u8(note);
    w.u8(velocity);
    w.u16(track);
    w.u16(instrument);
    return w.ok() && queue(Msg::NOTE, b, w.size());
}

bool StcOut::sendSongOp(SongOp op, uint16_t slot, int16_t arg) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.u16(slot);
    w.i16(arg);
    return w.ok() && queue(Msg::SONG_OP, b, w.size());
}

bool StcOut::sendSongRangeOp(SongRangeOp op, uint16_t slot0, uint16_t track0, uint16_t slot1, uint16_t track1) {
    uint8_t b[9];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.u16(slot0);
    w.u16(track0);
    w.u16(slot1);
    w.u16(track1);
    return w.ok() && queue(Msg::SONG_RANGE_OP, b, w.size());
}

bool StcOut::sendInstrumentOp(InstrumentOp op, uint16_t instrument, int16_t arg, const char* text) {
    uint8_t b[6 + 255];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(op));
    w.u16(instrument);
    w.i16(arg);
    w.str(text);
    return w.ok() && queue(Msg::INSTRUMENT_OP, b, w.size());
}

bool StcOut::sendCommand(const char* commandId) {
    uint8_t b[1 + 255];
    Writer w(b, sizeof b);
    w.str(commandId);
    return w.ok() && queue(Msg::COMMAND, b, w.size());
}

// ---- pages ----

bool StcOut::sendSlotPress(uint16_t pageId, uint8_t slot, KeyState state, uint8_t mods) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(slot);
    w.u8(static_cast<uint8_t>(state));
    w.u8(mods);
    return w.ok() && queue(Msg::SLOT_PRESS, b, w.size());
}

bool StcOut::sendParamTurn(uint16_t pageId, uint8_t slotMask, int16_t delta, uint8_t mods, uint8_t gesture) {
    uint8_t b[7];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(slotMask);
    w.i16(delta);
    w.u8(mods);
    w.u8(gesture);
    return w.ok() && queue(Msg::PARAM_TURN, b, w.size());
}

bool StcOut::sendParamReset(uint16_t pageId, uint8_t slotMask) {
    uint8_t b[3];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(slotMask);
    return w.ok() && queue(Msg::PARAM_RESET, b, w.size());
}

bool StcOut::sendKey(uint16_t pageId, Key key, KeyState state, uint8_t mods) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(static_cast<uint8_t>(key));
    w.u8(static_cast<uint8_t>(state));
    w.u8(mods);
    return w.ok() && queue(Msg::KEY, b, w.size());
}

bool StcOut::sendListSelect(uint16_t pageId, uint8_t list, uint32_t index, uint8_t mods) {
    uint8_t b[8];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(list);
    w.u32(index);
    w.u8(mods);
    return w.ok() && queue(Msg::LIST_SELECT, b, w.size());
}

bool StcOut::sendListWindow(uint16_t pageId, uint8_t list, uint32_t start, uint8_t count) {
    uint8_t b[8];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(list);
    w.u32(start);
    w.u8(count);
    return w.ok() && queue(Msg::LIST_WINDOW, b, w.size());
}

bool StcOut::sendWaveReq(uint16_t pageId, uint32_t start, uint32_t end, uint16_t points) {
    uint8_t b[12];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u32(start);
    w.u32(end);
    w.u16(points);
    return w.ok() && queue(Msg::WAVE_REQ, b, w.size());
}

bool StcOut::sendDialogReply(uint16_t id, uint8_t slot) {
    uint8_t b[3];
    Writer w(b, sizeof b);
    w.u16(id);
    w.u8(slot);
    return w.ok() && queue(Msg::DIALOG_REPLY, b, w.size());
}

bool StcOut::sendTextResult(uint16_t id, uint8_t slot, const char* text) {
    uint8_t b[3 + 1 + 255];
    Writer w(b, sizeof b);
    w.u16(id);
    w.u8(slot);
    w.str(text);
    return w.ok() && queue(Msg::TEXT_RESULT, b, w.size());
}

bool StcOut::sendPad(uint16_t pageId, uint8_t pad, KeyState state, uint8_t mods) {
    uint8_t b[5];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(pad);
    w.u8(static_cast<uint8_t>(state));
    w.u8(mods);
    return w.ok() && queue(Msg::PAD, b, w.size());
}

bool StcOut::sendFocus(uint16_t pageId, uint8_t slot, uint8_t list) {
    uint8_t b[4];
    Writer w(b, sizeof b);
    w.u16(pageId);
    w.u8(slot);
    w.u8(list);
    return w.ok() && queue(Msg::FOCUS, b, w.size());
}

bool StcOut::sendFileStatus(FileState state, FileError error, uint32_t received) {
    uint8_t b[6];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(state));
    w.u8(static_cast<uint8_t>(error));
    w.u32(received);
    return w.ok() && queue(Msg::FILE_STATUS, b, w.size());
}

bool StcOut::sendTpList(uint16_t start, uint16_t total, uint8_t flags, const char (*names)[33], uint8_t count) {
    Writer w(scratch_, sizeof scratch_);
    w.u16(start);
    w.u16(total);
    w.u8(flags);
    w.u8(names ? count : 0);
    for (uint8_t i = 0; names && i < count; ++i) w.str(names[i]);
    return w.ok() && queue(Msg::TP_LIST, scratch_, w.size());
}

bool StcOut::sendTpStatus(ImportState state, ImportError error, uint16_t detail) {
    uint8_t b[4];
    Writer w(b, sizeof b);
    w.u8(static_cast<uint8_t>(state));
    w.u8(static_cast<uint8_t>(error));
    w.u16(detail);
    return w.ok() && queue(Msg::TP_STATUS, b, w.size());
}

bool StcOut::sendTpData(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset, uint32_t total,
                        ImportReadStatus status, size_t len) {
    if (len > kTpDataMax) return false;
    Writer w(scratch_, 14);  // the data is in place behind the fields
    w.u16(req);
    w.u8(kind);
    w.u16(index);
    w.u32(offset);
    w.u32(total);
    w.u8(static_cast<uint8_t>(status));
    return w.ok() && queue(Msg::TP_DATA, scratch_, 14 + len);
}

bool StcOut::sendCardDir(uint16_t req, uint16_t start, uint16_t total, CardStatus status, const CardEntryOut* entries,
                         uint8_t count) {
    Writer w(scratch_, sizeof scratch_);
    w.u16(req);
    w.u16(start);
    w.u16(total);
    w.u8(static_cast<uint8_t>(status));
    w.u8(entries ? count : 0);
    for (uint8_t i = 0; entries && i < count; ++i) {
        w.u8(entries[i].flags);
        w.u32(entries[i].size);
        w.str(entries[i].name);
    }
    return w.ok() && queue(Msg::CARD_DIR, scratch_, w.size());
}

bool StcOut::sendCardData(uint16_t req, uint32_t offset, uint32_t total, CardStatus status, size_t len) {
    if (len > kMaxPayload - 11) return false;
    Writer w(scratch_, 11);  // the data is in place behind the fields
    w.u16(req);
    w.u32(offset);
    w.u32(total);
    w.u8(static_cast<uint8_t>(status));
    return w.ok() && queue(Msg::CARD_DATA, scratch_, 11 + len);
}

bool StcOut::sendLog(uint8_t level, const char* text) {
    uint8_t b[1 + 1 + 255];
    Writer w(b, sizeof b);
    w.u8(level);
    w.str(text);
    return w.ok() && queue(Msg::LOG, b, w.size());
}

void StcOut::sendBye(ByeReason reason) {
    if (link_) link_->bye(reason);
}

// ---- coalescing ----

static bool samePlace(const CursorState& a, const CursorState& b) {
    return a.patternId == b.patternId && a.track == b.track && a.row == b.row && a.column == b.column &&
           a.selTrack0 == b.selTrack0 && a.selRow0 == b.selRow0 && a.selTrack1 == b.selTrack1 &&
           a.selRow1 == b.selRow1;
}

void StcOut::cursorChanged(const CursorState& c, bool localMove) {
    // the CURSOR_SET guard (StcModel::onCursorSet) follows real local moves only: not a cursor the host set, not
    // an edit-mode change (flags) at the same place
    bool known = cursor_.everSent || cursor_.pending;
    if (localMove && (!known || !samePlace(c, cursor_.state))) {
        cursor_.lastLocalMs = now_;
        cursor_.everLocal = true;
    }
    if (cursor_.everSent && !cursor_.pending && c == cursor_.state) return;
    cursor_.state = c;
    cursor_.pending = true;
    trySendCursor();
}

void StcOut::trySendCursor() {
    if (!cursor_.pending) return;
    if (cursor_.everSent && static_cast<uint32_t>(now_ - cursor_.lastSentMs) < kCursorIntervalMs) return;
    if (sendCursor(cursor_.state)) {
        cursor_.pending = false;
        cursor_.everSent = true;
        cursor_.lastSentMs = now_;
    }
}

void StcOut::listSelectChanged(uint16_t pageId, uint8_t list, uint32_t index, uint8_t mods) {
    if (list >= kMaxLists) {
        sendListSelect(pageId, list, index, mods);
        return;
    }
    ListCoalescer& l = lists_[list];
    l.pageId = pageId;
    l.index = index;
    l.mods = mods;
    l.pending = true;
    trySendList(list);
}

void StcOut::trySendList(uint8_t list) {
    ListCoalescer& l = lists_[list];
    if (!l.pending) return;
    if (l.everSent && static_cast<uint32_t>(now_ - l.lastSentMs) < kListSelectIntervalMs) return;
    if (sendListSelect(l.pageId, list, l.index, l.mods)) {
        l.pending = false;
        l.everSent = true;
        l.lastSentMs = now_;
    }
}

}  // namespace stc
