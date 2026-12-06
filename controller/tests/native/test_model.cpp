// Tests of model/: every host-to-device message decoded into the model, malformed payloads, pattern cells,
// pages, overlays, local edits, formatting.
#include <cstring>
#include <random>

#include "TestMain.h"
#include "TestSupport.h"
#include "model/StcFormat.h"
#include "model/StcModel.h"

using namespace stc;
using namespace stctest;

static std::unique_ptr<Host> session() {
    auto h = Host::make();
    h->hello();
    h->take();
    return h;
}

// ---------------------------------------------------------------- global state

TEST(model_project_transport_sync) {
    auto h = session();
    CHECK(!h->model.synced());
    CHECK(h->model.takeDirty(Dirty::SESSION));
    h->send("PROJECT", {I(ProjectFlags::DIRTY | ProjectFlags::CLIPBOARD), I(12345), I(55), I(4), I(7), I(8), I(9), I(10),
                        I(11), I(0x0203), I(5), I(4), I(2), S("My Song")});
    h->poll();
    const ProjectState& p = h->model.project;
    CHECK(p.valid);
    CHECK_EQ(p.flags, ProjectFlags::DIRTY | ProjectFlags::CLIPBOARD);
    CHECK_EQ(p.bpm100, 12345u);
    CHECK_EQ(p.swing100, 55);
    CHECK_EQ(p.linesPerBeat, 4);
    CHECK_EQ(p.tsNum, 7);
    CHECK_EQ(p.tsDen, 8);
    CHECK_EQ(p.trackCount, 9);
    CHECK_EQ(p.instrumentCount, 10);
    CHECK_EQ(p.patternCount, 11);
    CHECK_EQ(p.activePattern, 0x0203);
    CHECK_EQ(p.currentInstrument, 5);
    CHECK_EQ(p.octave, 4);
    CHECK_EQ(p.editStep, 2);
    CHECK_STR(p.name, "My Song");
    CHECK(h->model.takeDirty(Dirty::ALL) & Dirty::PROJECT);
    CHECK_EQ(h->model.takeDirty(Dirty::PROJECT), 0u);

    h->send("TRANSPORT", {I(TransportFlags::PLAYING | TransportFlags::LOOP), I(7), I(31), I(2), I(0xFFFF), I(14000), I(1234)});
    h->poll();
    const TransportState& t = h->model.transport;
    CHECK(t.valid);
    CHECK_EQ(t.flags, TransportFlags::PLAYING | TransportFlags::LOOP);
    CHECK_EQ(t.patternId, 7);
    CHECK_EQ(t.row, 31);
    CHECK_EQ(t.songSlot, 2);
    CHECK_EQ(t.queuedPattern, 0xFFFF);
    CHECK_EQ(t.bpm100, 14000u);
    CHECK_EQ(t.seconds10, 1234u);
    CHECK(!h->model.synced());  // PROJECT + TRANSPORT only: the burst is not complete
    CHECK(h->model.takeDirty(Dirty::TRANSPORT));

    // truncated PROJECT: rejected whole, BAD_PAYLOAD
    Bytes pr = enc("PROJECT", {I(0), I(1), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), S("xx")});
    pr.pop_back();
    h->sendFrame(16, pr);
    h->poll();
    CHECK_STR(h->model.project.name, "My Song");
    auto f = h->take();
    CHECK_EQ(Host::only(f, Msg::ERROR).payload[0], static_cast<uint8_t>(ErrorCode::BAD_PAYLOAD));
    // extra trailing bytes are ignored
    Bytes pr2 = enc("PROJECT", {I(0), I(100), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), I(0), S("New")});
    pr2.push_back(0xEE);
    h->sendFrame(16, pr2);
    h->poll();
    CHECK_STR(h->model.project.name, "New");
    CHECK_EQ(h->take().size(), 0u);
    // a new HELLO clears the caches
    h->hello();
    CHECK(!h->model.project.valid);
    CHECK(!h->model.synced());
}

// PROTOCOL.md section 9: TRANSPORT and METERS are accepted in every state, also before FX_TABLE; synced() needs
// every message of the initial burst, in any order, and does not need a TRANSPORT after the others.
TEST(model_sync_needs_whole_burst) {
    auto h = session();
    h->send("TRANSPORT", {I(TransportFlags::PLAYING), I(3), I(17), I(0), I(0xFFFF), I(12600), I(5)});
    Bytes peaks = {10, 20, 30};
    h->send("METERS", {I(200), I(201), I(0), B(peaks)});
    h->poll();
    CHECK_EQ(Host::count(h->take(), Msg::ERROR), 0);
    CHECK(h->model.transport.valid);
    CHECK_EQ(h->model.transport.row, 17);
    CHECK_EQ(h->model.meterPeak(1), 20);
    CHECK(!h->model.synced());
    h->model.takeDirty(Dirty::ALL);
    h->send("FX_TABLE", {I(0), I(1), I(1), I(1), I('V'), I(0), I(0), I(127), I(100), S("Volume")});
    h->send("PROJECT", {I(0), I(12600), I(0), I(4), I(4), I(4), I(1), I(1), I(1), I(0), I(0), I(4), I(1), S("S")});
    h->send("TRACKS", {I(0), I(1), I(1), I(0), I(0), I(1), S("T1")});
    h->send("INSTRUMENTS", {I(0), I(1), I(1), I(1), I(0), S("I1")});
    h->send("PATTERNS", {I(0), I(1), I(1), I(0), I(64), I(0), I(0), S("P1")});
    h->send("SONG", {I(0), I(1), I(0xFFFF), I(0xFFFF), I(0), I(1), I(0)});
    h->poll();
    CHECK(!h->model.synced());
    CHECK_EQ(h->model.takeDirty(Dirty::SESSION), 0u);
    h->send("PAD_MAP", {I(0), I(1), B(Bytes(96, 0))});
    h->poll();
    CHECK(h->model.synced());
    CHECK(h->model.takeDirty(Dirty::SESSION));
    CHECK_EQ(Host::count(h->take(), Msg::ERROR), 0);
    // before HELLO nothing is accepted; after the session ends synced() is false again
    h->send("BYE", {I(0)});
    h->poll();
    CHECK(!h->model.synced());
}

TEST(model_scales) {
    auto h = session();
    StcModel& m = h->model;
    CHECK_EQ(m.scaleCount(), 0);
    CHECK(m.scaleName(0) == nullptr);
    m.takeDirty(Dirty::ALL);
    // two chunks of a 4-entry list; the second name is longer than limits.scaleName (16) and is cut
    h->send("SCALES", {I(0), I(4), I(2), S("No scale"), S("Major (Ionian) and more")});
    h->poll();
    CHECK(m.takeDirty(Dirty::SCALES));
    CHECK_EQ(m.scaleCount(), 4);
    CHECK_STR(m.scaleName(0), "No scale");
    CHECK_STR(m.scaleName(1), "Major (Ionian) a");
    CHECK_STR(m.scaleName(2), "");  // not received yet
    h->send("SCALES", {I(2), I(4), I(2), S("Minor"), S("Dorian")});
    h->poll();
    CHECK(m.takeDirty(Dirty::SCALES));
    CHECK_STR(m.scaleName(3), "Dorian");
    CHECK(m.scaleName(4) == nullptr);
    CHECK(!m.synced());  // not one of the messages the device waits for (PROTOCOL.md section 9)
    // more than limits.maxScales: the first 64 are kept
    Vals v = {I(0), I(100), I(70)};
    for (int i = 0; i < 70; ++i) v.push_back(S("S" + std::to_string(i)));
    h->send("SCALES", v);
    h->poll();
    CHECK_EQ(m.scaleCount(), 64);
    CHECK_EQ(m.scales.total, 100);
    CHECK_STR(m.scaleName(63), "S63");
    CHECK_EQ(Host::count(h->take(), Msg::ERROR), 0);
    // a new list from 0 forgets the old names; a new session forgets the list
    h->send("SCALES", {I(0), I(2), I(1), S("Off")});
    h->poll();
    CHECK_EQ(m.scaleCount(), 2);
    CHECK_STR(m.scaleName(1), "");
    h->hello();
    CHECK_EQ(m.scaleCount(), 0);
}

TEST(model_tracks_instruments_patterns) {
    auto h = session();
    h->send("TRACKS", {I(0), I(3), I(2), I(TrackFlags::MUTE), I(4), I(2), S("Kick drum track"), I(TrackFlags::MIDI), I(9), I(1),
                       S("Bass")});
    h->send("TRACKS", {I(2), I(3), I(1), I(0), I(1), I(1), S("Lead")});
    h->poll();
    CHECK_EQ(h->model.trackCount(), 3);
    CHECK_STR(h->model.track(0)->name, "Kick drum tr");  // cut to 12
    CHECK_EQ(h->model.track(0)->flags, TrackFlags::MUTE);
    CHECK_EQ(h->model.track(0)->instrument, 4);
    CHECK_EQ(h->model.track(0)->noteColumns, 2);
    CHECK_STR(h->model.track(1)->name, "Bass");
    CHECK_STR(h->model.track(2)->name, "Lead");
    CHECK(h->model.track(3) == nullptr);
    // entries past the capacity are dropped, total is kept
    h->send("TRACKS", {I(127), I(300), I(2), I(0), I(0), I(1), S("T128"), I(0), I(0), I(1), S("T129")});
    h->poll();
    CHECK_EQ(h->model.tracksTotal(), 300);
    CHECK_EQ(h->model.trackCount(), kMaxTracks);
    CHECK_STR(h->model.track(127)->name, "T128");
    CHECK(h->model.takeDirty(Dirty::TRACKS));

    h->send("INSTRUMENTS", {I(0), I(2), I(2), I(static_cast<int>(InstrumentKind::SAMPLE)), I(0), S("Piano Grand Long Name 1234"),
                            I(static_cast<int>(InstrumentKind::PLUGIN)), I(3), S("Pigments")});
    h->poll();
    CHECK_EQ(h->model.instrumentCount(), 2);
    CHECK_STR(h->model.instrument(0)->name, "Piano Grand Long Name ");  // 22
    CHECK_EQ(h->model.instrument(1)->kind, static_cast<uint8_t>(InstrumentKind::PLUGIN));
    CHECK_EQ(h->model.instrument(1)->flags, 3);

    h->send("PATTERNS", {I(0), I(3), I(3), I(10), I(64), I(PatternFlags::HAS_NOTES), I(0x80000001), S("Intro"), I(20), I(128),
                         I(0), I(0), S("Verse"), I(5), I(16), I(3), I(0xFF), S("Pattern with a long name")});
    h->poll();
    CHECK_EQ(h->model.patternCount(), 3);
    CHECK_EQ(h->model.patternIndexById(20), 1);
    CHECK_EQ(h->model.patternIndexById(99), -1);
    CHECK(h->model.patternById(99) == nullptr);
    CHECK_STR(h->model.patternById(10)->name, "Intro");
    CHECK_EQ(h->model.patternById(10)->usedMask, 0x80000001u);
    CHECK_EQ(h->model.patternById(10)->length, 64);
    CHECK_STR(h->model.patternAt(2)->name, "Pattern with a long ");
    CHECK_EQ(h->model.patternAt(2)->id, 5);
    // malformed entry: earlier entries kept, error reported
    Bytes p = enc("PATTERNS", {I(0), I(3), I(2), I(30), I(1), I(0), I(0), S("A"), I(31), I(1), I(0), I(0), S("B")});
    p.resize(p.size() - 3);
    h->sendFrame(19, p);
    h->poll();
    CHECK_EQ(h->model.patternAt(0)->id, 30);
    CHECK_EQ(h->model.patternAt(1)->id, 20);
    CHECK_EQ(Host::count(h->take(), Msg::ERROR), 1);
}

TEST(model_fx_table_and_formatting) {
    auto h = session();
    h->send("FX_TABLE", {I(0), I(4), I(4),
                         I(18), I('V'), I(static_cast<int>(FxFormat::INT)), I(0), I(100), I(100), S("Volume/Velocity"),
                         I(31), I('P'), I(static_cast<int>(FxFormat::SIGNED)), I(-50), I(50), I(0), S("Panning"),
                         I(43), I('w'), I(static_cast<int>(FxFormat::HEX_)), I(0), I(255), I(0), S("WT Volume Env"),
                         I(26), I('r'), I(static_cast<int>(FxFormat::DIRECTION)), I(0), I(1), I(0), S("Reverse")});
    h->send("FX_TABLE", {I(4), I(6), I(2),
                         I(1), I('!'), I(static_cast<int>(FxFormat::ONOFF)), I(0), I(1), I(0), S("Off"),
                         I(4), I('C'), I(static_cast<int>(FxFormat::PERCENT)), I(0), I(100), I(100), S("Chance")});
    h->poll();
    StcModel& m = h->model;
    CHECK_EQ(m.fxCount(), 6);
    CHECK_EQ(m.fxIndexByType(31), 1);
    CHECK_EQ(m.fxIndexByType(4), 5);
    CHECK(m.fxByType(99) == nullptr);
    CHECK_EQ(m.fxByType(31)->min, -50);
    char c[5];
    m.formatFxCell(18, 100, c);
    CHECK_STR(c, "V100");
    m.formatFxCell(18, 7, c);
    CHECK_STR(c, "V  7");
    m.formatFxCell(18, 1234, c);
    CHECK_STR(c, "V999");
    m.formatFxCell(31, -50, c);
    CHECK_STR(c, "P-50");
    m.formatFxCell(31, -500, c);
    CHECK_STR(c, "P-99");
    m.formatFxCell(31, 5, c);
    CHECK_STR(c, "P  5");
    m.formatFxCell(43, 0x1F, c);
    CHECK_STR(c, "w 1F");
    m.formatFxCell(26, 1, c);
    CHECK_STR(c, "r<<<");
    m.formatFxCell(26, 0, c);
    CHECK_STR(c, "r>>>");
    m.formatFxCell(1, 0, c);
    CHECK_STR(c, "!OFF");
    m.formatFxCell(1, 1, c);
    CHECK_STR(c, "! ON");
    m.formatFxCell(0, 50, c);
    CHECK_STR(c, "----");
    m.formatFxCell(77, 12, c);  // unknown type
    CHECK_STR(c, "? 12");
    char t[40];
    m.formatFxLongName(18, t, sizeof t);
    CHECK_STR(t, "V - Volume/Velocity");
    m.formatFxLongName(18, t, 6);
    CHECK_STR(t, "V - V");
    m.formatFxValue(31, 12, t, sizeof t);
    CHECK_STR(t, "+12");
    m.formatFxValue(31, -12, t, sizeof t);
    CHECK_STR(t, "-12");
    m.formatFxValue(4, 50, t, sizeof t);
    CHECK_STR(t, "50%");
    m.formatFxValue(43, 0xAB, t, sizeof t);
    CHECK_STR(t, "AB");
    m.formatFxValue(1, 1, t, sizeof t);
    CHECK_STR(t, "On");
    // a table resent from start 0 drops old type mappings
    h->send("FX_TABLE", {I(0), I(1), I(1), I(50), I('X'), I(0), I(0), I(100), I(0), S("Cutoff")});
    h->poll();
    CHECK_EQ(m.fxCount(), 1);
    CHECK(m.fxByType(18) == nullptr);
    CHECK_EQ(m.fxIndexByType(50), 0);
}

TEST(format_notes_and_instruments) {
    char n[5];
    formatNote(60, true, n);  // limits.middleCOctave = 4: MIDI 60 = C4
    CHECK_STR(n, "C4");
    formatNote(61, true, n);
    CHECK_STR(n, "C#4");
    formatNote(0, true, n);
    CHECK_STR(n, "C-1");
    formatNote(1, true, n);
    CHECK_STR(n, "C#-1");
    formatNote(12, true, n);
    CHECK_STR(n, "C0");
    formatNote(127, true, n);
    CHECK_STR(n, "G9");
    formatNote(Note::OFF, true, n);
    CHECK_STR(n, "OFF");
    formatNote(Note::CUT, true, n);
    CHECK_STR(n, "CUT");
    formatNote(60, false, n);
    CHECK_STR(n, "---");
    formatNote(200, true, n);
    CHECK_STR(n, "???");
    char i[3];
    formatInstrument(0, true, i);
    CHECK_STR(i, "01");
    formatInstrument(98, true, i);
    CHECK_STR(i, "99");
    formatInstrument(99, true, i);
    CHECK_STR(i, "00");
    formatInstrument(255, true, i);
    CHECK_STR(i, "56");
    formatInstrument(3, false, i);
    CHECK_STR(i, "--");
    char f[5];
    formatMicroCell(25, true, f);
    CHECK_STR(f, "m 25");
    formatVelocityCell(100, true, f);
    CHECK_STR(f, "V100");
    formatVelocityCell(1, false, f);
    CHECK_STR(f, "----");
    char b[12];
    formatInt(-2147483647 - 1, b);
    CHECK_STR(b, "-2147483648");
    formatIntRight(5, 4, b);
    CHECK_STR(b, "   5");
}

TEST(model_song_padmap_meters) {
    auto h = session();
    h->send("SONG", {I(0), I(3), I(1), I(2), I(2), I(3), I(10), I(10), I(20)});
    h->poll();
    CHECK_EQ(h->model.songLength(), 3);
    CHECK_EQ(h->model.songSlot(0), 10);
    CHECK_EQ(h->model.songSlot(2), 20);
    CHECK_EQ(h->model.songSlot(3), 0xFFFF);
    CHECK_EQ(h->model.song.loopStart, 1);
    CHECK_EQ(h->model.song.loopEnd, 2);
    CHECK_EQ(h->model.song.selected, 2);
    // a chunk past the capacity
    h->send("SONG", {I(1023), I(2000), I(0xFFFF), I(0xFFFF), I(0), I(2), I(7), I(8)});
    h->poll();
    CHECK_EQ(h->model.songLength(), kMaxSongSlots);
    CHECK_EQ(h->model.songSlot(1023), 7);
    CHECK(h->model.takeDirty(Dirty::SONG));

    Bytes data;
    for (int i = 0; i < 48; ++i) data.push_back(static_cast<uint8_t>(36 + i));
    for (int i = 0; i < 48; ++i) data.push_back(static_cast<uint8_t>(i % 32));
    h->send("PAD_MAP", {I(static_cast<int>(PadMode::SLICES)), I(9), B(data)});
    h->poll();
    CHECK(h->model.padMap.valid);
    CHECK_EQ(h->model.padMap.mode, static_cast<uint8_t>(PadMode::SLICES));
    CHECK_EQ(h->model.padMap.rev, 9);
    CHECK_EQ(h->model.padMap.notes[47], 83);
    CHECK_EQ(h->model.padMap.leds[33], 1);
    // short data: the rest is "no note" / dark
    h->send("PAD_MAP", {I(0), I(10), B({60, 61})});
    h->poll();
    CHECK_EQ(h->model.padMap.notes[1], 61);
    CHECK_EQ(h->model.padMap.notes[2], 0xFF);
    CHECK_EQ(h->model.padMap.leds[0], 0);

    Bytes peaks(70);
    for (size_t i = 0; i < peaks.size(); ++i) peaks[i] = static_cast<uint8_t>(i + 1);
    h->send("METERS", {I(200), I(201), I(8), B(peaks)});
    h->poll();
    CHECK_EQ(h->model.meters.masterL, 200);
    CHECK_EQ(h->model.meters.masterR, 201);
    CHECK_EQ(h->model.meters.count, kMaxMeterTracks);
    CHECK_EQ(h->model.meterPeak(8), 1);
    CHECK_EQ(h->model.meterPeak(7), 0);
    CHECK_EQ(h->model.meterPeak(8 + 63), 64);
    CHECK_EQ(h->model.meterPeak(8 + 64), 0);
}

TEST(model_overlays) {
    auto h = session();
    h->send("TOAST", {I(static_cast<int>(ToastKind::INFO)), I(500), I(0), S("Saved")});
    h->poll();
    CHECK(h->model.toast.active);
    CHECK(h->model.toast.pending);
    CHECK_STR(h->model.toast.text, "Saved");
    CHECK(h->model.toastVisible(h->now));
    h->poll(499);
    CHECK(h->model.toast.active);
    h->poll(2);
    CHECK(!h->model.toast.active);
    CHECK(h->model.takeDirty(Dirty::TOAST));
    h->send("TOAST", {I(static_cast<int>(ToastKind::PROGRESS)), I(0), I(140), S("Rendering")});
    h->poll(100000);
    CHECK(h->model.toastVisible(h->now));
    CHECK_EQ(h->model.toast.percent, 100);
    h->send("TOAST", {I(static_cast<int>(ToastKind::HIDE)), I(0), I(0), S("")});
    h->poll();
    CHECK(!h->model.toast.active);

    Vals d = {I(77), I(static_cast<int>(DialogKind::CONFIRM)), S("Delete?"), S("Delete pattern 3?"), I(9)};
    for (int i = 0; i < 9; ++i) {
        d.push_back(I(i));
        d.push_back(S("Button " + std::to_string(i)));
    }
    h->send("DIALOG", d);
    h->poll();
    CHECK(h->model.dialog.active);
    CHECK(h->model.dialog.pending);
    CHECK_EQ(h->model.dialog.id, 77);
    CHECK_STR(h->model.dialog.title, "Delete?");
    CHECK_STR(h->model.dialog.text, "Delete pattern 3?");
    CHECK_EQ(h->model.dialog.buttonCount, kMaxDialogButtons);
    CHECK_EQ(h->model.dialog.buttons[7].slot, 7);
    CHECK_STR(h->model.dialog.buttons[7].label, "Button 7");
    h->model.dialog.pending = false;
    h->send("DIALOG_CLOSE", {I(78)});
    h->poll();
    CHECK(h->model.dialog.active);
    h->send("DIALOG_CLOSE", {I(77)});
    h->poll();
    CHECK(!h->model.dialog.active);
    CHECK(h->model.dialog.pending);

    h->send("TEXT_INPUT", {I(5), I(30), S("Edit Pattern 1 Name"), S("Intro"), I(2), I(6), S("Cancel"), I(7), S("Save")});
    h->poll();
    CHECK(h->model.textInput.active);
    CHECK(h->model.textInput.pending);
    CHECK_EQ(h->model.textInput.maxLen, 30);
    CHECK_STR(h->model.textInput.initial, "Intro");
    CHECK_EQ(h->model.textInput.buttonCount, 2);
    CHECK_STR(h->model.textInput.buttons[1].label, "Save");
    h->send("TEXT_INPUT", {I(6), I(200), S("T"), S(std::string(100, 'a')), I(0)});
    h->poll();
    CHECK_EQ(h->model.textInput.maxLen, kTextInputLen);
    CHECK_EQ(std::strlen(h->model.textInput.initial), static_cast<size_t>(kTextInputLen));

    h->send("SCREEN_SET", {I(static_cast<int>(Screen::SONG))});
    h->poll();
    CHECK(h->model.screenSet.pending);
    CHECK_EQ(h->model.screenSet.screen, static_cast<uint8_t>(Screen::SONG));
    h->model.screenSet.pending = false;
    h->send("SCREEN_SET", {I(99)});
    h->poll();
    CHECK(!h->model.screenSet.pending);

    // EDIT_MODE_SET (protocol 1.2): a pending request with its dirty bit; the latest wins; cleared by a new session
    h->model.takeDirty(Dirty::ALL);
    h->send("EDIT_MODE_SET", {I(1)});
    h->poll();
    CHECK(h->model.editModeSet.pending);
    CHECK_EQ(h->model.editModeSet.on, 1);
    CHECK(h->model.takeDirty(Dirty::EDIT_MODE_SET) & Dirty::EDIT_MODE_SET);
    h->send("EDIT_MODE_SET", {I(0)});
    h->send("EDIT_MODE_SET", {I(7)});  // any non-zero value is on
    h->poll();
    CHECK(h->model.editModeSet.pending);
    CHECK_EQ(h->model.editModeSet.on, 1);
    h->send("EDIT_MODE_SET", {I(0)});
    h->poll();
    CHECK_EQ(h->model.editModeSet.on, 0);
    h->hello();
    h->take();
    CHECK(!h->model.editModeSet.pending);
}

TEST(model_next_at_end) {
    // 0.1.4 (protocol 1.4): Right on the last track = TRACK_OP NEXT_AT_END with that track; the host may add a lane
    // and put the cursor on it with CURSOR_SET, which must pass the 300 ms local-move guard
    auto h = session();
    StcOut& o = h->model.out;
    CursorState c{3, 6, 2, 0, 0, 0xFFFF, 0, 0, 0};
    o.cursorChanged(c);  // the first CURSOR goes at once
    h->poll(1);
    h->take();
    c.track = 7;
    o.cursorChanged(c);  // the move onto the last track, within 34 ms: still in the coalescer
    CHECK(o.cursorPending());
    CHECK(o.sendNextAtEnd(7));
    CHECK(!o.cursorPending());
    h->link.flush();
    auto f = h->take();
    // that CURSOR first (the host must not get an older cursor after the lane is added), then the op
    CHECK_EQ(f.size(), 2u);
    CHECK_EQ(f[0].id, static_cast<uint8_t>(Msg::CURSOR));
    CHECK_STR(hex(f[0].payload), hex(enc("CURSOR", {I(3), I(7), I(2), I(0), I(0), I(0xFFFF), I(0), I(0), I(0)})));
    CHECK_EQ(f[1].id, static_cast<uint8_t>(Msg::TRACK_OP));
    CHECK_STR(hex(f[1].payload), "09" "0700" "0000" "00");
    CHECK_EQ(static_cast<int>(TrackOp::NEXT_AT_END), 9);
    // the host's CURSOR_SET onto the new lane (track 8), 10 ms after the local move: accepted
    h->send("CURSOR_SET", {I(3), I(8), I(2), I(0)});
    h->poll(10);
    CHECK(h->model.cursorSet.pending);
    CHECK_EQ(h->model.cursorSet.track, 8);
    CHECK_EQ(h->model.counters.cursorSetDropped, 0u);
    h->model.cursorSet.pending = false;
    // once only: another CURSOR_SET within the guard is dropped as before
    h->send("CURSOR_SET", {I(3), I(8), I(2), I(0)});
    h->poll(10);
    CHECK(!h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 1u);
    // only onto track + 1: a CURSOR_SET elsewhere is still guarded (and leaves the invitation)
    h->poll(400);
    c.track = 8;
    o.cursorChanged(c);
    h->poll(1);
    CHECK(o.sendNextAtEnd(8));
    h->send("CURSOR_SET", {I(3), I(3), I(2), I(0)});
    h->poll(10);
    CHECK(!h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 2u);
    h->send("CURSOR_SET", {I(3), I(9), I(2), I(0)});
    h->poll(10);
    CHECK(h->model.cursorSet.pending);
    CHECK_EQ(h->model.cursorSet.track, 9);
    h->model.cursorSet.pending = false;
    // the invitation ends after kNextAtEndInviteMs
    h->poll(400);
    c.track = 9;
    o.cursorChanged(c);
    h->poll(1);
    CHECK(o.sendNextAtEnd(9));
    h->poll(kNextAtEndInviteMs);
    c.row = 3;
    o.cursorChanged(c);  // a fresh local move: the guard runs again
    h->send("CURSOR_SET", {I(3), I(10), I(2), I(0)});
    h->poll(10);
    CHECK(!h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 3u);
    // without a session nothing is sent and nothing is invited
    h->poll(400);
    h->link.bye(ByeReason::QUIT);
    CHECK(!o.sendNextAtEnd(10));
    CHECK(!o.takeCursorSetInvite(11));
}

TEST(model_cursor_set_guard) {
    auto h = session();
    h->send("CURSOR_SET", {I(3), I(4), I(5), I(2)});
    h->poll();
    CHECK(h->model.cursorSet.pending);
    CHECK_EQ(h->model.cursorSet.track, 4);
    CHECK_EQ(h->model.cursorSet.row, 5);
    CHECK_EQ(h->model.cursorSet.column, 2);
    h->model.cursorSet.pending = false;
    // the user moves the cursor on the device: CURSOR_SET within 300 ms is ignored
    CursorState c{3, 1, 1, 0, 0, 0xFFFF, 0, 0, 0};
    h->model.out.cursorChanged(c);
    h->send("CURSOR_SET", {I(3), I(9), I(9), I(0)});
    h->poll(100);
    CHECK(!h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 1u);
    h->poll(300);
    h->send("CURSOR_SET", {I(3), I(9), I(9), I(0)});
    h->poll();
    CHECK(h->model.cursorSet.pending);
    h->model.cursorSet.pending = false;
    // 0.1.2: only a real local move starts the guard: not the CURSOR reporting a cursor the host set ...
    h->poll(400);
    CursorState hc{3, 9, 9, 0, 0, 0xFFFF, 0, 0, 0};
    h->model.out.cursorChanged(hc, false);
    h->send("CURSOR_SET", {I(3), I(2), I(2), I(0)});
    h->poll(10);
    CHECK(h->model.cursorSet.pending);
    CHECK_EQ(h->model.cursorSet.row, 2);
    h->model.cursorSet.pending = false;
    // ... nor an edit-mode change at the same place (flags only)
    hc.flags = 1;
    h->model.out.cursorChanged(hc);
    h->send("CURSOR_SET", {I(3), I(4), I(4), I(0)});
    h->poll(10);
    CHECK(h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 1u);
    h->model.cursorSet.pending = false;
    // a move is
    hc.row = 10;
    h->model.out.cursorChanged(hc);
    h->send("CURSOR_SET", {I(3), I(5), I(5), I(0)});
    h->poll(10);
    CHECK(!h->model.cursorSet.pending);
    CHECK_EQ(h->model.counters.cursorSetDropped, 2u);
}

// ---------------------------------------------------------------- pattern window

// Test-side cell encoder (independent of the model): empties as runs, others with their masks.
static Bytes encodeCells(const std::vector<Cell>& cells) {
    Bytes out;
    size_t i = 0;
    while (i < cells.size()) {
        if (cells[i].bits == 0) {
            size_t k = 0;
            while (i + k < cells.size() && cells[i + k].bits == 0 && k < 127) ++k;
            out.push_back(static_cast<uint8_t>(0x80 | k));
            i += k;
            continue;
        }
        const Cell& c = cells[i++];
        out.push_back(c.bits);
        if (c.bits & CellBits::NOTE) out.push_back(c.note);
        if (c.bits & CellBits::INSTR) {
            out.push_back(c.instr & 0xFF);
            out.push_back(c.instr >> 8);
        }
        if (c.bits & CellBits::FX1) {
            out.push_back(c.fx1Type);
            out.push_back(static_cast<uint8_t>(c.fx1Value));
            out.push_back(static_cast<uint8_t>(static_cast<uint16_t>(c.fx1Value) >> 8));
        }
        if (c.bits & CellBits::FX2) {
            out.push_back(c.fx2Type);
            out.push_back(static_cast<uint8_t>(c.fx2Value));
            out.push_back(static_cast<uint8_t>(static_cast<uint16_t>(c.fx2Value) >> 8));
        }
        if (c.bits & CellBits::VEL) out.push_back(c.vel);
        if (c.bits & CellBits::MICRO) out.push_back(c.micro);
    }
    return out;
}

static Cell makeCell(uint8_t bits, int seed) {
    Cell c;
    std::memset(&c, 0, sizeof c);
    c.note = Note::NONE;
    c.bits = bits;
    if (bits & CellBits::NOTE) c.note = static_cast<uint8_t>(seed % 128);
    if (bits & CellBits::INSTR) c.instr = static_cast<uint16_t>(seed * 7 + 300);
    if (bits & CellBits::FX1) {
        c.fx1Type = static_cast<uint8_t>(1 + seed % 200);
        c.fx1Value = static_cast<int16_t>(-1000 + seed * 13);
    }
    if (bits & CellBits::FX2) {
        c.fx2Type = static_cast<uint8_t>(2 + seed % 100);
        c.fx2Value = static_cast<int16_t>(seed * -3);
    }
    if (bits & CellBits::VEL) c.vel = static_cast<uint8_t>(seed % 128);
    if (bits & CellBits::MICRO) c.micro = static_cast<uint8_t>(seed % 96);
    return c;
}

static bool sameCell(const Cell& a, const Cell& b) {
    return a.bits == b.bits && a.note == b.note && a.instr == b.instr && a.fx1Type == b.fx1Type &&
           a.fx1Value == b.fx1Value && a.fx2Type == b.fx2Type && a.fx2Value == b.fx2Value && a.vel == b.vel &&
           a.micro == b.micro;
}

static void begin(Host& h, uint16_t pid, uint16_t rev, uint16_t len, uint16_t ts, uint8_t tc) {
    h.send("PATTERN_BEGIN", {I(pid), I(rev), I(len), I(ts), I(tc), S("Pat")});
    h.poll();
}

TEST(pattern_cells_all_field_combinations) {
    auto h = session();
    begin(*h, 7, 3, 64, 4, 8);
    StcModel& m = h->model;
    CHECK(m.window.valid);
    CHECK(!m.window.complete);
    CHECK_EQ(m.window.length, 64);
    CHECK_STR(m.window.name, "Pat");
    CHECK(m.takeDirty(Dirty::PATTERN_WINDOW));
    // 128 masks (bit 7 clear) x 1, interleaved with empties; 8 tracks x 32 rows = 256 cells
    std::vector<Cell> cells;
    for (int i = 0; i < 256; ++i) cells.push_back(i % 2 ? makeCell(0, 0) : makeCell(static_cast<uint8_t>(i / 2), i));
    // put a longer run of empties at the end
    for (int i = 200; i < 256; ++i) cells[i] = makeCell(0, 0);
    Bytes data = encodeCells(cells);
    h->send("PATTERN_CELLS", {I(7), I(3), I(4), I(8), I(0), I(32), B(data)});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);  // no error
    for (int i = 0; i < 256; ++i) {
        const Cell* c = m.cell(static_cast<uint16_t>(4 + i % 8), static_cast<uint16_t>(i / 8));
        CHECK(c != nullptr);
        if (c && !sameCell(*c, cells[i])) {
            CHECK(sameCell(*c, cells[i]));
            break;
        }
    }
    uint16_t r0, r1;
    CHECK(m.takeDirtyRows(r0, r1));
    CHECK_EQ(r0, 0);
    CHECK_EQ(r1, 255);  // BEGIN marked everything
    // a rectangle update: tracks 6..7, rows 40..41
    std::vector<Cell> rect = {makeCell(CellBits::NOTE | CellBits::EXTRA, 60), makeCell(0, 0), makeCell(CellBits::VEL, 99),
                              makeCell(CellBits::FX2, 5)};
    h->send("PATTERN_CELLS", {I(7), I(3), I(6), I(2), I(40), I(2), B(encodeCells(rect))});
    h->poll();
    CHECK(sameCell(*m.cell(6, 40), rect[0]));
    CHECK(m.cell(6, 40)->has(CellBits::EXTRA));
    CHECK(m.cell(7, 40)->empty());
    CHECK(sameCell(*m.cell(6, 41), rect[2]));
    CHECK(sameCell(*m.cell(7, 41), rect[3]));
    CHECK(m.takeDirtyRows(r0, r1));
    CHECK_EQ(r0, 40);
    CHECK_EQ(r1, 41);
    // outside the window
    CHECK(m.cell(3, 0) == nullptr);
    CHECK(m.cell(12, 0) == nullptr);
    CHECK(m.cell(4, 64) == nullptr);
    // PATTERN_END completes
    h->send("PATTERN_END", {I(7), I(3)});
    h->poll();
    CHECK(m.window.complete);
}

TEST(pattern_stale_and_clipping) {
    auto h = session();
    StcModel& m = h->model;
    begin(*h, 7, 3, 16, 0, 4);
    std::vector<Cell> one = {makeCell(CellBits::NOTE, 61)};
    // old rev / other pattern: dropped silently
    h->send("PATTERN_CELLS", {I(7), I(2), I(0), I(1), I(0), I(1), B(encodeCells(one))});
    h->send("PATTERN_CELLS", {I(8), I(3), I(0), I(1), I(0), I(1), B(encodeCells(one))});
    h->send("PATTERN_END", {I(7), I(2)});
    h->poll();
    CHECK(m.cell(0, 0)->empty());
    CHECK(!m.window.complete);
    CHECK_EQ(m.counters.staleCells, 3u);
    CHECK_EQ(h->take().size(), 0u);
    // a rectangle reaching outside the window and past the length: only the inside is stored
    std::vector<Cell> big;
    for (int i = 0; i < 6 * 20; ++i) big.push_back(makeCell(CellBits::NOTE, i));
    h->send("PATTERN_CELLS", {I(7), I(3), I(2), I(6), I(0), I(20), B(encodeCells(big))});  // tracks 2..7, rows 0..19
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    CHECK_EQ(m.cell(2, 0)->note, 0);
    CHECK_EQ(m.cell(3, 15)->note, (15 * 6 + 1) % 128);
    CHECK(m.cell(4, 0) == nullptr);
    CHECK(m.cell(2, 16) == nullptr);
    // trackCount > 16 in BEGIN is clamped to the window
    h->send("PATTERN_BEGIN", {I(9), I(1), I(64), I(0), I(17), S("x")});
    h->poll();
    CHECK_EQ(m.window.patternId, 9);
    CHECK_EQ(m.window.trackCount, 16);
    CHECK_EQ(h->take().size(), 0u);
    // length > 256 is clamped
    begin(*h, 9, 1, 1000, 0, 16);
    CHECK_EQ(m.window.length, 256);
    CHECK(m.cell(15, 255) != nullptr);
}

TEST(pattern_cells_malformed) {
    auto h = session();
    StcModel& m = h->model;
    begin(*h, 1, 1, 64, 0, 2);
    // pre-fill a known cell
    std::vector<Cell> pre = {makeCell(CellBits::NOTE, 50), makeCell(CellBits::NOTE, 51)};
    h->send("PATTERN_CELLS", {I(1), I(1), I(0), I(2), I(0), I(1), B(encodeCells(pre))});
    h->poll();
    CHECK_EQ(m.cell(0, 0)->note, 50);
    const Bytes bad[] = {
        {0x80},                       // run of 0
        {0x85},                       // run past the end (total 4)
        {CellBits::NOTE},             // field missing
        {CellBits::FX1, 1, 2},        // fx value cut
        {0x82},                       // only 3 of 4 cells
        {},                           // no data for 4 cells
        {CellBits::INSTR | CellBits::VEL, 1},
    };
    for (const Bytes& b : bad) {
        // the first cell would be written if the data were applied before validation
        Bytes d = {CellBits::NOTE, 99};
        d.insert(d.end(), b.begin(), b.end());
        if (b.empty()) d.clear();
        h->send("PATTERN_CELLS", {I(1), I(1), I(0), I(2), I(0), I(2), B(d)});
        h->poll();
        auto f = h->take();
        CHECK_EQ(Host::count(f, Msg::ERROR), 1);
        CHECK_EQ(m.cell(0, 0)->note, 50);
    }
    // more cells than any data can describe: rejected without walking
    h->send("PATTERN_CELLS", {I(1), I(1), I(0), I(255), I(0), I(65535), B({0x81})});
    h->poll();
    CHECK_EQ(Host::count(h->take(), Msg::ERROR), 1);
    // a run of 127 is fine; trailing bytes after the cells are ignored
    h->send("PATTERN_CELLS", {I(1), I(1), I(0), I(2), I(0), I(64), B({0xFF, 0x81, 0xEE})});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    CHECK(m.cell(0, 0)->empty());
}

TEST(pattern_local_edits) {
    auto h = session();
    StcModel& m = h->model;
    begin(*h, 4, 2, 32, 8, 4);
    m.takeDirty(Dirty::ALL);
    CHECK(m.setNote(9, 3, 64));
    CHECK(m.setInstrument(9, 3, 12));
    CHECK(m.setFx(9, 3, 0, 18, 50));
    CHECK(m.setFx(9, 3, 1, 31, -5));
    CHECK(m.setVelocity(9, 3, 90));
    CHECK(m.setMicro(9, 3, 12));
    const Cell* c = m.cell(9, 3);
    CHECK_EQ(c->bits, CellBits::NOTE | CellBits::INSTR | CellBits::FX1 | CellBits::FX2 | CellBits::VEL | CellBits::MICRO);
    CHECK_EQ(c->note, 64);
    CHECK_EQ(c->instr, 12);
    CHECK_EQ(c->fx1Type, 18);
    CHECK_EQ(c->fx2Value, -5);
    uint16_t r0, r1;
    CHECK(m.takeDirtyRows(r0, r1));
    CHECK_EQ(r0, 3);
    CHECK_EQ(r1, 3);
    CHECK(m.clearFields(9, 3, CellBits::FX1 | CellBits::NOTE));
    CHECK_EQ(c->bits, CellBits::INSTR | CellBits::FX2 | CellBits::VEL | CellBits::MICRO);
    CHECK_EQ(c->note, Note::NONE);
    CHECK_EQ(c->fx1Type, 0);
    CHECK(!m.setNote(7, 3, 60));  // outside the window
    CHECK(!m.setNote(9, 32, 60));
    // writeSteps: local + STEP_WRITE
    CellWrite w[2];
    std::memset(w, 0, sizeof w);
    w[0] = StcModel::cellWriteFrom(10, 5, *m.cell(9, 3), CellBits::INSTR | CellBits::VEL, CellBits::FX2);
    w[1].track = 11;
    w[1].row = 6;
    w[1].setMask = CellBits::NOTE;
    w[1].note = Note::OFF;
    uint8_t g = m.out.newGesture();
    CHECK(m.writeSteps(w, 2, g));
    CHECK_EQ(m.cell(10, 5)->instr, 12);
    CHECK_EQ(m.cell(10, 5)->vel, 90);
    CHECK_EQ(m.cell(11, 6)->note, Note::OFF);
    h->poll();
    auto f = h->take();
    Frame sw = Host::only(f, Msg::STEP_WRITE);
    Bytes want = enc("STEP_WRITE", {I(4), I(g), I(2),
                                    I(10), I(5), I(CellBits::INSTR | CellBits::VEL), I(CellBits::FX2), I(Note::NONE), I(12), I(0), I(0),
                                    I(31), I(-5), I(90), I(12),
                                    I(11), I(6), I(CellBits::NOTE), I(0), I(Note::OFF), I(0), I(0), I(0), I(0), I(0), I(0), I(0)});
    CHECK_STR(hex(sw.payload), hex(want));
    // the host's answer overwrites the optimistic cache
    std::vector<Cell> back = {makeCell(CellBits::NOTE, 70)};
    h->send("PATTERN_CELLS", {I(4), I(2), I(11), I(1), I(6), I(1), B(encodeCells(back))});
    h->poll();
    CHECK_EQ(m.cell(11, 6)->note, 70);
    // gestures are never 0
    for (int i = 0; i < 600; ++i) CHECK(m.out.newGesture() != 0);
}

// ---------------------------------------------------------------- pages

static Vals slot(int kind, int flags, int span, int norm, const std::string& top, const std::string& bottom) {
    return {I(kind), I(flags), I(span), I(norm), S(top), S(bottom)};
}

static void sendPage(Host& h, Screen s, uint16_t pageId, uint8_t focusSlot, const std::vector<Vals>& slots, int flags = 0) {
    Vals v = {I(static_cast<int>(s)), I(pageId), I(static_cast<int>(Layout::BARS)), I(flags), I(1), I(3), I(focusSlot),
              S("Instrument 1"), S("Piano"), I(static_cast<int64_t>(slots.size()))};
    for (auto& sl : slots) v.insert(v.end(), sl.begin(), sl.end());
    h.send("PAGE", v);
    h.poll();
}

static std::vector<Vals> eightSlots() {
    return {slot(static_cast<int>(SlotKind::ACTION), 0, 1, 0, "Load", ""),
            slot(static_cast<int>(SlotKind::BAR), SlotFlags::INACTIVE, 1, 100, "Volume", "50"),
            slot(static_cast<int>(SlotKind::BAR), SlotFlags::BIPOLAR, 1, 32768, "Panning", "0"),
            slot(static_cast<int>(SlotKind::OPTIONS), 0, 1, 0, "Filter", "LP"),
            slot(static_cast<int>(SlotKind::VALUE), 0, 1, 0, "Tune", "+0"),
            slot(static_cast<int>(SlotKind::LIST), 0, 2, 0, "Files", ""),
            slot(static_cast<int>(SlotKind::EMPTY), SlotFlags::CONTINUED, 1, 0, "", ""),
            slot(static_cast<int>(SlotKind::ACTION), SlotFlags::DOTS, 1, 0, "More", "")};
}

TEST(page_life_cycle) {
    auto h = session();
    StcModel& m = h->model;
    CHECK(m.enterScreen(Screen::INSTRUMENT, 0));
    h->poll();
    CHECK_STR(hex(Host::only(h->take(), Msg::SCREEN).payload), "0300");
    CHECK(!m.pageShowing());
    sendPage(*h, Screen::INSTRUMENT, 300, 0xFF, eightSlots());
    CHECK(m.pageShowing());
    CHECK_EQ(m.page.pageId, 300);
    CHECK_EQ(m.page.layout, static_cast<uint8_t>(Layout::BARS));
    CHECK_EQ(m.page.pageIndex, 1);
    CHECK_EQ(m.page.pageCount, 3);
    CHECK_STR(m.page.title, "Instrument 1");
    CHECK_STR(m.page.rightTitle, "Piano");
    CHECK_STR(m.page.slots[2].top, "Panning");
    CHECK_EQ(m.page.slots[2].norm, 32768);
    CHECK_EQ(m.page.focus, 2);  // ACTION and INACTIVE slots are skipped
    CHECK(!m.slotFocusable(6));
    CHECK(m.slotFocusable(5));
    CHECK(m.takeDirty(Dirty::PAGE));
    CHECK_EQ(m.takeDirtySlots(), 0xFF);
    m.setFocus(4);
    CHECK_EQ(m.page.focus, 4);
    CHECK_EQ(m.takeDirtySlots(), (1 << 2) | (1 << 4));
    m.setFocus(1);  // inactive: ignored
    CHECK_EQ(m.page.focus, 4);
    // SLOT_UPDATE
    h->send("SLOT_UPDATE", {I(300), I(2), I(SlotFlags::BIPOLAR | SlotFlags::ACCENT), I(40000), S("Panning"), S("+12")});
    h->poll();
    CHECK_STR(m.page.slots[2].bottom, "+12");
    CHECK_EQ(m.page.slots[2].norm, 40000);
    CHECK_EQ(m.takeDirtySlots(), 1 << 2);
    // other pageId: dropped
    h->send("SLOT_UPDATE", {I(301), I(2), I(0), I(1), S("X"), S("Y")});
    h->send("TITLE", {I(301), S("Other"), S("")});
    h->poll();
    CHECK_STR(m.page.slots[2].top, "Panning");
    CHECK_STR(m.page.title, "Instrument 1");
    CHECK_EQ(m.counters.otherPage, 2u);
    // same pageId again: slots replaced, focus kept
    auto s2 = eightSlots();
    s2[2] = slot(static_cast<int>(SlotKind::BAR), 0, 1, 1, "Pan", "L50");
    sendPage(*h, Screen::INSTRUMENT, 300, 0, s2);
    CHECK_EQ(m.page.focus, 4);
    CHECK_STR(m.page.slots[2].bottom, "L50");
    // new pageId: reset, focusSlot honoured
    sendPage(*h, Screen::INSTRUMENT, 302, 3, eightSlots());
    CHECK_EQ(m.page.focus, 3);
    // focusSlot pointing at an unfocusable slot: default
    sendPage(*h, Screen::INSTRUMENT, 303, 0, eightSlots());
    CHECK_EQ(m.page.focus, 2);
    // a PAGE for a screen that is not showing is dropped but remembered
    sendPage(*h, Screen::MASTER, 900, 0xFF, eightSlots());
    CHECK_EQ(m.page.pageId, 303);
    CHECK_EQ(m.lastPageId(Screen::MASTER), 900);
    CHECK_EQ(m.lastPageId(Screen::FILE), 0xFFFF);
    // switching screens drops the page
    m.enterScreen(Screen::MASTER, 2);
    CHECK(!m.pageShowing());
    CHECK_EQ(m.screen(), Screen::MASTER);
    h->poll();
    CHECK_STR(hex(Host::only(h->take(), Msg::SCREEN).payload), "0902");
    // Standby / Device are not reported
    m.enterScreen(Screen::DEVICE, 0);
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    // fewer than 8 slots: the rest are EMPTY; TITLE and PAGE_TEXT
    m.enterScreen(Screen::FILE, 0);
    sendPage(*h, Screen::FILE, 10, 0xFF, {slot(static_cast<int>(SlotKind::VALUE), 0, 1, 0, "A", "B")});
    CHECK_EQ(m.page.slots[1].kind, static_cast<uint8_t>(SlotKind::EMPTY));
    CHECK_EQ(m.page.focus, 0);
    h->send("TITLE", {I(10), S("File"), S("Untitled")});
    h->send("PAGE_TEXT", {I(10), S("Line one"), S(std::string(kPageTextLen, 'z'))});  // limits.pageText: kept whole
    h->poll();
    CHECK_STR(m.page.rightTitle, "Untitled");
    CHECK_STR(m.page.text, "Line one");
    CHECK_EQ(std::strlen(m.page.text2), static_cast<size_t>(kPageTextLen));
    CHECK(m.takeDirty(Dirty::TITLE | Dirty::PAGE_TEXT) == (Dirty::TITLE | Dirty::PAGE_TEXT));
}

TEST(page_slot_options_pool) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::INSTRUMENT, 0);
    sendPage(*h, Screen::INSTRUMENT, 1, 0xFF, eightSlots());
    h->send("SLOT_OPTIONS", {I(1), I(1), I(2), I(3), S("A"), S("B"), S("C")});
    h->send("SLOT_OPTIONS", {I(1), I(3), I(0), I(2), S("LP"), S("HP")});
    h->send("SLOT_OPTIONS", {I(1), I(1), I(4), I(5), S("one"), S("two"), S("three"), S("four"), S("five-is-long-name-cut-at-24")});
    h->poll();
    CHECK_EQ(m.page.slots[1].optCount, 5);
    CHECK_EQ(m.page.slots[1].optSelected, 4);
    CHECK_STR(m.slotOption(1, 0), "one");
    CHECK_STR(m.slotOption(1, 4), "five-is-long-name-cut-at");
    CHECK(m.slotOption(1, 5) == nullptr);
    CHECK_EQ(m.page.slots[3].optCount, 2);
    CHECK_STR(m.slotOption(3, 0), "LP");
    CHECK_STR(m.slotOption(3, 1), "HP");
    CHECK_EQ(m.page.optionCount, 7);
    // more than 32 options for one slot: the first 32 are kept
    Vals v = {I(1), I(4), I(0), I(40)};
    for (int i = 0; i < 40; ++i) v.push_back(S("o" + std::to_string(i)));
    h->send("SLOT_OPTIONS", v);
    h->poll();
    CHECK_EQ(m.page.slots[4].optCount, kMaxSlotOptions);
    CHECK_EQ(m.page.optionCount, 7 + kMaxSlotOptions);
    CHECK(m.page.optionsTruncated);
    CHECK_STR(m.slotOption(4, 31), "o31");
    // 24 characters per option
    h->send("SLOT_OPTIONS", {I(1), I(5), I(0), I(1), S("abcdefghijklmnopqrstuvwxyz")});
    // overflow of the shared pool (128): four more slots of 32
    for (int sl = 0; sl < 8; ++sl) {
        if (sl == 1 || sl == 3 || sl == 4 || sl == 5) continue;
        Vals w = {I(1), I(sl), I(0), I(32)};
        for (int i = 0; i < 32; ++i) w.push_back(S("s" + std::to_string(sl) + "-" + std::to_string(i)));
        h->send("SLOT_OPTIONS", w);
    }
    h->poll();
    CHECK_STR(m.slotOption(5, 0), "abcdefghijklmnopqrstuvwx");
    CHECK_EQ(m.page.optionCount, kMaxOptions);
    CHECK_STR(m.slotOption(3, 1), "HP");
    CHECK_STR(m.slotOption(0, 31), "s0-31");
    CHECK_EQ(m.page.slots[6].optCount, 128 - 104);  // 7 + 32 + 1 + 32 (slot 0) + 32 (slot 2) = 104 before slot 6
    CHECK_EQ(m.page.slots[7].optCount, 0);
    // any PAGE (also the same pageId) drops every slot's options (PROTOCOL.md section 9)
    sendPage(*h, Screen::INSTRUMENT, 1, 0xFF, eightSlots());
    CHECK(m.slotOption(3, 0) == nullptr);
    CHECK_EQ(m.page.optionCount, 0);
    CHECK(!m.page.optionsTruncated);
    CHECK(m.takeDirty(Dirty::OPTIONS));
    h->send("SLOT_OPTIONS", {I(1), I(3), I(1), I(2), S("LP"), S("HP")});
    h->poll();
    CHECK_STR(m.slotOption(3, 1), "HP");
    // new pageId clears them too
    sendPage(*h, Screen::INSTRUMENT, 2, 0xFF, eightSlots());
    CHECK(m.slotOption(3, 0) == nullptr);
    CHECK_EQ(m.page.optionCount, 0);
}

TEST(page_lists) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::SAMPLE_LOADER, 0);
    sendPage(*h, Screen::SAMPLE_LOADER, 5, 0xFF, eightSlots());
    h->take();
    CHECK_EQ(m.takeDirtyLists(), 0x0F);
    h->send("LIST_INFO", {I(5), I(0), I(0), I(3), I(ListFlags::ACTIVE), I(1000), I(10), S("Samples")});
    h->poll();
    const ListState& l = m.page.lists[0];
    CHECK(l.valid);
    CHECK_EQ(l.total, 1000u);
    CHECK_EQ(l.selected, 10u);
    CHECK_STR(l.title, "Samples");
    CHECK_EQ(m.takeDirtyLists(), 1);
    CHECK(m.listItem(0, 0) == nullptr);
    // ask for rows 0..14
    CHECK(m.listEnsure(0, 0, 15));
    h->poll();
    auto f = h->take();
    CHECK_STR(hex(Host::only(f, Msg::LIST_WINDOW).payload), hex(enc("LIST_WINDOW", {I(5), I(0), I(0), I(48)})));
    // the same request is not repeated while outstanding
    CHECK(m.listEnsure(0, 0, 15));
    h->poll(10);
    CHECK_EQ(h->take().size(), 0u);
    // items arrive (24 per message)
    for (int part = 0; part < 2; ++part) {
        Vals v = {I(5), I(0), I(part * 24), I(24)};
        for (int i = 0; i < 24; ++i) {
            int idx = part * 24 + i;
            v.push_back(I(idx == 3 ? ItemFlags::FOLDER : 0));
            v.push_back(S("item " + std::to_string(idx)));
            v.push_back(S(std::to_string(idx) + "k"));
        }
        h->send("LIST_ITEMS", v);
    }
    h->poll();
    CHECK(m.listItem(0, 0) != nullptr);
    CHECK_STR(m.listItem(0, 47)->text, "item 47");
    CHECK_STR(m.listItem(0, 47)->right, "47k");
    CHECK_EQ(m.listItem(0, 3)->flags, ItemFlags::FOLDER);
    CHECK(m.listItem(0, 48) == nullptr);
    CHECK(!m.page.lists[0].requested);
    // items outside the window are dropped
    h->send("LIST_ITEMS", {I(5), I(0), I(500), I(1), I(0), S("far"), S("")});
    h->poll();
    CHECK(m.listItem(0, 500) == nullptr);
    // scroll to 100..114: the window moves (centred) and asks for everything new
    CHECK(m.listEnsure(0, 100, 15));
    CHECK_EQ(m.page.lists[0].winStart, 100u - (48 - 15) / 2);
    h->poll();
    f = h->take();
    CHECK_STR(hex(Host::only(f, Msg::LIST_WINDOW).payload), hex(enc("LIST_WINDOW", {I(5), I(0), I(84), I(48)})));
    // a small move keeps the overlap (the items stay) and asks for the whole window: the host takes LIST_WINDOW as
    // the window the device keeps and pushes later changes only inside it
    Vals v = {I(5), I(0), I(84), I(24)};
    for (int i = 0; i < 24; ++i) {
        v.push_back(I(0));
        v.push_back(S("n" + std::to_string(84 + i)));
        v.push_back(S(""));
    }
    h->send("LIST_ITEMS", v);
    Vals v2 = {I(5), I(0), I(108), I(24)};
    for (int i = 0; i < 24; ++i) {
        v2.push_back(I(0));
        v2.push_back(S("n" + std::to_string(108 + i)));
        v2.push_back(S(""));
    }
    h->send("LIST_ITEMS", v2);
    h->poll();
    CHECK(m.listEnsure(0, 125, 15));  // needs 125..139: window -> 109..156 (132..156 missing)
    CHECK_EQ(m.page.lists[0].winStart, 109u);
    CHECK_STR(m.listItem(0, 109)->text, "n109");
    CHECK_STR(m.listItem(0, 116)->text, "n116");
    CHECK_STR(m.listItem(0, 131)->text, "n131");
    CHECK(m.listItem(0, 132) == nullptr);
    h->poll();
    f = h->take();
    CHECK_STR(hex(Host::only(f, Msg::LIST_WINDOW).payload), hex(enc("LIST_WINDOW", {I(5), I(0), I(109), I(48)})));
    // scrolling back keeps the overlap too
    CHECK(m.listEnsure(0, 110, 4));
    CHECK_STR(m.listItem(0, 120)->text, "n120");
    // the end of the list clamps the window
    CHECK(m.listEnsure(0, 995, 5));
    CHECK_EQ(m.page.lists[0].winStart, 1000u - 48);
    // shrinking the list unloads items past the end
    h->poll(1000);
    h->take();
    h->send("LIST_INFO", {I(5), I(0), I(0), I(3), I(0), I(960), I(10), S("Samples")});
    Vals v3 = {I(5), I(0), I(952), I(8)};
    for (int i = 0; i < 8; ++i) {
        v3.push_back(I(0));
        v3.push_back(S("e"));
        v3.push_back(S(""));
    }
    h->send("LIST_ITEMS", v3);
    h->poll();
    CHECK(m.listItem(0, 955) != nullptr);
    h->send("LIST_INFO", {I(5), I(0), I(0), I(3), I(0), I(954), I(10), S("Samples")});
    h->poll();
    CHECK(m.listItem(0, 953) != nullptr);
    CHECK(m.listItem(0, 955) == nullptr);
    // an empty list asks for nothing
    h->send("LIST_INFO", {I(5), I(1), I(3), I(2), I(0), I(0), I(0), S("Empty")});
    h->poll();
    h->take();
    CHECK(m.listEnsure(1, 0, 10));
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    // list index out of range is ignored
    h->send("LIST_INFO", {I(5), I(4), I(0), I(1), I(0), I(5), I(0), S("x")});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
}

TEST(page_list_select_local) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::FILE, 0);
    sendPage(*h, Screen::FILE, 8, 0xFF, eightSlots());
    h->send("LIST_INFO", {I(8), I(0), I(0), I(3), I(0), I(100), I(0), S("Recent")});
    h->poll();
    h->take();
    // jog through 10 entries within 100 ms: first goes out at once, the last after the interval
    for (int i = 1; i <= 10; ++i) {
        m.listSelectLocal(0, static_cast<uint32_t>(i), 0);
        h->poll(10);
    }
    auto f = h->take();
    int n = Host::count(f, Msg::LIST_SELECT);
    CHECK(n >= 2 && n <= 3);
    CHECK_EQ(m.page.lists[0].selected, 10u);
    h->poll(60);
    f = h->take();
    if (Host::count(f, Msg::LIST_SELECT) == 1)
        CHECK_STR(hex(Host::only(f, Msg::LIST_SELECT).payload), hex(enc("LIST_SELECT", {I(8), I(0), I(10), I(0)})));
    // a stale host echo within 300 ms does not move the selection back
    h->send("LIST_INFO", {I(8), I(0), I(0), I(3), I(0), I(100), I(4), S("Recent")});
    h->poll();
    CHECK_EQ(m.page.lists[0].selected, 10u);
    h->poll(400);
    h->send("LIST_INFO", {I(8), I(0), I(0), I(3), I(0), I(100), I(4), S("Recent")});
    h->poll();
    CHECK_EQ(m.page.lists[0].selected, 4u);
}

TEST(page_wave_and_markers) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::SAMPLE_PLAYBACK, 0);
    sendPage(*h, Screen::SAMPLE_PLAYBACK, 40, 0xFF, eightSlots(), PageFlags::HAS_WAVE);
    h->take();
    CHECK(m.requestWaveIfNeeded());
    CHECK(!m.requestWaveIfNeeded());  // outstanding
    h->poll();
    auto f = h->take();
    CHECK_STR(hex(Host::only(f, Msg::WAVE_REQ).payload), hex(enc("WAVE_REQ", {I(40), I(0), I(0), I(600)})));
    Bytes a, b;
    for (int i = 0; i < 300; ++i) {
        a.push_back(static_cast<uint8_t>(-i / 3));
        a.push_back(static_cast<uint8_t>(i / 3));
    }
    for (int i = 300; i < 600; ++i) {
        b.push_back(static_cast<uint8_t>(-100));
        b.push_back(static_cast<uint8_t>(100));
    }
    h->send("WAVE_DATA", {I(40), I(0), I(16777216), I(600), I(0), B(a)});
    h->poll();
    CHECK(!m.page.wave.valid);
    CHECK_EQ(m.page.wave.received, 300);
    CHECK(!m.requestWaveIfNeeded());  // the rest of the answer is on its way: no new WAVE_REQ yet
    h->send("WAVE_DATA", {I(40), I(0), I(16777216), I(600), I(300), B(b)});
    h->poll();
    CHECK(m.page.wave.valid);
    CHECK_EQ(m.page.wave.minv[299], -99);
    CHECK_EQ(m.page.wave.maxv[599], 100);
    CHECK(!m.requestWaveIfNeeded());
    // data past the points / an odd trailing byte are ignored
    Bytes c(10, 1);
    c.push_back(7);
    h->send("WAVE_DATA", {I(40), I(0), I(16777216), I(600), I(598), B(c)});
    h->poll();
    CHECK_EQ(m.page.wave.received, 600);
    // a new view starts over
    h->send("WAVE_DATA", {I(40), I(100), I(200), I(600), I(0), B({1, 2})});
    h->poll();
    CHECK(!m.page.wave.valid);
    CHECK_EQ(m.page.wave.received, 1);
    CHECK_EQ(m.page.wave.start, 100u);
    // more than 600 points: the first 600 are kept and make it complete
    Bytes d(1300, 5);
    h->send("WAVE_DATA", {I(40), I(0), I(5), I(650), I(0), B(d)});
    h->poll();
    CHECK(m.page.wave.valid);
    // markers
    Vals mk = {I(40), I(70)};
    for (int i = 0; i < 70; ++i) {
        mk.push_back(I(static_cast<int>(MarkerKind::SLICE)));
        mk.push_back(I(i * 1000));
    }
    h->send("WAVE_MARKERS", mk);
    h->poll();
    CHECK_EQ(m.page.markerCount, kMaxMarkers);
    CHECK_EQ(m.page.markers[63].pos, 63000u);
    h->send("WAVE_MARKERS", {I(40), I(1), I(static_cast<int>(MarkerKind::PLAYHEAD)), I(123)});
    h->poll();
    CHECK_EQ(m.page.markerCount, 1);
    CHECK(m.takeDirty(Dirty::MARKERS | Dirty::WAVE) == (Dirty::MARKERS | Dirty::WAVE));
}

TEST(page_resets_attachments_and_slot_meters) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::MASTER, 0);
    std::vector<Vals> strips;
    for (int i = 0; i < 6; ++i) strips.push_back(slot(static_cast<int>(SlotKind::METER_BAR), 0, 1, 30000, "0.00 dB", "Mute"));
    sendPage(*h, Screen::MASTER, 70, 0xFF, strips, PageFlags::KEYS_RAW);
    CHECK_EQ(m.page.focus, 0);
    CHECK(!m.page.metersValid);
    CHECK_EQ(m.slotMeterLevel(0), 0);
    m.takeDirty(Dirty::ALL);
    // SLOT_METERS: tracks 4..7, NONE, master L / R
    h->send("SLOT_METERS", {I(70), I(8), I(4), I(5), I(6), I(7), I(0xFFFF), I(0xFFF0), I(0xFFF1), I(0xFFFF)});
    h->send("METERS", {I(201), I(202), I(4), B({10, 20, 30, 40})});
    h->poll();
    CHECK(m.page.metersValid);
    CHECK(m.takeDirty(Dirty::SLOT_METERS));
    CHECK_EQ(m.page.meterSources[0], 4);
    CHECK_EQ(m.slotMeterLevel(0), 10);
    CHECK_EQ(m.slotMeterLevel(3), 40);
    CHECK_EQ(m.slotMeterLevel(4), 0);
    CHECK_EQ(m.slotMeterLevel(5), 201);
    CHECK_EQ(m.slotMeterLevel(6), 202);
    CHECK_EQ(m.slotMeterLevel(8), 0);
    // fewer than 8 sources: the rest NONE; more: dropped; another pageId: ignored
    h->send("SLOT_METERS", {I(70), I(2), I(7), I(6)});
    h->poll();
    CHECK_EQ(m.slotMeterLevel(0), 40);
    CHECK_EQ(m.page.meterSources[2], 0xFFFF);
    h->send("SLOT_METERS", {I(71), I(1), I(5)});
    h->poll();
    CHECK_EQ(m.page.meterSources[0], 7);
    Vals ten = {I(70), I(10)};
    for (int i = 0; i < 10; ++i) ten.push_back(I(i));
    h->send("SLOT_METERS", ten);
    h->poll();
    CHECK_EQ(m.page.meterSources[7], 7);
    CHECK_EQ(m.counters.malformed, 0u);
    // PAGE_TEXT, options and meters are cleared by any PAGE; focus and lists stay with the same pageId
    h->send("PAGE_TEXT", {I(70), S("Hello"), S("Kick\nSnare")});
    h->send("LIST_INFO", {I(70), I(0), I(6), I(2), I(0), I(5), I(2), S("L")});
    h->poll();
    m.setFocus(3);
    CHECK_STR(m.page.text2, "Kick\nSnare");
    sendPage(*h, Screen::MASTER, 70, 0xFF, strips, PageFlags::KEYS_RAW);
    CHECK_STR(m.page.text, "");
    CHECK_STR(m.page.text2, "");
    CHECK(!m.page.metersValid);
    CHECK_EQ(m.slotMeterLevel(0), 0);
    CHECK_EQ(m.page.focus, 3);
    CHECK(m.page.lists[0].valid);
    CHECK_EQ(m.page.lists[0].selected, 2u);
    CHECK(m.takeDirty(Dirty::PAGE_TEXT | Dirty::SLOT_METERS) == (Dirty::PAGE_TEXT | Dirty::SLOT_METERS));
    // a new pageId drops the lists and resets the focus
    sendPage(*h, Screen::MASTER, 72, 0xFF, strips, PageFlags::KEYS_RAW);
    CHECK(!m.page.lists[0].valid);
    CHECK_EQ(m.page.focus, 0);
}

static Vals listInfo(int pageId, int list, int start, int span, int flags, int total, int selected, const char* title) {
    return {I(pageId), I(list), I(start), I(span), I(flags), I(total), I(selected), S(title)};
}

TEST(page_focus_over_slots_lists) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::SAMPLE_LOADER, 0);
    // Sample Loader: ACTION 0-5, BAR 6, OPTIONS 7; list 0 over 0-2 (ACTIVE), list 1 over 3-5
    std::vector<Vals> sl;
    for (int i = 0; i < 6; ++i) sl.push_back(slot(static_cast<int>(SlotKind::ACTION), 0, 1, 0, "A", ""));
    sl.push_back(slot(static_cast<int>(SlotKind::BAR), 0, 1, 1000, "Preview Vol", "-9 dB"));
    sl.push_back(slot(static_cast<int>(SlotKind::OPTIONS), 0, 1, 0, "Source", "Samples"));
    sendPage(*h, Screen::SAMPLE_LOADER, 400, 0xFF, sl);
    CHECK_EQ(m.page.focus, 6);  // before the lists arrive: the first focusable slot
    CHECK_EQ(m.focusedList(), 0xFF);
    h->send("LIST_INFO", listInfo(400, 0, 0, 3, ListFlags::OVER_SLOTS | ListFlags::ACTIVE, 5000, 3, "Samples"));
    h->send("LIST_INFO", listInfo(400, 1, 3, 3, ListFlags::OVER_SLOTS, 48, 0, "Instruments"));
    h->poll();
    CHECK_EQ(m.page.focusList, 0);  // ACTIVE took the focus
    CHECK_EQ(m.page.focus, 0xFF);
    CHECK_EQ(m.focusedList(), 0);
    CHECK(m.listOverSlots(1));
    CHECK_EQ(m.listOfSlot(0), 0xFF);  // ACTION under an OVER_SLOTS list: no LIST slot
    // Right: list 1, slot 6, slot 7, then stays; Left back
    CHECK(m.moveFocus(1));
    CHECK_EQ(m.page.focusList, 1);
    CHECK(m.moveFocus(1));
    CHECK_EQ(m.page.focus, 6);
    CHECK_EQ(m.page.focusList, 0xFF);
    CHECK(m.moveFocus(1));
    CHECK_EQ(m.page.focus, 7);
    CHECK(!m.moveFocus(1));
    CHECK_EQ(m.page.focus, 7);
    CHECK(m.moveFocus(-1));
    CHECK(m.moveFocus(-1));
    CHECK(m.moveFocus(-1));
    CHECK_EQ(m.page.focusList, 0);
    CHECK(!m.moveFocus(-1));
    // a later ACTIVE does not move the focus; the same PAGE keeps a list focus
    m.moveFocus(1);
    h->send("LIST_INFO", listInfo(400, 0, 0, 3, ListFlags::OVER_SLOTS | ListFlags::ACTIVE, 5000, 3, "Samples"));
    h->poll();
    CHECK_EQ(m.page.focusList, 1);
    sendPage(*h, Screen::SAMPLE_LOADER, 400, 0xFF, sl);
    CHECK_EQ(m.page.focusList, 1);
    CHECK_EQ(m.page.focus, 0xFF);
    // setFocus on a slot clears the list focus; setFocusList refuses a non-OVER_SLOTS list
    m.setFocus(7);
    CHECK_EQ(m.page.focusList, 0xFF);
    CHECK_EQ(m.page.focus, 7);
    CHECK(!m.setFocusList(3));
    // a list that loses OVER_SLOTS while focused: the focus falls back to a slot
    CHECK(m.setFocusList(1));
    h->send("LIST_INFO", listInfo(400, 1, 3, 3, 0, 48, 0, "Instruments"));
    h->poll();
    CHECK_EQ(m.page.focusList, 0xFF);
    CHECK_EQ(m.page.focus, 6);
    // a page of ACTION slots only: the first OVER_SLOTS list gets the focus when it arrives (File - Open)
    std::vector<Vals> acts;
    for (int i = 0; i < 8; ++i) acts.push_back(slot(static_cast<int>(SlotKind::ACTION), 0, 1, 0, "A", ""));
    sendPage(*h, Screen::SAMPLE_LOADER, 401, 0xFF, acts);
    CHECK_EQ(m.page.focus, 0xFF);
    CHECK_EQ(m.page.focusList, 0xFF);
    CHECK(!m.moveFocus(1));
    h->send("LIST_INFO", listInfo(401, 1, 3, 3, ListFlags::OVER_SLOTS, 4, 0, "Templates"));
    h->send("LIST_INFO", listInfo(401, 0, 0, 3, ListFlags::OVER_SLOTS, 10, 0, "Recent"));
    h->poll();
    CHECK_EQ(m.page.focusList, 1);  // the first one that arrived
    CHECK(m.moveFocus(-1));
    CHECK_EQ(m.page.focusList, 0);
}

TEST(page_focus_list_slots_and_active) {
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::CONFIG, 0);
    // Config menu: LIST span 2 at 0, LIST span 4 at 2, ACTION 6, 7
    std::vector<Vals> cfg = {slot(static_cast<int>(SlotKind::LIST), 0, 2, 0, "Project", ""),
                             slot(static_cast<int>(SlotKind::EMPTY), SlotFlags::CONTINUED, 1, 0, "", ""),
                             slot(static_cast<int>(SlotKind::LIST), 0, 4, 0, "Tempo", ""),
                             slot(static_cast<int>(SlotKind::EMPTY), SlotFlags::CONTINUED, 1, 0, "", ""),
                             slot(static_cast<int>(SlotKind::EMPTY), SlotFlags::CONTINUED, 1, 0, "", ""),
                             slot(static_cast<int>(SlotKind::EMPTY), SlotFlags::CONTINUED, 1, 0, "", ""),
                             slot(static_cast<int>(SlotKind::ACTION), 0, 1, 0, "Back", ""),
                             slot(static_cast<int>(SlotKind::ACTION), 0, 1, 0, "Enter", "")};
    sendPage(*h, Screen::CONFIG, 600, 0xFF, cfg);
    CHECK_EQ(m.page.focus, 0);
    CHECK_EQ(m.focusedList(), 0xFF);  // no LIST_INFO yet
    h->send("LIST_INFO", listInfo(600, 0, 0, 2, 0, 5, 0, "Groups"));
    h->send("LIST_INFO", listInfo(600, 1, 2, 4, ListFlags::ACTIVE, 6, 1, "Project"));
    h->poll();
    CHECK_EQ(m.page.focus, 2);  // ACTIVE on the LIST slot's list
    CHECK_EQ(m.focusedList(), 1);
    CHECK_EQ(m.listOfSlot(0), 0);
    CHECK(m.moveFocus(-1));
    CHECK_EQ(m.focusedList(), 0);
    CHECK(!m.moveFocus(-1));
    CHECK(m.moveFocus(1));
    CHECK(!m.moveFocus(1));  // ACTION slots are skipped
    // choose mode: new pageId with focusSlot 2; an ACTIVE list elsewhere does not override an explicit focusSlot
    sendPage(*h, Screen::CONFIG, 601, 2, cfg);
    h->send("LIST_INFO", listInfo(601, 0, 0, 2, ListFlags::ACTIVE, 5, 0, "Groups"));
    h->send("LIST_INFO", listInfo(601, 1, 2, 4, 0, 6, 1, "Tempo"));
    h->poll();
    CHECK_EQ(m.page.focus, 2);
    CHECK_EQ(m.focusedList(), 1);
}

// ---------------------------------------------------------------- robustness

// Every host-to-device message with random valid content, then every truncation and random mutations of it,
// fed straight into the model (exact-size heap buffers, so ASan sees any read past the end).
TEST(model_fuzz_all_inbound) {
    std::mt19937 rng(12345);
    auto h = session();
    StcModel& m = h->model;
    m.enterScreen(Screen::INSTRUMENT, 0);
    int decoded = 0;
    for (int round = 0; round < 40; ++round) {
        for (int i = 0; i < kMsgCount; ++i) {
            const LMsg& lm = kMsgs[i];
            if (std::string(lm.dir) == "d2h") continue;
            if (lm.id == 1 || lm.id == 3 || lm.id == 5) continue;  // HELLO, PING, BYE: link
            Vals v = randomVals(lm, rng);
            // keep page messages on the current page now and then
            if (round % 2 == 0 && lm.count > 0 && std::string(lm.fields[0].name) == "pageId") v[0] = I(m.page.pageId);
            if (lm.id == static_cast<uint8_t>(Msg::PAGE)) {
                v[0] = I(static_cast<int>(Screen::INSTRUMENT));
            }
            Bytes p;
            std::string err;
            if (!encodeGeneric(lm, v, p, &err)) {
                CHECK(false);
                continue;
            }
            if (p.size() > kMaxPayload) continue;
            {
                std::vector<uint8_t> buf(p.begin(), p.end());
                Reader r(buf.data(), buf.size());
                m.handleMessage(static_cast<Msg>(lm.id), r);
                // random cell / hit data rarely has the size its header announces: refused as malformed
                if (lm.id != static_cast<uint8_t>(Msg::PATTERN_CELLS) && lm.id != static_cast<uint8_t>(Msg::PATTERN_BEGIN) &&
                    lm.id != static_cast<uint8_t>(Msg::PATTERN_HITS) && lm.id != static_cast<uint8_t>(Msg::PATTERN_NOTES)) {
                    if (r.error()) std::printf("  unexpected error decoding %s\n", lm.name);
                    CHECK(!r.error());
                }
                ++decoded;
            }
            for (size_t cut = 0; cut < p.size(); ++cut) {
                std::unique_ptr<uint8_t[]> buf(new uint8_t[cut ? cut : 1]);
                std::memcpy(buf.get(), p.data(), cut);
                Reader r(buf.get(), cut);
                m.handleMessage(static_cast<Msg>(lm.id), r);
                if (cut < msgFixedSize(lm.id)) CHECK(r.error());
            }
            for (int k = 0; k < 8; ++k) {
                std::vector<uint8_t> buf(p.begin(), p.end());
                if (buf.empty()) break;
                for (int j = 0; j < 3; ++j) buf[rng() % buf.size()] = static_cast<uint8_t>(rng());
                Reader r(buf.data(), buf.size());
                m.handleMessage(static_cast<Msg>(lm.id), r);
            }
            std::uniform_int_distribution<int> len(0, 300);
            std::vector<uint8_t> junk(len(rng));
            for (auto& x : junk) x = static_cast<uint8_t>(rng());
            Reader r(junk.data(), junk.size());
            m.handleMessage(static_cast<Msg>(lm.id), r);
        }
    }
    CHECK(decoded > 500);
    // the model is still consistent
    CHECK(m.page.optionCount <= kMaxOptions);
    CHECK(m.window.trackCount <= kWindowTracks);
    CHECK(m.page.markerCount <= kMaxMarkers);
    for (int i = 0; i < kSlots; ++i)
        CHECK(m.page.slots[i].optFirst + m.page.slots[i].optCount <= m.page.optionCount || m.page.slots[i].optCount == 0);
}

// Random PATTERN_CELLS data (valid and invalid) against a window: never out of bounds.
TEST(pattern_cells_fuzz) {
    std::mt19937 rng(99);
    auto h = session();
    StcModel& m = h->model;
    begin(*h, 1, 1, 256, 0, 16);
    for (int i = 0; i < 3000; ++i) {
        std::uniform_int_distribution<int> len(0, 400);
        Bytes data(len(rng));
        for (auto& x : data) x = static_cast<uint8_t>(rng());
        uint16_t ts = static_cast<uint16_t>(rng() % 20);
        uint8_t tc = static_cast<uint8_t>(rng() % 20);
        uint16_t rs = static_cast<uint16_t>(rng() % 300);
        uint16_t rc = static_cast<uint16_t>(rng() % 40);
        Bytes p = enc("PATTERN_CELLS", {I(1), I(1), I(ts), I(tc), I(rs), I(rc), B(data)});
        std::vector<uint8_t> buf(p.begin(), p.end());
        Reader r(buf.data(), buf.size());
        m.handleMessage(Msg::PATTERN_CELLS, r);
    }
    // valid random rectangles decode without error
    for (int i = 0; i < 300; ++i) {
        uint8_t tc = static_cast<uint8_t>(1 + rng() % 16);
        uint16_t rc = static_cast<uint16_t>(1 + rng() % 64);
        std::vector<Cell> cells;
        for (int k = 0; k < tc * rc; ++k)
            cells.push_back(rng() % 3 ? makeCell(0, 0) : makeCell(static_cast<uint8_t>(rng() % 128), k));
        Bytes p = enc("PATTERN_CELLS", {I(1), I(1), I(0), I(tc), I(0), I(rc), B(encodeCells(cells))});
        Reader r(p.data(), p.size());
        m.handleMessage(Msg::PATTERN_CELLS, r);
        CHECK(!r.error());
        int k = static_cast<int>(rng() % cells.size());
        CHECK(sameCell(*m.cell(static_cast<uint16_t>(k % tc), static_cast<uint16_t>(k / tc)), cells[k]));
    }
}

// The firmware may place the objects in memory that is neither zeroed nor constructed: init() must be enough.
TEST(model_in_unconstructed_memory) {
    alignas(StcLink) static unsigned char linkMem[sizeof(StcLink)];
    alignas(StcModel) static unsigned char modelMem[sizeof(StcModel)];
    std::memset(linkMem, 0xA5, sizeof linkMem);
    std::memset(modelMem, 0x5A, sizeof modelMem);
    StcLink* link = reinterpret_cast<StcLink*>(linkMem);
    StcModel* model = reinterpret_cast<StcModel*>(modelMem);
    static StcModelBridge bridge(model);
    FakePort port;
    DeviceInfo info{0, 1, "v", "b"};
    link->begin(port.transport(), info);
    model->init(link);
    link->setHandler(&bridge);
    CHECK(!model->window.valid);
    CHECK(!model->page.valid);
    CHECK_EQ(model->trackCount(), 0);
    CHECK(model->cell(0, 0) == nullptr);
    CHECK_EQ(model->takeDirty(Dirty::ALL), Dirty::ALL);
    uint8_t wire[64];
    Bytes hello = enc("HELLO", {I(1), I(0), S("h"), S("v")});
    size_t n = frameEncode(1, 0, hello.data(), hello.size(), wire, sizeof wire);
    port.toDevice.insert(port.toDevice.end(), wire, wire + n);
    Bytes tr = enc("TRANSPORT", {I(1), I(2), I(3), I(4), I(5), I(6), I(7)});
    n = frameEncode(22, 1, tr.data(), tr.size(), wire, sizeof wire);
    port.toDevice.insert(port.toDevice.end(), wire, wire + n);
    link->poll(10);
    CHECK(link->sessionActive());
    CHECK(!model->synced());  // TRANSPORT alone (accepted before FX_TABLE) does not complete the burst
    CHECK_EQ(model->transport.row, 3);
    auto f = parseFrames(port.fromDevice);
    CHECK_EQ(f.size(), 1u);
}

// ---------------------------------------------------------------- overview (protocol 1.6, firmware 0.1.7)

static Bytes noteRows(const std::vector<std::vector<uint8_t>>& rows) {
    Bytes out;
    for (const auto& row : rows) out.insert(out.end(), row.begin(), row.end());
    return out;
}

static const uint8_t kON = static_cast<uint8_t>(OverviewNote::NONE);

TEST(overview_not_with_an_older_host) {
    // a host before 1.6 has no PATTERN_NOTES (1.5 would answer with PATTERN_HITS, which has no notes): nothing is sent
    auto h = Host::make();
    for (uint8_t minor : {4, 5}) {
        h->hello(1, minor);
        h->take();
        CHECK(!h->model.overviewSupported());
        CHECK(!h->model.viewOverview(0xFFFF, 0, 32));
        h->link.flush();
        CHECK_EQ(h->take().size(), 0u);
    }
    // and with 1.6 it is
    h->hello(1, 6);
    h->take();
    CHECK(h->model.overviewSupported());
    CHECK(h->model.viewOverview(0xFFFF, 0, 32));
    h->link.flush();
    auto f = h->take();
    CHECK_EQ(Host::count(f, Msg::VIEW_OVERVIEW), 1);
    // a PATTERN_HITS from a host that sends both is ignored without an error
    h->send("PATTERN_HITS", {I(7), I(64), I(0), I(4), I(0), I(1), B(Bytes{0x1B})});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    CHECK(!h->model.overview.valid);
}

TEST(overview_request_and_notes) {
    auto h = Host::make();
    h->hello(1, 6);
    h->take();
    StcModel& m = h->model;
    // before any request: PATTERN_NOTES is stale
    h->send("PATTERN_NOTES", {I(7), I(64), I(0), I(4), I(0), I(1), B(noteRows({{60, 61, 254, 255}}))});
    h->poll();
    CHECK_EQ(m.counters.staleNotes, 1u);
    CHECK(!m.overview.valid);
    // VIEW_OVERVIEW bytes; more than 32 tracks are clamped
    CHECK(m.viewOverview(0xFFFF, 4, 40));
    h->link.flush();
    auto f = h->take();
    CHECK_STR(hex(Host::only(f, Msg::VIEW_OVERVIEW).payload), "ffff" "0400" "20");
    m.takeDirty(Dirty::ALL);
    // rows 0..1 and 62..63 of 32 tracks from 4: every byte value, track by track
    std::vector<std::vector<uint8_t>> rows(2, std::vector<uint8_t>(32));
    for (int r = 0; r < 2; ++r)
        for (int t = 0; t < 32; ++t) rows[r][t] = static_cast<uint8_t>(t * 8 + r * 5);
    h->send("PATTERN_NOTES", {I(7), I(64), I(4), I(32), I(0), I(2), B(noteRows(rows))});
    h->send("PATTERN_NOTES", {I(7), I(64), I(4), I(32), I(62), I(2), B(noteRows(rows))});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);  // no error
    CHECK(m.takeDirty(Dirty::OVERVIEW));
    CHECK(m.overview.valid);
    CHECK_EQ(m.overview.patternId, 7);
    CHECK_EQ(m.overview.length, 64);
    for (int r = 0; r < 2; ++r)
        for (int t = 0; t < 32; ++t) {
            CHECK_EQ(m.overviewNoteAt(static_cast<uint16_t>(4 + t), static_cast<uint16_t>(r)), t * 8 + r * 5);
            CHECK_EQ(m.overviewNoteAt(static_cast<uint16_t>(4 + t), static_cast<uint16_t>(62 + r)), t * 8 + r * 5);
        }
    CHECK_EQ(m.overviewNoteAt(4, 2), kOverviewUnknown);   // a row not received
    CHECK_EQ(m.overviewNoteAt(3, 0), kOverviewUnknown);   // left of the tracks asked for
    CHECK_EQ(m.overviewNoteAt(36, 0), kOverviewUnknown);  // right of them
    CHECK_EQ(m.overviewNoteAt(4, 64), kOverviewUnknown);  // past the length
    // other tracks than asked for: stale, nothing changes
    h->send("PATTERN_NOTES", {I(7), I(64), I(5), I(32), I(0), I(1), B(noteRows({std::vector<uint8_t>(32, 252)}))});
    h->poll();
    CHECK_EQ(m.counters.staleNotes, 2u);
    CHECK_EQ(m.overviewNoteAt(4, 0), 0);
    // the active pattern changed (follow): another pattern resets the rows
    h->send("PATTERN_NOTES", {I(9), I(32), I(4), I(32), I(0), I(1), B(noteRows({std::vector<uint8_t>(32, 48)}))});
    h->poll();
    CHECK_EQ(m.overview.patternId, 9);
    CHECK_EQ(m.overview.length, 32);
    CHECK_EQ(m.overviewNoteAt(4, 0), 48);
    CHECK_EQ(m.overviewNoteAt(4, 1), kOverviewUnknown);
    // a request for one pattern drops notes of another
    CHECK(m.viewOverview(9, 4, 32));
    h->send("PATTERN_NOTES", {I(10), I(32), I(4), I(32), I(0), I(1), B(noteRows({std::vector<uint8_t>(32, 50)}))});
    h->poll();
    CHECK_EQ(m.counters.staleNotes, 3u);
    CHECK_EQ(m.overviewNoteAt(4, 0), 48);
    // 5 tracks at the end of a 256-row pattern
    CHECK(m.viewOverview(0xFFFF, 30, 5));
    h->send("PATTERN_NOTES", {I(9), I(256), I(30), I(5), I(254), I(2), B(noteRows({{60, kON, kON, 254, 252}, {kON, kON, kON, kON, 188}}))});
    h->poll();
    CHECK_EQ(m.overview.trackCount, 5);
    CHECK_EQ(m.overviewNoteAt(30, 254), 60);
    CHECK_EQ(m.overviewNoteAt(31, 254), 255);
    CHECK_EQ(m.overviewNoteAt(33, 254), 254);
    CHECK_EQ(m.overviewNoteAt(34, 254), 252);
    CHECK_EQ(m.overviewNoteAt(34, 255), 188);
    CHECK_EQ(m.overviewNoteAt(35, 255), kOverviewUnknown);
    // closed: later notes are stale
    h->link.flush();
    h->take();
    CHECK(m.viewOverview(0xFFFF, 0, 0));
    h->link.flush();
    CHECK_STR(hex(Host::only(h->take(), Msg::VIEW_OVERVIEW).payload), "ffff" "0000" "00");
    uint32_t stale = m.counters.staleNotes;
    h->send("PATTERN_NOTES", {I(9), I(256), I(30), I(5), I(0), I(1), B(noteRows({{1, 1, 1, 1, 1}}))});
    h->poll();
    CHECK_EQ(m.counters.staleNotes, stale + 1);
    // a new session forgets everything
    h->hello(1, 6);
    CHECK(!m.overview.valid);
}

TEST(overview_malformed_notes) {
    auto h = Host::make();
    h->hello(1, 6);
    h->take();
    StcModel& m = h->model;
    CHECK(m.viewOverview(0xFFFF, 0, 8));
    h->link.flush();
    h->take();
    struct Bad {
        int tc, rowStart, rowCount, bytes, length;
    } bad[] = {
        {8, 0, 2, 15, 64},    // 2 rows of 8 tracks are 16 bytes
        {8, 0, 1, 9, 64},     // too many
        {0, 0, 1, 0, 64},     // no tracks
        {33, 0, 1, 33, 64},   // more than 32 tracks
        {8, 255, 2, 16, 256}, // past row 255
        {8, 0, 1, 8, 300},    // a length past 256 rows
    };
    for (const Bad& b : bad) {
        h->send("PATTERN_NOTES", {I(3), I(b.length), I(0), I(b.tc), I(b.rowStart), I(b.rowCount), B(Bytes(b.bytes, 0x40))});
        h->poll();
        auto f = h->take();
        CHECK_EQ(Host::count(f, Msg::ERROR), 1);
        CHECK(!m.overview.valid);
    }
    // a valid one after them
    h->send("PATTERN_NOTES", {I(3), I(64), I(0), I(8), I(0), I(1), B(Bytes(8, 0x40))});
    h->poll();
    CHECK(m.overview.valid);
    CHECK_EQ(m.overviewNoteAt(7, 0), 0x40);
}

TEST(overview_note_bytes_and_window_first) {
    auto h = Host::make();
    h->hello(1, 6);
    h->take();
    StcModel& m = h->model;
    Cell c;
    std::memset(&c, 0, sizeof c);
    c.note = Note::NONE;
    CHECK_EQ(StcModel::overviewNoteOf(c), 255);
    c.bits = CellBits::NOTE;
    c.note = 60;
    CHECK_EQ(StcModel::overviewNoteOf(c), 60);
    c.bits = CellBits::NOTE | CellBits::EXTRA;
    CHECK_EQ(StcModel::overviewNoteOf(c), 188);  // 128 + 60: more note columns
    c.note = 123;
    CHECK_EQ(StcModel::overviewNoteOf(c), 251);
    c.note = 124;  // the bytes above 251 are taken: no marker for the top four notes
    CHECK_EQ(StcModel::overviewNoteOf(c), 124);
    c.bits = CellBits::NOTE | CellBits::INSTR | CellBits::FX1;
    c.note = 0;
    CHECK_EQ(StcModel::overviewNoteOf(c), 0);
    c.note = Note::OFF;
    CHECK_EQ(StcModel::overviewNoteOf(c), 254);
    c.note = Note::CUT;
    CHECK_EQ(StcModel::overviewNoteOf(c), 253);
    c.note = Note::NONE;
    c.bits = CellBits::FX1;
    CHECK_EQ(StcModel::overviewNoteOf(c), 252);
    c.bits = CellBits::INSTR;
    CHECK_EQ(StcModel::overviewNoteOf(c), 252);
    c.bits = CellBits::EXTRA;
    CHECK_EQ(StcModel::overviewNoteOf(c), 252);
    // the 16-track window of pattern 7 (tracks 0..15), complete, and the overview of tracks 0..31
    begin(*h, 7, 1, 64, 0, 16);
    h->send("PATTERN_END", {I(7), I(1)});
    CHECK(m.viewOverview(0xFFFF, 0, 32));
    h->send("PATTERN_NOTES", {I(7), I(64), I(0), I(32), I(0), I(1), B(noteRows({std::vector<uint8_t>(32, 252)}))});
    h->poll();
    CHECK(m.window.complete);
    // inside the window its (empty) cell wins; outside the overview's byte
    CHECK_EQ(m.overviewNoteAt(2, 0), 255);
    CHECK_EQ(m.overviewNoteAt(20, 0), 252);
    // a local edit shows at once, before the host answers
    CHECK(m.setNote(2, 0, 64));
    CHECK_EQ(m.overviewNoteAt(2, 0), 64);
    // the window still loading (a new BEGIN): the overview's data
    begin(*h, 7, 2, 64, 0, 16);
    CHECK_EQ(m.overviewNoteAt(2, 0), 252);
    // a window of another pattern than the overview: the overview's data
    h->send("PATTERN_END", {I(7), I(2)});
    begin(*h, 8, 3, 64, 0, 16);
    h->send("PATTERN_END", {I(8), I(3)});
    h->poll();
    CHECK_EQ(m.overviewNoteAt(2, 0), 252);
}
