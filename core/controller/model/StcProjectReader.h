// Project import, device side (protocol 1.7, messages 120..126; README "Project import"): reads a project the
// stock firmware saved on the SD card and describes it to the host in plain units.
//
//   TP_LIST_REQ -> TP_LIST    the folders in /Projects, sorted by name without regard to case, 24 per message
//   TP_OPEN     -> TP_STATUS  opens /Projects/<name> (or /Workspace for an empty name). The project file, every
//                             pattern file and every instrument file header are looked at first, one file per
//                             poll(), so the main loop keeps running; then OPEN, or ERROR with the reason
//   TP_READ     -> TP_DATA    one slice (at most kImportChunk bytes) of one item: INFO (JSON), PATTERN (step
//                             data), INSTRUMENT (JSON), SAMPLE (WAV). Answered from poll(), in the order asked
//   TP_CLOSE    -> TP_STATUS CLOSED
//
// The same item gives the same bytes for as long as the project is open: step data and audio are converted
// straight from the files, the JSON items are generated again for every slice by a writer that keeps the asked
// window (model/StcJson.h). Nothing is written to the card. What a stored value means is in
// model/StcTrackerFormat.h.
//
// Portable: the card is reached through ProjectCard (app/ProjectImport.cpp on the device, a folder on disk in the
// native tests). The reader's tables are in ProjectReaderState, a plain structure the device keeps in the upper
// RAM block.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcProtocolGen.h"
#include "model/StcJson.h"
#include "model/StcTrackerFormat.h"

namespace stc {

class StcOut;

// The SD card as the reader needs it: one file open at a time, read only, and one directory listing at a time.
// Paths start with '/' and use '/' as the separator.
class ProjectCard {
public:
    virtual ~ProjectCard() = default;
    virtual bool cardPresent() = 0;
    virtual bool exists(const char* path) = 0;
    virtual bool open(const char* path, uint32_t& size) = 0;             // closes the file that was open
    virtual size_t read(uint32_t offset, uint8_t* buf, size_t len) = 0;  // from the open file; short at its end
    virtual void close() = 0;
    virtual bool dirOpen(const char* path) = 0;
    // The next entry that is not hidden; false at the end. Names that do not fit in cap are skipped.
    // size: the file size in bytes (0 for a folder).
    virtual bool dirNext(char* name, size_t cap, bool& isDir, uint32_t& size) = 0;
    virtual void dirClose() = 0;
};

// What StcModel calls for the TP_* messages (it knows nothing else of the reader, so a build without project
// import does not link it).
class TpHandler {
public:
    virtual ~TpHandler() = default;
    virtual void tpListReq(uint16_t start) = 0;
    virtual void tpOpen(const char* name) = 0;
    virtual void tpRead(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset) = 0;
    virtual void tpClose() = 0;
    virtual void tpSessionLost() = 0;  // a session started or ended: the project is closed without a reply
};

constexpr uint8_t kTpNameMax = 32;       // a project folder name (PROJECT_NAME_SIZE - 1)
constexpr uint8_t kTpReadQueue = 8;      // TP_READs waiting for their answer
constexpr uint8_t kTpReadsPerPoll = 4;

struct ProjectReaderState {
    enum Phase : uint8_t { CLOSED = 0, OPEN_PROJECT, OPEN_PATTERN_DIR, OPEN_PATTERNS, OPEN_SONG, OPEN_INSTRUMENTS, OPEN };
    enum SlotState : uint8_t { SLOT_NONE = 0, SLOT_OK, SLOT_VERSION, SLOT_UNREADABLE, SLOT_OLD_FORMAT };

    uint8_t phase;
    bool workspace;
    uint8_t projectVersion;
    uint8_t fw[3];             // firmware version in the project file header
    uint8_t tracks;            // 8..16: the most tracks any pattern file has
    uint8_t midiTracks;        // tp::ProjectLayout
    uint16_t nameOffset;
    uint16_t step;             // the pattern number or instrument slot the opening works on
    uint16_t defaultRows;      // the project's length for new patterns
    uint32_t extraColumnSteps; // steps with a velocity or micro-move column value (Tracker CE pattern files)
    char name[kTpNameMax + 1]; // folder in /Projects; "" with workspace

    uint8_t patternRows[256];  // by pattern number 1..255: rows, 0 = no such pattern, 0xFF = found, not read yet
    uint8_t patternNoFile[32]; // bit set: in the song but without a file (the stock firmware plays it empty)
    uint8_t fxSeen[32];        // effect types the patterns use
    uint8_t instrumentUsed[9]; // instrument numbers the patterns' notes use

    struct Slot {              // sample instruments
        uint8_t state;         // SlotState
        uint8_t playMode;      // with SLOT_VERSION: the file's version
        uint8_t channels;      // 0: no audio in the file
        uint8_t reserved;
        uint16_t dataOffset;   // where the audio starts
        uint16_t reserved2;
        uint32_t frames;
        char name[32];
    } slots[tp::kSampleInstruments];

    // the file the card has open
    uint8_t openKind;          // 0 none, 1 project, 2 pattern, 3 instrument
    uint8_t openIndex;
    uint8_t openTracks, openStepBytes;  // tp::PatternLayout of the open pattern
    uint32_t openSize;

    // TP_LIST: where the last list message ended, so the next one needs one pass over the folder
    uint16_t listNext;
    char listCursor[kTpNameMax + 1];

    struct Read {
        uint16_t req;
        uint8_t kind;
        uint16_t index;
        uint32_t offset;
    } reads[kTpReadQueue];
    uint8_t readHead, readCount;
};

class ProjectReader : public TpHandler {
public:
    // st must be zeroed (a static is); out may be nullptr (tests of the items alone)
    ProjectReader(ProjectCard& card, StcOut* out, ProjectReaderState& st) : card_(card), out_(out), st_(st) {}

    // inbound messages
    void tpListReq(uint16_t start) override;
    void tpOpen(const char* name) override;
    void tpRead(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset) override;
    void tpClose() override;
    void tpSessionLost() override;

    void setBusy(bool busy) { busy_ = busy; }  // a firmware file transfer runs: TP_OPEN answers BUSY
    void poll();                               // every main-loop pass

    bool isOpen() const { return st_.phase == ProjectReaderState::OPEN; }
    bool opening() const { return st_.phase != ProjectReaderState::CLOSED && !isOpen(); }

    // One slice of one item into buf (cap <= kImportChunk bytes are filled at most): what TP_READ answers.
    ImportReadStatus readItem(uint8_t kind, uint16_t index, uint32_t offset, uint8_t* buf, size_t cap, size_t& len,
                          uint32_t& total);

    // One page of the project list: up to maxNames names after `start` in sorted order. Returns the count;
    // total = the number of project folders. names[i] has room for kTpNameMax + 1 bytes.
    uint8_t listPage(uint16_t start, char names[][kTpNameMax + 1], uint8_t maxNames, uint16_t& total);
    bool workspaceExists();

    static bool validName(const char* name);
    // < 0, 0, > 0: the order of the project list (letters compared without regard to case, then by byte)
    static int compareNames(const char* a, const char* b);

    const ProjectReaderState& state() const { return st_; }

private:
    using St = ProjectReaderState;

    void status(ImportState s, ImportError e = ImportError::NONE, uint16_t detail = 0);
    void fail(ImportError e, ImportKind detail);
    void closeProject();
    void openStep();
    bool stepProject();
    bool stepPatternDir();
    bool stepPattern(uint8_t number);
    bool stepSong();
    void stepInstrument(uint8_t slot);
    void answer(const St::Read& r);

    // paths and files
    void rootPath(char* out, size_t cap) const;
    bool openProjectFile();
    bool openPattern(uint8_t number);
    bool openInstrument(uint8_t slot);
    bool findInstrumentFile(uint8_t slot, char* path, size_t cap);
    bool readExact(uint32_t offset, uint8_t* buf, size_t len);
    uint8_t collectPage(const char* cursor, char names[][kTpNameMax + 1], uint8_t maxNames, uint16_t& total);

    // items
    bool renderInfo(JsonOut& j);
    bool renderInstrument(JsonOut& j, uint8_t index, bool& exists);
    ImportReadStatus readPattern(uint8_t number, uint32_t offset, uint8_t* buf, size_t cap, size_t& len, uint32_t& total);
    ImportReadStatus readSample(uint8_t slot, uint32_t offset, uint8_t* buf, size_t cap, size_t& len, uint32_t& total);
    bool instrumentListed(uint8_t index) const;
    bool bit(const uint8_t* set, unsigned i) const { return (set[i >> 3] >> (i & 7)) & 1u; }

    ProjectCard& card_;
    StcOut* out_;
    ProjectReaderState& st_;
    bool busy_ = false;
};

}  // namespace stc
