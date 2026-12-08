// The stock firmware's project files as the project import needs them (README "Project import"): where the values
// are in the files, and how a stored value becomes a plain unit (Hz, seconds, dB, semitones, 0..1).
//
// The files are images of the stock structures as the ARM compiler lays them out (core/source/mtStructs.h,
// core/source/mtSequencer.h, core/FileManager/fileManagerDefs.h). The reader takes single values at byte
// offsets, so it does not depend on the layout the compiler of a native test gives those structures; on the
// device app/ProjectImport.cpp checks every offset below against the structures with static_assert.
//
// Portable: no card access here (StcProjectReader does that). Native tests: test_tracker_format.cpp.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model/StcJson.h"

namespace stc {
namespace tp {

// ---------------------------------------------------------------- file layout
// every file: strProjectFileHeader (14 bytes), then the data at the next multiple of 4
constexpr uint32_t kHdrId = 0;        // "MT" project, "TI" instrument, "KS" pattern
constexpr uint32_t kHdrType = 2;      // u16: fileType (0 project, 1 instrument, 2 pattern)
constexpr uint32_t kHdrFw = 4;        // firmware version major, minor, patch, (beta)
constexpr uint32_t kHdrVersion = 8;   // file structure version (4 equal bytes)
constexpr uint32_t kHdrSize = 12;     // u16
constexpr uint32_t kHdrBytes = 16;

// project.mt (strProjectFile): song at 16, strMtValues at 272
constexpr uint32_t kProjSong = 16;             // 255 pattern numbers, 0 ends the song
constexpr uint32_t kProjSongSlots = 255;
constexpr uint32_t kProjDelayFeedback = 282;   // u8 0..99
constexpr uint32_t kProjDelayTime = 284;       // u16 ms
constexpr uint32_t kProjDelayParams = 286;     // bit 7 ping-pong, bit 6 sync, bits 5..0 sync rate
constexpr uint32_t kProjTrackMute = 300;       // u8[8]
constexpr uint32_t kProjTempo = 448;           // float BPM
constexpr uint32_t kProjReverb = 1048;         // 4 floats: size, damp, predelay, diffusion
constexpr uint32_t kProjTrackNames = 1064;     // char[8][21]
constexpr uint32_t kProjTrackNameSize = 21;
constexpr uint32_t kProjTrackVolume = 1232;    // u8[8]
constexpr uint32_t kProjReverbVolume = 1240;
constexpr uint32_t kProjDelayVolume = 1241;
constexpr uint32_t kProjReverbMute = 1242;
constexpr uint32_t kProjDelayMute = 1243;
constexpr uint32_t kProjDryMixMute = 1244;
constexpr uint32_t kProjDryMixVolume = 1245;
constexpr uint32_t kProjMidiInstrument = 1277; // strMidiInstr[16], 16 bytes each
constexpr uint32_t kProjMidiInstrumentSize = 16;
constexpr uint32_t kProjDelayFilter = 1534;    // u16 Hz (file version 14 on)
constexpr uint32_t kProjNameV15 = 1539;        // projectName[33] in versions 12..15 that end here
constexpr uint32_t kProjMidiTrackNames = 1539; // char[8][8] (version 16 on)
constexpr uint32_t kProjMidiTrackNameSize = 8;
constexpr uint32_t kProjMidiTrackMute = 1858;  // u8[8] (version 16 on)
constexpr uint32_t kProjNameV16 = 2060;
constexpr uint32_t kProjNameV17 = 2064;
constexpr uint32_t kProjNameSize = 33;
constexpr uint32_t kProjFileV15 = 1800, kProjFileV16 = 2320, kProjFileV17 = 2324;
constexpr uint8_t kProjVersionMin = 12, kProjVersionMax = 17;

// pattern_NN.mtp (Sequencer::strPattern): header, 12 reserved bytes, then the tracks; a track is its length
// byte (rows - 1) and 128 steps
constexpr uint32_t kPatTracks = 28;
constexpr uint32_t kPatSteps = 128;
constexpr uint8_t kPatVersionMin = 4, kPatVersionMax = 6;
constexpr uint8_t kSampleTracks = 8, kMaxTracks = 16;

// instrument file (strInstrumentFile): strInstrument (372 bytes) at 16, CRC at 388, then the audio (16 bit,
// 44100 Hz; a stereo file holds all left samples, then all right samples)
constexpr uint32_t kInstrStruct = 16;
constexpr uint32_t kInstrStructSize = 372;
constexpr uint32_t kInstrFileHeader = 392;
constexpr uint8_t kInstrVersion = 9;
// offsets inside strInstrument
constexpr uint32_t kInsActive = 0, kInsSampleType = 4, kInsFileName = 5, kInsLength = 44, kInsWtWindowSize = 48,
                   kInsWtWindows = 52, kInsPlayMode = 60, kInsStart = 62, kInsLoop1 = 64, kInsLoop2 = 66,
                   kInsEnd = 68, kInsWtWindow = 72, kInsEnvelope = 76, kInsLfo = 196, kInsCutoff = 244,
                   kInsResonance = 248, kInsFilterType = 252, kInsFilterEnable = 253, kInsTune = 254,
                   kInsFineTune = 255, kInsVolume = 256, kInsGlide = 258, kInsPanning = 260,
                   kInsDelaySend = 262, kInsSlices = 264, kInsSliceNumber = 360, kInsSelectedSlice = 361,
                   kInsGranular = 362, kInsReverbSend = 368, kInsOverdrive = 369, kInsBitDepth = 370,
                   kInsTuneResample = 371;
constexpr uint32_t kInsFileNameSize = 32;
constexpr uint32_t kEnvSize = 20, kEnvAmount = 0, kEnvDelay = 4, kEnvAttack = 6, kEnvHold = 8, kEnvDecay = 10,
                   kEnvSustain = 12, kEnvRelease = 16, kEnvLoop = 18, kEnvEnable = 19;
constexpr uint32_t kLfoSize = 8, kLfoShape = 0, kLfoSpeed = 1, kLfoAmount = 4;
constexpr uint8_t kEnvAmp = 0, kEnvPan = 1, kEnvCutoff = 2, kEnvWtPos = 3, kEnvGranPos = 4, kEnvFinetune = 5;

// instrument numbers in the step data
constexpr uint8_t kSampleInstruments = 48, kMidiInstruments = 16, kSynthInstruments = 3;
constexpr uint8_t kInstrumentSlots = kSampleInstruments + kMidiInstruments + kSynthInstruments;  // 67
constexpr uint32_t kSampleRate = 44100;

// little endian reads
inline uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
float rdFloat(const uint8_t* p);

struct ProjectLayout {
    bool ok;
    uint8_t version;
    uint8_t midiTracks;     // 0 or 8: the project file has names and mutes for MIDI tracks
    uint16_t nameOffset;    // projectName, 0 when its place is not known
};
// version = the file structure version of the header, fileSize = the size on the card
ProjectLayout projectLayout(uint8_t version, uint32_t fileSize);

struct PatternLayout {
    bool ok;
    uint8_t tracks;     // 8, 12 or 16
    uint8_t stepBytes;  // 6 (versions 4, 5) or 8 (version 6: + velocity and micro-move columns)
    uint32_t trackBytes() const { return 1u + kPatSteps * stepBytes; }
    uint32_t stepOffset(uint8_t track, uint8_t row) const {
        return kPatTracks + track * trackBytes() + 1u + row * static_cast<uint32_t>(stepBytes);
    }
};
PatternLayout patternLayout(uint8_t version, uint32_t fileSize);

// ---------------------------------------------------------------- values
// Volumes are indexes 0..100 into the stock tables (AudioEngine/ConstantValues/ampLogarythmicValues.h).
float instrumentGain(uint8_t volume);  // instrument volume and the Volume step effect: 50 = 1.0, 100 = +24 dB
float mixerGain(uint8_t volume);       // track, dry mix, delay and reverb return: 86 = 1.0, 100 = +6 dB
float sendGain(uint8_t send);          // delay / reverb send: 100 = 1.0
float gainToDb(float gain);            // 0 gives -96
// Filter cutoff 0..1 -> Hz: the stock filter's lookup (libs/Audio/filter_variable.cpp), 20 Hz * 2^(i / 50) with
// i = cutoff * 477 cut to a whole number
float cutoffHz(float cutoff);
// LFO speed index -> rows per cycle (tempoSyncRateValues.h: the tables are in steps); amp = the volume LFO's table
float lfoRows(bool amp, uint8_t speed);
// delay sync rate index -> rows (libs/Audio/effect_shortDelay.cpp)
float delaySyncRows(uint8_t rate);
// Glide effect value 0..100 -> seconds (AudioEngine/mtAudioSequencer.cpp fxGlide): 0..50 = 0..1 s, 50..100 = 1..15 s
float glideFxSeconds(uint8_t value);

// ---------------------------------------------------------------- steps
namespace wire {
constexpr uint8_t kNoteEmpty = 255, kNoteOff = 254, kNoteCut = 253, kNoteFade = 252, kNoInstrument = 255;
constexpr uint8_t kStepBytes = 8;
constexpr uint8_t kPatternHeader = 4;
}  // namespace wire

// The stock note number is the MIDI number already: note 60 plays a sample at its own pitch
// (libs/Audio/play_memory.cpp kMiddleNoteIdx) and goes out as MIDI note 60; the stock firmware prints it as "C5".
uint8_t noteToWire(int8_t stockNote);
// The value the Tracker shows for an effect (source/mtSequencer_patternEdit.cpp getFxValueCorrection)
int16_t fxShownValue(uint8_t type, uint8_t value);
// One stock step (stepBytes bytes: note, instrument, fx1 type, fx1 value, fx2 type, fx2 value[, velocity,
// micro-move]) -> the 8 bytes of PROJECT_IMPORT.md section 5. A step without a note has no instrument.
void encodeStep(const uint8_t* stockStep, uint8_t* out);
void emptyStep(uint8_t* out);

// ---------------------------------------------------------------- JSON pieces
// The step effect table. seen: bit set of the effect types the project's patterns use (256 bits); types this
// table does not know are added from it with unit "raw". nullptr: only the known ones.
void writeFxTable(JsonOut& j, const uint8_t* seen);
bool fxKnown(uint8_t type);
uint8_t fxKnownCount();

struct SampleInfo {
    uint32_t frames;   // 0: no audio
    uint8_t channels;  // 1 or 2
    uint32_t wavBytes() const { return frames ? 44u + frames * channels * 2u : 0u; }
};
const char* instrumentKind(uint8_t playMode);  // "sample", "slice", ...
// INSTRUMENT of a sample instrument: ins = the 372 bytes of strInstrument
void writeSampleInstrument(JsonOut& j, uint8_t index, const uint8_t* ins, const SampleInfo& sample);
// INSTRUMENT of a MIDI instrument: mi = the 16 bytes of strMidiInstr, or nullptr
void writeMidiInstrument(JsonOut& j, uint8_t index, const uint8_t* mi);
void writeUnsupportedInstrument(JsonOut& j, uint8_t index, const char* name, const char* reason);
// "MIDI 1".."MIDI 16", "Synth 1".."Synth 3"
void instrumentDefaultName(uint8_t index, char* out, size_t cap);

// RIFF/WAVE header of 16 bit PCM at 44100 Hz
void wavHeader(uint8_t out[44], uint32_t frames, uint8_t channels);

}  // namespace tp
}  // namespace stc
