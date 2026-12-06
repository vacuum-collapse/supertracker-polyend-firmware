// Tests of link/: CRC, COBS, framing, Reader/Writer, session state machine, TX ring.
#include <cstring>
#include <random>

#include "TestMain.h"
#include "TestSupport.h"
#include "link/StcCobs.h"
#include "link/StcCodec.h"
#include "link/StcCrc.h"
#include "link/StcFrame.h"
#include "link/StcLink.h"

using namespace stc;
using namespace stctest;

// ---------------------------------------------------------------- CRC

TEST(crc_check_value) {
    const char* s = "123456789";
    CHECK_EQ(crc16(reinterpret_cast<const uint8_t*>(s), 9), 0x29B1);
    uint16_t c = kCrcInit;
    for (int i = 0; i < 9; ++i) c = crc16Update(c, static_cast<uint8_t>(s[i]));
    CHECK_EQ(c, 0x29B1);
    CHECK_EQ(crc16(nullptr, 0), 0xFFFF);
}

// ---------------------------------------------------------------- COBS

static Bytes cobs(const Bytes& in) {
    Bytes out(cobsMaxEncoded(in.size()));
    size_t n = cobsEncode(in.data(), in.size(), out.data(), out.size());
    out.resize(n);
    return out;
}

static Bytes seqBytes(int from, int to) {
    Bytes b;
    for (int i = from; i <= to; ++i) b.push_back(static_cast<uint8_t>(i));
    return b;
}

TEST(cobs_known_vectors) {
    CHECK_STR(hex(cobs({})), "01");
    CHECK_STR(hex(cobs({0x00})), "0101");
    CHECK_STR(hex(cobs({0x00, 0x00})), "010101");
    CHECK_STR(hex(cobs({0x11, 0x22, 0x00, 0x33})), "0311220233");
    CHECK_STR(hex(cobs({0x11, 0x22, 0x33, 0x44})), "0511223344");
    CHECK_STR(hex(cobs({0x11, 0x00, 0x00, 0x00})), "0211010101");
    Bytes b254 = seqBytes(1, 254);  // 01..FE
    Bytes e = {0xFF};
    e.insert(e.end(), b254.begin(), b254.end());
    CHECK(cobs(b254) == e);
    Bytes z = {0x00};
    z.insert(z.end(), b254.begin(), b254.end());  // 00 01..FE
    Bytes ez = {0x01, 0xFF};
    ez.insert(ez.end(), b254.begin(), b254.end());
    CHECK(cobs(z) == ez);
    Bytes b255 = seqBytes(1, 255);  // 01..FF
    Bytes e255 = {0xFF};
    e255.insert(e255.end(), b254.begin(), b254.end());
    e255.push_back(0x02);
    e255.push_back(0xFF);
    CHECK(cobs(b255) == e255);
    // fits exactly / does not fit
    uint8_t small[4];
    CHECK_EQ(cobsEncode(b254.data(), 4, small, 4), 0u);
    CHECK_EQ(cobsEncode(b254.data(), 3, small, 4), 4u);
}

static bool streamDecode(const Bytes& enc, Bytes& out) {
    CobsDecoder d;
    d.reset();
    for (uint8_t b : enc)
        if (d.push(b) != CobsDecoder::NONE) return false;
    if (d.push(0) != CobsDecoder::FRAME) return false;
    out.assign(d.data(), d.data() + d.size());
    return true;
}

TEST(cobs_round_trips) {
    std::mt19937 rng(1);
    const size_t lens[] = {0, 1, 2, 253, 254, 255, 256, 508, 509, 1000, 2048, 2052};
    for (size_t len : lens) {
        for (int pattern = 0; pattern < 4; ++pattern) {
            Bytes in(len);
            for (size_t i = 0; i < len; ++i) {
                switch (pattern) {
                case 0: in[i] = 0; break;
                case 1: in[i] = static_cast<uint8_t>(1 + i % 255); break;
                case 2: in[i] = static_cast<uint8_t>(rng()); break;
                default: in[i] = (i % 254 == 253) ? 0 : 0xAA; break;
                }
            }
            if (len == 0 && pattern) continue;
            Bytes e = cobs(in);
            CHECK(e.size() <= cobsMaxEncoded(len));
            for (uint8_t b : e) CHECK(b != 0);
            Bytes out;
            if (len <= CobsDecoder::kCapacity) {
                CHECK(streamDecode(e, out));
                CHECK(out == in);
            }
            Bytes out2(len + 8);
            int n = cobsDecode(e.data(), e.size(), out2.data(), out2.size());
            CHECK_EQ(n, static_cast<int>(len));
            out2.resize(n < 0 ? 0 : n);
            CHECK(out2 == in);
        }
    }
}

TEST(cobs_garbage_resync) {
    std::mt19937 rng(7);
    CobsDecoder d;
    d.reset();
    // Garbage: random bytes with zeros in between. Whatever comes out, the decoder must then decode a good frame.
    for (int i = 0; i < 5000; ++i) d.push(static_cast<uint8_t>(rng() % 7 == 0 ? 0 : rng()));
    d.push(0);  // end whatever was in progress
    Bytes in = {1, 2, 0, 3, 4, 0, 0};
    Bytes e = cobs(in);
    Bytes out;
    CHECK(streamDecode(e, out));
    CHECK(out == in);
    // A block cut short by the delimiter is a framing error.
    d.reset();
    d.push(0x05);
    d.push(0x11);
    CHECK_EQ(d.push(0), CobsDecoder::ERROR);
    // Empty frames are ignored.
    CHECK_EQ(d.push(0), CobsDecoder::NONE);
    // Over-long: more than the capacity.
    d.reset();
    CobsDecoder::Result r = CobsDecoder::NONE;
    for (int i = 0; i < 3000; ++i) r = d.push(static_cast<uint8_t>(i % 254 == 0 ? 0xFF : 0x41));
    CHECK_EQ(r, CobsDecoder::NONE);
    CHECK_EQ(d.push(0), CobsDecoder::OVERLONG);
    CHECK(streamDecode(e, out));
    CHECK(out == in);
}

// ---------------------------------------------------------------- framing, codec

TEST(frame_round_trip_and_crc) {
    Bytes payload = {0x00, 0x01, 0x00, 0xFF, 0x7E};
    uint8_t wire[64];
    size_t n = frameEncode(0x10, 0x22, payload.data(), payload.size(), wire, sizeof wire);
    CHECK(n > 0);
    CHECK_EQ(wire[n - 1], 0);
    auto frames = parseFrames(Bytes(wire, wire + n));
    CHECK_EQ(frames.size(), 1u);
    CHECK(frames[0].ok);
    CHECK_EQ(frames[0].id, 0x10);
    CHECK_EQ(frames[0].seq, 0x22);
    CHECK(frames[0].payload == payload);
    // body: id seq payload crc_lo crc_hi
    uint8_t body[16];
    int bn = cobsDecode(wire, n - 1, body, sizeof body);
    CHECK_EQ(bn, 9);
    uint16_t crc = crc16(body, 7);
    CHECK_EQ(body[7], crc & 0xFF);
    CHECK_EQ(body[8], crc >> 8);
    FrameView v;
    body[3] ^= 1;
    CHECK(frameParse(body, 9, v) == FrameStatus::BAD_CRC);
    CHECK(frameParse(body, 3, v) == FrameStatus::TOO_SHORT);
    // too long a payload is refused
    Bytes big(kMaxPayload + 1);
    Bytes w2(frameMaxWire(big.size()) + 8);
    CHECK_EQ(frameEncode(1, 0, big.data(), big.size(), w2.data(), w2.size()), 0u);
    Bytes max(kMaxPayload, 0);
    CHECK(frameEncode(1, 0, max.data(), max.size(), w2.data(), w2.size()) > 0);
    CHECK(frameEncode(1, 0, max.data(), max.size(), w2.data(), w2.size()) <= kMaxFrameWire);
}

TEST(reader_writer) {
    uint8_t buf[64];
    Writer w(buf, sizeof buf);
    w.u8(0xAB);
    w.i8(-2);
    w.u16(0x1234);
    w.i16(-300);
    w.u32(0xDEADBEEF);
    w.i32(-70000);
    w.str("hello");
    w.str(nullptr);
    CHECK(w.ok());
    CHECK_EQ(w.size(), 1u + 1 + 2 + 2 + 4 + 4 + 6 + 1);
    Reader r(buf, w.size());
    CHECK_EQ(r.u8(), 0xAB);
    CHECK_EQ(r.i8(), -2);
    CHECK_EQ(r.u16(), 0x1234);
    CHECK_EQ(r.i16(), -300);
    CHECK_EQ(r.u32(), 0xDEADBEEFu);
    CHECK_EQ(r.i32(), -70000);
    char s[4];
    CHECK_EQ(r.str(s, sizeof s), 3u);  // truncated
    CHECK_STR(s, "hel");
    char e[8];
    CHECK_EQ(r.str(e, sizeof e), 0u);
    CHECK_STR(e, "");
    CHECK(r.ok());
    CHECK_EQ(r.remaining(), 0u);
    CHECK_EQ(r.u8(), 0);
    CHECK(r.error());
    // non-printable bytes become '?'
    uint8_t np[] = {3, 'a', 0x01, 0xC3};
    Reader r2(np, sizeof np);
    char t[8];
    r2.str(t, sizeof t);
    CHECK_STR(t, "a??");
    // LF: kept only by strMultiline (DIALOG.text, PAGE_TEXT.text/text2, TOAST.text), '?' everywhere else
    uint8_t lf[] = {5, 'a', 0x0A, 'b', 0x0D, 0x09, 5, 'a', 0x0A, 'b', 0x0D, 0x09};
    Reader r4(lf, sizeof lf);
    char m1[8], m2[8];
    r4.strMultiline(m1, sizeof m1);
    r4.str(m2, sizeof m2);
    CHECK(r4.ok());
    CHECK_STR(m1, "a\nb??");
    CHECK_STR(m2, "a?b??");
    // string longer than the data
    uint8_t bad[] = {10, 'a', 'b'};
    Reader r3(bad, sizeof bad);
    char u[8] = "xxx";
    r3.str(u, sizeof u);
    CHECK(r3.error());
    CHECK_STR(u, "");
    // writer overflow
    uint8_t small[3];
    Writer w2(small, sizeof small);
    w2.u16(1);
    w2.u16(2);
    CHECK(!w2.ok());
    CHECK_EQ(w2.size(), 2u);
    // long strings are cut at 255
    std::string longs(300, 'x');
    uint8_t lb[300];
    Writer w3(lb, sizeof lb);
    w3.str(longs.c_str());
    CHECK(w3.ok());
    CHECK_EQ(lb[0], 255);
    CHECK_EQ(w3.size(), 256u);
}

// ---------------------------------------------------------------- session

// Records handler calls (used instead of the model for some tests).
struct RecHandler : StcMessageHandler {
    int starts = 0, ends = 0, msgs = 0;
    SessionEndReason lastEnd = SessionEndReason::TIMEOUT;
    uint8_t lastId = 0;
    bool failNext = false;
    void onSessionStart() override { ++starts; }
    void onSessionEnd(SessionEndReason r) override {
        ++ends;
        lastEnd = r;
    }
    void onMessage(Msg id, Reader& r) override {
        ++msgs;
        lastId = static_cast<uint8_t>(id);
        if (failNext) {
            r.fail();
            failNext = false;
        }
    }
};

struct LinkRig {
    FakePort port;
    StcLink link;
    RecHandler h;
    uint8_t seq = 0;
    uint32_t now = 5000;
    LinkRig() {
        DeviceInfo info{Caps::PADS | Caps::DISPLAY_ | Caps::JOG, 0x01020304u, "1.2.3", "abc"};
        link.begin(port.transport(), info);
        link.setHandler(&h);
    }
    void frame(uint8_t id, const Bytes& p, int seqOverride = -1) {
        uint8_t s = seqOverride >= 0 ? static_cast<uint8_t>(seqOverride) : seq;
        uint8_t wire[kMaxFrameWire];
        size_t n = frameEncode(id, s, p.data(), p.size(), wire, sizeof wire);
        port.toDevice.insert(port.toDevice.end(), wire, wire + n);
        seq = static_cast<uint8_t>(s + 1);
    }
    void raw(const Bytes& b) { port.toDevice.insert(port.toDevice.end(), b.begin(), b.end()); }
    void poll(uint32_t adv = 1) {
        now += adv;
        link.poll(now);
    }
    void hello(uint8_t major = 1, uint8_t s = 0x55) {
        frame(1, enc("HELLO", {I(major), I(7), S("SuperTracker"), S("2.0")}), s);
        poll();
    }
    std::vector<Frame> take() {
        auto f = parseFrames(port.fromDevice);
        port.fromDevice.clear();
        return f;
    }
};

TEST(session_hello_ack) {
    LinkRig r;
    CHECK(!r.link.sessionActive());
    CHECK(!r.link.send(Msg::LOG, nullptr, 0));
    r.hello();
    CHECK(r.link.sessionActive());
    CHECK_EQ(r.h.starts, 1);
    CHECK_STR(r.link.hostName(), "SuperTracker");
    CHECK_STR(r.link.hostVersion(), "2.0");
    CHECK_EQ(r.link.hostProtoMinor(), 7);
    auto f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK(f[0].ok);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::HELLO_ACK));
    CHECK_EQ(f[0].seq, 0);
    Bytes want = enc("HELLO_ACK", {I(kProtoMajor), I(kProtoMinor), I(Caps::PADS | Caps::DISPLAY_ | Caps::JOG),
                                   I(kMaxPayload), I(0x01020304), S("1.2.3"), S("abc")});
    CHECK_STR(hex(f[0].payload), hex(want));
    // following frames count from 1
    CHECK(r.link.send(Msg::LOG, enc("LOG", {I(1), S("x")}).data(), 3));
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_EQ(f[0].seq, 1);
}

TEST(session_host_minor_0_to_6_accepted) {
    // protocol 1.6 (VIEW_OVERVIEW / PATTERN_NOTES): a host speaking 1.0 .. 1.6 is accepted, only the major must match
    CHECK_EQ(kProtoMinor, 6);
    for (uint8_t minor = 0; minor <= 6; ++minor) {
        LinkRig r;
        r.frame(1, enc("HELLO", {I(1), I(minor), S("SuperTracker"), S("2.0")}), 0x55);
        r.poll();
        CHECK(r.link.sessionActive());
        CHECK(!r.link.versionMismatch());
        CHECK_EQ(r.link.hostProtoMinor(), minor);
        auto f = r.take();
        CHECK_EQ(Host::count(f, Msg::HELLO_ACK), 1);
        CHECK_EQ(Host::only(f, Msg::HELLO_ACK).payload[1], 6);
    }
}

TEST(session_version_mismatch) {
    LinkRig r;
    r.hello(2);
    CHECK(!r.link.sessionActive());
    CHECK(r.link.versionMismatch());
    CHECK(r.link.state() == SessionState::VERSION_MISMATCH);
    CHECK_EQ(r.h.starts, 0);
    auto f = r.take();
    CHECK_EQ(Host::count(f, Msg::HELLO_ACK), 1);
    CHECK_EQ(Host::only(f, Msg::HELLO_ACK).payload[0], kProtoMajor);
    // nothing else is answered
    r.frame(3, enc("PING", {I(42)}));
    r.poll();
    CHECK_EQ(r.take().size(), 0u);
    CHECK_EQ(r.h.msgs, 0);
    // times out to IDLE, mismatch stays latched
    r.poll(kSessionTimeoutMs);
    CHECK(r.link.state() == SessionState::IDLE);
    CHECK(r.link.versionMismatch());
    // a matching HELLO starts a session
    r.hello(1);
    CHECK(r.link.sessionActive());
    CHECK(!r.link.versionMismatch());
    CHECK_EQ(r.h.starts, 1);
}

TEST(session_ping_pong_timeout_bye) {
    LinkRig r;
    r.hello();
    r.take();
    r.frame(3, enc("PING", {I(0xCAFEBABE)}));
    r.poll();
    auto f = r.take();
    Frame p = Host::only(f, Msg::PONG);
    CHECK_STR(hex(p.payload), hex(enc("PONG", {I(0xCAFEBABE), I(r.now)})));
    // 2999 ms of silence is fine, 3000 ends the session
    r.poll(kSessionTimeoutMs - 1);
    CHECK(r.link.sessionActive());
    r.frame(3, enc("PING", {I(1)}));
    r.poll(1);
    r.poll(kSessionTimeoutMs - 1);
    CHECK(r.link.sessionActive());
    r.poll(1);
    CHECK(!r.link.sessionActive());
    CHECK_EQ(r.h.ends, 1);
    CHECK(r.h.lastEnd == SessionEndReason::TIMEOUT);
    CHECK_EQ(r.link.counters().timeouts, 1u);
    // BYE from the host
    r.hello();
    r.frame(5, enc("BYE", {I(0)}));
    r.poll();
    CHECK(!r.link.sessionActive());
    CHECK(r.h.lastEnd == SessionEndReason::HOST_BYE);
    // BYE from the device
    r.hello();
    r.take();
    r.link.bye(ByeReason::FIRMWARE_UPDATE);
    CHECK(!r.link.sessionActive());
    CHECK(r.h.lastEnd == SessionEndReason::LOCAL_BYE);
    f = r.take();
    CHECK_STR(hex(Host::only(f, Msg::BYE).payload), hex(enc("BYE", {I(3)})));
    // a new HELLO in a session restarts it
    r.hello();
    r.hello();
    CHECK(r.h.lastEnd == SessionEndReason::NEW_HELLO);
    CHECK(r.link.sessionActive());
}

TEST(session_errors_and_resync) {
    LinkRig r;
    r.hello();
    r.take();
    // bad CRC
    uint8_t wire[64];
    Bytes ping = enc("PING", {I(9)});
    size_t n = frameEncode(3, r.seq, ping.data(), ping.size(), wire, sizeof wire);
    wire[2] ^= 0x01;  // a payload byte (no zero introduced: COBS data byte flipped)
    if (wire[2] == 0) wire[2] = 0x02;
    r.raw(Bytes(wire, wire + n));
    r.poll();
    auto f = r.take();
    CHECK_EQ(f.size(), 2u);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::ERROR));
    CHECK_EQ(f[0].payload[0], static_cast<uint8_t>(ErrorCode::CRC));
    CHECK_EQ(f[1].id, static_cast<uint8_t>(Msg::RESYNC));
    CHECK_EQ(f[1].payload.size(), 0u);
    CHECK_EQ(r.link.counters().crcErrors, 1u);
    // further errors within a second are not reported again
    r.raw(Bytes(wire, wire + n));
    r.poll(10);
    CHECK_EQ(r.take().size(), 0u);
    CHECK_EQ(r.link.counters().crcErrors, 2u);
    // after a second they are
    r.poll(kResyncIntervalMs);
    r.raw({0x05, 0x11, 0x00});  // COBS block cut short: framing
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 2u);
    CHECK_EQ(f[0].payload[0], static_cast<uint8_t>(ErrorCode::FRAMING));
    CHECK_EQ(f[1].id, static_cast<uint8_t>(Msg::RESYNC));
    // over-long frame
    r.hello();
    r.take();
    Bytes big(3000, 0x41);
    r.raw(big);
    r.raw({0});
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 2u);
    CHECK_EQ(f[0].payload[0], static_cast<uint8_t>(ErrorCode::OVERFLOW_));
    CHECK_EQ(r.link.counters().overlongErrors, 1u);
    CHECK(r.link.sessionActive());
    // a good frame right after still works
    r.frame(3, enc("PING", {I(5)}));
    r.poll();
    CHECK_EQ(Host::count(r.take(), Msg::PONG), 1);
}

TEST(session_sequence_gap) {
    LinkRig r;
    r.hello(1, 200);  // HELLO's seq restarts the count: next expected 201
    r.take();
    r.frame(3, enc("PING", {I(1)}));  // seq 201
    r.poll();
    CHECK_EQ(Host::count(r.take(), Msg::PONG), 1);
    r.frame(3, enc("PING", {I(2)}), 205);  // gap: expected 202
    r.poll();
    auto f = r.take();
    CHECK_EQ(f.size(), 3u);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::ERROR));
    CHECK_STR(hex(f[0].payload), hex(enc("ERROR", {I(3), I(3), I((202 << 8) | 205)})));
    CHECK_EQ(f[1].id, static_cast<uint8_t>(Msg::RESYNC));
    CHECK_EQ(f[2].id, static_cast<uint8_t>(Msg::PONG));  // the frame itself was valid and is handled
    CHECK_EQ(r.link.counters().seqErrors, 1u);
    // the count continues from the received frame; wrap 255 -> 0
    r.frame(3, enc("PING", {I(3)}), 255);
    r.poll(kResyncIntervalMs + 1);
    r.take();
    r.frame(3, enc("PING", {I(4)}));  // seq 0
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::PONG));
}

TEST(session_unknown_and_bad_payload) {
    LinkRig r;
    r.hello();
    r.take();
    r.frame(200, {1, 2, 3});
    r.frame(200, {1, 2, 3});
    r.frame(static_cast<uint8_t>(Msg::CURSOR), {0});  // a device-to-host id from the host: unknown too
    r.poll();
    auto f = r.take();
    CHECK_EQ(f.size(), 2u);
    CHECK_STR(hex(f[0].payload), hex(enc("ERROR", {I(4), I(200), I(0)})));
    CHECK_STR(hex(f[1].payload), hex(enc("ERROR", {I(4), I(49), I(0)})));
    CHECK_EQ(r.h.msgs, 0);
    // handler marks the payload malformed -> BAD_PAYLOAD, no RESYNC
    r.h.failNext = true;
    r.frame(static_cast<uint8_t>(Msg::PROJECT), {1});
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_STR(hex(f[0].payload), hex(enc("ERROR", {I(5), I(16), I(0)})));
    CHECK_EQ(r.h.msgs, 1);
    // truncated PING
    r.frame(3, {1, 2});
    r.poll();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_EQ(f[0].payload[0], static_cast<uint8_t>(ErrorCode::BAD_PAYLOAD));
    // a new session reports unknown ids again
    r.hello();
    r.take();
    r.frame(200, {});
    r.poll();
    CHECK_EQ(Host::count(r.take(), Msg::ERROR), 1);
}

TEST(session_idle_frames_get_resync) {
    LinkRig r;
    r.frame(3, enc("PING", {I(1)}));
    r.poll();
    auto f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::RESYNC));
    r.frame(3, enc("PING", {I(1)}));
    r.poll(10);
    CHECK_EQ(r.take().size(), 0u);  // rate limited
    r.frame(3, enc("PING", {I(1)}));
    r.poll(kResyncIntervalMs);
    CHECK_EQ(r.take().size(), 1u);
    CHECK_EQ(r.h.msgs, 0);
    // errors while idle are not reported
    r.raw({0x05, 0x11, 0x00});
    r.poll(kResyncIntervalMs);
    CHECK_EQ(r.take().size(), 0u);
}

TEST(tx_ring_back_pressure) {
    LinkRig r;
    r.hello();
    r.take();
    r.port.writeBudget = 0;  // the port accepts nothing
    Bytes p(500, 0x5A);
    int queued = 0;
    while (r.link.send(Msg::LOG, p.data(), static_cast<uint16_t>(p.size()))) ++queued;
    CHECK(queued >= 7);
    CHECK(queued <= static_cast<int>(kTxRingSize / 500));
    CHECK_EQ(r.link.counters().txDropped, 1u);
    CHECK(!r.link.canSend(500));
    CHECK(r.link.canSend(0) || r.link.txFree() < frameMaxWire(0));
    r.poll();  // nothing goes out, nothing blocks
    CHECK_EQ(r.port.fromDevice.size(), 0u);
    // drain in small chunks
    r.port.writeBudget = -1;
    r.port.chunkLimit = 7;
    for (int i = 0; i < 2000 && r.link.txUsed(); ++i) r.link.flush();
    CHECK_EQ(r.link.txUsed(), 0u);
    auto f = r.take();
    CHECK_EQ(static_cast<int>(f.size()), queued);
    for (size_t i = 0; i < f.size(); ++i) {
        CHECK(f[i].ok);
        CHECK_EQ(f[i].seq, static_cast<uint8_t>(1 + i));
        CHECK(f[i].payload == p);
    }
    // the dropped frame did not use a sequence number
    CHECK(r.link.send(Msg::LOG, p.data(), 10));
    r.link.flush();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK_EQ(f[0].seq, static_cast<uint8_t>(1 + queued));
    // payload over the maximum is refused
    Bytes big(kMaxPayload + 1);
    CHECK(!r.link.send(Msg::LOG, big.data(), static_cast<uint16_t>(big.size())));
    // a frame of the maximum size fits
    Bytes max(kMaxPayload, 0);
    CHECK(r.link.send(Msg::LOG, max.data(), kMaxPayload));
    r.link.flush();
    f = r.take();
    CHECK_EQ(f.size(), 1u);
    CHECK(f[0].ok);
    CHECK_EQ(f[0].payload.size(), static_cast<size_t>(kMaxPayload));
}

TEST(tx_hello_mid_frame_terminates_partial) {
    LinkRig r;
    r.hello();
    r.take();
    Bytes p(300, 0x33);
    CHECK(r.link.send(Msg::LOG, p.data(), 300));
    r.port.writeBudget = 100;  // only part of the frame goes out
    r.link.flush();
    r.port.writeBudget = -1;
    r.hello();  // new session: the unsent rest is dropped, a 0x00 closes the cut frame
    auto f = r.take();
    CHECK_EQ(f.size(), 2u);
    CHECK(!f[0].ok);  // the cut frame
    CHECK(f[1].ok);
    CHECK_EQ(f[1].id, static_cast<uint8_t>(Msg::HELLO_ACK));
}

TEST(rx_byte_at_a_time_and_budget) {
    LinkRig r;
    r.port.readChunk = 1;
    r.hello();
    r.take();
    for (int i = 0; i < 50; ++i) r.frame(3, enc("PING", {I(i)}));
    for (int i = 0; i < 20; ++i) r.poll();
    CHECK_EQ(Host::count(r.take(), Msg::PONG), 50);
    CHECK_EQ(r.link.counters().seqErrors, 0u);
}

TEST(generated_tables_consistent) {
    for (int i = 0; i < kMsgCount; ++i) {
        const LMsg& m = kMsgs[i];
        CHECK_STR(msgName(m.id), m.name);
        bool h2d = std::string(m.dir) != "d2h";
        bool d2h = std::string(m.dir) != "h2d";
        CHECK_EQ(msgIsHostToDevice(m.id), h2d);
        CHECK_EQ(msgIsDeviceToHost(m.id), d2h);
    }
    CHECK_STR(msgName(250), "?");
    CHECK_EQ(kCellWriteSize, 17);
    CHECK_EQ(msgFixedSize(static_cast<uint8_t>(Msg::RANGE_OP)), 17);
}
