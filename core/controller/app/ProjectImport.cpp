#include "ProjectImport.h"

#include "FileTransfer.h"
#include "Host.h"

#include "model/StcCardFiles.h"
#include "model/StcProjectReader.h"

#include "Platform.h"

#include <string.h>

// The stock structures the reader's byte offsets stand for (model/StcTrackerFormat.h)
#include "fileManagerDefs.h"
#include "mtSequencer.h"
#include "mtStructs.h"

#include <stddef.h>

namespace stc
{

ProjectImport projectImport;

//======================================================================================================================
// model/StcTrackerFormat.h against the structures of this source tree: a change of a structure fails the build
// here instead of reading wrong values. (The files of older versions are subsets of these: see projectLayout().)
#define STC_PROJ(field) (offsetof(strProjectFile, projectDataAndHeader.project.values) + offsetof(strMtValues, field))
#define STC_INS(field)  offsetof(strInstrument, field)
static_assert(sizeof(strProjectFileHeader) == 14 && offsetof(strProjectFileHeader, type) == tp::kHdrType &&
                offsetof(strProjectFileHeader, fwVersion) == tp::kHdrFw &&
                offsetof(strProjectFileHeader, fileStructureVersion) == tp::kHdrVersion &&
                offsetof(strProjectFileHeader, size) == tp::kHdrSize,
              "file header");
static_assert(PROJECT_FILE_VERSION == tp::kProjVersionMax && sizeof(strProjectFile) == tp::kProjFileV17, "project file");
static_assert(offsetof(strProjectFile, projectDataAndHeader.project.song) == tp::kProjSong && SONG_MAX == tp::kProjSongSlots,
              "song");
static_assert(STC_PROJ(delayFeedback) == tp::kProjDelayFeedback && STC_PROJ(delayTime) == tp::kProjDelayTime &&
                STC_PROJ(delayParams) == tp::kProjDelayParams && STC_PROJ(trackMute) == tp::kProjTrackMute &&
                STC_PROJ(globalTempo) == tp::kProjTempo && STC_PROJ(patternLength) == tp::kProjTempo + 4,
              "project values 1");
static_assert(STC_PROJ(reverb) == tp::kProjReverb && STC_PROJ(TrackNames) == tp::kProjTrackNames &&
                sizeof(strMtValues::TrackNames[0]) == tp::kProjTrackNameSize &&
                STC_PROJ(trackVolume) == tp::kProjTrackVolume && STC_PROJ(reverbVolume) == tp::kProjReverbVolume &&
                STC_PROJ(delayVolume) == tp::kProjDelayVolume && STC_PROJ(reverbMute) == tp::kProjReverbMute &&
                STC_PROJ(delayMute) == tp::kProjDelayMute && STC_PROJ(dryMixMute) == tp::kProjDryMixMute &&
                STC_PROJ(dryMixVolume) == tp::kProjDryMixVolume,
              "project values 2");
static_assert(STC_PROJ(midiInstrument) == tp::kProjMidiInstrument &&
                sizeof(strMtValues::strMidiInstr) == tp::kProjMidiInstrumentSize &&
                offsetof(strMtValues::strMidiInstr, velocity) == 1 && offsetof(strMtValues::strMidiInstr, ccOut) == 2 &&
                STC_PROJ(delayFilterFrequency) == tp::kProjDelayFilter &&
                STC_PROJ(midiTrackNames) == tp::kProjMidiTrackNames && STC_PROJ(midiTrackNames) == tp::kProjNameV15 &&
                sizeof(strMtValues::midiTrackNames[0]) == tp::kProjMidiTrackNameSize &&
                STC_PROJ(midiTrackMute) == tp::kProjMidiTrackMute && STC_PROJ(recorderGainUsb) == tp::kProjNameV16 &&
                offsetof(strProjectFile, projectDataAndHeader.project.projectName) == tp::kProjNameV17 &&
                PROJECT_NAME_SIZE == tp::kProjNameSize && PROJECT_NAME_SIZE - 1 == kTpNameMax,
              "project values 3");

static_assert(INSTRUMENT_FILE_VERSION == tp::kInstrVersion && sizeof(strInstrument) == tp::kInstrStructSize &&
                sizeof(strInstrumentFile) == tp::kInstrFileHeader &&
                offsetof(strInstrumentFile, instrumentDataAndHeader.instrument) == tp::kInstrStruct,
              "instrument file");
static_assert(STC_INS(sample.type) == tp::kInsSampleType && STC_INS(sample.file_name) == tp::kInsFileName &&
                sizeof(strInstrument::strSampleBankSlot::file_name) == tp::kInsFileNameSize &&
                STC_INS(sample.length) == tp::kInsLength && STC_INS(sample.wavetable_window_size) == tp::kInsWtWindowSize &&
                STC_INS(sample.wavetableWindowNumber) == tp::kInsWtWindows && STC_INS(playMode) == tp::kInsPlayMode &&
                STC_INS(startPoint) == tp::kInsStart && STC_INS(loopPoint1) == tp::kInsLoop1 &&
                STC_INS(loopPoint2) == tp::kInsLoop2 && STC_INS(endPoint) == tp::kInsEnd &&
                STC_INS(wavetableCurrentWindow) == tp::kInsWtWindow,
              "instrument 1");
static_assert(STC_INS(envelope) == tp::kInsEnvelope && sizeof(envelopeGenerator::strEnv) == tp::kEnvSize &&
                offsetof(envelopeGenerator::strEnv, amount) == tp::kEnvAmount &&
                offsetof(envelopeGenerator::strEnv, delay) == tp::kEnvDelay &&
                offsetof(envelopeGenerator::strEnv, attack) == tp::kEnvAttack &&
                offsetof(envelopeGenerator::strEnv, hold) == tp::kEnvHold &&
                offsetof(envelopeGenerator::strEnv, decay) == tp::kEnvDecay &&
                offsetof(envelopeGenerator::strEnv, sustain) == tp::kEnvSustain &&
                offsetof(envelopeGenerator::strEnv, release) == tp::kEnvRelease &&
                offsetof(envelopeGenerator::strEnv, loop) == tp::kEnvLoop &&
                offsetof(envelopeGenerator::strEnv, enable) == tp::kEnvEnable && STC_INS(lfo) == tp::kInsLfo &&
                sizeof(strInstrument::strEnvBasedLfo) == tp::kLfoSize &&
                offsetof(strInstrument::strEnvBasedLfo, speed) == tp::kLfoSpeed &&
                offsetof(strInstrument::strEnvBasedLfo, amount) == tp::kLfoAmount,
              "instrument envelopes");
static_assert(envAmp == tp::kEnvAmp && envPan == tp::kEnvPan && envCutoff == tp::kEnvCutoff && envWtPos == tp::kEnvWtPos &&
                envGranPos == tp::kEnvGranPos && envFinetune == tp::kEnvFinetune && envMax == 6,
              "envelope slots");
static_assert(STC_INS(cutOff) == tp::kInsCutoff && STC_INS(resonance) == tp::kInsResonance &&
                STC_INS(filterType) == tp::kInsFilterType && STC_INS(filterEnable) == tp::kInsFilterEnable &&
                STC_INS(tune) == tp::kInsTune && STC_INS(fineTune) == tp::kInsFineTune && STC_INS(volume) == tp::kInsVolume &&
                STC_INS(glide) == tp::kInsGlide && STC_INS(panning) == tp::kInsPanning &&
                STC_INS(delaySend) == tp::kInsDelaySend && STC_INS(slices) == tp::kInsSlices &&
                STC_INS(sliceNumber) == tp::kInsSliceNumber && STC_INS(selectedSlice) == tp::kInsSelectedSlice &&
                STC_INS(granular) == tp::kInsGranular && STC_INS(reverbSend) == tp::kInsReverbSend &&
                STC_INS(overdrive) == tp::kInsOverdrive && STC_INS(bitDepth) == tp::kInsBitDepth &&
                STC_INS(tuneResample) == tp::kInsTuneResample && MAX_SLICE_NUMBER == 48 && FIRST_BEAT_SLICE_NOTE == 24,
              "instrument 2");
static_assert(playModeSlice == 4 && playModeBeatSlice == 5 && playModeWavetable == 6 && playModeGranular == 7 &&
                lowPass == 0 && highPass == 1 && bandPass == 2 && lfoShapeReverseSaw == 0 && lfoShapeSaw == 1 &&
                lfoShapeTriangle == 2 && lfoShapeSquare == 3 && lfoShapeRandom == 4 && granularShapeTriangle == 1 &&
                granularShapeGauss == 2 && granularLoopBackward == 1 && granularLoopPingPong == 2,
              "instrument enums");
static_assert(kSampleInstrumentsCount == tp::kSampleInstruments && kMidiInstrumentsCount == tp::kMidiInstruments &&
                kSynthInstrumentsCount == tp::kSynthInstruments && kSampleTracks == tp::kSampleTracks &&
                kAllTracks == tp::kMaxTracks,
              "instrument and track counts");

// pattern files
static_assert(PATTERN_FILE_VERSION == tp::kPatVersionMax && offsetof(Sequencer::strPattern, track) == tp::kPatTracks &&
                Sequencer::MAXSTEP + 1 == tp::kPatSteps && sizeof(Sequencer::strPattern::strTrack::strStep) == 8 &&
                sizeof(Sequencer::strPattern::strTrack) == 1 + tp::kPatSteps * 8 &&
                offsetof(Sequencer::strPattern::strTrack::strStep, fx) == 2 &&
                offsetof(Sequencer::strPattern::strTrack::strStep, volume) == 6 &&
                offsetof(Sequencer::strPattern::strTrack::strStep, micromove) == 7 &&
                Sequencer::STEP_NOTE_EMPTY == -1 && Sequencer::STEP_NOTE_OFF_FADE == -2 &&
                Sequencer::STEP_NOTE_OFF_CUT == -3 && Sequencer::STEP_NOTE_OFF_DEFAULT == -4,
              "pattern file");
// the effect numbers of the table in model/StcTrackerFormat.cpp
#define STC_FX(name, number) static_assert(Sequencer::strFxConsts::FX_TYPE_##name == number, "fx " #name)
STC_FX(OFF, 1);
STC_FX(MICROMOVE, 2);
STC_FX(ROLL, 3);
STC_FX(CHANCE, 4);
STC_FX(RANDOM_NOTE, 5);
STC_FX(RANDOM_INSTRUMENT, 6);
STC_FX(RANDOM_VOLUME, 7);
STC_FX(SEND_CC_A, 8);
STC_FX(SEND_CC_E, 12);
STC_FX(BREAK_PATTERN, 13);
STC_FX(MIDI_CHORD, 14);
STC_FX(TEMPO, 15);
STC_FX(RANDOM_VALUE, 16);
STC_FX(SWING, 17);
STC_FX(VOLUME, 18);
STC_FX(GLIDE, 19);
STC_FX(GATE_LENGTH, 20);
STC_FX(ARP, 21);
STC_FX(POSITION, 22);
STC_FX(VOLUME_LFO, 23);
STC_FX(PANNING_LFO, 24);
STC_FX(SAMPLE_SLICE, 25);
STC_FX(REVERSE_PLAYBACK, 26);
STC_FX(FILTER_LOWPASS, 27);
STC_FX(FILTER_HIGHPASS, 28);
STC_FX(FILTER_BANDPASS, 29);
STC_FX(DELAY_SEND, 30);
STC_FX(PANNING, 31);
STC_FX(REVERB_SEND, 32);
STC_FX(FINETUNE_LFO, 33);
STC_FX(MICROTUNING, 34);
STC_FX(FILTER_LFO, 35);
STC_FX(POSITION_LFO, 36);
STC_FX(SEND_CC_F, 37);
STC_FX(OVERDRIVE, 38);
STC_FX(BIT_DEPTH, 39);
STC_FX(TUNE, 40);
STC_FX(SLIDE_UP, 41);
STC_FX(SLIDE_DOWN, 42);
STC_FX(AMP_ENV, 43);
STC_FX(FILTER_ENV, 44);
STC_FX(GRANULAR_LENGTH, 45);
#undef STC_FX
#undef STC_PROJ
#undef STC_INS

#if !defined(PLATFORM_IMX)
static_assert(kDeviceHasProjectImport, "the Original Tracker build has the project import");

//======================================================================================================================
// The card for the reader: one file at a time, read only
namespace
{
class SdProjectCard : public ProjectCard
{
  public:
    void begin(FileSystem* fileSystem) { fs = fileSystem; }

    bool cardPresent() override { return fs != nullptr && fs->isSdCardInserted(); }

    bool exists(const char* path) override { return cardPresent() && fs->exists(path); }

    bool open(const char* path, uint32_t& size) override
    {
        close();
        if (!cardPresent() || strlen(path) >= sizeof(openPath))
        {
            return false;
        }
        auto r = fs->openFile(path, FileSystem::kRead);
        if (!std::get<0>(r))
        {
            return false;
        }
        strcpy(openPath, path);
        streams[0].file = std::get<1>(r);
        streams[0].position = 0;
        size = (uint32_t)fs->getFileSize(streams[0].file);
        return true;
    }

    // Reads go on from where a stream stands whenever one stands there. A stereo sample is read at two places
    // in turn (its left and its right half): seeking back and forth walks the file's cluster chain from the
    // start every time, so a far jump backwards opens the file a second time and each half gets its own stream.
    size_t read(uint32_t offset, uint8_t* buf, size_t len) override
    {
        if (streams[0].file == nullptr || !cardPresent())
        {
            return 0;
        }
        Stream* st = nullptr;
        for (Stream& candidate : streams)
        {
            if (candidate.file != nullptr && candidate.position == offset)
            {
                st = &candidate;
            }
        }
        if (st == nullptr)
        {
            st = &streams[lastStream];
            const bool farBack = offset < st->position && st->position - offset > kSecondStreamJump;
            if (farBack || streams[1].file != nullptr)
            {
                if (streams[1].file == nullptr)
                {
                    auto r = fs->openFile(openPath, FileSystem::kRead);
                    if (std::get<0>(r))
                    {
                        streams[1].file = std::get<1>(r);
                        streams[1].position = 0;
                    }
                }
                if (streams[1].file != nullptr)
                {
                    st = &streams[lastStream ^ 1]; // the stream that was not read last moves
                }
            }
            if (!fs->seekFile(offset, st->file))
            {
                st->position = kUnknown; // the next read seeks again
                return 0;
            }
        }
        size_t n = fs->readFile(buf, len, st->file);
        if (n > len)
        {
            st->position = kUnknown; // an error value from the card layer
            return 0;
        }
        st->position = offset + (uint32_t)n;
        lastStream = (uint8_t)(st - streams);
        return n;
    }

    void close() override
    {
        for (Stream& st : streams)
        {
            if (st.file != nullptr)
            {
                fs->closeFile(st.file); // closes and frees the handle
                st.file = nullptr;
            }
        }
        lastStream = 0;
    }

    bool dirOpen(const char* path) override { return cardPresent() && fs->nesDir_open(path); }

    bool dirNext(char* name, size_t cap, bool& isDir, uint32_t& size) override
    {
        char entry[256]; // the card's long file names
        uint8_t dir = 0, hidden = 0;
        uint32_t bytes = 0;
        while (cardPresent() && fs->nesDir_readItem(entry, &dir, &hidden, &bytes))
        {
            size_t n = strlen(entry);
            if (hidden || n + 1 > cap)
            {
                continue;
            }
            memcpy(name, entry, n + 1);
            isDir = dir != 0;
            size = dir ? 0 : bytes;
            return true;
        }
        return false;
    }

    void dirClose() override
    {
        if (fs != nullptr)
        {
            fs->nesDir_close();
        }
    }

  private:
    static constexpr uint32_t kSecondStreamJump = 65536;
    static constexpr uint32_t kUnknown = 0xFFFFFFFFu;
    struct Stream
    {
        FileSystem::FileHandle file = nullptr;
        uint32_t position = 0;
    };

    FileSystem* fs = nullptr;
    Stream streams[2]; // the same file; the second is opened when a stereo sample is read
    uint8_t lastStream = 0;
    char openPath[320] = {0}; // StcProjectReader's longest path
};

// The reader's tables (about 2.7 KB) are plain data in the upper RAM block next to the model
// (app/HostLinkGlue.cpp explains the section); the card and the reader object themselves are small.
#if defined(__arm__)
__attribute__((section(".stc_upper")))
#endif
ProjectReaderState readerState;
SdProjectCard card;
ProjectReader reader(card, &hostModel().out, readerState); // the model is a static: its address is fixed before main()

// Card files (model/StcCardFiles.h): a card object of its own, so the file the host reads stays open next to
// the project reader's. Both use the file system's one folder listing, each within a single call.
#if defined(__arm__)
__attribute__((section(".stc_upper")))
#endif
CardFilesState cardFilesState;
SdProjectCard filesCard;
CardFiles cardFiles(filesCard, &hostModel().out, cardFilesState);
} // namespace

void ProjectImport::begin(Platform* platform)
{
    card.begin(platform->getFileSystem());
    filesCard.begin(platform->getFileSystem());
    hostModel().setTpHandler(&reader);
    hostModel().setCardHandler(&cardFiles);
}

void ProjectImport::update()
{
    // no project is opened while a firmware file comes in or waits for its flash countdown (TP_STATUS BUSY)
    const bool transfer = fileTransfer.receiver().active() || fileTransfer.countdownActive();
    reader.setBusy(transfer);
    reader.poll();
    // card files wait for the project import: BUSY while a project is being opened or its reads wait
    cardFiles.setBusy(transfer || reader.opening() || reader.state().readCount != 0);
    cardFiles.poll();
}

bool ProjectImport::active() const
{
    return reader.isOpen() || reader.opening();
}

#else // Tracker+ / Tracker Mini: no project import in this version

static_assert(!kDeviceHasProjectImport, "the Tracker+ / Mini builds have no project import");

void ProjectImport::begin(Platform*) {}
void ProjectImport::update() {}
bool ProjectImport::active() const
{
    return false;
}

#endif

} // namespace stc
