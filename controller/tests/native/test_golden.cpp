// Cross-check with the desktop side's codec: golden frames written by the JavaScript codec
// (docs/polyend/golden-frames.json in the SuperTracker repo), converted to golden_gen.h by golden_to_cpp.py.
//   host-to-device: fed to a real link + model in a session; must decode without ERROR; a few fields re-checked
//   device-to-host: built with the typed builders from the frame's field values; bytes must match
//   both: when field values are given, the generic layout encoder must reproduce the payload
#include <cstdio>
#include <cstring>

#include "OutDispatch.h"
#include "TestMain.h"
#include "TestSupport.h"
#include "golden_gen.h"

using namespace stc;
using namespace stctest;

#if STC_GOLDEN_PRESENT

static Vals toVals(const stcgolden::GFrame& g) {
    Vals v;
    for (int i = 0; i < g.nvals; ++i) {
        const stcgolden::GV& x = g.vals[i];
        if (x.kind == 'i') v.push_back(I(x.i));
        else if (x.kind == 's') v.push_back(S(x.s));
        else v.push_back(B(Bytes(x.b, x.b + x.blen)));
    }
    return v;
}

static void prepareContext(Host& h, const stcgolden::GFrame& g, const Vals& v) {
    const LMsg* m = msgById(static_cast<uint8_t>(g.id));
    if (!m) return;
    std::string first = m->count ? m->fields[0].name : "";
    if (g.id == static_cast<int>(Msg::PAGE) && !v.empty()) {
        h.model.enterScreen(static_cast<Screen>(v[0].i), 0);
    } else if (first == "pageId" && !v.empty()) {
        h.model.enterScreen(Screen::INSTRUMENT, 0);
        h.send("PAGE", {I(static_cast<int>(Screen::INSTRUMENT)), I(v[0].i), I(1), I(PageFlags::HAS_WAVE), I(0), I(1),
                        I(0xFF), S("t"), S(""), I(0)});
    } else if ((g.id == static_cast<int>(Msg::PATTERN_CELLS) || g.id == static_cast<int>(Msg::PATTERN_END)) &&
               v.size() >= 2) {
        uint16_t ts = g.id == static_cast<int>(Msg::PATTERN_CELLS) ? static_cast<uint16_t>(v[2].i) : 0;
        uint8_t tc = g.id == static_cast<int>(Msg::PATTERN_CELLS) ? static_cast<uint8_t>(v[3].i) : 16;
        if (tc > 16) tc = 16;
        h.send("PATTERN_BEGIN", {I(v[0].i), I(v[1].i), I(256), I(ts), I(tc), S("g")});
    }
    h.poll();
    h.take();
}

static int g_cellsChecked = 0;

static void recheck(Host& h, const stcgolden::GFrame& g, const Vals& v) {
    StcModel& m = h.model;
    switch (static_cast<Msg>(g.id)) {
    case Msg::PROJECT:
        CHECK_EQ(m.project.bpm100, static_cast<uint32_t>(v[1].i));
        CHECK_EQ(m.project.activePattern, static_cast<uint16_t>(v[9].i));
        CHECK_STR(m.project.name, v[13].s.substr(0, kProjectNameLen));
        break;
    case Msg::TRANSPORT:
        CHECK_EQ(m.transport.row, static_cast<uint16_t>(v[2].i));
        CHECK_EQ(m.transport.bpm100, static_cast<uint32_t>(v[5].i));
        break;
    case Msg::TRACKS:
        if (v[2].i > 0 && v[0].i < kMaxTracks) CHECK_STR(m.track(static_cast<uint16_t>(v[0].i)) ? m.track(static_cast<uint16_t>(v[0].i))->name : "?", v[6].s.substr(0, kTrackNameLen));
        break;
    case Msg::PATTERN_BEGIN:
        CHECK_EQ(m.window.patternId, static_cast<uint16_t>(v[0].i));
        CHECK_EQ(m.window.rev, static_cast<uint16_t>(v[1].i));
        break;
    case Msg::PAGE:
        if (v[0].i >= kScreenCount) break;  // a screen this firmware does not know: dropped by design
        CHECK_EQ(m.page.pageId, static_cast<uint16_t>(v[1].i));
        CHECK_STR(m.page.title, v[7].s.substr(0, kTitleLen));
        break;
    case Msg::TOAST:
        if (v[0].i != static_cast<int>(ToastKind::HIDE)) CHECK_STR(m.toast.text, v[3].s.substr(0, kToastLen));
        break;
    case Msg::PATTERN_CELLS: {
        // the JS side's decoded cells, row by row, track by track
        uint16_t ts = static_cast<uint16_t>(v[2].i), tc = static_cast<uint16_t>(v[3].i), rs = static_cast<uint16_t>(v[4].i);
        for (int k = 0; k < g.cellCount && tc; ++k) {
            const int* e = g.cells + 10 * k;
            const Cell* c = m.cell(static_cast<uint16_t>(ts + k % tc), static_cast<uint16_t>(rs + k / tc));
            if (!c) continue;
            CHECK_EQ(c->empty(), e[0] == 0);
            if (!e[0]) continue;
            if (c->has(CellBits::NOTE)) CHECK_EQ(c->note, e[1]);
            if (c->has(CellBits::INSTR)) CHECK_EQ(c->instr, e[2]);
            if (c->has(CellBits::FX1)) { CHECK_EQ(c->fx1Type, e[3]); CHECK_EQ(c->fx1Value, e[4]); }
            if (c->has(CellBits::FX2)) { CHECK_EQ(c->fx2Type, e[5]); CHECK_EQ(c->fx2Value, e[6]); }
            if (c->has(CellBits::VEL)) CHECK_EQ(c->vel, e[7]);
            if (c->has(CellBits::MICRO)) CHECK_EQ(c->micro, e[8]);
            CHECK_EQ(c->has(CellBits::EXTRA), e[9] != 0);
            ++g_cellsChecked;
        }
        break;
    }
    case Msg::DIALOG:
        CHECK_STR(m.dialog.title, v[2].s.substr(0, kDialogTitleLen));
        CHECK_STR(m.dialog.text, v[3].s.substr(0, kDialogTextLen));  // LF kept (PROTOCOL.md section 9)
        break;
    case Msg::PAGE_TEXT:
        CHECK_STR(m.page.text, v[1].s.substr(0, kPageTextLen));
        CHECK_STR(m.page.text2, v[2].s.substr(0, kPageTextLen));
        break;
    case Msg::SCALES: {
        // start, total, count, names...: names beyond kMaxScaleNames are dropped, the rest cut to kScaleNameLen
        CHECK_EQ(m.scales.total, static_cast<uint8_t>(v[1].i));
        for (int k = 0; k < v[2].i; ++k) {
            int idx = static_cast<int>(v[0].i) + k;
            if (idx < kMaxScaleNames && idx < v[1].i) CHECK_STR(m.scales.names[idx], v[3 + k].s.substr(0, kScaleNameLen));
        }
        CHECK(m.scaleCount() <= kMaxScaleNames);
        CHECK(!m.synced());  // SCALES is not part of the burst
        break;
    }
    case Msg::LIST_INFO:
        if (v[1].i < kMaxLists) CHECK_EQ(m.page.lists[v[1].i].total, static_cast<uint32_t>(v[5].i));
        break;
    default: break;
    }
}

TEST(golden_frames) {
    std::printf("  golden: %d frames from %s (%d entries not usable)\n", stcgolden::kGoldenCount, STC_GOLDEN_PATH,
                stcgolden::kGoldenSkipped);
    CHECK(stcgolden::kGoldenCount > 0);
    int decoded = 0, built = 0, generic = 0;
    for (int i = 0; i < stcgolden::kGoldenCount; ++i) {
        const stcgolden::GFrame& g = stcgolden::kGolden[i];
        Bytes payload(g.payload, g.payload + g.len);
        const LMsg* lm = msgById(static_cast<uint8_t>(g.id));
        CHECK(lm != nullptr);
        if (!lm) continue;
        Vals v = toVals(g);
        if (g.nvals >= 0) {
            Bytes e;
            std::string err;
            bool ok = encodeGeneric(*lm, v, e, &err);
            if (!ok || e != payload) {
                std::printf("  golden %d %s: layout encoder %s (%s)\n", i, g.name, ok ? hex(e).c_str() : err.c_str(),
                            hex(payload).c_str());
                CHECK(false);
            }
            ++generic;
        } else if (g.note[0]) {
            std::printf("  golden %d %s: values not mapped (%s); payload checked only\n", i, g.name, g.note);
        }
        if (g.h2d) {
            auto h = Host::make();
            h->hello();
            h->take();
            if (g.nvals >= 0) prepareContext(*h, g, v);
            if (g.id == static_cast<int>(Msg::HELLO)) {
                h->sendFrame(static_cast<uint8_t>(g.id), payload);
                h->poll();
                CHECK(h->link.sessionActive() || h->link.versionMismatch());
                CHECK_EQ(Host::count(h->take(), Msg::HELLO_ACK), 1);
            } else {
                h->sendFrame(static_cast<uint8_t>(g.id), payload);
                h->poll();
                auto f = h->take();
                if (Host::count(f, Msg::ERROR)) {
                    std::printf("  golden %d %s: device answered ERROR\n", i, g.name);
                    CHECK(false);
                }
                if (g.id == static_cast<int>(Msg::PING)) CHECK_EQ(Host::count(f, Msg::PONG), 1);
                if (g.id == static_cast<int>(Msg::BYE)) CHECK(!h->link.sessionActive());
                if (g.nvals >= 0) recheck(*h, g, v);
            }
            ++decoded;
        }
        if (!g.h2d || g.id == static_cast<int>(Msg::BYE)) {
            if (g.nvals < 0) continue;
            auto h = Host::make();
            h->hello();
            h->take();
            int r = callBuilder(h->model.out, h->link, static_cast<uint8_t>(g.id), v);
            if (r == kNotABuilder) {
                if (g.id == static_cast<int>(Msg::PONG)) {  // PING token -> PONG(token, uptime)
                    h->now = static_cast<uint32_t>(v[1].i) - 1;
                    h->send("PING", {I(v[0].i)});
                    h->poll();
                    auto f = h->take();
                    CHECK_STR(hex(Host::only(f, Msg::PONG).payload), hex(payload));
                    ++built;
                }
                continue;
            }
            CHECK_EQ(r, 1);
            h->link.flush();
            auto f = h->take();
            Frame fr = Host::only(f, static_cast<Msg>(g.id));
            if (fr.payload != payload) {
                std::printf("  golden %d %s: built %s want %s\n", i, g.name, hex(fr.payload).c_str(), hex(payload).c_str());
                CHECK(false);
            }
            ++built;
        }
    }
    std::printf("  golden: %d decoded on the device side (%d pattern cells compared), %d built by the device builders, "
                "%d layout-checked\n", decoded, g_cellsChecked, built, generic);
}

#else

TEST(golden_frames) { std::printf("  golden frames: skipped (%s not found)\n", STC_GOLDEN_PATH); }

#endif
