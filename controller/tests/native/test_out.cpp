// Tests of the outbound builders (StcOut): every device-to-host message is built with random values by its
// typed builder and compared byte for byte with the generic encoder driven by protocol.json's layout.
#include <cstring>
#include <random>
#include <set>

#include "OutDispatch.h"
#include "TestMain.h"
#include "TestSupport.h"

using namespace stc;
using namespace stctest;

static std::unique_ptr<Host> session() {
    auto h = Host::make();
    h->hello();
    h->take();
    return h;
}

TEST(out_every_builder_matches_layout) {
    std::mt19937 rng(2024);
    auto h = session();
    std::set<std::string> covered;
    for (int round = 0; round < 60; ++round) {
        for (int i = 0; i < kMsgCount; ++i) {
            const LMsg& m = kMsgs[i];
            if (std::string(m.dir) == "h2d") continue;
            Vals v = randomVals(m, rng, round % 10 == 0 ? 40 : 6);
            Bytes want;
            std::string err;
            CHECK(encodeGeneric(m, v, want, &err));
            if (want.size() > kMaxPayload) continue;
            int r = callBuilder(h->model.out, h->link, m.id, v);
            if (r == kNotABuilder) continue;  // session messages: tested in test_link
            CHECK(r == 1);
            h->link.flush();
            auto f = h->take();
            CHECK_EQ(f.size(), 1u);
            if (f.size() != 1) continue;
            CHECK(f[0].ok);
            CHECK_EQ(f[0].id, m.id);
            if (f[0].payload != want) {
                std::printf("  %s: got %s want %s\n", m.name, hex(f[0].payload).c_str(), hex(want).c_str());
                CHECK(f[0].payload == want);
            }
            covered.insert(m.name);
            if (m.id == static_cast<uint8_t>(Msg::BYE)) {  // BYE ends the session: start a new one
                h->hello();
                h->take();
            }
        }
    }
    // every device-to-host message except the session ones has a typed builder
    for (int i = 0; i < kMsgCount; ++i) {
        const LMsg& m = kMsgs[i];
        if (std::string(m.dir) == "h2d") continue;
        std::string n = m.name;
        if (n == "HELLO_ACK" || n == "PONG" || n == "ERROR" || n == "RESYNC" || n == "BYE") continue;
        if (!covered.count(n)) std::printf("  no builder test for %s\n", m.name);
        CHECK(covered.count(n) == 1);
    }
}

TEST(out_hand_written_expectations) {
    auto h = session();
    StcOut& o = h->model.out;
    CHECK(o.sendTransportOp(TransportOp::PLAY_SELECTION, 4, -1));
    CHECK(o.sendNote(true, 12, 0xFF, 0, 0xFFFF, 0xFFFF));
    CHECK(o.sendParamTurn(0x1234, 0x05, -3, Mods::SHIFT, 9));
    CHECK(o.sendCommand("undo"));
    CHECK(o.sendRangeOp({0x0102, RangeOp::TRANSPOSE, 1, 2, 3, 4, CellBits::NOTE, 12, 0, 7}));
    CHECK(o.sendSongRangeOp(SongRangeOp::PASTE, 3, 1, 0x0104, 47));
    h->link.flush();
    auto f = h->take();
    CHECK_EQ(f.size(), 6u);
    CHECK_STR(hex(f[0].payload), "08" "04000000" "ffffffff");
    CHECK_STR(hex(f[1].payload), "01" "0c" "ff" "00" "ffff" "ffff");
    CHECK_STR(hex(f[2].payload), "3412" "05" "fdff" "01" "09");
    CHECK_STR(hex(f[3].payload), "04" "756e646f");
    CHECK_STR(hex(f[4].payload), "0201" "07" "0100" "0200" "0300" "0400" "01" "0c00" "0000" "07");
    CHECK_EQ(f[5].id, static_cast<uint8_t>(Msg::SONG_RANGE_OP));
    CHECK_STR(hex(f[5].payload), "02" "0300" "0100" "0401" "2f00");
    // no session: builders return false
    h->link.bye(ByeReason::QUIT);
    CHECK(!o.sendCommand("redo"));
}

TEST(out_step_write_split) {
    auto h = session();
    std::vector<CellWrite> w(250);
    for (size_t i = 0; i < w.size(); ++i) {
        std::memset(&w[i], 0, sizeof w[i]);
        w[i].track = static_cast<uint16_t>(i % 16);
        w[i].row = static_cast<uint16_t>(i);
        w[i].setMask = CellBits::NOTE;
        w[i].note = static_cast<uint8_t>(i % 128);
    }
    CHECK(h->model.out.sendStepWrite(3, 44, w.data(), w.size()));
    h->link.flush();
    auto f = h->take();
    CHECK_EQ(f.size(), 3u);
    size_t total = 0;
    for (auto& fr : f) {
        CHECK_EQ(fr.id, static_cast<uint8_t>(Msg::STEP_WRITE));
        CHECK(fr.payload.size() <= kMaxPayload);
        CHECK_EQ(fr.payload[2], 44);  // same gesture in every part
        total += fr.payload[3];
        CHECK_EQ(fr.payload.size(), 4u + fr.payload[3] * kCellWriteSize);
    }
    CHECK_EQ(total, 250u);
    CHECK_EQ(f[0].payload[3], kMaxCellWritesPerMessage);
}

TEST(out_cursor_coalescing) {
    auto h = session();
    StcOut& o = h->model.out;
    CursorState c{1, 0, 0, 0, 1, 0xFFFF, 0, 0, 0};
    o.cursorChanged(c);  // first: at once
    h->link.flush();
    CHECK_EQ(Host::count(h->take(), Msg::CURSOR), 1);
    // 20 moves within 100 ms (5 ms apart): at most 30/s -> 3 or 4 sends, the last state last
    int sent = 0;
    for (int i = 1; i <= 20; ++i) {
        c.row = static_cast<uint16_t>(i);
        o.cursorChanged(c);
        h->poll(5);
        sent += Host::count(h->take(), Msg::CURSOR);
    }
    CHECK(sent >= 2 && sent <= 4);
    h->poll(40);
    auto f = h->take();
    int last = Host::count(f, Msg::CURSOR);
    CHECK(last <= 1);
    CHECK(!o.cursorPending());
    // the final state went out
    CHECK_EQ(o.lastCursor().row, 20);
    // unchanged state is not sent again
    o.cursorChanged(c);
    h->poll(100);
    CHECK_EQ(Host::count(h->take(), Msg::CURSOR), 0);
    // when the ring is full the state stays pending and goes out later
    h->port.writeBudget = 0;
    Bytes big(2000, 1);
    while (h->link.send(Msg::LOG, big.data(), 2000)) {
    }
    while (h->link.send(Msg::LOG, big.data(), 1)) {
    }
    c.row = 77;
    h->poll(100);
    o.cursorChanged(c);
    CHECK(o.cursorPending());
    h->port.writeBudget = -1;
    h->poll(1);   // drains
    h->poll(50);  // retries
    f = h->take();
    CHECK(!o.cursorPending());
    Frame cf;
    for (auto& fr : f)
        if (fr.id == static_cast<uint8_t>(Msg::CURSOR)) cf = fr;
    CHECK(cf.ok);
    CHECK_STR(hex(cf.payload), hex(enc("CURSOR", {I(1), I(0), I(77), I(0), I(1), I(0xFFFF), I(0), I(0), I(0)})));
}

TEST(out_list_select_coalescing) {
    auto h = session();
    StcOut& o = h->model.out;
    for (int i = 0; i < 10; ++i) {
        o.listSelectChanged(9, 1, static_cast<uint32_t>(i), 0);
        o.listSelectChanged(9, 2, static_cast<uint32_t>(100 + i), Mods::SHIFT);
        h->poll(5);
    }
    h->poll(60);
    auto f = h->take();
    std::vector<Frame> l1, l2;
    for (auto& fr : f)
        if (fr.id == static_cast<uint8_t>(Msg::LIST_SELECT)) (fr.payload[2] == 1 ? l1 : l2).push_back(fr);
    CHECK(l1.size() >= 2 && l1.size() <= 3);
    CHECK(l2.size() >= 2 && l2.size() <= 3);
    CHECK_STR(hex(l1.back().payload), hex(enc("LIST_SELECT", {I(9), I(1), I(9), I(0)})));
    CHECK_STR(hex(l2.back().payload), hex(enc("LIST_SELECT", {I(9), I(2), I(109), I(Mods::SHIFT)})));
}
