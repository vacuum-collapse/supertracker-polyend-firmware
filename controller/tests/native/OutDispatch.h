// Calls the typed StcOut builder of a device-to-host message with field values given in layout order (the same
// flattened value list the generic encoder takes). Used by the builder tests and the golden-frame test.
#pragma once

#include <cstdio>
#include <cstring>
#include <vector>

#include "TestSupport.h"
#include "model/StcCardFiles.h"
#include "model/StcOut.h"

namespace stctest {

constexpr int kNotABuilder = -1;

// Returns 1 if the builder queued the message, 0 if it returned false, kNotABuilder for session messages
// (HELLO_ACK, PONG, ERROR, RESYNC are produced by StcLink; BYE goes through StcLink::bye, also handled here).
inline int callBuilder(stc::StcOut& o, stc::StcLink& link, uint8_t id, const Vals& v) {
    using namespace stc;
    size_t k = 0;
    auto n = [&]() -> int64_t { return k < v.size() ? v[k++].i : 0; };
    auto s = [&]() -> std::string { return k < v.size() ? v[k++].s : std::string(); };
    auto u8 = [&]() { return static_cast<uint8_t>(n()); };
    auto u16 = [&]() { return static_cast<uint16_t>(n()); };
    auto i16 = [&]() { return static_cast<int16_t>(n()); };
    auto u32 = [&]() { return static_cast<uint32_t>(n()); };
    auto i32 = [&]() { return static_cast<int32_t>(n()); };
    switch (static_cast<Msg>(id)) {
    case Msg::HELLO_ACK:
    case Msg::PONG:
    case Msg::ERROR:
    case Msg::RESYNC: return kNotABuilder;
    case Msg::BYE: {
        bool active = link.sessionActive();
        o.sendBye(static_cast<ByeReason>(u8()));
        return active ? 1 : 0;
    }
    case Msg::LOG: {
        uint8_t level = u8();
        std::string t = s();
        return o.sendLog(level, t.c_str());
    }
    case Msg::VIEW_PATTERN: {
        uint16_t p = u16(), ts = u16();
        return o.sendViewPattern(p, ts, u8());
    }
    case Msg::VIEW_OVERVIEW: {
        uint16_t p = u16(), ts = u16();
        return o.sendViewOverview(p, ts, u8());
    }
    case Msg::CURSOR: {
        CursorState c;
        c.patternId = u16();
        c.track = u16();
        c.row = u16();
        c.column = u8();
        c.flags = u8();
        c.selTrack0 = u16();
        c.selRow0 = u16();
        c.selTrack1 = u16();
        c.selRow1 = u16();
        return o.sendCursor(c);
    }
    case Msg::STEP_WRITE: {
        uint16_t p = u16();
        uint8_t g = u8();
        uint8_t cnt = u8();
        std::vector<CellWrite> w(cnt);
        for (auto& c : w) {
            c.track = u16();
            c.row = u16();
            c.setMask = u8();
            c.clearMask = u8();
            c.note = u8();
            c.instr = u16();
            c.fx1Type = u8();
            c.fx1Value = i16();
            c.fx2Type = u8();
            c.fx2Value = i16();
            c.vel = u8();
            c.micro = u8();
        }
        return o.sendStepWrite(p, g, w.data(), w.size());
    }
    case Msg::RANGE_OP: {
        RangeOpArgs a;
        a.patternId = u16();
        a.op = static_cast<RangeOp>(u8());
        a.track0 = u16();
        a.row0 = u16();
        a.track1 = u16();
        a.row1 = u16();
        a.columns = u8();
        a.arg1 = i16();
        a.arg2 = i16();
        a.gesture = u8();
        return o.sendRangeOp(a);
    }
    case Msg::PATTERN_OP: {
        auto op = static_cast<PatternOp>(u8());
        uint16_t p = u16();
        int16_t a = i16();
        std::string t = s();
        return o.sendPatternOp(op, p, a, t.c_str());
    }
    case Msg::TRACK_OP: {
        auto op = static_cast<TrackOp>(u8());
        uint16_t t = u16();
        int16_t a = i16();
        std::string x = s();
        return o.sendTrackOp(op, t, a, x.c_str());
    }
    case Msg::FILL: {
        FillArgs a;
        a.patternId = u16();
        a.track0 = u16();
        a.row0 = u16();
        a.track1 = u16();
        a.row1 = u16();
        a.column = static_cast<FillColumn>(u8());
        a.where = static_cast<FillWhere>(u8());
        a.density = u8();
        a.param = u8();
        a.type = static_cast<FillType>(u8());
        a.from = i16();
        a.to = i16();
        return o.sendFill(a);
    }
    case Msg::TRANSPORT_OP: {
        auto op = static_cast<TransportOp>(u8());
        int32_t a = i32();
        return o.sendTransportOp(op, a, i32());
    }
    case Msg::NOTE: {
        uint8_t on = u8(), pad = u8(), note = u8(), vel = u8();
        uint16_t t = u16();
        return o.sendNote(on, pad, note, vel, t, u16());
    }
    case Msg::SONG_OP: {
        auto op = static_cast<SongOp>(u8());
        uint16_t sl = u16();
        return o.sendSongOp(op, sl, i16());
    }
    case Msg::SONG_RANGE_OP: {
        auto op = static_cast<SongRangeOp>(u8());
        uint16_t s0 = u16(), t0 = u16(), s1 = u16();
        return o.sendSongRangeOp(op, s0, t0, s1, u16());
    }
    case Msg::INSTRUMENT_OP: {
        auto op = static_cast<InstrumentOp>(u8());
        uint16_t i = u16();
        int16_t a = i16();
        std::string t = s();
        return o.sendInstrumentOp(op, i, a, t.c_str());
    }
    case Msg::COMMAND: {
        std::string t = s();
        return o.sendCommand(t.c_str());
    }
    case Msg::SCREEN: {
        auto sc = static_cast<Screen>(u8());
        return o.sendScreen(sc, u8());
    }
    case Msg::SLOT_PRESS: {
        uint16_t p = u16();
        uint8_t sl = u8();
        auto st = static_cast<KeyState>(u8());
        return o.sendSlotPress(p, sl, st, u8());
    }
    case Msg::PARAM_TURN: {
        uint16_t p = u16();
        uint8_t m = u8();
        int16_t d = i16();
        uint8_t mods = u8();
        return o.sendParamTurn(p, m, d, mods, u8());
    }
    case Msg::PARAM_RESET: {
        uint16_t p = u16();
        return o.sendParamReset(p, u8());
    }
    case Msg::KEY: {
        uint16_t p = u16();
        auto key = static_cast<Key>(u8());
        auto st = static_cast<KeyState>(u8());
        return o.sendKey(p, key, st, u8());
    }
    case Msg::LIST_SELECT: {
        uint16_t p = u16();
        uint8_t l = u8();
        uint32_t i = u32();
        return o.sendListSelect(p, l, i, u8());
    }
    case Msg::LIST_WINDOW: {
        uint16_t p = u16();
        uint8_t l = u8();
        uint32_t st = u32();
        return o.sendListWindow(p, l, st, u8());
    }
    case Msg::WAVE_REQ: {
        uint16_t p = u16();
        uint32_t a = u32(), b = u32();
        return o.sendWaveReq(p, a, b, u16());
    }
    case Msg::DIALOG_REPLY: {
        uint16_t i = u16();
        return o.sendDialogReply(i, u8());
    }
    case Msg::TEXT_RESULT: {
        uint16_t i = u16();
        uint8_t sl = u8();
        std::string t = s();
        return o.sendTextResult(i, sl, t.c_str());
    }
    case Msg::PAD: {
        uint16_t p = u16();
        uint8_t pad = u8();
        auto st = static_cast<KeyState>(u8());
        return o.sendPad(p, pad, st, u8());
    }
    case Msg::FOCUS: {
        uint16_t p = u16();
        uint8_t slot = u8();
        return o.sendFocus(p, slot, u8());
    }
    case Msg::FILE_STATUS: {
        auto st = static_cast<FileState>(u8());
        auto e = static_cast<FileError>(u8());
        return o.sendFileStatus(st, e, u32());
    }
    case Msg::TP_LIST: {
        uint16_t start = u16(), total = u16();
        uint8_t flags = u8();
        uint8_t count = u8();
        static char names[64][33];
        for (uint8_t i = 0; i < count && i < 64; ++i) std::snprintf(names[i], sizeof names[i], "%s", s().c_str());
        return o.sendTpList(start, total, flags, names, count);
    }
    case Msg::TP_STATUS: {
        auto st = static_cast<ImportState>(u8());
        auto e = static_cast<ImportError>(u8());
        return o.sendTpStatus(st, e, u16());
    }
    case Msg::TP_DATA: {
        uint16_t req = u16();
        uint8_t kind = u8();
        uint16_t index = u16();
        uint32_t offset = u32(), total = u32();
        auto st = static_cast<ImportReadStatus>(u8());
        Bytes data = k < v.size() ? v[k++].b : Bytes();
        if (data.size() > StcOut::kTpDataMax) return 0;
        if (!data.empty()) std::memcpy(o.tpDataBuffer(), data.data(), data.size());
        return o.sendTpData(req, kind, index, offset, total, st, data.size());
    }
    case Msg::CARD_DIR: {
        uint16_t req = u16(), start = u16(), total = u16();
        auto st = static_cast<CardStatus>(u8());
        uint8_t count = u8();
        static CardEntryOut entries[64];
        for (uint8_t i = 0; i < count && i < 64; ++i) {
            entries[i].flags = u8();
            entries[i].size = u32();
            std::snprintf(entries[i].name, sizeof entries[i].name, "%s", s().c_str());
        }
        return o.sendCardDir(req, start, total, st, entries, count);
    }
    case Msg::CARD_DATA: {
        uint16_t req = u16();
        uint32_t offset = u32(), total = u32();
        auto st = static_cast<CardStatus>(u8());
        Bytes data = k < v.size() ? v[k++].b : Bytes();
        if (!data.empty()) std::memcpy(o.cardDataBuffer(), data.data(), data.size());
        return o.sendCardData(req, offset, total, st, data.size());
    }
    default: return kNotABuilder;
    }
}

}  // namespace stctest
