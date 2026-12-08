#include "StcProjectReader.h"

#include "StcOut.h"

#include "link/StcCodec.h"

#include <stdio.h>
#include <string.h>

namespace stc {

using namespace tp;

namespace {

constexpr const char* kProjectsDir = "/Projects";
constexpr const char* kWorkspaceDir = "/Workspace";
constexpr size_t kPathMax = 320;  // /Projects/<32>/instruments/<a long file name>

void setBit(uint8_t* set, unsigned i) {
    set[i >> 3] = static_cast<uint8_t>(set[i >> 3] | (1u << (i & 7)));
}

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

bool endsWithNoCase(const char* s, const char* suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    if (n < m) return false;
    for (size_t i = 0; i < m; ++i)
        if (lower(s[n - m + i]) != lower(suffix[i])) return false;
    return true;
}

// "pattern_07.mtp" -> 7 (the stock name format is pattern_%02d.mtp); 0 for anything else
int patternNumber(const char* name) {
    static const char kPrefix[] = "pattern_";
    const size_t np = sizeof(kPrefix) - 1;
    for (size_t i = 0; i < np; ++i)
        if (lower(name[i]) != kPrefix[i]) return 0;
    int n = 0, digits = 0;
    const char* p = name + np;
    while (*p >= '0' && *p <= '9' && digits < 3) {
        n = n * 10 + (*p - '0');
        ++p;
        ++digits;
    }
    if (digits < 2 || !endsWithNoCase(p, ".mtp") || strlen(p) != 4) return 0;
    return n >= 1 && n <= 255 ? n : 0;
}

// "7 kick.pti" / "07 kick.pti" -> 7 (the stock project folder names its instrument files so; the stock list
// function SdDir::createInstrumentsList reads them the same way); 0 for anything else
int instrumentNumber(const char* name) {
    int n = 0, digits = 0;
    const char* p = name;
    while (*p >= '0' && *p <= '9' && digits < 2) {
        n = n * 10 + (*p - '0');
        ++p;
        ++digits;
    }
    if (digits == 0 || *p != ' ' || !endsWithNoCase(p, ".pti")) return 0;
    return n;
}

}  // namespace

// ---------------------------------------------------------------- names and the list

bool ProjectReader::validName(const char* name) {
    if (name == nullptr) return false;
    size_t n = strlen(name);
    if (n == 0 || n > kTpNameMax) return false;
    if (name[0] == '.') return false;  // ".", "..", and the folders a computer leaves on a card (.Trashes, ...)
    for (size_t i = 0; i < n; ++i) {
        char c = name[i];
        if (c < 0x20 || c > 0x7E || c == '/' || c == '\\') return false;
    }
    return true;
}

int ProjectReader::compareNames(const char* a, const char* b) {
    for (size_t i = 0;; ++i) {
        unsigned char ca = static_cast<unsigned char>(lower(a[i])), cb = static_cast<unsigned char>(lower(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
        if (ca == 0) break;
    }
    return strcmp(a, b);
}

// One pass over /Projects: the maxNames smallest names after cursor (nullptr or "": from the start), sorted.
uint8_t ProjectReader::collectPage(const char* cursor, char names[][kTpNameMax + 1], uint8_t maxNames,
                                   uint16_t& total) {
    total = 0;
    uint8_t n = 0;
    if (!card_.cardPresent() || !card_.dirOpen(kProjectsDir)) return 0;
    char entry[256];
    bool isDir = false;
    uint32_t entrySize = 0;
    while (card_.dirNext(entry, sizeof entry, isDir, entrySize)) {
        if (!isDir || !validName(entry)) continue;  // a name the stock firmware or the link cannot carry
        if (total < 0xFFFF) ++total;
        if (cursor && cursor[0] && compareNames(entry, cursor) <= 0) continue;
        // insert into the sorted page, dropping the largest when it is full
        uint8_t at = n;
        while (at > 0 && compareNames(entry, names[at - 1]) < 0) --at;
        if (at >= maxNames) continue;
        uint8_t last = n < maxNames ? n : static_cast<uint8_t>(maxNames - 1);
        for (uint8_t i = last; i > at; --i) memcpy(names[i], names[i - 1], kTpNameMax + 1);
        copyText(names[at], kTpNameMax + 1, entry);
        if (n < maxNames) ++n;
    }
    card_.dirClose();
    return n;
}

uint8_t ProjectReader::listPage(uint16_t start, char names[][kTpNameMax + 1], uint8_t maxNames, uint16_t& total) {
    total = 0;
    if (maxNames == 0) return 0;
    char cursor[kTpNameMax + 1] = {0};
    uint16_t pos = 0;
    if (start != 0 && start == st_.listNext) {
        // the host asks on from where the last message ended: one pass
        pos = start;
        memcpy(cursor, st_.listCursor, sizeof cursor);
    }
    uint8_t n = 0;
    for (;;) {
        n = collectPage(cursor, names, maxNames, total);
        if (n == maxNames && pos + n <= start) {  // the whole page lies before start: go on after it
            memcpy(cursor, names[n - 1], sizeof cursor);
            pos = static_cast<uint16_t>(pos + n);
            continue;
        }
        break;
    }
    uint8_t skip = start > pos ? static_cast<uint8_t>(start - pos > n ? n : start - pos) : 0;
    if (skip) {
        for (uint8_t i = skip; i < n; ++i) memcpy(names[i - skip], names[i], kTpNameMax + 1);
        n = static_cast<uint8_t>(n - skip);
    }
    if (n) {
        st_.listNext = static_cast<uint16_t>(start + n);
        memcpy(st_.listCursor, names[n - 1], sizeof st_.listCursor);
    } else {
        st_.listNext = 0;
    }
    return n;
}

bool ProjectReader::workspaceExists() {
    char path[40];
    snprintf(path, sizeof path, "%s/project.mt", kWorkspaceDir);
    return card_.cardPresent() && card_.exists(path);
}

void ProjectReader::tpListReq(uint16_t start) {
    if (!out_) return;
    if (!card_.cardPresent()) {
        out_->sendTpList(start, 0, ImportListFlags::NO_CARD, nullptr, 0);
        return;
    }
    char names[kMaxListItemsPerMessage][kTpNameMax + 1];
    uint16_t total = 0;
    uint8_t n = listPage(start, names, kMaxListItemsPerMessage, total);
    uint8_t flags = workspaceExists() ? ImportListFlags::WORKSPACE : 0;
    out_->sendTpList(start, total, flags, names, n);
}

// ---------------------------------------------------------------- open and close

void ProjectReader::status(ImportState s, ImportError e, uint16_t detail) {
    if (out_) out_->sendTpStatus(s, e, detail);
}

void ProjectReader::closeProject() {
    card_.close();
    // the list position stays; everything about the project goes
    uint16_t listNext = st_.listNext;
    char cursor[kTpNameMax + 1];
    memcpy(cursor, st_.listCursor, sizeof cursor);
    memset(&st_, 0, sizeof st_);
    st_.listNext = listNext;
    memcpy(st_.listCursor, cursor, sizeof cursor);
}

void ProjectReader::fail(ImportError e, ImportKind detail) {
    closeProject();
    status(ImportState::ERROR, e, static_cast<uint16_t>(detail));
}

void ProjectReader::tpClose() {
    closeProject();
    status(ImportState::CLOSED);
}

void ProjectReader::tpSessionLost() {
    closeProject();
}

void ProjectReader::tpOpen(const char* name) {
    closeProject();  // only one project is open at a time
    if (busy_) return status(ImportState::ERROR, ImportError::BUSY);
    if (!card_.cardPresent()) return status(ImportState::ERROR, ImportError::NO_CARD);
    bool workspace = name == nullptr || name[0] == 0;
    if (!workspace && !validName(name)) return status(ImportState::ERROR, ImportError::NOT_FOUND);
    st_.workspace = workspace;
    if (!workspace) copyText(st_.name, sizeof st_.name, name);
    char path[kPathMax];
    rootPath(path, sizeof path);
    strncat(path, "/project.mt", sizeof(path) - strlen(path) - 1);
    if (!card_.exists(path)) {
        closeProject();
        return status(ImportState::ERROR, ImportError::NOT_FOUND);
    }
    st_.tracks = kSampleTracks;
    st_.phase = St::OPEN_PROJECT;
}

void ProjectReader::tpRead(uint16_t req, uint8_t kind, uint16_t index, uint32_t offset) {
    if (st_.readCount >= kTpReadQueue) return;  // more than the host may have in flight: it asks again
    St::Read& r = st_.reads[(st_.readHead + st_.readCount) % kTpReadQueue];
    r.req = req;
    r.kind = kind;
    r.index = index;
    r.offset = offset;
    ++st_.readCount;
}

void ProjectReader::poll() {
    if (st_.phase != St::CLOSED && !card_.cardPresent()) {
        // the card went: nothing of the project can be read any more
        fail(ImportError::NO_CARD, ImportKind::INFO);
    }
    if (opening()) openStep();
    if (opening()) return;  // reads wait until the project is open (or the opening failed)
    for (uint8_t i = 0; i < kTpReadsPerPoll && st_.readCount; ++i) {
        // a TP_DATA frame must fit the send buffer now; else the read waits for the next pass
        if (out_ && out_->link() && !out_->link()->canSend(static_cast<uint16_t>(14 + kImportChunk))) {
            out_->link()->flush();
            if (!out_->link()->canSend(static_cast<uint16_t>(14 + kImportChunk))) break;
        }
        St::Read r = st_.reads[st_.readHead];
        st_.readHead = static_cast<uint8_t>((st_.readHead + 1) % kTpReadQueue);
        --st_.readCount;
        answer(r);
    }
}

void ProjectReader::answer(const St::Read& r) {
    if (!out_) return;
    size_t len = 0;
    uint32_t total = 0;
    uint8_t* buf = out_->tpDataBuffer();
    ImportReadStatus s = readItem(r.kind, r.index, r.offset, buf, kImportChunk, len, total);
    if (s != ImportReadStatus::OK) len = 0;
    out_->sendTpData(r.req, r.kind, r.index, r.offset, total, s, len);
}

// One step of the opening per main-loop pass: a file or a folder at a time.
void ProjectReader::openStep() {
    switch (st_.phase) {
    case St::OPEN_PROJECT:
        if (!stepProject()) return fail(ImportError::UNREADABLE, ImportKind::INFO);
        st_.phase = St::OPEN_PATTERN_DIR;
        break;
    case St::OPEN_PATTERN_DIR:
        stepPatternDir();
        st_.step = 1;
        st_.phase = St::OPEN_PATTERNS;
        break;
    case St::OPEN_PATTERNS: {
        while (st_.step <= 255 && st_.patternRows[st_.step] == 0) ++st_.step;
        if (st_.step > 255) {
            st_.phase = St::OPEN_SONG;
            break;
        }
        if (!stepPattern(static_cast<uint8_t>(st_.step))) return fail(ImportError::UNREADABLE, ImportKind::PATTERN);
        ++st_.step;
        break;
    }
    case St::OPEN_SONG:
        if (!stepSong()) return fail(ImportError::UNREADABLE, ImportKind::INFO);
        st_.step = 0;
        st_.phase = St::OPEN_INSTRUMENTS;
        break;
    case St::OPEN_INSTRUMENTS:
        stepInstrument(static_cast<uint8_t>(st_.step));
        if (++st_.step >= kSampleInstruments) {
            card_.close();
            st_.openKind = 0;
            st_.phase = St::OPEN;
            status(ImportState::OPEN);
        }
        break;
    default: break;
    }
}

bool ProjectReader::stepProject() {
    if (!openProjectFile()) return false;
    uint8_t h[kHdrBytes];
    if (!readExact(0, h, sizeof h)) return false;
    if (h[0] != 'M' || h[1] != 'T' || rd16(h + kHdrType) != 0) return false;
    ProjectLayout l = projectLayout(h[kHdrVersion], st_.openSize);
    if (!l.ok) return false;
    st_.projectVersion = l.version;
    st_.midiTracks = l.midiTracks;
    st_.nameOffset = l.nameOffset;
    memcpy(st_.fw, h + kHdrFw, 3);
    uint8_t rows[2];
    if (!readExact(kProjTempo + 4, rows, 2)) return false;  // patternLength follows the tempo
    st_.defaultRows = rd16(rows);
    if (st_.defaultRows < 1 || st_.defaultRows > kPatSteps) st_.defaultRows = 32;
    return true;
}

bool ProjectReader::stepPatternDir() {
    char path[kPathMax];
    rootPath(path, sizeof path);
    strncat(path, "/patterns", sizeof(path) - strlen(path) - 1);
    if (!card_.dirOpen(path)) return false;  // no folder: a project without patterns
    char entry[256];
    bool isDir = false;
    uint32_t entrySize = 0;
    while (card_.dirNext(entry, sizeof entry, isDir, entrySize)) {
        int n = isDir ? 0 : patternNumber(entry);
        if (n) st_.patternRows[n] = 0xFF;
    }
    card_.dirClose();
    return true;
}

// Length and track count of one pattern file, and what its steps use.
bool ProjectReader::stepPattern(uint8_t number) {
    st_.patternRows[number] = 0;
    if (!openPattern(number)) return false;
    uint8_t rowsMinus1 = 0;
    if (!readExact(kPatTracks, &rowsMinus1, 1)) return false;  // track 0's length is the pattern's (stock rule)
    uint8_t rows = static_cast<uint8_t>((rowsMinus1 > 127 ? 127 : rowsMinus1) + 1);
    if (st_.openTracks > st_.tracks) st_.tracks = st_.openTracks;
    PatternLayout l = {true, st_.openTracks, st_.openStepBytes};
    uint8_t chunk[32 * 8];
    for (uint8_t t = 0; t < l.tracks; ++t) {
        for (uint8_t r = 0; r < rows;) {
            uint8_t n = static_cast<uint8_t>(rows - r > 32 ? 32 : rows - r);
            if (!readExact(l.stepOffset(t, r), chunk, static_cast<size_t>(n) * l.stepBytes)) return false;
            for (uint8_t i = 0; i < n; ++i) {
                const uint8_t* s = chunk + static_cast<size_t>(i) * l.stepBytes;
                if (static_cast<int8_t>(s[0]) >= 0 && s[1] < kInstrumentSlots) setBit(st_.instrumentUsed, s[1]);
                if (s[2]) setBit(st_.fxSeen, s[2]);
                if (s[4]) setBit(st_.fxSeen, s[4]);
                if (l.stepBytes == 8 && (static_cast<int8_t>(s[6]) >= 0 || static_cast<int8_t>(s[7]) >= 0))
                    ++st_.extraColumnSteps;
            }
            r = static_cast<uint8_t>(r + n);
        }
    }
    st_.patternRows[number] = rows;
    return true;
}

// A pattern the song names without a file plays as an empty pattern in the stock firmware: it is listed too.
bool ProjectReader::stepSong() {
    if (!openProjectFile()) return false;
    uint8_t song[kProjSongSlots];
    if (!readExact(kProjSong, song, sizeof song)) return false;
    for (uint32_t i = 0; i < kProjSongSlots && song[i]; ++i) {
        if (st_.patternRows[song[i]] == 0) {
            st_.patternRows[song[i]] = static_cast<uint8_t>(st_.defaultRows);
            setBit(st_.patternNoFile, song[i]);
        }
    }
    return true;
}

void ProjectReader::stepInstrument(uint8_t slot) {
    St::Slot& s = st_.slots[slot];
    memset(&s, 0, sizeof s);
    char path[kPathMax];
    if (!findInstrumentFile(slot, path, sizeof path)) {
        // the format before .pti: instrument_NN.mti with the audio in samples/instrNN.wav
        rootPath(path, sizeof path);
        size_t n = strlen(path);
        snprintf(path + n, sizeof(path) - n, "/instruments/instrument_%02d.mti", slot + 1);
        if (card_.exists(path)) {
            s.state = St::SLOT_OLD_FORMAT;
            instrumentDefaultName(slot, s.name, sizeof s.name);
        }
        return;
    }
    instrumentDefaultName(slot, s.name, sizeof s.name);
    s.state = St::SLOT_UNREADABLE;
    st_.openKind = 0;
    uint32_t size = 0;
    if (!card_.open(path, size)) return;
    st_.openKind = 3;
    st_.openIndex = slot;
    st_.openSize = size;
    uint8_t h[kInstrFileHeader];
    if (size < kInstrFileHeader || !readExact(0, h, sizeof h)) return;
    if (h[0] != 'T' || h[1] != 'I' || rd16(h + kHdrType) != 1) return;
    if (h[kHdrVersion] != kInstrVersion || rd16(h + kHdrSize) != kInstrStructSize) {
        s.state = St::SLOT_VERSION;
        s.playMode = h[kHdrVersion];
        return;
    }
    const uint8_t* ins = h + kInstrStruct;
    s.state = St::SLOT_OK;
    s.playMode = ins[kInsPlayMode];
    if (ins[kInsFileName]) {
        memcpy(s.name, ins + kInsFileName, sizeof s.name);
        s.name[sizeof s.name - 1] = 0;
    }
    // the audio follows the header: 2 bytes per sample, a stereo file has twice the instrument's length
    // (FileManager/fileManager.cpp isPtiFileValid, SampleImport.cpp)
    s.dataOffset = static_cast<uint16_t>(rd16(h + kHdrSize) + (kInstrFileHeader - kInstrStructSize));
    uint32_t dataBytes = size - s.dataOffset;
    uint32_t length = rd32(ins + kInsLength);
    if (dataBytes >= 2) {
        if (length > 0 && dataBytes == length * 4u) {
            s.channels = 2;
            s.frames = length;
        } else {
            s.channels = 1;
            s.frames = dataBytes / 2u;  // a length that does not fit the file: the file counts (stock rule)
            if (length > 0 && length * 2u == dataBytes) s.frames = length;
        }
    }
}

// ---------------------------------------------------------------- paths and files

void ProjectReader::rootPath(char* out, size_t cap) const {
    if (st_.workspace)
        snprintf(out, cap, "%s", kWorkspaceDir);
    else
        snprintf(out, cap, "%s/%s", kProjectsDir, st_.name);
}

bool ProjectReader::readExact(uint32_t offset, uint8_t* buf, size_t len) {
    return card_.read(offset, buf, len) == len;
}

bool ProjectReader::openProjectFile() {
    if (st_.openKind == 1) return true;
    char path[kPathMax];
    rootPath(path, sizeof path);
    strncat(path, "/project.mt", sizeof(path) - strlen(path) - 1);
    st_.openKind = 0;
    if (!card_.open(path, st_.openSize)) return false;
    st_.openKind = 1;
    return true;
}

bool ProjectReader::openPattern(uint8_t number) {
    if (st_.openKind == 2 && st_.openIndex == number) return true;
    char path[kPathMax];
    rootPath(path, sizeof path);
    size_t n = strlen(path);
    snprintf(path + n, sizeof(path) - n, "/patterns/pattern_%02d.mtp", number);
    st_.openKind = 0;
    if (!card_.open(path, st_.openSize)) return false;
    uint8_t h[kHdrBytes];
    if (!readExact(0, h, sizeof h) || h[0] != 'K' || h[1] != 'S') {
        card_.close();
        return false;
    }
    PatternLayout l = patternLayout(h[kHdrVersion], st_.openSize);
    if (!l.ok) {
        card_.close();
        return false;
    }
    st_.openKind = 2;
    st_.openIndex = number;
    st_.openTracks = l.tracks;
    st_.openStepBytes = l.stepBytes;
    return true;
}

// The working copy names its instrument files by number; a saved project by number and name, so the folder is
// searched for the file of the slot.
bool ProjectReader::findInstrumentFile(uint8_t slot, char* path, size_t cap) {
    rootPath(path, cap);
    size_t n = strlen(path);
    if (st_.workspace) {
        snprintf(path + n, cap - n, "/instruments/instrument_%02d.pti", slot + 1);
        return card_.exists(path);
    }
    snprintf(path + n, cap - n, "/instruments");
    if (!card_.dirOpen(path)) return false;
    char entry[256];
    bool isDir = false, found = false;
    uint32_t entrySize = 0;
    while (card_.dirNext(entry, sizeof entry, isDir, entrySize)) {
        if (!isDir && instrumentNumber(entry) == slot + 1) {
            found = true;
            break;
        }
    }
    card_.dirClose();
    if (!found) return false;
    n = strlen(path);
    snprintf(path + n, cap - n, "/%s", entry);
    return strlen(path) + 1 < cap;
}

bool ProjectReader::openInstrument(uint8_t slot) {
    if (st_.openKind == 3 && st_.openIndex == slot) return true;
    char path[kPathMax];
    st_.openKind = 0;
    if (!findInstrumentFile(slot, path, sizeof path)) return false;
    if (!card_.open(path, st_.openSize)) return false;
    st_.openKind = 3;
    st_.openIndex = slot;
    return true;
}

// ---------------------------------------------------------------- items

bool ProjectReader::instrumentListed(uint8_t index) const {
    if (index < kSampleInstruments) return st_.slots[index].state != St::SLOT_NONE;
    return index < kInstrumentSlots && bit(st_.instrumentUsed, index);  // MIDI and synth: when a note uses them
}

ImportReadStatus ProjectReader::readItem(uint8_t kind, uint16_t index, uint32_t offset, uint8_t* buf, size_t cap,
                                     size_t& len, uint32_t& total) {
    len = 0;
    total = 0;
    if (!isOpen()) return ImportReadStatus::NOT_OPEN;
    if (!card_.cardPresent()) return ImportReadStatus::READ_ERROR;
    if (cap > kImportChunk) cap = kImportChunk;
    switch (static_cast<ImportKind>(kind)) {
    case ImportKind::INFO: {
        if (index != 0) return ImportReadStatus::NO_SUCH_ITEM;
        JsonOut j(buf, cap, offset);
        if (!renderInfo(j)) return ImportReadStatus::READ_ERROR;
        total = j.total();
        len = j.stored();
        break;
    }
    case ImportKind::INSTRUMENT: {
        if (index >= kInstrumentSlots || !instrumentListed(static_cast<uint8_t>(index)))
            return ImportReadStatus::NO_SUCH_ITEM;
        JsonOut j(buf, cap, offset);
        bool exists = true;
        if (!renderInstrument(j, static_cast<uint8_t>(index), exists)) return ImportReadStatus::READ_ERROR;
        total = j.total();
        len = j.stored();
        break;
    }
    case ImportKind::PATTERN:
        if (index < 1 || index > 255 || st_.patternRows[index] == 0) return ImportReadStatus::NO_SUCH_ITEM;
        return readPattern(static_cast<uint8_t>(index), offset, buf, cap, len, total);
    case ImportKind::SAMPLE:
        if (index >= kSampleInstruments || st_.slots[index].state != St::SLOT_OK || st_.slots[index].frames == 0)
            return ImportReadStatus::NO_SUCH_ITEM;
        return readSample(static_cast<uint8_t>(index), offset, buf, cap, len, total);
    default: return ImportReadStatus::NO_SUCH_ITEM;
    }
    if (offset >= total) {
        len = 0;
        return ImportReadStatus::BAD_OFFSET;
    }
    return ImportReadStatus::OK;
}

ImportReadStatus ProjectReader::readPattern(uint8_t number, uint32_t offset, uint8_t* buf, size_t cap, size_t& len,
                                        uint32_t& total) {
    const uint8_t rows = st_.patternRows[number];
    const uint8_t tracks = st_.tracks;  // every pattern is given with the project's track count
    total = wire::kPatternHeader + static_cast<uint32_t>(tracks) * rows * wire::kStepBytes;
    if (offset >= total) return ImportReadStatus::BAD_OFFSET;
    const bool noFile = bit(st_.patternNoFile, number);
    if (!noFile && !openPattern(number)) return ImportReadStatus::READ_ERROR;
    PatternLayout l = {true, st_.openTracks, st_.openStepBytes};

    uint32_t end = offset + cap > total ? total : offset + static_cast<uint32_t>(cap);
    uint32_t pos = offset;
    if (pos < wire::kPatternHeader) {
        const uint8_t head[wire::kPatternHeader] = {1, tracks, rows, 0};
        while (pos < wire::kPatternHeader && pos < end) buf[len++] = head[pos++];
    }
    uint8_t stock[32 * 8];
    while (pos < end) {
        // the steps of one track that the slice covers, at most 32 at a time
        uint32_t stepIndex = (pos - wire::kPatternHeader) / wire::kStepBytes;
        uint8_t track = static_cast<uint8_t>(stepIndex / rows), row = static_cast<uint8_t>(stepIndex % rows);
        uint32_t lastStep = (end - 1 - wire::kPatternHeader) / wire::kStepBytes;
        uint32_t n = lastStep - stepIndex + 1;
        if (n > static_cast<uint32_t>(rows - row)) n = rows - row;
        if (n > 32) n = 32;
        bool inFile = !noFile && track < l.tracks;
        if (inFile && !readExact(l.stepOffset(track, row), stock, n * l.stepBytes)) {
            len = 0;
            return ImportReadStatus::READ_ERROR;
        }
        for (uint32_t i = 0; i < n && pos < end; ++i) {
            uint8_t step[wire::kStepBytes];
            if (inFile)
                encodeStep(stock + i * l.stepBytes, step);
            else
                emptyStep(step);
            uint32_t stepStart = wire::kPatternHeader + (stepIndex + i) * wire::kStepBytes;
            for (uint32_t b = pos - stepStart; b < wire::kStepBytes && pos < end; ++b, ++pos) buf[len++] = step[b];
        }
    }
    return ImportReadStatus::OK;
}

ImportReadStatus ProjectReader::readSample(uint8_t slot, uint32_t offset, uint8_t* buf, size_t cap, size_t& len,
                                       uint32_t& total) {
    const St::Slot& s = st_.slots[slot];
    SampleInfo info = {s.frames, s.channels};
    total = info.wavBytes();
    if (offset >= total) return ImportReadStatus::BAD_OFFSET;
    uint32_t end = offset + cap > total ? total : offset + static_cast<uint32_t>(cap);
    uint32_t pos = offset;
    if (pos < 44) {
        uint8_t head[44];
        wavHeader(head, s.frames, s.channels);
        while (pos < 44 && pos < end) buf[len++] = head[pos++];
    }
    if (pos >= end) return ImportReadStatus::OK;
    if (!openInstrument(slot)) {
        len = 0;
        return ImportReadStatus::READ_ERROR;
    }
    uint32_t dataPos = pos - 44, n = end - pos;
    if (s.channels == 1) {
        if (!readExact(s.dataOffset + dataPos, buf + len, n)) {
            len = 0;
            return ImportReadStatus::READ_ERROR;
        }
        len += n;
        return ImportReadStatus::OK;
    }
    // stereo: the file holds all left samples, then all right samples; a WAV file alternates them
    uint8_t left[kImportChunk / 2 + 4], right[kImportChunk / 2 + 4];
    uint32_t f0 = dataPos / 4, f1 = (dataPos + n - 1) / 4;
    uint32_t bytes = (f1 - f0 + 1) * 2;
    if (!readExact(s.dataOffset + f0 * 2, left, bytes) ||
        !readExact(s.dataOffset + s.frames * 2 + f0 * 2, right, bytes)) {
        len = 0;
        return ImportReadStatus::READ_ERROR;
    }
    for (uint32_t p = dataPos; p < dataPos + n; ++p) {
        uint32_t f = p / 4 - f0, b = p % 4;
        buf[len++] = b < 2 ? left[f * 2 + b] : right[f * 2 + (b - 2)];
    }
    return ImportReadStatus::OK;
}

bool ProjectReader::renderInstrument(JsonOut& j, uint8_t index, bool& exists) {
    exists = true;
    if (index >= kSampleInstruments + kMidiInstruments) {
        char name[16];
        instrumentDefaultName(index, name, sizeof name);
        writeUnsupportedInstrument(j, index, name, "synth instrument of the Tracker+ / Tracker Mini");
        return true;
    }
    if (index >= kSampleInstruments) {
        uint8_t mi[kProjMidiInstrumentSize];
        if (!openProjectFile() ||
            !readExact(kProjMidiInstrument + (index - kSampleInstruments) * kProjMidiInstrumentSize, mi, sizeof mi))
            return false;
        writeMidiInstrument(j, index, mi);
        return true;
    }
    const St::Slot& s = st_.slots[index];
    switch (s.state) {
    case St::SLOT_OK: break;
    case St::SLOT_VERSION: {
        char reason[64];
        snprintf(reason, sizeof reason, "instrument file version %u (this firmware reads %u)", s.playMode,
                 kInstrVersion);
        writeUnsupportedInstrument(j, index, s.name, reason);
        return true;
    }
    case St::SLOT_OLD_FORMAT:
        writeUnsupportedInstrument(j, index, s.name, "instrument file of the old .mti format");
        return true;
    default:
        writeUnsupportedInstrument(j, index, s.name, "the instrument file cannot be read");
        return true;
    }
    uint8_t ins[kInstrStructSize];
    if (!openInstrument(index) || !readExact(kInstrStruct, ins, sizeof ins)) return false;
    SampleInfo info = {s.frames, s.channels};
    writeSampleInstrument(j, index, ins, info);
    return true;
}

bool ProjectReader::renderInfo(JsonOut& j) {
    if (!openProjectFile()) return false;
    uint8_t b[kProjSongSlots];  // the largest piece read at once: the song

    j.beginObject();
    j.kvNum("format", 1);
    j.kv("device", "Tracker");
    {
        char source[32];
        snprintf(source, sizeof source, "firmware %u.%u.%u", st_.fw[0], st_.fw[1], st_.fw[2]);
        j.kv("source", source);
    }
    j.key("name");
    if (!st_.workspace) {
        j.str(st_.name);
    } else {
        // the working copy carries the name of the project it came from, where this reader knows its place
        char name[kProjNameSize] = {0};
        if (st_.nameOffset && !readExact(st_.nameOffset, reinterpret_cast<uint8_t*>(name), sizeof name)) return false;
        name[sizeof name - 1] = 0;
        j.str(name[0] ? name : "Workspace");
    }
    if (!readExact(kProjTempo, b, 4)) return false;
    j.kvFixed("bpm", rdFloat(b), 2);
    j.kvNum("swing", 50);      // the project has no swing setting: only the Swing step effect
    j.kvNum("rowsPerBeat", 4); // the stock sequencer plays a step in 15 / BPM seconds

    // ---- tracks and mixer
    uint8_t volume[8], mute[8], midiMute[8] = {0};
    if (!readExact(kProjTrackVolume, volume, 8) || !readExact(kProjTrackMute, mute, 8)) return false;
    if (st_.midiTracks && !readExact(kProjMidiTrackMute, midiMute, 8)) return false;
    j.key("tracks");
    j.beginArray();
    for (uint8_t t = 0; t < st_.tracks; ++t) {
        char name[kProjTrackNameSize + 1] = {0};
        if (t < kSampleTracks) {
            if (!readExact(kProjTrackNames + t * kProjTrackNameSize, reinterpret_cast<uint8_t*>(name),
                           kProjTrackNameSize))
                return false;
        } else if (st_.midiTracks) {
            if (!readExact(kProjMidiTrackNames + (t - kSampleTracks) * kProjMidiTrackNameSize,
                           reinterpret_cast<uint8_t*>(name), kProjMidiTrackNameSize))
                return false;
            name[kProjMidiTrackNameSize] = 0;
        }
        if (!name[0]) snprintf(name, sizeof name, "Track %u", t + 1);
        j.beginObject();
        j.kv("name", name);
        if (t < kSampleTracks) {
            j.kvFixed("gainDb", gainToDb(mixerGain(volume[t])), 2);
            j.kvBool("mute", mute[t] != 0);
        } else {
            j.kvNum("gainDb", 0);
            j.kvBool("mute", midiMute[t - kSampleTracks] != 0);
            j.kv("kind", "midi");  // a track of the Tracker+ / Mini that plays MIDI and synth instruments
        }
        j.endObject();
    }
    j.endArray();

    uint8_t mix[6];  // reverbVolume, delayVolume, reverbMute, delayMute, dryMixMute, dryMixVolume
    if (!readExact(kProjReverbVolume, mix, sizeof mix)) return false;
    j.key("master");
    j.beginObject();
    j.kvFixed("gainDb", mix[4] ? -96.0f : gainToDb(mixerGain(mix[5])), 2);  // the dry mix level of the mixer
    j.endObject();

    // ---- send effects
    uint8_t d[5];
    if (!readExact(kProjDelayFeedback, d, sizeof d)) return false;
    uint8_t params = d[kProjDelayParams - kProjDelayFeedback];
    j.key("delay");
    j.beginObject();
    j.kvFixed("timeSeconds", rd16(d + (kProjDelayTime - kProjDelayFeedback)) / 1000.0f, 3);
    j.kvFixed("syncBeats", (params & 0x40) ? delaySyncRows(params & 0x3F) / 4.0f : 0.0f, 6);
    j.kvFixed("feedback", (d[0] > 99 ? 99 : d[0]) / 100.0f, 2);
    j.kvBool("pingPong", (params & 0x80) != 0);
    j.kvFixed("returnDb", mix[3] ? -96.0f : gainToDb(mixerGain(mix[1])), 2);
    if (st_.projectVersion >= 14) {
        if (!readExact(kProjDelayFilter, b, 2)) return false;
        j.kvNum("filterHz", rd16(b));
    }
    j.endObject();

    if (!readExact(kProjReverb, b, 16)) return false;
    j.key("reverb");
    j.beginObject();
    j.kvFixed("size", rdFloat(b), 3);
    j.kvFixed("damping", rdFloat(b + 4), 3);
    // the stock reverb's predelay line is 5000 samples long (libs/Audio/Polyverb/reverb.h)
    j.kvFixed("predelaySeconds", rdFloat(b + 8) * 5000.0f / kSampleRate, 4);
    j.kvFixed("diffusion", rdFloat(b + 12), 3);
    j.kvFixed("returnDb", mix[2] ? -96.0f : gainToDb(mixerGain(mix[0])), 2);
    j.endObject();

    // ---- song and patterns
    if (!readExact(kProjSong, b, kProjSongSlots)) return false;
    j.key("song");
    j.beginArray();
    for (uint32_t i = 0; i < kProjSongSlots && b[i]; ++i) j.num(b[i]);
    j.endArray();

    j.key("patterns");
    j.beginArray();
    for (int p = 1; p <= 255; ++p) {
        if (!st_.patternRows[p]) continue;
        j.beginObject();
        j.kvNum("index", p);
        j.kvNum("length", st_.patternRows[p]);
        j.endObject();
    }
    j.endArray();

    // ---- instruments
    uint8_t noAudio = 0, synths = 0, notRead = 0;
    j.key("instruments");
    j.beginArray();
    for (uint8_t i = 0; i < kInstrumentSlots; ++i) {
        if (!instrumentListed(i)) continue;
        char name[16];
        instrumentDefaultName(i, name, sizeof name);
        j.beginObject();
        j.kvNum("index", i);
        if (i < kSampleInstruments) {
            const St::Slot& s = st_.slots[i];
            j.kv("name", s.name);
            j.kv("kind", s.state == St::SLOT_OK ? instrumentKind(s.playMode) : "unsupported");
            if (s.state == St::SLOT_OK && s.frames == 0) ++noAudio;
            if (s.state != St::SLOT_OK) ++notRead;
        } else if (i < kSampleInstruments + kMidiInstruments) {
            j.kv("name", name);
            j.kv("kind", "midi");
        } else {
            j.kv("name", name);
            j.kv("kind", "unsupported");
            ++synths;
        }
        j.endObject();
    }
    j.endArray();

    j.key("fx");
    writeFxTable(j, st_.fxSeen);

    j.key("notes");
    j.beginObject();
    j.kvNum("empty", wire::kNoteEmpty);
    j.kvNum("off", wire::kNoteOff);
    j.kvNum("cut", wire::kNoteCut);
    j.kvNum("fade", wire::kNoteFade);
    j.endObject();

    j.key("notices");
    j.beginArray();
    char text[120];
    if (synths) {
        snprintf(text, sizeof text, "%u synth instrument%s of the Tracker+ / Tracker Mini cannot be imported.", synths,
                 synths == 1 ? "" : "s");
        j.str(text);
    }
    if (notRead) {
        snprintf(text, sizeof text, "%u instrument file%s could not be read by this firmware.", notRead,
                 notRead == 1 ? "" : "s");
        j.str(text);
    }
    if (noAudio) {
        snprintf(text, sizeof text, "%u instrument%s without audio in the file.", noAudio,
                 noAudio == 1 ? " is" : "s are");
        j.str(text);
    }
    if (st_.extraColumnSteps) {
        snprintf(text, sizeof text, "%lu step%s with a velocity or micro-move column value: these columns are left out.",
                 static_cast<unsigned long>(st_.extraColumnSteps), st_.extraColumnSteps == 1 ? "" : "s");
        j.str(text);
    }
    j.endArray();
    j.endObject();
    return true;
}

}  // namespace stc
