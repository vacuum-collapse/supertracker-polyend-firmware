#include "link/StcLink.h"

#include <string.h>

namespace stc {

namespace {

constexpr uint32_t kRingMask = static_cast<uint32_t>(kTxRingSize - 1);

// CobsEncoder sink that writes into the free part of the TX ring, starting at the head.
struct RingSink {
    uint8_t* ring;
    uint32_t start;
    size_t cap;
    size_t n;
    bool overflow;

    size_t pos() const { return n; }
    bool put(uint8_t b) {
        if (n >= cap) {
            overflow = true;
            return false;
        }
        ring[(start + n) & kRingMask] = b;
        ++n;
        return true;
    }
    void patch(size_t at, uint8_t b) {
        if (at < n) ring[(start + at) & kRingMask] = b;
    }
};

}  // namespace

void StcLink::begin(const StcTransport& t, const DeviceInfo& info) {
    t_ = t;
    info_ = info;
    handler_ = nullptr;
    state_ = SessionState::IDLE;
    mismatch_ = false;
    resyncSent_ = false;
    hostMajor_ = hostMinor_ = 0;
    rxSeq_ = txSeq_ = 0;
    lastTxByte_ = 0;
    now_ = lastRx_ = lastResync_ = 0;
    memset(unknownSeen_, 0, sizeof unknownSeen_);
    hostName_[0] = hostVersion_[0] = 0;
    memset(&counters_, 0, sizeof counters_);
    rx_.reset();
    txHead_ = txTail_ = 0;
}

void StcLink::resetCounters() { memset(&counters_, 0, sizeof counters_); }

void StcLink::poll(uint32_t nowMs) {
    now_ = nowMs;
    if (t_.read) {
        uint8_t buf[64];
        size_t budget = kRxBytesPerPoll;
        while (budget > 0) {
            int want = budget < sizeof buf ? static_cast<int>(budget) : static_cast<int>(sizeof buf);
            int n = t_.read(t_.ctx, buf, want);
            if (n <= 0) break;
            if (n > want) n = want;
            for (int i = 0; i < n; ++i) handleByte(buf[i]);
            budget -= static_cast<size_t>(n);
        }
    }
    if (state_ != SessionState::IDLE && static_cast<uint32_t>(now_ - lastRx_) >= kSessionTimeoutMs) {
        if (state_ == SessionState::ACTIVE) {
            ++counters_.timeouts;
            endSession(SessionEndReason::TIMEOUT);
        } else {
            state_ = SessionState::IDLE;  // mismatch stays latched in versionMismatch()
        }
    }
    flush();
}

void StcLink::flush() {
    if (!t_.write) return;
    while (txHead_ != txTail_) {
        size_t used = txUsed();
        size_t avail = used;
        if (t_.writeAvailable) {
            int a = t_.writeAvailable(t_.ctx);
            if (a <= 0) break;
            avail = static_cast<size_t>(a);
        }
        size_t off = txTail_ & kRingMask;
        size_t chunk = kTxRingSize - off;
        if (chunk > used) chunk = used;
        if (chunk > avail) chunk = avail;
        int w = t_.write(t_.ctx, txRing_ + off, static_cast<int>(chunk));
        if (w <= 0) break;
        if (static_cast<size_t>(w) > chunk) w = static_cast<int>(chunk);
        lastTxByte_ = txRing_[(txTail_ + static_cast<uint32_t>(w) - 1) & kRingMask];
        txTail_ += static_cast<uint32_t>(w);
        counters_.txBytes += static_cast<uint32_t>(w);
        if (static_cast<size_t>(w) < chunk) break;
    }
}

bool StcLink::send(Msg id, const uint8_t* payload, uint16_t len) {
    if (state_ != SessionState::ACTIVE) return false;
    return queueFrame(static_cast<uint8_t>(id), payload, len);
}

bool StcLink::sendRaw(uint8_t id, const uint8_t* payload, uint16_t len) { return queueFrame(id, payload, len); }

bool StcLink::queueFrame(uint8_t id, const uint8_t* payload, uint16_t len) {
    if (len > kMaxPayload) {
        ++counters_.txDropped;
        return false;
    }
    RingSink s{txRing_, txHead_, txFree(), 0, false};
    bool ok = frameWrite(s, id, txSeq_, payload, len) && !s.overflow;
    if (!ok) {
        ++counters_.txDropped;
        return false;
    }
    txHead_ += static_cast<uint32_t>(s.n);
    ++txSeq_;
    ++counters_.txFrames;
    return true;
}

void StcLink::clearTx() {
    // Drop everything not yet handed to the transport. If a frame was cut half way, a lone 0x00 ends it on the
    // host side (the host drops it as a bad frame) so the next frame starts clean.
    txTail_ = txHead_;
    if (lastTxByte_ != 0) {
        txRing_[txHead_ & kRingMask] = 0;
        ++txHead_;  // lastTxByte_ changes only when bytes really go out, so a second clear adds it again
    }
}

void StcLink::bye(ByeReason reason) {
    uint8_t p = static_cast<uint8_t>(reason);
    if (state_ == SessionState::ACTIVE) {
        queueFrame(static_cast<uint8_t>(Msg::BYE), &p, 1);
        endSession(SessionEndReason::LOCAL_BYE);
    }
    flush();
}

bool StcLink::sendError(ErrorCode code, uint8_t msgId, uint16_t detail) {
    if (state_ != SessionState::ACTIVE) return false;
    uint8_t p[4] = {static_cast<uint8_t>(code), msgId, static_cast<uint8_t>(detail), static_cast<uint8_t>(detail >> 8)};
    return queueFrame(static_cast<uint8_t>(Msg::ERROR), p, sizeof p);
}

void StcLink::sendResync() {
    if (resyncSent_ && static_cast<uint32_t>(now_ - lastResync_) < kResyncIntervalMs) return;
    if (queueFrame(static_cast<uint8_t>(Msg::RESYNC), nullptr, 0)) {
        resyncSent_ = true;
        lastResync_ = now_;
        ++counters_.resyncsSent;
    }
}

void StcLink::protocolError(ErrorCode code, uint8_t msgId, uint16_t detail) {
    if (state_ != SessionState::ACTIVE) return;
    // After a RESYNC the host starts over; until then (or for a second) further errors are not reported again.
    if (resyncSent_ && static_cast<uint32_t>(now_ - lastResync_) < kResyncIntervalMs) return;
    sendError(code, msgId, detail);
    sendResync();
}

void StcLink::endSession(SessionEndReason reason) {
    state_ = SessionState::IDLE;
    if (handler_) handler_->onSessionEnd(reason);
}

void StcLink::handleByte(uint8_t b) {
    ++counters_.rxBytes;
    switch (rx_.push(b)) {
    case CobsDecoder::FRAME: handleFrame(rx_.data(), rx_.size()); break;
    case CobsDecoder::ERROR:
        ++counters_.framingErrors;
        protocolError(ErrorCode::FRAMING, 0, 0);
        break;
    case CobsDecoder::OVERLONG: {
        ++counters_.overlongErrors;
        size_t raw = rx_.rawCount();
        protocolError(ErrorCode::OVERFLOW_, 0, static_cast<uint16_t>(raw > 0xFFFF ? 0xFFFF : raw));
        break;
    }
    case CobsDecoder::NONE: break;
    }
}

void StcLink::handleFrame(const uint8_t* body, size_t len) {
    FrameView f;
    FrameStatus st = frameParse(body, len, f);
    if (st == FrameStatus::TOO_SHORT) {
        ++counters_.framingErrors;
        protocolError(ErrorCode::FRAMING, 0, static_cast<uint16_t>(len));
        return;
    }
    if (st == FrameStatus::BAD_CRC) {
        ++counters_.crcErrors;
        protocolError(ErrorCode::CRC, body[0], 0);
        return;
    }
    ++counters_.rxFrames;
    Reader r(f.payload, f.len);

    if (f.id == static_cast<uint8_t>(Msg::HELLO)) {
        handleHello(f.seq, r);
        return;
    }
    if (state_ != SessionState::ACTIVE) {
        ++counters_.ignoredFrames;
        if (state_ == SessionState::IDLE)
            sendResync();
        else
            lastRx_ = now_;  // version mismatch: the host is still there
        return;
    }
    lastRx_ = now_;

    if (f.seq != rxSeq_) {
        ++counters_.seqErrors;
        protocolError(ErrorCode::SEQUENCE, f.id, static_cast<uint16_t>((rxSeq_ << 8) | f.seq));
    }
    rxSeq_ = static_cast<uint8_t>(f.seq + 1);

    switch (f.id) {
    case static_cast<uint8_t>(Msg::PING): {
        uint32_t token = r.u32();
        if (!r.ok()) {
            ++counters_.badPayloads;
            sendError(ErrorCode::BAD_PAYLOAD, f.id, 0);
            return;
        }
        uint8_t p[8];
        Writer w(p, sizeof p);
        w.u32(token);
        w.u32(now_);
        queueFrame(static_cast<uint8_t>(Msg::PONG), p, static_cast<uint16_t>(w.size()));
        return;
    }
    case static_cast<uint8_t>(Msg::BYE): endSession(SessionEndReason::HOST_BYE); return;
    default: break;
    }

    if (!msgIsHostToDevice(f.id)) {
        uint8_t bit = static_cast<uint8_t>(1u << (f.id & 7));
        if (!(unknownSeen_[f.id >> 3] & bit)) {
            unknownSeen_[f.id >> 3] |= bit;
            ++counters_.unknownMessages;
            sendError(ErrorCode::UNKNOWN_MESSAGE, f.id, 0);
        }
        return;
    }
    if (!handler_) return;
    handler_->onMessage(static_cast<Msg>(f.id), r);
    if (r.error() && state_ == SessionState::ACTIVE) {
        ++counters_.badPayloads;
        sendError(ErrorCode::BAD_PAYLOAD, f.id, 0);
    }
}

void StcLink::handleHello(uint8_t seq, Reader& r) {
    uint8_t major = r.u8();
    uint8_t minor = r.u8();
    if (!r.ok()) {
        ++counters_.badPayloads;
        return;
    }
    // Names are optional for robustness (an older or minimal host may leave them out).
    Reader names = r;
    char name[kHostNameLen + 1], version[kHostNameLen + 1];
    names.str(name, sizeof name);
    names.str(version, sizeof version);
    if (names.ok()) {
        memcpy(hostName_, name, sizeof name);
        memcpy(hostVersion_, version, sizeof version);
    } else {
        hostName_[0] = hostVersion_[0] = 0;
    }

    lastRx_ = now_;
    hostMajor_ = major;
    hostMinor_ = minor;
    bool wasActive = state_ == SessionState::ACTIVE;

    clearTx();
    txSeq_ = 0;
    rxSeq_ = static_cast<uint8_t>(seq + 1);
    memset(unknownSeen_, 0, sizeof unknownSeen_);
    resyncSent_ = false;

    uint8_t p[12 + 2 + 2 * 255];
    Writer w(p, sizeof p);
    w.u8(kProtoMajor);
    w.u8(kProtoMinor);
    w.u32(info_.caps);
    w.u16(kMaxPayload);
    w.u32(info_.serial);
    w.str(info_.fwVersion);
    w.str(info_.buildId);
    queueFrame(static_cast<uint8_t>(Msg::HELLO_ACK), p, static_cast<uint16_t>(w.size()));

    if (major != kProtoMajor) {
        mismatch_ = true;
        if (wasActive) endSession(SessionEndReason::VERSION);
        state_ = SessionState::VERSION_MISMATCH;
        return;
    }
    mismatch_ = false;
    if (wasActive) endSession(SessionEndReason::NEW_HELLO);
    state_ = SessionState::ACTIVE;
    ++counters_.sessions;
    if (handler_) handler_->onSessionStart();
}

}  // namespace stc
