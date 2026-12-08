// StcOut: typed builders for every device-to-host message, plus rate-limited senders.
//
// Every send* function builds the payload exactly as protocol.json lays it out and queues it on the link. It
// returns false when the message could not be queued (no session, TX ring full, text too long for a frame);
// nothing is retried except by the coalescing senders.
//
// Coalescing senders (call tick(nowMs) every main-loop pass):
//   cursorChanged(state)                        CURSOR at most 30/s; the latest state is always sent in the end
//   listSelectChanged(pageId, list, index, mods)  LIST_SELECT at most 20/s per list; the latest always sent
//
// Gestures: newGesture() gives 1..255 (never 0). Take a new one for every new press or new cell; reuse it for
// the jog detents of the same press so the host makes one undo step of them.
//
// Session messages (HELLO_ACK, PONG, ERROR, RESYNC) are sent by StcLink itself; BYE: sendBye().
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcLink.h"
#include "link/StcProtocolGen.h"
#include "model/StcModelTypes.h"

namespace stc {

struct CardEntryOut;  // model/StcCardFiles.h

struct CursorState {
    uint16_t patternId;
    uint16_t track;  // absolute
    uint16_t row;
    uint8_t column;  // Column
    uint8_t flags;   // bit 0: edit mode (Rec) on
    uint16_t selTrack0, selRow0, selTrack1, selRow1;  // selTrack0 = 0xFFFF: no selection

    bool operator==(const CursorState& o) const {
        return patternId == o.patternId && track == o.track && row == o.row && column == o.column &&
               flags == o.flags && selTrack0 == o.selTrack0 && selRow0 == o.selRow0 && selTrack1 == o.selTrack1 &&
               selRow1 == o.selRow1;
    }
};

struct RangeOpArgs {
    uint16_t patternId;
    RangeOp op;
    uint16_t track0, row0, track1, row1;  // inclusive, absolute tracks
    uint8_t columns;                      // CellBits
    int16_t arg1, arg2;
    uint8_t gesture;
};

struct FillArgs {
    uint16_t patternId;
    uint16_t track0, row0, track1, row1;
    FillColumn column;
    FillWhere where;
    uint8_t density, param;
    FillType type;
    int16_t from, to;
};

class StcOut {
public:
    void init(StcLink* link);
    void reset();  // drops pending coalesced sends (the model calls it on session start)
    void tick(uint32_t nowMs);
    uint32_t nowMs() const { return now_; }
    StcLink* link() const { return link_; }

    uint8_t newGesture();

    // ---- pattern ----
    bool sendScreen(Screen screen, uint8_t flags);  // flags bit 0: same key again, bit 1: Shift held
    bool sendViewPattern(uint16_t patternId, uint16_t trackStart, uint8_t trackCount);  // 0xFFFF = follow active
    bool sendViewOverview(uint16_t patternId, uint16_t trackStart, uint8_t trackCount);  // protocol 1.5; 0 = stop
    bool sendCursor(const CursorState& c);  // immediate; screens normally use cursorChanged()
    // STEP_WRITE; more than kMaxCellWritesPerMessage cells are split into several messages with the same gesture.
    bool sendStepWrite(uint16_t patternId, uint8_t gesture, const CellWrite* cells, size_t count);
    bool sendRangeOp(const RangeOpArgs& a);
    bool sendPatternOp(PatternOp op, uint16_t patternId, int16_t arg, const char* text = nullptr);
    bool sendTrackOp(TrackOp op, uint16_t track, int16_t arg, const char* text = nullptr);
    // TRACK_OP NEXT_AT_END (protocol 1.4): Right on the last track of the Pattern screen. A CURSOR still waiting in
    // the coalescer goes out first (so the host never sees an older cursor after it), and for kNextAtEndInviteMs
    // one CURSOR_SET onto track + 1 (the lane the host may add) is accepted despite the local-move guard.
    bool sendNextAtEnd(uint16_t track);
    // True (once) when a CURSOR_SET onto `track` is the answer sendNextAtEnd() invited; StcModel::onCursorSet.
    bool takeCursorSetInvite(uint16_t track);
    bool sendFill(const FillArgs& a);

    // ---- transport, notes, song, instruments, commands ----
    bool sendTransportOp(TransportOp op, int32_t arg = 0, int32_t arg2 = 0);
    // note 0xFF = use the pad map; track 0xFFFF = cursor track; instrument 0xFFFF = current; velocity 0 = host's.
    bool sendNote(uint8_t on /*1 press, 0 release*/, uint8_t pad, uint8_t note, uint8_t velocity, uint16_t track, uint16_t instrument);
    bool sendSongOp(SongOp op, uint16_t slot, int16_t arg);
    // SONG_RANGE_OP (protocol 1.3): song blocks, slots slot0..slot1 x tracks track0..track1 (inclusive)
    bool sendSongRangeOp(SongRangeOp op, uint16_t slot0, uint16_t track0, uint16_t slot1, uint16_t track1);
    bool sendInstrumentOp(InstrumentOp op, uint16_t instrument, int16_t arg, const char* text = nullptr);
    bool sendCommand(const char* commandId);

    // ---- pages ----
    bool sendSlotPress(uint16_t pageId, uint8_t slot, KeyState state, uint8_t mods);
    bool sendParamTurn(uint16_t pageId, uint8_t slotMask, int16_t delta, uint8_t mods, uint8_t gesture);
    bool sendParamReset(uint16_t pageId, uint8_t slotMask);
    bool sendKey(uint16_t pageId, Key key, KeyState state, uint8_t mods);
    bool sendListSelect(uint16_t pageId, uint8_t list, uint32_t index, uint8_t mods);  // immediate
    bool sendListWindow(uint16_t pageId, uint8_t list, uint32_t start, uint8_t count);
    bool sendWaveReq(uint16_t pageId, uint32_t start, uint32_t end, uint16_t points);
    bool sendDialogReply(uint16_t id, uint8_t slot);
    bool sendTextResult(uint16_t id, uint8_t slot, const char* text);
    bool sendPad(uint16_t pageId, uint8_t pad, KeyState state, uint8_t mods);
    // the page focus (protocol 1.1): slot 0..7 or 0xFF, list 0..3 or 0xFF
    bool sendFocus(uint16_t pageId, uint8_t slot, uint8_t list);
    // firmware update over the link (protocol 1.1)
    bool sendFileStatus(FileState state, FileError error, uint32_t received);
    // project import (protocol 1.7). names: count strings of at most 32 characters, 33 bytes apart.
    bool sendTpList(uint16_t start, uint16_t total, uint8_t flags, const char (*names)[33], uint8_t count);
    bool sendTpStatus(ImportState state, ImportError error, uint16_t detail);
    // TP_DATA: the data is written straight into the send scratch at tpDataBuffer() (room for kTpDataMax bytes),
    // then sendTpData() puts the fields in front of it. Nothing else may be sent in between.
    static constexpr size_t kTpDataMax = kMaxPayload - 14;
    uint8_t* tpDataBuffer() {
        scratchHeld_ = static_cast<uint8_t>(Msg::TP_DATA);
        return scratch_ + 14;
    }
    bool sendTpData(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset, uint32_t total, ImportReadStatus status,
                    size_t len);
    // card files (protocol 1.7): entries may be nullptr with count 0
    bool sendCardDir(uint16_t req, uint16_t start, uint16_t total, CardStatus status, const CardEntryOut* entries,
                     uint8_t count);
    // CARD_DATA: the data is written at cardDataBuffer() first (as tpDataBuffer())
    uint8_t* cardDataBuffer() {
        scratchHeld_ = static_cast<uint8_t>(Msg::CARD_DATA);
        return scratch_ + 11;
    }
    // The send scratch is handed out by tpDataBuffer() / cardDataBuffer() until the matching send. Another
    // message sent in between would be built over that data: counted here (and an abort in builds with
    // STC_ASSERTS, the native tests). Always 0 in a correct build.
    uint32_t scratchConflicts() const { return scratchConflicts_; }
    bool sendCardData(uint16_t req, uint32_t offset, uint32_t total, CardStatus status, size_t len);
    bool sendLog(uint8_t level, const char* text);
    void sendBye(ByeReason reason);

    // ---- coalescing ----
    // localMove = the user moved the cursor on the device (starts the CURSOR_SET guard when the place changed);
    // false for a cursor the host set (CURSOR_SET applied, the screen shown again) or a redraw
    void cursorChanged(const CursorState& c, bool localMove = true);
    void listSelectChanged(uint16_t pageId, uint8_t list, uint32_t index, uint8_t mods);
    bool cursorPending() const { return cursor_.pending; }
    // Time of the last local cursor change (for the CURSOR_SET guard); valid if hasLocalCursorMove().
    uint32_t lastLocalCursorMs() const { return cursor_.lastLocalMs; }
    bool hasLocalCursorMove() const { return cursor_.everLocal; }
    const CursorState& lastCursor() const { return cursor_.state; }

private:
    bool queue(Msg id, const uint8_t* p, size_t n);
    void trySendCursor();
    void trySendList(uint8_t list);

    StcLink* link_;
    uint32_t now_;
    uint8_t gesture_;

    struct CursorCoalescer {
        bool pending, everSent, everLocal;
        uint32_t lastSentMs, lastLocalMs;
        CursorState state;
    } cursor_;

    struct CursorSetInvite {
        bool active;
        uint16_t track;
        uint32_t sinceMs;
    } invite_;

    struct ListCoalescer {
        bool pending, everSent;
        uint32_t lastSentMs;
        uint16_t pageId;
        uint32_t index;
        uint8_t mods;
    } lists_[kMaxLists];

    uint8_t scratch_[kMaxPayload];
    uint8_t scratchHeld_;        // 0, or the message id the scratch's data area is being filled for
    uint32_t scratchConflicts_;
};

}  // namespace stc
