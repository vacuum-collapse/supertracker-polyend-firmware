// StcLink: the device side of the SuperTracker link session. Transport-agnostic, never blocks, never allocates.
//
// API overview
//   StcTransport t{readFn, writeFn, writeAvailableFn, ctx};   // the serial port (USB CDC on the device)
//   DeviceInfo info{caps, serial, "1.0.0", "build-id"};        // strings must outlive the link
//   link.begin(t, info);         // once; the object needs no constructor (plain data, any memory)
//   link.setHandler(&handler);   // gets every valid message except HELLO / PING / BYE, plus session events
//   loop: link.poll(nowMs);      // reads all available bytes, handles them, drains the TX ring, checks the timeout
//   link.send(Msg::X, p, n);     // queue a message; false if no session or the TX ring is full (txDropped++)
//   link.bye(ByeReason::POWER_OFF);   // queue BYE and end the session (keep polling to drain it)
//   link.flush();                // drain the TX ring now (poll() does it too)
//
// Session
//   IDLE -- HELLO (same major) --> ACTIVE: answers HELLO_ACK, clears the TX ring, restarts both sequence counts,
//            calls handler->onSessionStart() (the model clears its caches there).
//   HELLO with another protoMajor: answers HELLO_ACK anyway, state VERSION_MISMATCH, versionMismatch() latched
//            until a matching HELLO. Nothing else is accepted in that state.
//   ACTIVE: PING -> PONG(token, uptimeMs = nowMs). BYE -> onSessionEnd(HOST_BYE). No frame for 3 s ->
//            onSessionEnd(TIMEOUT). A new HELLO restarts the session (onSessionEnd(NEW_HELLO), onSessionStart()).
//   Errors while ACTIVE: CRC, COBS framing, over-long frame, sequence gap -> ERROR(code) then RESYNC (once per
//            second at most; the host answers with a new HELLO). A frame for an id the host may not send ->
//            ERROR UNKNOWN_MESSAGE once per id per session. A payload the handler marked malformed
//            (Reader::fail() or a read past the end) -> ERROR BAD_PAYLOAD (no RESYNC).
//   While IDLE a valid non-HELLO frame gets a RESYNC (at most once per second) so a host that missed the
//            device's restart starts over at once.
//
// Threading: everything runs in the caller's context (main loop). Do not call from interrupts.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcCobs.h"
#include "link/StcCodec.h"
#include "link/StcFrame.h"
#include "link/StcProtocolGen.h"

#ifndef STC_TX_RING_SIZE
#define STC_TX_RING_SIZE 4096
#endif

namespace stc {

constexpr size_t kTxRingSize = STC_TX_RING_SIZE;  // must be a power of two
static_assert((kTxRingSize & (kTxRingSize - 1)) == 0, "STC_TX_RING_SIZE must be a power of two");
static_assert(kTxRingSize >= kMaxFrameWire + 64, "STC_TX_RING_SIZE must hold a maximum frame");

constexpr uint32_t kSessionTimeoutMs = 3000;
constexpr uint32_t kResyncIntervalMs = 1000;
constexpr size_t kRxBytesPerPoll = 4096;  // upper bound of bytes handled per poll() call
constexpr size_t kHostNameLen = 24;

// The serial port. All functions must return at once.
struct StcTransport {
    int (*read)(void* ctx, uint8_t* buf, int max);         // bytes read (0 = none, < 0 = error/closed)
    int (*write)(void* ctx, const uint8_t* buf, int len);  // bytes accepted (may be fewer than len)
    int (*writeAvailable)(void* ctx);                      // bytes write() accepts now; nullptr = unlimited
    void* ctx;
};

struct DeviceInfo {
    uint32_t caps;          // Caps bits
    uint32_t serial;
    const char* fwVersion;  // must stay valid while the link runs
    const char* buildId;
};

enum class SessionState : uint8_t { IDLE = 0, ACTIVE, VERSION_MISMATCH };

enum class SessionEndReason : uint8_t {
    TIMEOUT = 0,  // no frame for kSessionTimeoutMs
    HOST_BYE,     // the host sent BYE
    NEW_HELLO,    // the host started a new session (onSessionStart follows at once)
    LOCAL_BYE,    // bye() was called on the device
    VERSION,      // a HELLO with another major version arrived during a session
};

class StcMessageHandler {
public:
    virtual void onSessionStart() = 0;
    virtual void onSessionEnd(SessionEndReason reason) = 0;
    // Every valid message other than HELLO, PING and BYE, in a session. Read the payload with r; the bytes are
    // only valid during the call. Call r.fail() if the payload is malformed: the link reports BAD_PAYLOAD.
    virtual void onMessage(Msg id, Reader& r) = 0;

protected:
    ~StcMessageHandler() = default;
};

struct StcLinkCounters {
    uint32_t rxBytes, rxFrames, txBytes, txFrames;
    uint32_t txDropped;      // send() refused: ring full (or payload too long)
    uint32_t crcErrors, framingErrors, overlongErrors, seqErrors;
    uint32_t unknownMessages, badPayloads, ignoredFrames;  // ignoredFrames: valid frames outside a session
    uint32_t timeouts, sessions, resyncsSent;
};

class StcLink {
public:
    void begin(const StcTransport& t, const DeviceInfo& info);
    void setHandler(StcMessageHandler* h) { handler_ = h; }
    // Changes the caps reported in the next HELLO_ACK (e.g. SD card inserted or removed).
    void setCaps(uint32_t caps) { info_.caps = caps; }

    // Call often (every main-loop pass). nowMs: a free-running millisecond clock (wraps are handled).
    void poll(uint32_t nowMs);
    // Drains the TX ring into the transport as far as writeAvailable allows.
    void flush();

    // Queues a message. Returns false when there is no active session, the payload is longer than kMaxPayload,
    // or the frame does not fit in the TX ring (counters().txDropped is incremented then).
    bool send(Msg id, const uint8_t* payload, uint16_t len);
    // Same without the session check (used for BYE and by tests).
    bool sendRaw(uint8_t id, const uint8_t* payload, uint16_t len);

    // Sends BYE(reason) and ends the session locally (onSessionEnd(LOCAL_BYE)).
    void bye(ByeReason reason);
    // Sends ERROR(code, msgId, detail) when a session is active.
    bool sendError(ErrorCode code, uint8_t msgId, uint16_t detail);

    SessionState state() const { return state_; }
    bool sessionActive() const { return state_ == SessionState::ACTIVE; }
    bool versionMismatch() const { return mismatch_; }
    uint8_t hostProtoMajor() const { return hostMajor_; }
    uint8_t hostProtoMinor() const { return hostMinor_; }
    const char* hostName() const { return hostName_; }
    const char* hostVersion() const { return hostVersion_; }
    uint32_t nowMs() const { return now_; }
    uint32_t lastRxMs() const { return lastRx_; }

    size_t txUsed() const { return static_cast<size_t>(txHead_ - txTail_); }
    size_t txFree() const { return kTxRingSize - txUsed(); }
    // Whether a frame with this payload length fits in the TX ring right now (worst case).
    bool canSend(uint16_t len) const { return frameMaxWire(len) <= txFree(); }

    const StcLinkCounters& counters() const { return counters_; }
    void resetCounters();

private:
    void handleByte(uint8_t b);
    void handleFrame(const uint8_t* body, size_t len);
    void handleHello(uint8_t seq, Reader& r);
    void protocolError(ErrorCode code, uint8_t msgId, uint16_t detail);
    void sendResync();
    void endSession(SessionEndReason reason);
    bool queueFrame(uint8_t id, const uint8_t* payload, uint16_t len);
    void clearTx();

    StcTransport t_;
    DeviceInfo info_;
    StcMessageHandler* handler_;
    SessionState state_;
    bool mismatch_;
    bool resyncSent_;
    uint8_t hostMajor_, hostMinor_;
    uint8_t rxSeq_;  // expected next sequence number
    uint8_t txSeq_;  // next sequence number to send
    uint8_t lastTxByte_;
    uint32_t now_;
    uint32_t lastRx_;
    uint32_t lastResync_;
    uint8_t unknownSeen_[32];  // one bit per message id: UNKNOWN_MESSAGE already reported
    char hostName_[kHostNameLen + 1];
    char hostVersion_[kHostNameLen + 1];
    StcLinkCounters counters_;
    CobsDecoder rx_;
    uint32_t txHead_, txTail_;  // free-running indexes into txRing_
    uint8_t txRing_[kTxRingSize];
};

}  // namespace stc
