// Project import (protocol 1.7): StcProjectReader against small projects the test writes into a temporary folder
// as the stock firmware stores them (the byte offsets of model/StcTrackerFormat.h, which the firmware build
// checks against the stock structures), read through the real link and model with TP_* frames.
#include <unistd.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>

#include "DiskCard.h"
#include "TestJson.h"
#include "TestMain.h"
#include "TestSupport.h"
#include "model/StcCardFiles.h"
#include "model/StcFileReceiver.h"
#include "model/StcProjectReader.h"

using namespace stc;
using namespace stc::tp;
using namespace stctest;
namespace fs = std::filesystem;

namespace {

void w16(Bytes& b, size_t at, uint16_t v) {
    b[at] = static_cast<uint8_t>(v);
    b[at + 1] = static_cast<uint8_t>(v >> 8);
}
void w32(Bytes& b, size_t at, uint32_t v) {
    w16(b, at, static_cast<uint16_t>(v));
    w16(b, at + 2, static_cast<uint16_t>(v >> 16));
}
void wf(Bytes& b, size_t at, float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    w32(b, at, u);
}
void wstr(Bytes& b, size_t at, const std::string& s) {
    memcpy(b.data() + at, s.data(), s.size());
}
void header(Bytes& b, const char* id, uint16_t type, uint8_t version, uint16_t size) {
    b[0] = static_cast<uint8_t>(id[0]);
    b[1] = static_cast<uint8_t>(id[1]);
    w16(b, kHdrType, type);
    b[4] = 1, b[5] = 7, b[6] = 2, b[7] = 255;
    for (int i = 0; i < 4; ++i) b[kHdrVersion + i] = version;
    w16(b, kHdrSize, size);
}
void save(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

struct Step {
    int8_t note = -1;
    uint8_t instrument = 0, fx1 = 0, v1 = 0, fx2 = 0, v2 = 0;
    int8_t velocity = -1, micro = -1;
};

// a pattern file: version 4 / 5 (6 bytes a step) or 6 (8 bytes)
Bytes patternFile(uint8_t version, uint8_t tracks, uint8_t rows, const std::map<std::pair<int, int>, Step>& steps) {
    uint8_t sb = version >= 6 ? 8 : 6;
    size_t tb = 1 + 128 * sb;
    Bytes b(28 + tracks * tb + 4, 0);
    header(b, "KS", 2, version, static_cast<uint16_t>(b.size()));
    for (int t = 0; t < tracks; ++t) {
        b[28 + t * tb] = static_cast<uint8_t>(rows - 1);
        for (int r = 0; r < 128; ++r) {
            Step s;
            auto it = steps.find({t, r});
            if (it != steps.end()) s = it->second;
            uint8_t* p = b.data() + 28 + t * tb + 1 + r * sb;
            p[0] = static_cast<uint8_t>(s.note);
            p[1] = s.instrument;
            p[2] = s.fx1, p[3] = s.v1, p[4] = s.fx2, p[5] = s.v2;
            if (sb == 8) p[6] = static_cast<uint8_t>(s.velocity), p[7] = static_cast<uint8_t>(s.micro);
        }
    }
    return b;
}

Bytes projectFile(uint8_t version, const std::string& name) {
    size_t size = version >= 17 ? kProjFileV17 : version == 16 ? kProjFileV16 : kProjFileV15;
    Bytes b(size, 0);
    header(b, "MT", 0, version, static_cast<uint16_t>(size));
    const uint8_t song[] = {1, 2, 2, 7};
    memcpy(b.data() + kProjSong, song, sizeof song);
    b[kProjDelayFeedback] = 35;
    w16(b, kProjDelayTime, 375);
    b[kProjDelayParams] = 0x80 | 0x40 | 6;  // ping-pong, synced, rate 6 = 1 step
    b[kProjTrackMute + 1] = 1;
    wf(b, kProjTempo, 97.5f);
    w16(b, kProjTempo + 4, 16);  // patternLength
    wf(b, kProjReverb, 0.7f);
    wf(b, kProjReverb + 4, 0.4f);
    wf(b, kProjReverb + 8, 0.25f);
    wf(b, kProjReverb + 12, 0.5f);
    const char* names[8] = {"Kick", "Snare", "Hats", "Bass \"sub\"", "", "Track 6", "Track 7", "Lead"};
    for (int t = 0; t < 8; ++t) {
        wstr(b, kProjTrackNames + t * kProjTrackNameSize, names[t]);
        b[kProjTrackVolume + t] = 86;
    }
    b[kProjTrackVolume + 1] = 100;
    b[kProjTrackVolume + 2] = 50;
    b[kProjReverbVolume] = 86;
    b[kProjDelayVolume] = 100;
    b[kProjDryMixVolume] = 86;
    for (int i = 0; i < 16; ++i) {
        uint8_t* m = b.data() + kProjMidiInstrument + i * kProjMidiInstrumentSize;
        m[0] = static_cast<uint8_t>(i);
        m[1] = 127;
        const uint8_t cc[6] = {1, 5, 7, 11, 64, 128};
        memcpy(m + 2, cc, 6);
    }
    b[kProjMidiInstrument + 1 * kProjMidiInstrumentSize + 1] = 90;  // MIDI 2: velocity
    b[kProjMidiInstrument + 1 * kProjMidiInstrumentSize + 2] = 74;  // and CC A
    w16(b, kProjDelayFilter, 8000);
    if (version >= 16) {
        wstr(b, kProjMidiTrackNames, "Synth A");
        wstr(b, kProjMidiTrackNames + 3 * kProjMidiTrackNameSize, "Pad");
        b[kProjMidiTrackMute + 3] = 1;
    }
    wstr(b, version >= 17 ? kProjNameV17 : version == 16 ? kProjNameV16 : kProjNameV15, name);
    return b;
}

struct Instr {
    std::string name;
    uint8_t version = 9;
    uint8_t playMode = 0;
    uint32_t frames = 0;
    uint8_t channels = 1;
    bool filter = false;
};

int16_t sampleValue(uint32_t frame, int channel) {
    return static_cast<int16_t>((frame * 7 + 11) * (channel ? 3 : 1) % 30011 - 15000);
}

Bytes instrumentFile(const Instr& in) {
    Bytes b(kInstrFileHeader + static_cast<size_t>(in.frames) * 2 * in.channels, 0);
    header(b, "TI", 1, in.version, kInstrStructSize);
    uint8_t* s = b.data() + kInstrStruct;
    Bytes ins(kInstrStructSize, 0);
    ins[kInsActive] = 1;
    wstr(ins, kInsFileName, in.name);
    w32(ins, kInsLength, in.frames);
    w16(ins, kInsWtWindowSize, 2048);
    ins[kInsPlayMode] = in.playMode;
    w16(ins, kInsStart, 6553);    // 0.1
    w16(ins, kInsLoop1, 16384);
    w16(ins, kInsLoop2, 49151);
    w16(ins, kInsEnd, 65535);
    for (int e = 0; e < 6; ++e) {
        size_t at = kInsEnvelope + e * kEnvSize;
        wf(ins, at + kEnvAmount, 1.0f);
        w16(ins, at + kEnvAttack, 3000);
        wf(ins, at + kEnvSustain, 1.0f);
        w16(ins, at + kEnvRelease, 1000);
        ins[kInsLfo + e * kLfoSize + kLfoShape] = 2;
        wf(ins, kInsLfo + e * kLfoSize + kLfoAmount, 0.5f);
    }
    // amp: an envelope 10 ms attack, 250 ms decay, sustain 0.5, 2 s release
    size_t amp = kInsEnvelope;
    w16(ins, amp + kEnvAttack, 10);
    w16(ins, amp + kEnvDecay, 250);
    wf(ins, amp + kEnvSustain, 0.5f);
    w16(ins, amp + kEnvRelease, 2000);
    ins[amp + kEnvEnable] = 1;
    wf(ins, kInsCutoff, 1.0f);
    ins[kInsVolume] = 50;
    w16(ins, kInsPanning, 50);
    ins[kInsBitDepth] = 16;
    if (in.filter) {
        ins[kInsFilterEnable] = 1;
        ins[kInsFilterType] = 2;  // band-pass
        wf(ins, kInsCutoff, 0.5f);
        wf(ins, kInsResonance, 2.15f);
        ins[kInsVolume] = 100;
        w16(ins, kInsPanning, 75);
        ins[kInsTune] = static_cast<uint8_t>(-12);
        ins[kInsFineTune] = 25;
        w16(ins, kInsGlide, 500);
        ins[kInsDelaySend] = 50;
        ins[kInsReverbSend] = 100;
        ins[kInsOverdrive] = 30;
        ins[kInsBitDepth] = 12;
        // cutoff: an envelope; pan: an LFO (sine is not a stock shape: saw), speed 14 = 1 row
        size_t cut = kInsEnvelope + kEnvCutoff * kEnvSize;
        ins[cut + kEnvEnable] = 1;
        wf(ins, cut + kEnvAmount, 0.75f);
        w16(ins, cut + kEnvAttack, 20);
        size_t pan = kInsEnvelope + kEnvPan * kEnvSize;
        ins[pan + kEnvEnable] = 1;
        ins[pan + kEnvLoop] = 1;
        ins[kInsLfo + kEnvPan * kLfoSize + kLfoShape] = 1;
        ins[kInsLfo + kEnvPan * kLfoSize + kLfoSpeed] = 14;
        wf(ins, kInsLfo + kEnvPan * kLfoSize + kLfoAmount, 0.3f);
    }
    if (in.playMode == 4) {
        ins[kInsSliceNumber] = 3;
        ins[kInsSelectedSlice] = 1;
        w16(ins, kInsSlices + 2, 16384);
        w16(ins, kInsSlices + 4, 32768);
    }
    memcpy(s, ins.data(), ins.size());
    // the audio: every left sample, then every right sample
    for (uint8_t c = 0; c < in.channels; ++c)
        for (uint32_t f = 0; f < in.frames; ++f)
            w16(b, kInstrFileHeader + (static_cast<size_t>(c) * in.frames + f) * 2,
                static_cast<uint16_t>(sampleValue(f, c)));
    return b;
}

// a card in a temporary folder, removed at the end of the test
struct Card {
    fs::path root;
    Card() {
        static int n = 0;
        root = fs::temp_directory_path() / ("stc-tp-" + std::to_string(::getpid()) + "-" + std::to_string(n++));
        fs::remove_all(root);
        fs::create_directories(root / "Projects");
    }
    ~Card() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    std::map<std::pair<int, int>, Step> pattern1() {
        std::map<std::pair<int, int>, Step> s;
        s[{0, 0}] = {60, 0, 18, 80, 31, 10};    // C, instrument 0, Volume 80, Panning 10 (-40)
        s[{0, 4}] = {62, 1, 0, 0, 0, 0};
        s[{0, 8}] = {-4, 0, 0, 0, 0, 0};        // note off
        s[{0, 9}] = {-1, 5, 15, 65, 0, 0};      // tempo 130 on an empty step
        s[{0, 10}] = {-3, 0, 0, 0, 0, 0};       // cut
        s[{0, 11}] = {-2, 0, 0, 0, 0, 0};       // fade
        s[{1, 3}] = {48, 4, 3, 13, 49, 9};      // roll, and effect 49 this firmware does not know
        s[{7, 15}] = {127, 49, 8, 100, 0, 0};   // MIDI instrument 2, CC A
        return s;
    }

    // "Alpha song": file version 15 (8 tracks), patterns 1, 2, 3 (7 only in the song), four instrument files
    void alpha(const std::string& folder = "Alpha song") {
        fs::path p = root / "Projects" / folder;
        save(p / "project.mt", projectFile(15, folder));
        save(p / "patterns" / "pattern_01.mtp", patternFile(4, 8, 16, pattern1()));
        std::map<std::pair<int, int>, Step> full;
        for (int t = 0; t < 8; ++t)
            for (int r = 0; r < 128; ++r)
                full[{t, r}] = {static_cast<int8_t>((t * 13 + r) % 120), static_cast<uint8_t>(r % 2), 22,
                                static_cast<uint8_t>(r % 101), 0, 0};
        save(p / "patterns" / "pattern_02.mtp", patternFile(4, 8, 128, full));
        save(p / "patterns" / "pattern_03.mtp", patternFile(4, 8, 5, {}));
        save(p / "patterns" / "patternsMetadata", Bytes(64, 0));
        save(p / "instruments" / "1 kick.pti", instrumentFile({"kick", 9, 0, 1000, 1, false}));
        save(p / "instruments" / "02 pad.pti", instrumentFile({"pad", 9, 1, 300, 2, true}));
        save(p / "instruments" / "3 old.pti", instrumentFile({"old", 8, 0, 10, 1, false}));
        save(p / "instruments" / "5 slices.pti", instrumentFile({"slices", 9, 4, 0, 1, false}));
        save(p / "instruments" / "x.pti", Bytes(10, 0));
        save(p / "instruments" / "notes.txt", Bytes(10, 0));
    }

    // "Beta": file version 16, 16-track patterns of version 6 with velocity / micro-move columns, a synth note
    void beta() {
        fs::path p = root / "Projects" / "Beta";
        save(p / "project.mt", projectFile(16, "Beta"));
        std::map<std::pair<int, int>, Step> s = pattern1();
        s[{2, 0}] = {60, 0, 0, 0, 0, 0, 100, -1};
        s[{2, 1}] = {-1, 0, 0, 0, 0, 0, -1, 40};
        s[{8, 0}] = {64, 64, 0, 0, 0, 0};   // synth 1
        s[{15, 31}] = {65, 50, 0, 0, 0, 0}; // MIDI 3
        save(p / "patterns" / "pattern_01.mtp", patternFile(6, 16, 32, s));
        save(p / "patterns" / "pattern_02.mtp", patternFile(5, 12, 16, pattern1()));
        save(p / "instruments" / "1 kick.pti", instrumentFile({"kick", 9, 0, 100, 1, false}));
    }

    void workspace() {
        fs::path p = root / "Workspace";
        save(p / "project.mt", projectFile(15, "Alpha song"));
        save(p / "patterns" / "pattern_01.mtp", patternFile(4, 8, 16, pattern1()));
        save(p / "instruments" / "instrument_01.pti", instrumentFile({"kick", 9, 0, 50, 1, false}));
        save(p / "instruments" / "instrument_02.pti", instrumentFile({"header only", 9, 0, 0, 1, false}));
        save(p / "instruments" / "instrument_04.mti", Bytes(100, 0));
    }
};

// link + model + reader on a card
struct Rig {
    Card card;
    DiskCard disk{card.root.string()};
    ProjectReaderState state{};
    std::unique_ptr<Host> h = Host::make();
    ProjectReader reader{disk, &h->model.out, state};
    uint16_t nextReq = 100;

    Rig() {
        h->model.setTpHandler(&reader);
        h->hello(1, 7);
        h->take();
    }
    std::vector<Frame> pump(int passes = 1) {
        std::vector<Frame> all;
        for (int i = 0; i < passes; ++i) {
            h->poll();
            reader.poll();
            h->link.flush();
            auto f = h->take();
            all.insert(all.end(), f.begin(), f.end());
        }
        return all;
    }
    struct Status {
        bool got = false;
        uint8_t state = 0, error = 0;
        uint16_t detail = 0;
        int passes = 0;
    };
    Status open(const std::string& name) {
        h->send("TP_OPEN", {S(name)});
        Status st;
        for (int i = 0; i < 2000 && !st.got; ++i) {
            for (const Frame& f : pump()) {
                if (f.id != static_cast<uint8_t>(Msg::TP_STATUS)) continue;
                st.got = true;
                st.state = f.payload[0];
                st.error = f.payload[1];
                st.detail = rd16(f.payload.data() + 2);
            }
            st.passes = i + 1;
        }
        return st;
    }
    struct Data {
        uint16_t req = 0, index = 0;
        uint8_t kind = 0, status = 0xFF;
        uint32_t offset = 0, total = 0;
        Bytes data;
    };
    static Data parse(const Frame& f) {
        Data d;
        const uint8_t* p = f.payload.data();
        d.req = rd16(p);
        d.kind = p[2];
        d.index = rd16(p + 3);
        d.offset = rd32(p + 5);
        d.total = rd32(p + 9);
        d.status = p[13];
        d.data.assign(f.payload.begin() + 14, f.payload.end());
        return d;
    }
    Data read(ImportKind kind, uint16_t index, uint32_t offset) {
        uint16_t req = nextReq++;
        h->send("TP_READ", {I(req), I(static_cast<int>(kind)), I(index), I(offset)});
        Data d;
        for (const Frame& f : pump(3)) {
            if (f.id != static_cast<uint8_t>(Msg::TP_DATA)) continue;
            d = parse(f);
            CHECK(f.ok);
            CHECK_EQ(d.req, req);
            CHECK_EQ(d.kind, static_cast<uint8_t>(kind));
            CHECK_EQ(d.index, index);
            CHECK_EQ(d.offset, offset);
        }
        CHECK(d.status != 0xFF);  // exactly one answer came
        return d;
    }
    // the whole item, slice by slice from offset 0, as a host reads it
    Bytes fetch(ImportKind kind, uint16_t index) {
        Bytes all;
        uint32_t total = 0;
        do {
            Data d = read(kind, index, static_cast<uint32_t>(all.size()));
            CHECK_EQ(d.status, static_cast<uint8_t>(ImportReadStatus::OK));
            if (d.status != 0 || d.data.empty()) break;
            CHECK(d.data.size() <= kImportChunk);
            if (all.empty()) total = d.total;
            CHECK_EQ(d.total, total);
            // a full slice unless it is the last
            CHECK(d.data.size() == kImportChunk || all.size() + d.data.size() == total);
            all.insert(all.end(), d.data.begin(), d.data.end());
        } while (all.size() < total);
        CHECK_EQ(all.size(), total);
        return all;
    }
    JValue json(ImportKind kind, uint16_t index) {
        Bytes b = fetch(kind, index);
        std::string text(b.begin(), b.end());
        JValue v;
        if (!parseJson(text, v)) {
            std::printf("  not JSON: %s\n", text.c_str());
            CHECK(false);
        }
        for (char c : text) CHECK(c >= 0x20 && c <= 0x7E);
        return v;
    }
};

bool near(double a, double b, double tol = 1e-3) {
    return a - b <= tol && b - a <= tol;
}

// the 8 bytes of a step in a PATTERN item
const uint8_t* stepAt(const Bytes& item, int tracks, int rows, int track, int row) {
    (void)tracks;
    return item.data() + 4 + (static_cast<size_t>(track) * rows + row) * 8;
}

}  // namespace

// ---------------------------------------------------------------- messages

TEST(tp_messages_reach_the_handler) {
    struct Rec : TpHandler {
        std::string log;
        void tpListReq(uint16_t start) override { log += "list " + std::to_string(start) + ";"; }
        void tpOpen(const char* name) override { log += "open '" + std::string(name) + "';"; }
        void tpRead(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset) override {
            log += "read " + std::to_string(req) + " " + std::to_string(kind) + " " + std::to_string(index) + " " +
                   std::to_string(offset) + ";";
        }
        void tpClose() override { log += "close;"; }
        void tpSessionLost() override { log += "lost;"; }
    } rec;
    auto h = Host::make();
    // without a handler (a device without PROJECT_IMPORT) the messages are ignored: no ERROR, nothing sent
    h->hello(1, 7);
    h->take();
    h->send("TP_LIST_REQ", {I(0)});
    h->send("TP_OPEN", {S("x")});
    h->send("TP_READ", {I(1), I(1), I(0), I(0)});
    h->send("TP_CLOSE", {});
    h->poll();
    CHECK_EQ(h->take().size(), 0u);
    CHECK_EQ(h->model.counters.malformed, 0u);

    h->model.setTpHandler(&rec);
    h->send("TP_LIST_REQ", {I(48)});
    h->send("TP_OPEN", {S("My Song 2")});
    h->send("TP_OPEN", {S("")});
    h->send("TP_READ", {I(0xBEEF), I(4), I(47), I(0x12345678)});
    h->send("TP_CLOSE", {});
    h->poll();
    CHECK_STR(rec.log, "list 48;open 'My Song 2';open '';read 48879 4 47 305419896;close;");
    // truncated payloads are counted as malformed and do not reach the handler
    rec.log.clear();
    h->sendFrame(static_cast<uint8_t>(Msg::TP_READ), {1, 0, 2});
    h->sendFrame(static_cast<uint8_t>(Msg::TP_LIST_REQ), {1});
    h->poll();
    CHECK_STR(rec.log, "");
    CHECK_EQ(h->model.counters.malformed, 2u);
    // a new session and the end of one close the project
    h->hello(1, 7);
    CHECK_STR(rec.log, "lost;lost;");  // the old session ended, the new one started
    h->send("BYE", {I(0)});
    h->poll();
    CHECK_STR(rec.log, "lost;lost;lost;");
}

// ---------------------------------------------------------------- the list

TEST(tp_list_sorted_in_pages) {
    Rig r;
    std::vector<std::string> names;
    for (int i = 0; i < 53; ++i) {
        char n[40];
        std::snprintf(n, sizeof n, "%s %02d", i % 3 == 0 ? "song" : i % 3 == 1 ? "Song" : "beat", (i * 7) % 53);
        names.push_back(n);
    }
    names.push_back("a");
    names.push_back("B");
    names.push_back("Zeta 32 characters long name....");  // 32: the longest
    for (const auto& n : names) fs::create_directories(r.card.root / "Projects" / n);
    // not listed: a file, a hidden folder, a name of 33 characters, a name outside ASCII
    save(r.card.root / "Projects" / "recents", Bytes(4, 0));
    fs::create_directories(r.card.root / "Projects" / ".hidden");
    fs::create_directories(r.card.root / "Projects" / "Zeta 33 characters long name.....");
    fs::create_directories(r.card.root / "Projects" / "caf\xC3\xA9");
    std::sort(names.begin(), names.end(),
              [](const std::string& a, const std::string& b) { return ProjectReader::compareNames(a.c_str(), b.c_str()) < 0; });
    CHECK_STR(names[0], "a");
    CHECK_STR(names[1], "B");
    CHECK_STR(names[2], "beat 01");

    auto ask = [&](uint16_t start, uint16_t& total, uint8_t& flags) {
        r.h->send("TP_LIST_REQ", {I(start)});
        std::vector<std::string> got;
        auto f = r.pump();
        CHECK_EQ(Host::count(f, Msg::TP_LIST), 1);
        const Bytes& p = Host::only(f, Msg::TP_LIST).payload;
        CHECK_EQ(rd16(p.data()), start);
        total = rd16(p.data() + 2);
        flags = p[4];
        size_t at = 6;
        for (int i = 0; i < p[5]; ++i) {
            got.emplace_back(reinterpret_cast<const char*>(p.data() + at + 1), p[at]);
            at += 1 + p[at];
        }
        CHECK_EQ(at, p.size());
        return got;
    };
    // as a host reads it: from 0 on until it has `total`
    std::vector<std::string> all;
    uint16_t total = 0;
    uint8_t flags = 0;
    int messages = 0;
    r.disk.dirOpens = 0;
    do {
        auto page = ask(static_cast<uint16_t>(all.size()), total, flags);
        CHECK(page.size() <= kMaxListItemsPerMessage);
        CHECK(!page.empty());
        if (page.empty()) break;
        all.insert(all.end(), page.begin(), page.end());
        ++messages;
    } while (all.size() < total);
    CHECK_EQ(total, names.size());
    CHECK_EQ(messages, 3);
    CHECK_EQ(r.disk.dirOpens, 3);  // going on from the last message takes one pass over the folder
    CHECK(all == names);
    CHECK_EQ(flags, 0);
    // any start, in any order
    for (uint16_t start : {30, 0, 55, 5, 24, 48}) {
        auto page = ask(start, total, flags);
        CHECK_EQ(total, names.size());
        size_t want = std::min<size_t>(kMaxListItemsPerMessage, names.size() - start);
        CHECK(page.size() >= 1 && page.size() <= want);
        for (size_t i = 0; i < page.size(); ++i) CHECK_STR(page[i], names[start + i]);
    }
    CHECK_EQ(ask(56, total, flags).size(), 0u);
    CHECK_EQ(ask(500, total, flags).size(), 0u);
    CHECK_EQ(total, names.size());

    // the working copy, and no card
    r.card.workspace();
    ask(0, total, flags);
    CHECK_EQ(flags, ImportListFlags::WORKSPACE);
    r.disk.present = false;
    CHECK_EQ(ask(0, total, flags).size(), 0u);
    CHECK_EQ(total, 0);
    CHECK_EQ(flags, ImportListFlags::NO_CARD);
}

TEST(tp_list_without_projects_folder) {
    Rig r;
    fs::remove_all(r.card.root / "Projects");
    r.h->send("TP_LIST_REQ", {I(0)});
    auto f = r.pump();
    const Bytes& p = Host::only(f, Msg::TP_LIST).payload;
    CHECK_EQ(p.size(), 6u);
    CHECK_EQ(rd16(p.data() + 2), 0);
    CHECK_EQ(p[4], 0);
}

// ---------------------------------------------------------------- open, read, close

TEST(tp_open_reads_one_file_per_pass) {
    Rig r;
    r.card.alpha();
    Rig::Status st = r.open("Alpha song");
    CHECK(st.got);
    CHECK_EQ(st.state, static_cast<uint8_t>(ImportState::OPEN));
    CHECK_EQ(st.error, 0);
    // project file, pattern folder, 3 patterns, the song, 48 instrument slots
    CHECK(st.passes >= 1 + 1 + 3 + 1 + 48 && st.passes <= 60);
    CHECK(r.reader.isOpen());
    const ProjectReaderState& s = r.reader.state();
    CHECK_EQ(s.tracks, 8);
    CHECK_EQ(s.patternRows[1], 16);
    CHECK_EQ(s.patternRows[2], 128);
    CHECK_EQ(s.patternRows[3], 5);
    CHECK_EQ(s.patternRows[7], 16);  // in the song, no file: the project's length for new patterns
    CHECK_EQ(s.patternRows[4], 0);
    CHECK_EQ(s.slots[0].state, ProjectReaderState::SLOT_OK);
    CHECK_EQ(s.slots[0].frames, 1000u);
    CHECK_EQ(s.slots[1].channels, 2);
    CHECK_EQ(s.slots[1].frames, 300u);
    CHECK_EQ(s.slots[2].state, ProjectReaderState::SLOT_VERSION);
    CHECK_EQ(s.slots[3].state, ProjectReaderState::SLOT_NONE);
    CHECK_EQ(s.slots[4].state, ProjectReaderState::SLOT_OK);
    CHECK_EQ(s.slots[4].frames, 0u);
}

TEST(tp_info) {
    Rig r;
    r.card.alpha();
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
    JValue v = r.json(ImportKind::INFO, 0);
    CHECK_EQ(v["format"].n, 1);
    CHECK_STR(v["device"].s, "Tracker");
    CHECK_STR(v["source"].s, "firmware 1.7.2");
    CHECK_STR(v["name"].s, "Alpha song");
    CHECK(near(v["bpm"].n, 97.5));
    CHECK_EQ(v["swing"].n, 50);
    CHECK_EQ(v["rowsPerBeat"].n, 4);
    CHECK_EQ(v["tracks"].size(), 8u);
    CHECK_STR(v["tracks"][0]["name"].s, "Kick");
    CHECK_STR(v["tracks"][3]["name"].s, "Bass \"sub\"");
    CHECK_STR(v["tracks"][4]["name"].s, "Track 5");  // no name in the file
    CHECK(near(v["tracks"][0]["gainDb"].n, 0.0, 0.01));
    CHECK(near(v["tracks"][1]["gainDb"].n, 6.0, 0.01));
    CHECK(near(v["tracks"][2]["gainDb"].n, -15.0, 0.02));  // mixAmpLogValues[50]
    CHECK(!v["tracks"][0]["mute"].b && v["tracks"][1]["mute"].b);
    CHECK(near(v["master"]["gainDb"].n, 0.0, 0.01));
    CHECK(near(v["delay"]["timeSeconds"].n, 0.375));
    CHECK(near(v["delay"]["syncBeats"].n, 0.25));
    CHECK(near(v["delay"]["feedback"].n, 0.35));
    CHECK(v["delay"]["pingPong"].b);
    CHECK(near(v["delay"]["returnDb"].n, 6.0, 0.01));
    CHECK_EQ(v["delay"]["filterHz"].n, 8000);
    CHECK(near(v["reverb"]["size"].n, 0.7) && near(v["reverb"]["damping"].n, 0.4) && near(v["reverb"]["diffusion"].n, 0.5));
    CHECK(near(v["reverb"]["predelaySeconds"].n, 0.25 * 5000 / 44100, 1e-4));
    CHECK_EQ(v["song"].size(), 4u);
    CHECK(v["song"][0].n == 1 && v["song"][1].n == 2 && v["song"][2].n == 2 && v["song"][3].n == 7);
    CHECK_EQ(v["patterns"].size(), 4u);
    CHECK(v["patterns"][0]["index"].n == 1 && v["patterns"][0]["length"].n == 16);
    CHECK(v["patterns"][1]["index"].n == 2 && v["patterns"][1]["length"].n == 128);
    CHECK(v["patterns"][2]["index"].n == 3 && v["patterns"][2]["length"].n == 5);
    CHECK(v["patterns"][3]["index"].n == 7 && v["patterns"][3]["length"].n == 16);
    // instruments: the four files, and MIDI 2 because a note uses it
    CHECK_EQ(v["instruments"].size(), 5u);
    CHECK(v["instruments"][0]["index"].n == 0);
    CHECK_STR(v["instruments"][0]["name"].s, "kick");
    CHECK_STR(v["instruments"][0]["kind"].s, "sample");
    CHECK_STR(v["instruments"][1]["name"].s, "pad");
    CHECK(v["instruments"][2]["index"].n == 2);
    CHECK_STR(v["instruments"][2]["kind"].s, "unsupported");
    CHECK(v["instruments"][3]["index"].n == 4);
    CHECK_STR(v["instruments"][3]["kind"].s, "slice");
    CHECK(v["instruments"][4]["index"].n == 49);
    CHECK_STR(v["instruments"][4]["kind"].s, "midi");
    CHECK_STR(v["instruments"][4]["name"].s, "MIDI 2");
    // the effect table: the known ones and the unknown type the patterns use
    CHECK_EQ(v["fx"].size(), static_cast<size_t>(fxKnownCount() + 1));
    CHECK_EQ(v["fx"][v["fx"].size() - 1]["id"].n, 49);
    CHECK_STR(v["fx"][v["fx"].size() - 1]["unit"].s, "raw");
    CHECK(v["notes"]["empty"].n == 255 && v["notes"]["off"].n == 254 && v["notes"]["cut"].n == 253 &&
          v["notes"]["fade"].n == 252);
    // notices: one instrument file not read, one without audio
    CHECK_EQ(v["notices"].size(), 2u);
    CHECK(v["notices"][0].s.find("1 instrument file could not be read") == 0);
    CHECK(v["notices"][1].s.find("1 instrument is without audio") == 0);
}

TEST(tp_pattern_steps) {
    Rig r;
    r.card.alpha();
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
    Bytes p = r.fetch(ImportKind::PATTERN, 1);
    CHECK_EQ(p.size(), 4u + 8u * 16u * 8u);
    CHECK(p[0] == 1 && p[1] == 8 && rd16(p.data() + 2) == 16);
    const uint8_t want00[8] = {60, 0, 18, 80, 0, 31, 0xD8, 0xFF};
    CHECK(std::equal(want00, want00 + 8, stepAt(p, 8, 16, 0, 0)));
    const uint8_t want04[8] = {62, 1, 0, 0, 0, 0, 0, 0};
    CHECK(std::equal(want04, want04 + 8, stepAt(p, 8, 16, 0, 4)));
    CHECK_EQ(stepAt(p, 8, 16, 0, 8)[0], 254);
    CHECK_EQ(stepAt(p, 8, 16, 0, 8)[1], 255);
    const uint8_t want09[8] = {255, 255, 15, 130, 0, 0, 0, 0};  // tempo as shown: 130
    CHECK(std::equal(want09, want09 + 8, stepAt(p, 8, 16, 0, 9)));
    CHECK_EQ(stepAt(p, 8, 16, 0, 10)[0], 253);
    CHECK_EQ(stepAt(p, 8, 16, 0, 11)[0], 252);
    const uint8_t want13[8] = {48, 4, 3, 13, 0, 49, 9, 0};
    CHECK(std::equal(want13, want13 + 8, stepAt(p, 8, 16, 1, 3)));
    const uint8_t want715[8] = {127, 49, 8, 100, 0, 0, 0, 0};
    CHECK(std::equal(want715, want715 + 8, stepAt(p, 8, 16, 7, 15)));
    const uint8_t empty[8] = {255, 255, 0, 0, 0, 0, 0, 0};
    CHECK(std::equal(empty, empty + 8, stepAt(p, 8, 16, 3, 3)));

    // the long pattern: 8 * 128 steps, every one checked (several slices, slice ends inside steps)
    Bytes q = r.fetch(ImportKind::PATTERN, 2);
    CHECK_EQ(q.size(), 4u + 8u * 128u * 8u);
    for (int t = 0; t < 8; ++t)
        for (int row = 0; row < 128; ++row) {
            const uint8_t* s = stepAt(q, 8, 128, t, row);
            CHECK_EQ(s[0], (t * 13 + row) % 120);
            CHECK_EQ(s[1], row % 2);
            CHECK_EQ(s[2], 22);
            CHECK_EQ(s[3], row % 101);
            CHECK(s[4] == 0 && s[5] == 0 && s[6] == 0 && s[7] == 0);
        }
    // the pattern without a file: empty steps of the default length
    Bytes e = r.fetch(ImportKind::PATTERN, 7);
    CHECK_EQ(e.size(), 4u + 8u * 16u * 8u);
    for (size_t i = 4; i < e.size(); i += 8) CHECK(std::equal(empty, empty + 8, e.data() + i));

    // any offset gives the bytes of that place; a repeated read gives the same
    for (uint32_t off : {0u, 1u, 3u, 4u, 5u, 11u, 1023u, 1024u, 1029u, 4099u, 8195u}) {
        Rig::Data d = r.read(ImportKind::PATTERN, 2, off);
        CHECK_EQ(d.status, 0);
        CHECK_EQ(d.total, q.size());
        CHECK_EQ(d.data.size(), std::min<size_t>(kImportChunk, q.size() - off));
        CHECK(std::equal(d.data.begin(), d.data.end(), q.begin() + off));
        Rig::Data again = r.read(ImportKind::PATTERN, 2, off);
        CHECK(again.data == d.data);
    }
}

TEST(tp_instruments_and_samples) {
    Rig r;
    r.card.alpha();
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));

    JValue k = r.json(ImportKind::INSTRUMENT, 0);
    CHECK_EQ(k["index"].n, 0);
    CHECK_STR(k["name"].s, "kick");
    CHECK_STR(k["kind"].s, "sample");
    CHECK(k["sample"]["frames"].n == 1000 && k["sample"]["rate"].n == 44100 && k["sample"]["channels"].n == 1 &&
          k["sample"]["bytes"].n == 2044);
    CHECK_STR(k["play"].s, "oneshot");
    CHECK(near(k["start"].n, 0.1, 1e-4) && near(k["end"].n, 1.0) && near(k["loopStart"].n, 0.25, 1e-4) &&
          near(k["loopEnd"].n, 0.75, 1e-4));
    CHECK(near(k["gainDb"].n, 0.0, 0.01) && k["pan"].n == 0 && k["tuneSemitones"].n == 0 && k["fineCents"].n == 0);
    CHECK_STR(k["amp"]["mode"].s, "envelope");
    CHECK(near(k["amp"]["attack"].n, 0.01) && near(k["amp"]["decay"].n, 0.25) && near(k["amp"]["sustain"].n, 0.5) &&
          near(k["amp"]["release"].n, 2.0) && near(k["amp"]["amount"].n, 1.0) && k["amp"]["delay"].n == 0);
    CHECK(!k.has("filter"));
    CHECK_EQ(k["modulation"].size(), 0u);
    CHECK(k["overdrive"].n == 0 && k["bitDepth"].n == 16 && k["delaySend"].n == 0 && k["reverbSend"].n == 0);
    CHECK(!k.has("slices") && !k.has("wavetable") && !k.has("granular") && !k.has("midi"));

    JValue p = r.json(ImportKind::INSTRUMENT, 1);
    CHECK_STR(p["play"].s, "forward");
    CHECK(p["sample"]["frames"].n == 300 && p["sample"]["channels"].n == 2 && p["sample"]["bytes"].n == 1244);
    CHECK(near(p["gainDb"].n, 24.0, 0.01) && near(p["pan"].n, 0.5) && p["tuneSemitones"].n == -12 &&
          p["fineCents"].n == 25 && near(p["glideSeconds"].n, 0.5));
    CHECK_STR(p["filter"]["type"].s, "bandpass");
    CHECK(near(p["filter"]["cutoffHz"].n, 541.9, 0.1) && near(p["filter"]["resonance"].n, 0.5));
    CHECK_EQ(p["modulation"].size(), 2u);
    CHECK_STR(p["modulation"][0]["target"].s, "cutoff");
    CHECK_STR(p["modulation"][0]["mode"].s, "envelope");
    CHECK(near(p["modulation"][0]["amount"].n, 0.75) && near(p["modulation"][0]["attack"].n, 0.02));
    CHECK_STR(p["modulation"][1]["target"].s, "pan");
    CHECK_STR(p["modulation"][1]["mode"].s, "lfo");
    CHECK_STR(p["modulation"][1]["shape"].s, "saw");
    CHECK(near(p["modulation"][1]["amount"].n, 0.3) && p["modulation"][1]["cycleRows"].n == 1);
    CHECK(near(p["overdrive"].n, 0.3) && p["bitDepth"].n == 12 && near(p["delaySend"].n, 0.1) &&
          near(p["reverbSend"].n, 1.0));

    JValue old = r.json(ImportKind::INSTRUMENT, 2);
    CHECK_STR(old["kind"].s, "unsupported");
    CHECK(old["reason"].s.find("version 8") != std::string::npos);

    JValue sl = r.json(ImportKind::INSTRUMENT, 4);
    CHECK_STR(sl["kind"].s, "slice");
    CHECK(!sl.has("sample"));
    CHECK_EQ(sl["slices"].size(), 3u);
    CHECK(sl["slices"][0].n == 0 && near(sl["slices"][1].n, 0.25, 1e-4) && near(sl["slices"][2].n, 0.5, 1e-4));
    CHECK_EQ(sl["selectedSlice"].n, 2);

    JValue m = r.json(ImportKind::INSTRUMENT, 49);
    CHECK_STR(m["kind"].s, "midi");
    CHECK(m["midi"]["channel"].n == 2 && m["midi"]["velocity"].n == 90);
    CHECK(m["midi"]["cc"].size() == 6 && m["midi"]["cc"][0].n == 74 && m["midi"]["cc"][5].n == 128);

    // SAMPLE: a WAV file; mono as stored
    Bytes w = r.fetch(ImportKind::SAMPLE, 0);
    CHECK_EQ(w.size(), 2044u);
    CHECK(std::string(w.begin(), w.begin() + 4) == "RIFF" && std::string(w.begin() + 8, w.begin() + 12) == "WAVE");
    CHECK(rd16(w.data() + 22) == 1 && rd32(w.data() + 24) == 44100 && rd32(w.data() + 40) == 2000);
    for (uint32_t f = 0; f < 1000; ++f) CHECK_EQ(static_cast<int16_t>(rd16(w.data() + 44 + f * 2)), sampleValue(f, 0));
    // stereo: left and right alternate
    Bytes s = r.fetch(ImportKind::SAMPLE, 1);
    CHECK_EQ(s.size(), 1244u);
    CHECK(rd16(s.data() + 22) == 2 && rd32(s.data() + 40) == 1200 && rd16(s.data() + 32) == 4);
    for (uint32_t f = 0; f < 300; ++f) {
        CHECK_EQ(static_cast<int16_t>(rd16(s.data() + 44 + f * 4)), sampleValue(f, 0));
        CHECK_EQ(static_cast<int16_t>(rd16(s.data() + 44 + f * 4 + 2)), sampleValue(f, 1));
    }
    // slices at odd offsets, in any order, repeated
    for (uint32_t off : {1243u, 0u, 43u, 44u, 45u, 46u, 47u, 221u, 1024u, 1u}) {
        Rig::Data d = r.read(ImportKind::SAMPLE, 1, off);
        CHECK_EQ(d.status, 0);
        CHECK_EQ(d.total, 1244u);
        CHECK_EQ(d.data.size(), std::min<size_t>(kImportChunk, s.size() - off));
        CHECK(std::equal(d.data.begin(), d.data.end(), s.begin() + off));
    }
    // the same INFO and INSTRUMENT bytes again after other items were read
    Bytes info1 = r.fetch(ImportKind::INFO, 0);
    r.fetch(ImportKind::PATTERN, 2);
    CHECK(r.fetch(ImportKind::INFO, 0) == info1);
}

TEST(tp_read_errors_and_close) {
    Rig r;
    r.card.alpha();
    // not open
    Rig::Data d = r.read(ImportKind::INFO, 0, 0);
    CHECK_EQ(d.status, static_cast<uint8_t>(ImportReadStatus::NOT_OPEN));
    CHECK(d.data.empty() && d.total == 0);
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
    auto status = [&](ImportKind kind, uint16_t index, uint32_t offset) { return r.read(kind, index, offset).status; };
    const uint8_t noItem = static_cast<uint8_t>(ImportReadStatus::NO_SUCH_ITEM);
    const uint8_t badOffset = static_cast<uint8_t>(ImportReadStatus::BAD_OFFSET);
    CHECK_EQ(status(ImportKind::INFO, 1, 0), noItem);
    CHECK_EQ(status(ImportKind::PATTERN, 0, 0), noItem);
    CHECK_EQ(status(ImportKind::PATTERN, 4, 0), noItem);
    CHECK_EQ(status(ImportKind::PATTERN, 256, 0), noItem);
    CHECK_EQ(status(ImportKind::INSTRUMENT, 3, 0), noItem);   // no file
    CHECK_EQ(status(ImportKind::INSTRUMENT, 48, 0), noItem);  // MIDI 1: not used
    CHECK_EQ(status(ImportKind::INSTRUMENT, 67, 0), noItem);
    CHECK_EQ(status(ImportKind::SAMPLE, 2, 0), noItem);       // not readable
    CHECK_EQ(status(ImportKind::SAMPLE, 4, 0), noItem);       // no audio
    CHECK_EQ(status(ImportKind::SAMPLE, 49, 0), noItem);
    CHECK_EQ(status(static_cast<ImportKind>(9), 0, 0), noItem);
    CHECK_EQ(status(ImportKind::PATTERN, 1, 4 + 8 * 16 * 8), badOffset);
    CHECK_EQ(status(ImportKind::SAMPLE, 0, 2044), badOffset);
    CHECK_EQ(status(ImportKind::INFO, 0, 1000000), badOffset);
    CHECK_EQ(r.read(ImportKind::INFO, 0, 1000000).total > 5000, true);  // the size comes with the error
    // a read error (the card stops answering)
    r.disk.failReads = true;
    CHECK_EQ(status(ImportKind::SAMPLE, 0, 100), static_cast<uint8_t>(ImportReadStatus::READ_ERROR));
    CHECK_EQ(status(ImportKind::INFO, 0, 0), static_cast<uint8_t>(ImportReadStatus::READ_ERROR));
    r.disk.failReads = false;
    CHECK_EQ(status(ImportKind::SAMPLE, 0, 100), 0);

    // more reads at once than the queue holds: the first kTpReadQueue are answered in order, the rest dropped
    for (int i = 0; i < kTpReadQueue + 3; ++i)
        r.h->send("TP_READ", {I(500 + i), I(2), I(2), I(static_cast<uint32_t>(i) * 1024)});
    std::vector<uint16_t> reqs;
    for (const Frame& f : r.pump(6))
        if (f.id == static_cast<uint8_t>(Msg::TP_DATA)) reqs.push_back(Rig::parse(f).req);
    CHECK_EQ(reqs.size(), static_cast<size_t>(kTpReadQueue));
    for (size_t i = 0; i < reqs.size(); ++i) CHECK_EQ(reqs[i], 500 + i);

    // close
    r.h->send("TP_CLOSE", {});
    auto f = r.pump();
    const Bytes& p = Host::only(f, Msg::TP_STATUS).payload;
    CHECK(p[0] == static_cast<uint8_t>(ImportState::CLOSED) && p[1] == 0);
    CHECK(!r.reader.isOpen());
    CHECK_EQ(status(ImportKind::INFO, 0, 0), static_cast<uint8_t>(ImportReadStatus::NOT_OPEN));
    // closing again is answered too
    r.h->send("TP_CLOSE", {});
    f = r.pump();
    CHECK_EQ(Host::count(f, Msg::TP_STATUS), 1);
}

TEST(tp_open_errors) {
    Rig r;
    r.card.alpha();
    auto expect = [&](const std::string& name, ImportError e, int detail = -1) {
        Rig::Status st = r.open(name);
        CHECK(st.got);
        CHECK_EQ(st.state, static_cast<uint8_t>(ImportState::ERROR));
        CHECK_EQ(st.error, static_cast<uint8_t>(e));
        if (detail >= 0) CHECK_EQ(st.detail, detail);
        CHECK(!r.reader.isOpen() && !r.reader.opening());
    };
    expect("No such song", ImportError::NOT_FOUND);
    expect("../Alpha song", ImportError::NOT_FOUND);
    expect("Alpha song/patterns", ImportError::NOT_FOUND);
    expect("a name that is far longer than thirty-two characters", ImportError::NOT_FOUND);
    expect("", ImportError::NOT_FOUND);  // no working copy on this card
    // a folder without project.mt
    fs::create_directories(r.card.root / "Projects" / "Empty");
    expect("Empty", ImportError::NOT_FOUND);
    // project files this firmware cannot read: too short, another version, not a project file
    save(r.card.root / "Projects" / "Short" / "project.mt", Bytes(100, 0));
    expect("Short", ImportError::UNREADABLE, static_cast<int>(ImportKind::INFO));
    save(r.card.root / "Projects" / "V11" / "project.mt", projectFile(15, "x"));
    {
        Bytes b = projectFile(15, "x");
        for (int i = 0; i < 4; ++i) b[kHdrVersion + i] = 11;
        save(r.card.root / "Projects" / "V11" / "project.mt", b);
        b = projectFile(15, "x");
        b[0] = 'X';
        save(r.card.root / "Projects" / "NotMt" / "project.mt", b);
    }
    expect("V11", ImportError::UNREADABLE, static_cast<int>(ImportKind::INFO));
    expect("NotMt", ImportError::UNREADABLE, static_cast<int>(ImportKind::INFO));
    // a pattern file of a version before 4
    r.card.alpha("Old pattern");
    save(r.card.root / "Projects" / "Old pattern" / "patterns" / "pattern_02.mtp", patternFile(3, 8, 16, {}));
    expect("Old pattern", ImportError::UNREADABLE, static_cast<int>(ImportKind::PATTERN));
    // a firmware file transfer is running
    r.reader.setBusy(true);
    expect("Alpha song", ImportError::BUSY);
    r.reader.setBusy(false);
    // no card
    r.disk.present = false;
    expect("Alpha song", ImportError::NO_CARD);
    r.disk.present = true;
    // after all that the good one still opens
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
}

TEST(tp_open_replaces_and_session_closes) {
    Rig r;
    r.card.alpha();
    r.card.beta();
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
    CHECK_EQ(r.reader.state().tracks, 8);
    // a second TP_OPEN closes the first project
    CHECK_EQ(r.open("Beta").state, static_cast<uint8_t>(ImportState::OPEN));
    CHECK_EQ(r.reader.state().tracks, 16);
    CHECK_STR(r.json(ImportKind::INFO, 0)["name"].s, "Beta");
    // a TP_OPEN during the opening starts over with the new name: one TP_STATUS, for the last
    r.h->send("TP_OPEN", {S("Alpha song")});
    r.pump(5);
    CHECK(r.reader.opening());
    Rig::Status st = r.open("Beta");
    CHECK_EQ(st.state, static_cast<uint8_t>(ImportState::OPEN));
    CHECK_EQ(r.reader.state().tracks, 16);
    // reads asked during the opening are answered once it is open
    r.h->send("TP_OPEN", {S("Alpha song")});
    r.h->send("TP_READ", {I(7), I(1), I(0), I(0)});
    int statusAt = -1, dataAt = -1, n = 0;
    for (int i = 0; i < 200 && dataAt < 0; ++i)
        for (const Frame& f : r.pump()) {
            if (f.id == static_cast<uint8_t>(Msg::TP_STATUS)) statusAt = n;
            if (f.id == static_cast<uint8_t>(Msg::TP_DATA)) {
                dataAt = n;
                CHECK_EQ(Rig::parse(f).status, 0);
            }
            ++n;
        }
    CHECK(statusAt >= 0 && dataAt > statusAt);
    // a new HELLO closes the project without a reply
    r.h->hello(1, 7);
    auto f = r.h->take();
    CHECK_EQ(Host::count(f, Msg::TP_STATUS), 0);
    CHECK(!r.reader.isOpen());
    CHECK_EQ(r.read(ImportKind::INFO, 0, 0).status, static_cast<uint8_t>(ImportReadStatus::NOT_OPEN));
    // the card pulled while a project is open: TP_STATUS ERROR NO_CARD
    CHECK_EQ(r.open("Alpha song").state, static_cast<uint8_t>(ImportState::OPEN));
    r.disk.present = false;
    f = r.pump();
    const Bytes& p = Host::only(f, Msg::TP_STATUS).payload;
    CHECK(p[0] == static_cast<uint8_t>(ImportState::ERROR) && p[1] == static_cast<uint8_t>(ImportError::NO_CARD));
    CHECK(!r.reader.isOpen());
}

TEST(tp_project_with_midi_tracks_and_synths) {
    Rig r;
    r.card.beta();
    CHECK_EQ(r.open("Beta").state, static_cast<uint8_t>(ImportState::OPEN));
    JValue v = r.json(ImportKind::INFO, 0);
    CHECK_EQ(v["tracks"].size(), 16u);
    CHECK_STR(v["tracks"][8]["name"].s, "Synth A");
    CHECK_STR(v["tracks"][8]["kind"].s, "midi");
    CHECK_STR(v["tracks"][9]["name"].s, "Track 10");
    CHECK_STR(v["tracks"][11]["name"].s, "Pad");
    CHECK(v["tracks"][11]["mute"].b && !v["tracks"][8]["mute"].b);
    CHECK(!v["tracks"][0].has("kind"));
    // kick, MIDI 2, MIDI 3, synth 1
    CHECK_EQ(v["instruments"].size(), 4u);
    CHECK(v["instruments"][2]["index"].n == 50);
    CHECK(v["instruments"][3]["index"].n == 64);
    CHECK_STR(v["instruments"][3]["kind"].s, "unsupported");
    CHECK_STR(v["instruments"][3]["name"].s, "Synth 1");
    CHECK_EQ(v["notices"].size(), 2u);
    CHECK(v["notices"][0].s.find("1 synth instrument of") == 0);
    CHECK(v["notices"][1].s.find("2 steps with a velocity or micro-move") == 0);
    JValue syn = r.json(ImportKind::INSTRUMENT, 64);
    CHECK_STR(syn["kind"].s, "unsupported");
    CHECK(syn["reason"].s.find("synth") != std::string::npos);

    // the 16-track pattern of 8-byte steps
    Bytes p = r.fetch(ImportKind::PATTERN, 1);
    CHECK_EQ(p.size(), 4u + 16u * 32u * 8u);
    CHECK(p[1] == 16 && rd16(p.data() + 2) == 32);
    const uint8_t want00[8] = {60, 0, 18, 80, 0, 31, 0xD8, 0xFF};
    CHECK(std::equal(want00, want00 + 8, stepAt(p, 16, 32, 0, 0)));
    CHECK_EQ(stepAt(p, 16, 32, 8, 0)[0], 64);
    CHECK_EQ(stepAt(p, 16, 32, 8, 0)[1], 64);
    CHECK_EQ(stepAt(p, 16, 32, 15, 31)[0], 65);
    CHECK_EQ(stepAt(p, 16, 32, 15, 31)[1], 50);
    CHECK_EQ(stepAt(p, 16, 32, 2, 0)[0], 60);
    // the 12-track pattern is given with the project's 16 tracks: the last four are empty
    Bytes q = r.fetch(ImportKind::PATTERN, 2);
    CHECK_EQ(q.size(), 4u + 16u * 16u * 8u);
    CHECK_EQ(q[1], 16);
    CHECK(std::equal(want00, want00 + 8, stepAt(q, 16, 16, 0, 0)));
    CHECK_EQ(stepAt(q, 16, 16, 7, 15)[0], 127);
    const uint8_t empty[8] = {255, 255, 0, 0, 0, 0, 0, 0};
    for (int t = 8; t < 16; ++t)
        for (int row = 0; row < 16; ++row) CHECK(std::equal(empty, empty + 8, stepAt(q, 16, 16, t, row)));
}

TEST(tp_workspace) {
    Rig r;
    r.card.workspace();
    Rig::Status st = r.open("");
    CHECK_EQ(st.state, static_cast<uint8_t>(ImportState::OPEN));
    JValue v = r.json(ImportKind::INFO, 0);
    CHECK_STR(v["name"].s, "Alpha song");  // the name the working copy carries
    CHECK_EQ(v["patterns"].size(), 3u);    // 1, and 2 and 7 from the song
    CHECK_EQ(v["instruments"].size(), 4u); // two .pti, the .mti, MIDI 2
    CHECK_STR(v["instruments"][0]["name"].s, "kick");
    CHECK_STR(v["instruments"][1]["name"].s, "header only");
    CHECK_STR(v["instruments"][2]["kind"].s, "unsupported");
    CHECK_EQ(v["instruments"][2]["index"].n, 3);
    CHECK_EQ(r.fetch(ImportKind::SAMPLE, 0).size(), 144u);
    CHECK_EQ(r.read(ImportKind::SAMPLE, 1, 0).status, static_cast<uint8_t>(ImportReadStatus::NO_SUCH_ITEM));
    JValue old = r.json(ImportKind::INSTRUMENT, 3);
    CHECK(old["reason"].s.find(".mti") != std::string::npos);
}

TEST(tp_names) {
    CHECK(ProjectReader::validName("My Song"));
    CHECK(ProjectReader::validName("a"));
    CHECK(!ProjectReader::validName(""));
    CHECK(!ProjectReader::validName(nullptr));
    CHECK(!ProjectReader::validName("."));
    CHECK(!ProjectReader::validName(".."));
    CHECK(!ProjectReader::validName(".Trashes"));
    CHECK(!ProjectReader::validName("a/b"));
    CHECK(!ProjectReader::validName("a\\b"));
    CHECK(!ProjectReader::validName("caf\xC3\xA9"));
    CHECK(ProjectReader::validName("12345678901234567890123456789012"));
    CHECK(!ProjectReader::validName("123456789012345678901234567890123"));
    CHECK(ProjectReader::compareNames("abc", "ABD") < 0);
    CHECK(ProjectReader::compareNames("b", "A") > 0);
    CHECK(ProjectReader::compareNames("a", "a") == 0);
    CHECK(ProjectReader::compareNames("A", "a") < 0);
    CHECK(ProjectReader::compareNames("ab", "abc") < 0);
    CHECK(ProjectReader::compareNames("Song 2", "song 10") > 0);
}

// ---------------------------------------------------------------- everything at once

namespace {

// a card for the firmware receiver that takes everything (the transfer's content is not the subject here)
struct NullStore : FileStore {
    bool cardPresent() override { return true; }
    bool makeDir() override { return true; }
    bool tempExists() override { return false; }
    bool removeTemp() override { return true; }
    bool createTemp() override { return true; }
    bool write(const uint8_t*, size_t) override { return true; }
    void close() override {}
    bool openTempRead() override { return true; }
    size_t read(uint8_t*, size_t) override { return 0; }
    bool replace(const char*) override { return true; }
};

}  // namespace

// Found on the device (8 Dec 2026): text printed by the SD layer landed in the link's byte stream during an import
// that followed card reads. That cause is outside this code (the Serial port of the platform, now silent in the
// controller build); this test holds the part that is in it: whatever the host mixes (project import, card files,
// a firmware transfer, ordinary traffic), with a port that takes few bytes at a time, the device's stream is
// only well-formed frames, every slice carries the bytes of its place, and no message is built in the send
// scratch while a slice waits there (StcOut::scratchConflicts(), an abort in this build).
TEST(tp_card_firmware_and_controller_traffic_mixed) {
    Card card;
    card.alpha();
    card.beta();
    Bytes wav(200000);
    for (size_t i = 0; i < wav.size(); ++i) wav[i] = static_cast<uint8_t>(i * 7 + (i >> 9));
    save(card.root / "Samples" / "loop one.wav", wav);
    save(card.root / "Samples" / "small.wav", Bytes(wav.begin(), wav.begin() + 3000));
    for (int i = 0; i < 40; ++i) save(card.root / "Samples" / "Many" / ("f " + std::to_string(i) + ".wav"), Bytes(5, 1));

    // the reference: every project item, read alone
    std::map<std::string, std::map<uint32_t, Bytes>> ref;  // project -> (kind << 16 | index) -> bytes
    for (const char* name : {"Alpha song", "Beta"}) {
        Rig r0;
        fs::remove_all(r0.card.root);
        fs::create_directory_symlink(card.root, r0.card.root);
        CHECK_EQ(r0.open(name).state, static_cast<uint8_t>(ImportState::OPEN));
        const ProjectReaderState& st = r0.reader.state();
        ref[name][(1u << 16)] = r0.fetch(ImportKind::INFO, 0);
        for (uint16_t p = 1; p <= 255; ++p)
            if (st.patternRows[p]) ref[name][(2u << 16) | p] = r0.fetch(ImportKind::PATTERN, p);
        for (uint16_t i = 0; i < kSampleInstruments; ++i) {
            if (st.slots[i].state != ProjectReaderState::SLOT_NONE) ref[name][(3u << 16) | i] = r0.fetch(ImportKind::INSTRUMENT, i);
            if (st.slots[i].state == ProjectReaderState::SLOT_OK && st.slots[i].frames)
                ref[name][(4u << 16) | i] = r0.fetch(ImportKind::SAMPLE, i);
        }
        fs::remove(r0.card.root);  // the link, not the card
    }

    for (unsigned seed : {1u, 2u, 3u}) {
        DiskCard disk(card.root.string()), filesDisk(card.root.string());
        ProjectReaderState state{};
        CardFilesState cardState{};
        NullStore store;
        auto h = Host::make();
        ProjectReader reader(disk, &h->model.out, state);
        CardFiles files(filesDisk, &h->model.out, cardState);
        FileReceiver rx(store, h->model.out);
        h->model.setTpHandler(&reader);
        h->model.setCardHandler(&files);
        h->model.setFileReceiver(&rx);
        h->hello(1, 7);
        Bytes stream = h->port.fromDevice;
        h->port.fromDevice.clear();

        std::mt19937 rng(seed);
        auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
        std::string open;                                   // the project the host believes is open
        std::map<uint16_t, std::pair<std::string, uint32_t>> tpAsked;   // req -> project, key
        std::map<uint16_t, uint32_t> tpOffset;
        std::map<uint16_t, std::pair<std::string, uint32_t>> cardAsked;  // req -> path, offset
        uint16_t req = 1;
        uint32_t fileOffset = 0;
        const char* paths[] = {"/Samples/loop one.wav", "/Samples/small.wav", "/Samples/none.wav", "/Samples"};
        for (int step = 0; step < 4000; ++step) {
            switch (pick(14)) {
            case 0:
                if (!open.empty() && pick(25)) break;  // mostly a project stays open for a while
                open = pick(2) ? "Alpha song" : "Beta";
                h->send("TP_OPEN", {S(open)});
                tpAsked.clear();  // reads of the project before are dropped by the device
                break;
            case 1: case 2: case 3: case 4: {
                if (open.empty()) break;
                auto it = ref[open].begin();
                std::advance(it, pick(static_cast<int>(ref[open].size())));
                uint32_t off = static_cast<uint32_t>(pick(static_cast<int>(it->second.size()) + 20));
                if (pick(3) == 0) off = (off / 1024) * 1024;
                h->send("TP_READ", {I(req), I(it->first >> 16), I(it->first & 0xFFFF), I(off)});
                tpAsked[req] = {open, it->first};
                tpOffset[req] = off;
                ++req;
                break;
            }
            case 5: case 6: case 7: {
                const char* path = paths[pick(3)];
                uint32_t off = static_cast<uint32_t>(pick(pick(4) ? 2900 : 200100));
                h->send("CARD_READ", {I(req), I(off), S(path)});
                cardAsked[req] = {path, off};
                ++req;
                break;
            }
            case 8:
                h->send("CARD_DIR_REQ", {I(req++), I(pick(50)), S(pick(2) ? "/Samples/Many" : paths[pick(4)])});
                break;
            case 9:
                if (pick(4) == 0) h->send("TP_LIST_REQ", {I(pick(3))});
                if (pick(40) == 0) {
                    h->send("TP_CLOSE", {});
                    open.clear();
                    tpAsked.clear();
                }
                break;
            case 10:  // a firmware transfer now and then: begin, a few chunks, abort
                if (!rx.active() && pick(30) == 0) {
                    h->send("FILE_BEGIN", {I(1), I(100000), I(0), S("PolyendTracker_X.ptf")});
                    fileOffset = 0;
                } else if (rx.active() && pick(2)) {
                    h->send("FILE_DATA", {I(fileOffset), B(Bytes(512, 0x3A))});
                    fileOffset += 512;
                } else if (rx.active()) {
                    h->send("FILE_ABORT", {});
                }
                break;
            case 11:  // ordinary traffic, both ways
                h->send("PING", {I(step)});
                h->send("TOAST", {I(0), I(100), I(0), S("mixed traffic")});
                h->model.out.sendNote(1, 3, 60, 100, 0xFFFF, 0xFFFF);
                h->model.out.sendKey(1, Key::PLAY, KeyState::PRESS, 0);
                break;
            case 12:
                h->model.out.sendLog(1, "a log line of some length, sent between the slices of an import");
                break;
            default: break;
            }
            // the main loop, as app/ProjectImport.cpp runs it; the port takes a little or a lot
            h->port.chunkLimit = pick(4) == 0 ? pick(300) : -1;
            h->poll();
            const bool transfer = rx.active();
            rx.poll();
            reader.setBusy(transfer);
            reader.poll();
            files.setBusy(transfer || reader.opening() || reader.state().readCount != 0);
            files.poll();
            h->link.flush();
            stream.insert(stream.end(), h->port.fromDevice.begin(), h->port.fromDevice.end());
            h->port.fromDevice.clear();
        }
        h->port.chunkLimit = -1;
        for (int i = 0; i < 50; ++i) {
            h->poll();
            reader.poll();
            files.setBusy(reader.opening() || reader.state().readCount != 0);
            files.poll();
            h->link.flush();
        }
        stream.insert(stream.end(), h->port.fromDevice.begin(), h->port.fromDevice.end());

        // the stream: frames only, and every slice the bytes of its place
        auto frames = parseFrames(stream);
        int bad = 0, tpOk = 0, cardOk = 0, wrong = 0;
        uint8_t expectSeq = 0;
        bool first = true;
        for (const Frame& f : frames) {
            if (!f.ok) {
                ++bad;
                continue;
            }
            if (f.id == static_cast<uint8_t>(Msg::HELLO_ACK)) expectSeq = f.seq, first = false;
            if (!first && f.seq != expectSeq) ++bad;  // nothing lost, nothing twice
            expectSeq = static_cast<uint8_t>(f.seq + 1);
            if (f.id == static_cast<uint8_t>(Msg::TP_DATA)) {
                Rig::Data d = Rig::parse(f);
                if (d.status != 0) continue;
                // an answer may belong to a project opened before; the bytes must be those of one of the two
                uint32_t key = (static_cast<uint32_t>(d.kind) << 16) | d.index;
                bool match = false;
                for (const auto& project : ref) {
                    auto it = project.second.find(key);
                    if (it == project.second.end() || d.total != it->second.size() || d.offset >= it->second.size()) continue;
                    size_t n = std::min<size_t>(kImportChunk, it->second.size() - d.offset);
                    if (d.data.size() == n && std::equal(d.data.begin(), d.data.end(), it->second.begin() + d.offset)) match = true;
                }
                match ? ++tpOk : ++wrong;
            }
            if (f.id == static_cast<uint8_t>(Msg::CARD_DATA)) {
                const uint8_t* p = f.payload.data();
                uint16_t r = rd16(p);
                uint32_t off = rd32(p + 2), total = rd32(p + 6);
                if (p[10] != 0) continue;
                const Bytes data(f.payload.begin() + 11, f.payload.end());
                auto it = cardAsked.find(r);
                bool match = it != cardAsked.end() && it->second.second == off;
                if (match) {
                    size_t size = it->second.first == "/Samples/small.wav" ? 3000 : wav.size();
                    match = total == size && off < size && data.size() == std::min<size_t>(kImportChunk, size - off) &&
                            std::equal(data.begin(), data.end(), wav.begin() + off);
                }
                match ? ++cardOk : ++wrong;
            }
        }
        CHECK_EQ(bad, 0);
        CHECK_EQ(wrong, 0);
        CHECK(tpOk > 50);
        CHECK(cardOk > 50);
        CHECK(frames.size() > 2000);
        CHECK_EQ(h->model.out.scratchConflicts(), 0u);
        CHECK_EQ(h->model.counters.malformed, 0u);
        if (bad || wrong || tpOk <= 50 || cardOk <= 50) std::printf("  seed %u: %zu frames, %d bad, %d wrong, %d + %d slices right\n", seed, frames.size(), bad, wrong, tpOk, cardOk);
    }
}

TEST(out_scratch_guard_counts_a_message_between_buffer_and_send) {
    // the guard itself: only observable without the abort, so here it is checked that the pairs clear it
    auto h = Host::make();
    h->hello(1, 7);
    h->take();
    StcOut& o = h->model.out;
    o.tpDataBuffer()[0] = 1;
    CHECK(o.sendTpData(1, 1, 0, 0, 1, ImportReadStatus::OK, 1));
    CHECK(o.sendLog(1, "after the slice"));
    o.cardDataBuffer()[0] = 2;
    CHECK(o.sendCardData(2, 0, 1, CardStatus::OK, 1));
    CHECK(o.sendLog(1, "after the slice"));
    CHECK_EQ(o.scratchConflicts(), 0u);
    h->link.flush();
    CHECK_EQ(h->take().size(), 4u);
}
