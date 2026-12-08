// model/StcTrackerFormat: stock values to plain units, the step encoder, the file layouts and the effect table.
#include <cmath>
#include <set>
#include <string>

#include "TestJson.h"
#include "TestMain.h"
#include "ampLogarythmicValues.h"
#include "model/StcTrackerFormat.h"

using namespace stc;
using namespace stc::tp;
using namespace stctest;

static bool near(double a, double b, double tol) {
    return std::fabs(a - b) <= tol;
}

TEST(tp_volume_laws) {
    // the stock tables, entry by entry
    for (int v = 0; v <= 100; ++v) {
        CHECK(instrumentGain(static_cast<uint8_t>(v)) == ampLogValues[v]);
        CHECK(mixerGain(static_cast<uint8_t>(v)) == mixAmpLogValues[v]);
        CHECK(sendGain(static_cast<uint8_t>(v)) == sendsAmpLogValues[v]);
    }
    CHECK(instrumentGain(200) == ampLogValues[100]);
    // what they mean: instrument volume 50 is 0 dB and 100 is +24 dB, the mixer's 86 is 0 dB and 100 +6 dB
    CHECK(near(gainToDb(instrumentGain(50)), 0.0, 0.01));
    CHECK(near(gainToDb(instrumentGain(100)), 24.0, 0.01));
    CHECK(near(gainToDb(instrumentGain(1)), -24.0, 0.01));
    CHECK(near(gainToDb(mixerGain(86)), 0.0, 0.01));
    CHECK(near(gainToDb(mixerGain(100)), 6.0, 0.01));
    CHECK(near(gainToDb(sendGain(100)), 0.0, 0.01));
    CHECK(near(gainToDb(sendGain(50)), -20.0, 0.01));
    CHECK(near(gainToDb(0.0f), -96.0, 0.001));
}

TEST(tp_cutoff_lfo_delay_glide) {
    CHECK(near(cutoffHz(0.0f), 20.0, 0.001));
    CHECK(near(cutoffHz(1.0f), 20.0 * std::pow(2.0, 477.0 / 50.0), 1.0));  // 14888 Hz
    CHECK(near(cutoffHz(0.5f), 20.0 * std::pow(2.0, 238.0 / 50.0), 0.5));  // index 238.5 cut to 238
    CHECK(near(cutoffHz(-1.0f), 20.0, 0.001));
    CHECK(near(cutoffHz(7.0f), cutoffHz(1.0f), 0.001));
    CHECK(near(lfoRows(true, 0), 24, 0));
    CHECK(near(lfoRows(true, 9), 1, 0));
    CHECK(near(lfoRows(true, 23), 0.015625, 0));
    CHECK(near(lfoRows(true, 99), 0.015625, 0));
    CHECK(near(lfoRows(false, 0), 128, 0));
    CHECK(near(lfoRows(false, 14), 1, 0));
    CHECK(near(lfoRows(false, 28), 0.015625, 0));
    CHECK(near(delaySyncRows(0), 8, 0));
    CHECK(near(delaySyncRows(3), 3, 0));  // the real project's setting: 3 steps = 0.75 beat
    CHECK(near(delaySyncRows(18), 0.03125, 0));
    CHECK(near(glideFxSeconds(0), 0, 0));
    CHECK(near(glideFxSeconds(25), 0.5, 1e-6));
    CHECK(near(glideFxSeconds(50), 1.0, 1e-6));
    CHECK(near(glideFxSeconds(75), 8.0, 1e-6));
    CHECK(near(glideFxSeconds(100), 15.0, 1e-6));
}

TEST(tp_notes_and_shown_values) {
    CHECK_EQ(noteToWire(60), 60);  // the stock number is the MIDI number
    CHECK_EQ(noteToWire(0), 0);
    CHECK_EQ(noteToWire(127), 127);
    CHECK_EQ(noteToWire(-1), wire::kNoteEmpty);
    CHECK_EQ(noteToWire(-2), wire::kNoteFade);
    CHECK_EQ(noteToWire(-3), wire::kNoteCut);
    CHECK_EQ(noteToWire(-4), wire::kNoteOff);
    CHECK_EQ(noteToWire(-9), wire::kNoteEmpty);
    CHECK_EQ(fxShownValue(15, 65), 130);   // tempo
    CHECK_EQ(fxShownValue(31, 0), -50);    // panning
    CHECK_EQ(fxShownValue(34, 198), 99);   // micro-tune
    CHECK_EQ(fxShownValue(40, 0), -24);    // tune
    CHECK_EQ(fxShownValue(25, 0), 1);      // slice
    CHECK_EQ(fxShownValue(18, 77), 77);    // volume
    CHECK_EQ(fxShownValue(16, 255), 255);
}

TEST(tp_step_encoder) {
    uint8_t out[8];
    // note 62, instrument 5, fx1 volume 80, fx2 panning 10 (shown -40)
    const uint8_t a[6] = {62, 5, 18, 80, 31, 10};
    encodeStep(a, out);
    const uint8_t wantA[8] = {62, 5, 18, 80, 0, 31, 0xD8, 0xFF};
    CHECK(std::equal(out, out + 8, wantA));
    // no note: no instrument; tempo 200 -> 400
    const uint8_t b[6] = {0xFF, 7, 15, 200, 0, 99};
    encodeStep(b, out);
    const uint8_t wantB[8] = {255, 255, 15, 0x90, 0x01, 0, 0, 0};
    CHECK(std::equal(out, out + 8, wantB));
    // note off (cut), the instrument is dropped
    const uint8_t c[6] = {0xFD, 3, 0, 0, 0, 0};
    encodeStep(c, out);
    CHECK_EQ(out[0], wire::kNoteCut);
    CHECK_EQ(out[1], wire::kNoInstrument);
    emptyStep(out);
    const uint8_t wantE[8] = {255, 255, 0, 0, 0, 0, 0, 0};
    CHECK(std::equal(out, out + 8, wantE));
}

TEST(tp_file_layouts) {
    // the sizes of real files
    ProjectLayout p15 = projectLayout(15, 1800);
    CHECK(p15.ok && p15.midiTracks == 0 && p15.nameOffset == 1539);
    ProjectLayout p16 = projectLayout(16, 2320);
    CHECK(p16.ok && p16.midiTracks == 8 && p16.nameOffset == 2060);
    ProjectLayout p17 = projectLayout(17, 2324);
    CHECK(p17.ok && p17.midiTracks == 8 && p17.nameOffset == 2064);
    CHECK(!projectLayout(11, 1800).ok);
    CHECK(!projectLayout(18, 2400).ok);
    CHECK(!projectLayout(16, 1800).ok);  // too short for its version
    CHECK(!projectLayout(15, 600).ok);
    ProjectLayout p13 = projectLayout(13, 1795);
    CHECK(p13.ok && p13.nameOffset == 0);

    PatternLayout a = patternLayout(4, 6184);
    CHECK(a.ok && a.tracks == 8 && a.stepBytes == 6);
    CHECK_EQ(a.stepOffset(0, 0), 29u);
    CHECK_EQ(a.stepOffset(1, 2), 28u + 769u + 1u + 12u);
    PatternLayout b = patternLayout(5, 12336);
    CHECK(b.ok && b.tracks == 16 && b.stepBytes == 6);
    PatternLayout c = patternLayout(5, 9260);
    CHECK(c.ok && c.tracks == 12);
    PatternLayout d = patternLayout(6, 16432);
    CHECK(d.ok && d.tracks == 16 && d.stepBytes == 8);
    PatternLayout e = patternLayout(6, 12332);
    CHECK(e.ok && e.tracks == 12);
    CHECK(!patternLayout(3, 6184).ok);
    CHECK(!patternLayout(7, 16432).ok);
    CHECK(!patternLayout(4, 6000).ok);
    CHECK(!patternLayout(4, 20).ok);
}

TEST(tp_fx_table) {
    static uint8_t buf[32768];
    uint8_t seen[32] = {0};
    seen[18 >> 3] |= 1u << (18 & 7);    // a known one
    seen[49 >> 3] |= 1u << (49 & 7);    // unknown
    seen[200 >> 3] |= 1u << (200 & 7);  // unknown
    JsonOut j(buf, sizeof buf, 0);
    writeFxTable(j, seen);
    CHECK(j.total() < sizeof buf);
    std::string text(reinterpret_cast<char*>(buf), j.stored());
    JValue v;
    CHECK(parseJson(text, v));
    CHECK_EQ(v.size(), static_cast<size_t>(fxKnownCount() + 2));
    std::set<int> ids;
    static const std::set<std::string> units = {"gain", "pan", "semitones", "cents", "seconds", "probability",
                                                "hitsPerRow", "rows", "bool", "fraction", "index", "hz", "bits",
                                                "bpm", "percent", "none", "range", "midi", "raw"};
    for (size_t i = 0; i < v.size(); ++i) {
        const JValue& f = v[i];
        int id = static_cast<int>(f["id"].n);
        CHECK(id >= 1 && id <= 255);
        CHECK(ids.insert(id).second);  // every id once
        for (const char* key : {"id", "name", "label", "letter", "min", "max", "unit", "lo", "hi", "persist"})
            CHECK(f.has(key));
        CHECK(units.count(f["unit"].s) == 1);
        CHECK_EQ(f["letter"].s.size(), 1u);
        CHECK(f["min"].n <= f["max"].n);
        const std::string& persist = f["persist"].s;
        CHECK(persist == "step" || persist == "note" || persist == "track");
        CHECK(f.has("reset") == (persist == "track"));
        if (f.has("points")) {
            // sorted by value, the first at min and the last at max
            const JValue& pts = f["points"];
            CHECK(pts.size() >= 2);
            CHECK(pts[0][0].n == f["min"].n);
            CHECK(pts[pts.size() - 1][0].n == f["max"].n);
            for (size_t k = 1; k < pts.size(); ++k) CHECK(pts[k][0].n > pts[k - 1][0].n);
        }
    }
    auto byId = [&](int id) -> const JValue& {
        static const JValue none;
        for (size_t i = 0; i < v.size(); ++i)
            if (static_cast<int>(v[i]["id"].n) == id) return v[i];
        return none;
    };
    // a few entries in full
    const JValue& vol = byId(18);
    CHECK_STR(vol["name"].s, "volume");
    CHECK_STR(vol["letter"].s, "V");
    CHECK_STR(vol["persist"].s, "note");
    CHECK(near(vol["points"][10][0].n, 50, 0) && near(vol["points"][10][1].n, 1.0, 1e-4));
    CHECK(near(vol["points"][20][1].n, 15.8489, 1e-3));
    const JValue& pan = byId(31);
    CHECK_STR(pan["name"].s, "pan");
    CHECK(pan["min"].n == -50 && pan["max"].n == 50 && pan["lo"].n == -1 && pan["hi"].n == 1);
    const JValue& tempo = byId(15);
    CHECK_STR(tempo["persist"].s, "track");
    CHECK_STR(tempo["reset"].s, "pattern");
    CHECK(tempo["min"].n == 8 && tempo["max"].n == 400 && tempo["stop"].n == 8);
    CHECK_STR(byId(17)["reset"].s, "never");
    const JValue& lp = byId(27);
    CHECK_STR(lp["unit"].s, "hz");
    CHECK(near(lp["points"][0][1].n, 20, 0.01));
    CHECK(near(lp["points"][20][1].n, 14888.5, 1.0));
    const JValue& roll = byId(3);
    CHECK_EQ(roll["points"].size(), 54u);
    CHECK(roll["points"][8][1].n == 16 && roll["points"][9][1].n == 0 && roll["points"][14][1].n == 6);
    CHECK_STR(byId(1)["name"].s, "effectOff");
    CHECK(byId(8)["cc"].n == 0 && byId(37)["cc"].n == 5);
    CHECK_STR(byId(23)["name"].s, "lfoVolumeRate");
    CHECK(byId(23)["points"][23][1].n == 0.015625);
    // the unknown ones
    CHECK_STR(byId(49)["unit"].s, "raw");
    CHECK_STR(byId(49)["name"].s, "fx49");
    CHECK_STR(byId(200)["label"].s, "FX 200");
    CHECK(fxKnown(18) && !fxKnown(49) && !fxKnown(0));
}

TEST(tp_wav_header) {
    uint8_t h[44];
    wavHeader(h, 22050, 1);
    CHECK(std::string(reinterpret_cast<char*>(h), 4) == "RIFF");
    CHECK_EQ(rd32(h + 4), 36u + 44100u);
    CHECK(std::string(reinterpret_cast<char*>(h + 8), 8) == "WAVEfmt ");
    CHECK_EQ(rd16(h + 20), 1);
    CHECK_EQ(rd16(h + 22), 1);
    CHECK_EQ(rd32(h + 24), 44100u);
    CHECK_EQ(rd32(h + 28), 88200u);
    CHECK_EQ(rd16(h + 32), 2);
    CHECK_EQ(rd16(h + 34), 16);
    CHECK_EQ(rd32(h + 40), 44100u);
    wavHeader(h, 10, 2);
    CHECK_EQ(rd16(h + 22), 2);
    CHECK_EQ(rd32(h + 28), 176400u);
    CHECK_EQ(rd16(h + 32), 4);
    CHECK_EQ(rd32(h + 40), 40u);
    SampleInfo s = {10, 2};
    CHECK_EQ(s.wavBytes(), 84u);
    SampleInfo none = {0, 1};
    CHECK_EQ(none.wavBytes(), 0u);
}
