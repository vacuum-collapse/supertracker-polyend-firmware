#include "StcTrackerFormat.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// the stock volume tables: ampLogValues, sendsAmpLogValues, mixAmpLogValues (101 entries each)
#include "ampLogarythmicValues.h"

namespace stc {
namespace tp {

float rdFloat(const uint8_t* p) {
    float f;
    uint32_t u = rd32(p);
    memcpy(&f, &u, sizeof f);
    return f;
}

// ---------------------------------------------------------------- file layout

ProjectLayout projectLayout(uint8_t version, uint32_t fileSize) {
    ProjectLayout l = {false, version, 0, 0};
    if (version < kProjVersionMin || version > kProjVersionMax) return l;
    // Versions 12..15 end after strMtValues up to isSnapToZeroEnabled (or earlier: the values this reader takes
    // are all in place from version 12 on, FileManager/mtFileManagerOldVersionRecovery.cpp); 16 added the MIDI
    // track names and mutes and the synth parts, 17 one more byte.
    uint32_t minSize = version >= 16 ? kProjFileV16 : kProjMidiInstrument + kMidiInstruments * kProjMidiInstrumentSize;
    if (fileSize < minSize) return l;
    l.ok = true;
    l.midiTracks = version >= 16 ? 8 : 0;
    if (version == 15 && fileSize == kProjFileV15) l.nameOffset = kProjNameV15;
    if (version == 16 && fileSize == kProjFileV16) l.nameOffset = kProjNameV16;
    if (version == 17 && fileSize == kProjFileV17) l.nameOffset = kProjNameV17;
    return l;
}

PatternLayout patternLayout(uint8_t version, uint32_t fileSize) {
    PatternLayout l = {false, 0, 0};
    if (version < kPatVersionMin || version > kPatVersionMax) return l;
    l.stepBytes = version >= 6 ? 8 : 6;
    // header and reserved bytes (28), the tracks, the CRC (4); the stock sizes are 8, 12 and 16 tracks
    uint32_t body = fileSize >= kPatTracks + 4 ? fileSize - kPatTracks - 4 : 0;
    uint32_t tb = l.trackBytes();
    // the structure is padded to a multiple of 4 before the CRC
    uint32_t tracks = body / tb;
    if (tracks < kSampleTracks || tracks > kMaxTracks || body - tracks * tb > 3) return l;
    l.tracks = static_cast<uint8_t>(tracks);
    l.ok = true;
    return l;
}

// ---------------------------------------------------------------- values

float instrumentGain(uint8_t volume) {
    return ampLogValues[volume > 100 ? 100 : volume];
}

float mixerGain(uint8_t volume) {
    return mixAmpLogValues[volume > 100 ? 100 : volume];
}

float sendGain(uint8_t send) {
    return sendsAmpLogValues[send > 100 ? 100 : send];
}

float gainToDb(float gain) {
    if (!(gain > 0.0000158f)) return -96.0f;
    return 20.0f * log10f(gain);
}

float cutoffHz(float cutoff) {
    if (!(cutoff > 0.0f)) cutoff = 0.0f;
    if (cutoff > 1.0f) cutoff = 1.0f;
    int idx = static_cast<int>(cutoff * 477.0f);
    return 20.0f * powf(2.0f, static_cast<float>(idx) / 50.0f);
}

// AudioEngine/ConstantValues/tempoSyncRateValues.h (tempoSyncRatesAmp, tempoSyncRatesOthers): the length of one
// cycle in steps. The engine takes a step as 15 / BPM seconds (mtAudioEngine.cpp), a quarter of a beat.
static const float kLfoRowsAmp[24] = {24,       16,    12,       8,      6,        4,        3,        2,
                                      1.5f,     1,     0.75f,    0.5f,   0.375f,   0.333333f, 0.25f,    0.1875f,
                                      0.166667f, 0.125f, 0.083333f, 0.0625f, 0.041667f, 0.03125f, 0.020833f, 0.015625f};
static const float kLfoRowsOther[29] = {128,    96,        64,     48,        32,      24,        16,       12,        8,         6,
                                        4,      3,         2,      1.5f,      1,       0.75f,     0.5f,     0.375f,    0.333333f, 0.25f,
                                        0.1875f, 0.166667f, 0.125f, 0.083333f, 0.0625f, 0.041667f, 0.03125f, 0.020833f, 0.015625f};
// libs/Audio/effect_shortDelay.cpp tempoSyncRatesShortDelay
static const float kDelayRows[19] = {8,         6,     4,       3,         2,      1.5f,      1,       0.75f,     0.5f,    0.375f,
                                     0.333333f, 0.25f, 0.1875f, 0.166667f, 0.125f, 0.083333f, 0.0625f, 0.041667f, 0.03125f};

float lfoRows(bool amp, uint8_t speed) {
    if (amp) return kLfoRowsAmp[speed > 23 ? 23 : speed];  // the engine clamps to the last entry
    return kLfoRowsOther[speed > 28 ? 28 : speed];
}

float delaySyncRows(uint8_t rate) {
    return kDelayRows[rate > 18 ? 18 : rate];
}

float glideFxSeconds(uint8_t value) {
    if (value > 100) value = 100;
    // mapClamped<int>(v, 50, 100, 1000, 15000) above the middle, mapClamped<int>(v, 0, 50, 0, 1000) below (ms)
    int ms = value > 50 ? 1000 + (value - 50) * 14000 / 50 : value * 1000 / 50;
    return static_cast<float>(ms) / 1000.0f;
}

// ---------------------------------------------------------------- steps

// Sequencer::strFxConsts::enFxType (source/mtSequencer.h); app/ProjectImport.cpp checks the numbers
namespace fx {
enum : uint8_t {
    NONE = 0, OFF, MICROMOVE, ROLL, CHANCE, RANDOM_NOTE, RANDOM_INSTRUMENT, RANDOM_VOLUME, CC_A, CC_B, CC_C, CC_D,
    CC_E, BREAK_PATTERN, MIDI_CHORD, TEMPO, RANDOM_VALUE, SWING, VOLUME, GLIDE, GATE_LENGTH, ARP, POSITION,
    VOLUME_LFO, PANNING_LFO, SAMPLE_SLICE, REVERSE, LOWPASS, HIGHPASS, BANDPASS, DELAY_SEND, PANNING,
    REVERB_SEND, FINETUNE_LFO, MICROTUNING, FILTER_LFO, POSITION_LFO, CC_F, OVERDRIVE, BIT_DEPTH, TUNE, SLIDE_UP,
    SLIDE_DOWN, AMP_ENV, FILTER_ENV, GRANULAR_LENGTH,
};
}  // namespace fx

uint8_t noteToWire(int8_t n) {
    if (n >= 0) return static_cast<uint8_t>(n);
    switch (n) {
    case -2: return wire::kNoteFade;  // STEP_NOTE_OFF_FADE
    case -3: return wire::kNoteCut;   // STEP_NOTE_OFF_CUT
    case -4: return wire::kNoteOff;   // STEP_NOTE_OFF_DEFAULT
    default: return wire::kNoteEmpty; // STEP_NOTE_EMPTY and anything below (isNoteEmpty())
    }
}

int16_t fxShownValue(uint8_t type, uint8_t value) {
    switch (type) {
    case fx::TEMPO: return static_cast<int16_t>(value * 2);
    case fx::PANNING: return static_cast<int16_t>(value - 50);
    case fx::MICROTUNING: return static_cast<int16_t>(value - 99);
    case fx::TUNE: return static_cast<int16_t>(value - 24);
    case fx::SAMPLE_SLICE: return static_cast<int16_t>(value + 1);
    default: return value;
    }
}

void emptyStep(uint8_t* out) {
    out[0] = wire::kNoteEmpty;
    out[1] = wire::kNoInstrument;
    for (int i = 2; i < 8; ++i) out[i] = 0;
}

void encodeStep(const uint8_t* s, uint8_t* out) {
    int8_t note = static_cast<int8_t>(s[0]);
    out[0] = noteToWire(note);
    out[1] = note >= 0 ? s[1] : wire::kNoInstrument;
    for (int f = 0; f < 2; ++f) {
        uint8_t type = s[2 + 2 * f];
        int16_t v = type ? fxShownValue(type, s[3 + 2 * f]) : 0;
        uint8_t* o = out + 2 + 3 * f;
        o[0] = type;
        o[1] = static_cast<uint8_t>(v);
        o[2] = static_cast<uint8_t>(static_cast<uint16_t>(v) >> 8);
    }
}

// ---------------------------------------------------------------- the step effect table

namespace {

enum Persist : uint8_t { P_STEP, P_NOTE, P_TRACK_PATTERN, P_TRACK_NEVER };
enum Curve : uint8_t { C_LINEAR, C_VOLUME, C_SEND, C_CUTOFF, C_GLIDE, C_ROLL, C_CHANCE, C_LFO_AMP, C_LFO_OTHER };

struct FxDef {
    uint8_t id;
    char letter;
    uint8_t persist;
    uint8_t curve;
    int16_t min, max;  // as the Tracker shows the value
    float lo, hi;
    const char* name;
    const char* unit;
    const char* label;
};

// What the stock firmware does with an effect, and so `persist` and `reset` (read in source/mtSequencer.cpp
// handle_uStep() and AudioEngine/mtAudioSequencer.cpp, mtAudioNoteOnHandle.cpp):
//
//  - Effects of the sample engine (P_NOTE). A step with a note calls playerEngine::noteOn(), which runs
//    seqFx(fx2) and seqFx(fx1): each first ends the effect that was last set in its column (endFx(lastSeqFx[n]))
//    and then applies the step's own, also when that is none. A step without a note that has an effect calls
//    seqFx() for that column only and changes the note that sounds; a step without a note and without an effect
//    in a column leaves that column alone. So an effect holds from its step until the next note on the track
//    (or until the same column gets another effect or Off before that): persist "note". Nothing carries over to
//    the next note, so there is no `reset`. While it holds, its value takes the place of the instrument's own
//    setting (the Volume value is used instead of the instrument's volume, Tune instead of its tune, ...).
//  - Roll keeps repeating over the following steps until the next note or another effect in its column
//    (killFxOnSlot()): "note".
//  - Micro-move, Chance, the Random effects, Gate Length, MIDI CC / Chord / Arp, Break and Off act on their own
//    step: "step".
//  - Tempo is one value for the whole player (player.tempoFx): it holds until the next Tempo effect on any track
//    and is dropped when the next pattern starts (switchRamPatternsNow() -> cancelFxes()) and at stop:
//    "track", reset "pattern".
//  - Swing (player.swing) is only reset at stop: "track", reset "never".
const FxDef kFx[] = {
    {fx::OFF, '!', P_STEP, C_LINEAR, 0, 0, 0, 0, "effectOff", "none", "Off"},
    {fx::MICROMOVE, 'm', P_STEP, C_LINEAR, 0, 100, 0, 1, "microtiming", "rows", "Micro-move"},
    {fx::ROLL, 'R', P_NOTE, C_ROLL, 0, 53, 0, 16, "roll", "hitsPerRow", "Roll"},
    {fx::CHANCE, 'C', P_STEP, C_CHANCE, 0, 174, 0, 1, "chance", "probability", "Chance"},
    {fx::RANDOM_NOTE, 'n', P_STEP, C_LINEAR, 0, 100, 0, 100, "randomNote", "range", "Rnd Note"},
    {fx::RANDOM_INSTRUMENT, 'i', P_STEP, C_LINEAR, 0, 47, 0, 47, "randomInstrument", "range", "Rnd Instrument"},
    {fx::RANDOM_VOLUME, 'v', P_STEP, C_LINEAR, 0, 100, 0, 100, "randomVolume", "raw", "Rnd Volume"},
    {fx::CC_A, 'a', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC A"},
    {fx::CC_B, 'b', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC B"},
    {fx::CC_C, 'c', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC C"},
    {fx::CC_D, 'd', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC D"},
    {fx::CC_E, 'e', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC E"},
    {fx::BREAK_PATTERN, 'x', P_STEP, C_LINEAR, 1, 1, 0, 0, "breakPattern", "none", "Break pattern"},
    {fx::MIDI_CHORD, '0', P_STEP, C_LINEAR, 0, 29, 0, 29, "midiChord", "midi", "MIDI Chord"},
    {fx::TEMPO, 'T', P_TRACK_PATTERN, C_LINEAR, 8, 400, 8, 400, "tempo", "bpm", "Tempo"},
    {fx::RANDOM_VALUE, 'x', P_STEP, C_LINEAR, 0, 255, 0, 255, "randomValue", "range", "Rnd FX value"},
    {fx::SWING, 'I', P_TRACK_NEVER, C_LINEAR, 25, 75, 25, 75, "swing", "percent", "Swing"},
    {fx::VOLUME, 'V', P_NOTE, C_VOLUME, 0, 100, 0, 15.8489f, "volume", "gain", "Volume"},
    {fx::GLIDE, 'G', P_NOTE, C_GLIDE, 0, 100, 0, 15, "glide", "seconds", "Glide"},
    {fx::GATE_LENGTH, 'q', P_STEP, C_LINEAR, 0, 100, 0, 0.979f, "gateLength", "rows", "Gate Length"},
    {fx::ARP, 'A', P_STEP, C_LINEAR, 0, 33, 0, 33, "arp", "raw", "Arp"},
    {fx::POSITION, 'p', P_NOTE, C_LINEAR, 0, 100, 0, 1, "position", "fraction", "Position"},
    {fx::VOLUME_LFO, 'g', P_NOTE, C_LFO_AMP, 0, 23, 24, 0.015625f, "lfoVolumeRate", "rows", "Vol LFO"},
    {fx::PANNING_LFO, 'h', P_NOTE, C_LFO_OTHER, 0, 28, 128, 0.015625f, "lfoPanRate", "rows", "Pan LFO"},
    {fx::SAMPLE_SLICE, 'S', P_NOTE, C_LINEAR, 1, 48, 1, 48, "slice", "index", "Slice"},
    {fx::REVERSE, 'r', P_NOTE, C_LINEAR, 0, 1, 0, 1, "reverse", "bool", "Rev Playback"},
    {fx::LOWPASS, 'L', P_NOTE, C_CUTOFF, 0, 100, 20, 14888, "lowpass", "hz", "Low-pass"},
    {fx::HIGHPASS, 'H', P_NOTE, C_CUTOFF, 0, 100, 20, 14888, "highpass", "hz", "High-pass"},
    {fx::BANDPASS, 'B', P_NOTE, C_CUTOFF, 0, 100, 20, 14888, "bandpass", "hz", "Band-pass"},
    {fx::DELAY_SEND, 's', P_NOTE, C_SEND, 0, 100, 0, 1, "delaySend", "gain", "Delay Send"},
    {fx::PANNING, 'P', P_NOTE, C_LINEAR, -50, 50, -1, 1, "pan", "pan", "Panning"},
    {fx::REVERB_SEND, 't', P_NOTE, C_SEND, 0, 100, 0, 1, "reverbSend", "gain", "Reverb Send"},
    {fx::FINETUNE_LFO, 'l', P_NOTE, C_LFO_OTHER, 0, 28, 128, 0.015625f, "lfoFinetuneRate", "rows", "F.tune LFO"},
    {fx::MICROTUNING, 'M', P_NOTE, C_LINEAR, -99, 99, -100, 100, "finetune", "cents", "Micro-tune"},
    {fx::FILTER_LFO, 'j', P_NOTE, C_LFO_OTHER, 0, 28, 128, 0.015625f, "lfoCutoffRate", "rows", "Filt LFO"},
    {fx::POSITION_LFO, 'k', P_NOTE, C_LFO_OTHER, 0, 28, 128, 0.015625f, "lfoPositionRate", "rows", "Pos LFO"},
    {fx::CC_F, 'f', P_STEP, C_LINEAR, 0, 127, 0, 127, "midiCC", "midi", "CC F"},
    {fx::OVERDRIVE, 'D', P_NOTE, C_LINEAR, 0, 100, 0, 1, "overdrive", "fraction", "Overdrive"},
    {fx::BIT_DEPTH, 'E', P_NOTE, C_LINEAR, 4, 16, 4, 16, "bitDepth", "bits", "Bit Depth"},
    {fx::TUNE, 'U', P_NOTE, C_LINEAR, -24, 24, -24, 24, "tune", "semitones", "Tune"},
    // effects only Tracker CE has (the stock firmware keeps these numbers unused)
    {fx::SLIDE_UP, 'F', P_STEP, C_LINEAR, 0, 255, 0, 255, "slideUp", "raw", "Slide up"},
    {fx::SLIDE_DOWN, 'J', P_STEP, C_LINEAR, 0, 255, 0, 255, "slideDown", "raw", "Slide down"},
    {fx::AMP_ENV, 'w', P_NOTE, C_LINEAR, 0, 255, 0, 255, "volumeEnvelope", "raw", "WT Vol Env"},
    {fx::FILTER_ENV, 'y', P_NOTE, C_LINEAR, 0, 255, 0, 255, "filterEnvelope", "raw", "WT Filt Env"},
    {fx::GRANULAR_LENGTH, 'z', P_NOTE, C_LINEAR, 0, 100, 0, 100, "granularLength", "raw", "Gran Length"},
};
constexpr uint8_t kFxCount = sizeof(kFx) / sizeof(kFx[0]);

// roll: the value is type * 9 + period; the periods are none, 1/1, 1/2, 1/3, 1/4, 1/6, 1/8, 1/12, 1/16 of a step
const uint8_t kRollHits[9] = {0, 1, 2, 3, 4, 6, 8, 12, 16};

void point(JsonOut& j, int32_t value, float plain, uint8_t decimals) {
    j.beginArray();
    j.num(value);
    j.fixed(plain, decimals);
    j.endArray();
}

void writePoints(JsonOut& j, const FxDef& d) {
    if (d.curve == C_LINEAR) return;
    j.key("points");
    j.beginArray();
    switch (d.curve) {
    case C_VOLUME:
        for (int v = 0; v <= 100; v += 5) point(j, v, instrumentGain(static_cast<uint8_t>(v)), 4);
        break;
    case C_SEND:
        for (int v = 0; v <= 100; v += 5) point(j, v, sendGain(static_cast<uint8_t>(v)), 4);
        break;
    case C_CUTOFF:
        for (int v = 0; v <= 100; v += 5) point(j, v, cutoffHz(static_cast<float>(v) / 100.0f), 1);
        break;
    case C_GLIDE:
        point(j, 0, 0, 0);
        point(j, 50, 1, 0);
        point(j, 100, 15, 0);
        break;
    case C_ROLL:
        for (int v = 0; v <= 53; ++v) point(j, v, kRollHits[v % 9], 0);
        break;
    case C_CHANCE:
        // 0..100 is a probability in percent; 101..174 are play conditions (with the last, not with the last,
        // play N / skip M): given as "always"
        point(j, 0, 0, 0);
        point(j, 100, 1, 0);
        point(j, 174, 1, 0);
        break;
    case C_LFO_AMP:
        for (int v = 0; v <= 23; ++v) point(j, v, lfoRows(true, static_cast<uint8_t>(v)), 6);
        break;
    case C_LFO_OTHER:
        for (int v = 0; v <= 28; ++v) point(j, v, lfoRows(false, static_cast<uint8_t>(v)), 6);
        break;
    default: break;
    }
    j.endArray();
}

void writeFx(JsonOut& j, const FxDef& d) {
    char letter[2] = {d.letter, 0};
    j.beginObject();
    j.kvNum("id", d.id);
    j.kv("name", d.name);
    j.kv("label", d.label);
    j.kv("letter", letter);
    j.kvNum("min", d.min);
    j.kvNum("max", d.max);
    j.kv("unit", d.unit);
    j.kvFixed("lo", d.lo, 6);
    j.kvFixed("hi", d.hi, 6);
    writePoints(j, d);
    switch (d.persist) {
    case P_NOTE: j.kv("persist", "note"); break;
    case P_TRACK_PATTERN:
        j.kv("persist", "track");
        j.kv("reset", "pattern");
        break;
    case P_TRACK_NEVER:
        j.kv("persist", "track");
        j.kv("reset", "never");
        break;
    default: j.kv("persist", "step"); break;
    }
    if (d.id >= fx::CC_A && d.id <= fx::CC_E) j.kvNum("cc", d.id - fx::CC_A);  // place in the instrument's "cc"
    if (d.id == fx::CC_F) j.kvNum("cc", 5);
    if (d.id == fx::TEMPO) j.kvNum("stop", 8);  // shown as STP: playback stops after this step
    j.endObject();
}

}  // namespace

bool fxKnown(uint8_t type) {
    for (uint8_t i = 0; i < kFxCount; ++i)
        if (kFx[i].id == type) return true;
    return false;
}

uint8_t fxKnownCount() {
    return kFxCount;
}

void writeFxTable(JsonOut& j, const uint8_t* seen) {
    j.beginArray();
    for (uint8_t i = 0; i < kFxCount; ++i) writeFx(j, kFx[i]);
    if (seen) {
        for (int t = 1; t < 256; ++t) {
            if (!(seen[t >> 3] & (1u << (t & 7))) || fxKnown(static_cast<uint8_t>(t))) continue;
            char name[8], label[8];
            snprintf(name, sizeof name, "fx%d", t);
            snprintf(label, sizeof label, "FX %d", t);
            FxDef d = {static_cast<uint8_t>(t), '?', P_STEP, C_LINEAR, 0, 255, 0, 255, name, "raw", label};
            writeFx(j, d);
        }
    }
    j.endArray();
}

// ---------------------------------------------------------------- instruments

const char* instrumentKind(uint8_t playMode) {
    switch (playMode) {  // instrumentPlayMode
    case 4: return "slice";
    case 5: return "beatslice";
    case 6: return "wavetable";
    case 7: return "granular";
    default: return "sample";
    }
}

void instrumentDefaultName(uint8_t index, char* out, size_t cap) {
    if (index >= kSampleInstruments + kMidiInstruments)
        snprintf(out, cap, "Synth %d", index - (kSampleInstruments + kMidiInstruments) + 1);
    else if (index >= kSampleInstruments)
        snprintf(out, cap, "MIDI %d", index - kSampleInstruments + 1);
    else
        snprintf(out, cap, "Instrument %d", index + 1);
}

namespace {

float frac16(uint16_t v) {
    return static_cast<float>(v) / 65535.0f;
}

const char* lfoShape(uint8_t s) {
    switch (s) {  // lfoShapeType
    case 0: return "reverseSaw";
    case 1: return "saw";
    case 3: return "square";
    case 4: return "random";
    default: return "triangle";
    }
}

// one envelope slot: the keys of an "amp" or "modulation" entry after "target"
void writeEnvelope(JsonOut& j, const uint8_t* ins, uint8_t slot, bool enabled) {
    const uint8_t* e = ins + kInsEnvelope + slot * kEnvSize;
    const uint8_t* l = ins + kInsLfo + slot * kLfoSize;
    uint8_t loop = e[kEnvLoop];
    if (!enabled) {
        j.kv("mode", "off");
        return;
    }
    if (loop == 1 || loop == 3) {  // LFO (3: Tracker CE's wavetable LFO, given as an LFO of the same rate)
        j.kv("mode", "lfo");
        j.kv("shape", lfoShape(l[kLfoShape]));
        j.kvFixed("amount", rdFloat(l + kLfoAmount), 4);
        j.kvFixed("cycleRows", lfoRows(slot == kEnvAmp, l[kLfoSpeed]), 6);
        return;
    }
    j.kv("mode", "envelope");
    j.kvFixed("amount", rdFloat(e + kEnvAmount), 4);
    j.kvFixed("delay", rd16(e + kEnvDelay) / 1000.0f, 3);  // the stock times are milliseconds
    j.kvFixed("attack", rd16(e + kEnvAttack) / 1000.0f, 3);
    j.kvFixed("hold", rd16(e + kEnvHold) / 1000.0f, 3);
    j.kvFixed("decay", rd16(e + kEnvDecay) / 1000.0f, 3);
    j.kvFixed("sustain", rdFloat(e + kEnvSustain), 4);
    j.kvFixed("release", rd16(e + kEnvRelease) / 1000.0f, 3);
}

void modulation(JsonOut& j, const uint8_t* ins, uint8_t slot, const char* target) {
    j.beginObject();
    j.kv("target", target);
    writeEnvelope(j, ins, slot, true);
    j.endObject();
}

}  // namespace

void writeSampleInstrument(JsonOut& j, uint8_t index, const uint8_t* ins, const SampleInfo& sample) {
    uint8_t playMode = ins[kInsPlayMode];
    j.beginObject();
    j.kvNum("index", index);
    j.key("name");
    j.strN(reinterpret_cast<const char*>(ins + kInsFileName), kInsFileNameSize - 1);
    j.kv("kind", instrumentKind(playMode));
    if (sample.frames) {
        j.key("sample");
        j.beginObject();
        j.key("frames");
        j.unum(sample.frames);
        j.kvNum("rate", kSampleRate);
        j.kvNum("channels", sample.channels);
        j.key("bytes");
        j.unum(sample.wavBytes());
        j.endObject();
    }
    j.kv("play", playMode == 1 || playMode == 6 || playMode == 7 ? "forward"
                 : playMode == 2 ? "backward"
                 : playMode == 3 ? "pingpong"
                                 : "oneshot");
    j.kvFixed("start", frac16(rd16(ins + kInsStart)), 5);
    j.kvFixed("end", frac16(rd16(ins + kInsEnd)), 5);
    j.kvFixed("loopStart", frac16(rd16(ins + kInsLoop1)), 5);
    j.kvFixed("loopEnd", frac16(rd16(ins + kInsLoop2)), 5);
    j.kvFixed("gainDb", gainToDb(instrumentGain(ins[kInsVolume])), 2);
    j.kvFixed("pan", (static_cast<int16_t>(rd16(ins + kInsPanning)) - 50) / 50.0f, 2);
    // tuneResample is added to the tune by the player (libs/Audio/play_memory.cpp)
    j.kvNum("tuneSemitones", static_cast<int8_t>(ins[kInsTune]) + static_cast<int8_t>(ins[kInsTuneResample]));
    j.kvNum("fineCents", static_cast<int8_t>(ins[kInsFineTune]));
    j.kvFixed("glideSeconds", rd16(ins + kInsGlide) / 1000.0f, 3);

    j.key("amp");
    j.beginObject();
    writeEnvelope(j, ins, kEnvAmp, ins[kInsEnvelope + kEnvAmp * kEnvSize + kEnvEnable] != 0);
    j.endObject();

    if (ins[kInsFilterEnable]) {
        uint8_t t = ins[kInsFilterType];
        j.key("filter");
        j.beginObject();
        j.kv("type", t == 1 ? "highpass" : t == 2 ? "bandpass" : "lowpass");
        j.kvFixed("cutoffHz", cutoffHz(rdFloat(ins + kInsCutoff)), 1);
        j.kvFixed("resonance", rdFloat(ins + kInsResonance) / 4.3f, 4);  // RESONANCE_MAX
        j.endObject();
    }

    j.key("modulation");
    j.beginArray();
    auto enabled = [&](uint8_t slot) { return ins[kInsEnvelope + slot * kEnvSize + kEnvEnable]; };
    if (enabled(kEnvCutoff)) modulation(j, ins, kEnvCutoff, "cutoff");
    if (enabled(kEnvPan)) modulation(j, ins, kEnvPan, "pan");
    if (enabled(kEnvFinetune)) modulation(j, ins, kEnvFinetune, "finetune");
    // slot 3 is the wavetable position (bit 0 of enable; bit 1 is Tracker CE's granular length, left out),
    // slot 4 the granular position
    if (playMode == 6 && (enabled(kEnvWtPos) & 1)) modulation(j, ins, kEnvWtPos, "position");
    if (playMode == 7 && enabled(kEnvGranPos)) modulation(j, ins, kEnvGranPos, "position");
    j.endArray();

    j.kvFixed("overdrive", ins[kInsOverdrive] / 100.0f, 2);
    j.kvNum("bitDepth", ins[kInsBitDepth]);
    j.kvFixed("delaySend", sendGain(ins[kInsDelaySend]), 4);
    j.kvFixed("reverbSend", sendGain(ins[kInsReverbSend]), 4);

    if (playMode == 4 || playMode == 5) {
        uint8_t n = ins[kInsSliceNumber];
        if (n > 48) n = 48;
        j.key("slices");
        j.beginArray();
        for (uint8_t i = 0; i < n; ++i) j.fixed(frac16(rd16(ins + kInsSlices + 2 * i)), 5);
        j.endArray();
        if (playMode == 4) j.kvNum("selectedSlice", ins[kInsSelectedSlice] + 1);
        if (playMode == 5) j.kvNum("firstSliceNote", 24);  // FIRST_BEAT_SLICE_NOTE: this note plays slice 1
    }
    if (playMode == 6) {
        uint32_t windows = rd32(ins + kInsWtWindows);
        uint32_t window = rd32(ins + kInsWtWindow);
        j.key("wavetable");
        j.beginObject();
        j.kvNum("windowFrames", rd16(ins + kInsWtWindowSize));
        j.kvFixed("position", windows > 1 ? static_cast<float>(window) / static_cast<float>(windows - 1) : 0.0f, 5);
        j.key("windows");
        j.unum(windows);
        j.endObject();
    }
    if (playMode == 7) {
        const uint8_t* g = ins + kInsGranular;
        j.key("granular");
        j.beginObject();
        j.kvFixed("lengthSeconds", rd16(g) / static_cast<float>(kSampleRate), 5);
        j.kvFixed("position", frac16(rd16(g + 2)), 5);
        j.kv("shape", g[4] == 1 ? "triangle" : g[4] == 2 ? "gauss" : "square");
        j.kv("loop", g[5] == 1 ? "backward" : g[5] == 2 ? "pingpong" : "forward");
        j.endObject();
    }
    j.endObject();
}

void writeMidiInstrument(JsonOut& j, uint8_t index, const uint8_t* mi) {
    char name[16];
    instrumentDefaultName(index, name, sizeof name);
    j.beginObject();
    j.kvNum("index", index);
    j.kv("name", name);
    j.kv("kind", "midi");
    j.key("midi");
    j.beginObject();
    j.kvNum("channel", index - kSampleInstruments + 1);  // instrumentIdxToMidiChannel()
    if (mi) {
        // strMidiInstr: channel (not used by the stock firmware), velocity, ccOut[6], offset
        j.kvNum("velocity", mi[1]);
        j.key("cc");  // the controller numbers of CC A..F; 128 program change, 129 channel and 130 poly aftertouch
        j.beginArray();
        for (int i = 0; i < 6; ++i) j.num(mi[2 + i]);
        j.endArray();
    }
    j.endObject();
    j.endObject();
}

void writeUnsupportedInstrument(JsonOut& j, uint8_t index, const char* name, const char* reason) {
    j.beginObject();
    j.kvNum("index", index);
    j.kv("name", name);
    j.kv("kind", "unsupported");
    j.kv("reason", reason);
    j.endObject();
}

void wavHeader(uint8_t out[44], uint32_t frames, uint8_t channels) {
    uint32_t data = frames * channels * 2u;
    auto w32 = [&](int at, uint32_t v) {
        out[at] = static_cast<uint8_t>(v);
        out[at + 1] = static_cast<uint8_t>(v >> 8);
        out[at + 2] = static_cast<uint8_t>(v >> 16);
        out[at + 3] = static_cast<uint8_t>(v >> 24);
    };
    auto w16 = [&](int at, uint16_t v) {
        out[at] = static_cast<uint8_t>(v);
        out[at + 1] = static_cast<uint8_t>(v >> 8);
    };
    memcpy(out, "RIFF", 4);
    w32(4, 36u + data);
    memcpy(out + 8, "WAVEfmt ", 8);
    w32(16, 16);
    w16(20, 1);  // PCM
    w16(22, channels);
    w32(24, kSampleRate);
    w32(28, kSampleRate * channels * 2u);
    w16(32, static_cast<uint16_t>(channels * 2u));
    w16(34, 16);
    memcpy(out + 36, "data", 4);
    w32(40, data);
}

}  // namespace tp
}  // namespace stc
