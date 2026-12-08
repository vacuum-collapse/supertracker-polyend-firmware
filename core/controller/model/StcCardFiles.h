// Card files, device side (protocol 1.7, messages 127..130, cap CARD_FILES; README "Card files"): the host lists
// the folders of the SD card and reads any file from it, so samples on the card can be loaded. Read only.
//
//   CARD_DIR_REQ -> CARD_DIR   one page (at most 24 entries) of a folder: folders first, then files, each group
//                              sorted by name without regard to case. Left out: names starting with '.', names
//                              with a character outside printable ASCII, names longer than 60 characters
//   CARD_READ    -> CARD_DATA  one slice (at most kImportChunk bytes) of a file at any offset; the file of the
//                              last read stays open, so reading a file in order costs one open
//
// Requests wait in a queue of eight and are answered from poll(), in the order asked, when a whole answer fits
// the send buffer. One path is kept for the queue: a request for another path while requests wait is answered
// BUSY at once (a host reads one file, or lists one folder, at a time). While busy (a firmware file transfer
// runs, a project is being opened or project reads wait) every request is answered BUSY.
//
// A folder is never held in RAM: a page is found by one pass over the folder that keeps the 24 smallest
// entries after the last one sent (the next page of the same folder), or by as many passes as pages lie before
// `start` (any other start). So a folder with thousands of entries costs time, not memory.
//
// Portable: the card is a ProjectCard (model/StcProjectReader.h), an instance of its own, so the project
// reader's open file is left alone. The state is CardFilesState, a plain structure for the upper RAM block.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "link/StcProtocolGen.h"
#include "model/StcProjectReader.h"

namespace stc {

class StcOut;

// What StcModel calls for the CARD_* messages.
class CardHandler {
public:
    virtual ~CardHandler() = default;
    virtual void cardDirReq(uint16_t req, uint16_t start, const char* path) = 0;
    virtual void cardRead(uint16_t req, uint32_t offset, const char* path) = 0;
    virtual void cardSessionLost() = 0;  // a session started or ended: the open file and the queue are forgotten
};

constexpr uint8_t kCardPathMax = 200;   // characters of a path
constexpr uint8_t kCardNameMax = 60;    // characters of a listed name
constexpr uint8_t kCardQueue = 8;       // requests waiting for their answer
constexpr uint8_t kCardPerPoll = 4;

// One entry of a CARD_DIR message (StcOut::sendCardDir)
struct CardEntryOut {
    uint8_t flags;  // CardEntryFlags
    uint32_t size;
    char name[kCardNameMax + 1];
};

struct CardFilesState {
    struct Request {
        uint16_t req;
        uint8_t dir;      // 1: CARD_DIR_REQ (value = start), 0: CARD_READ (value = offset)
        uint32_t value;
    } queue[kCardQueue];
    uint8_t head, count;
    char queuePath[kCardPathMax + 1];  // the path of every waiting request

    bool fileOpen;                     // the card has openPath open
    uint32_t fileSize;
    char openPath[kCardPathMax + 1];

    // where the last CARD_DIR ended, so the next page of the same folder needs one pass
    uint32_t listPathCrc;
    uint16_t listNext;
    uint8_t listCursorDir;
    char listCursor[kCardNameMax + 1];
};

class CardFiles : public CardHandler {
public:
    // st must be zeroed (a static is); out may be nullptr (tests of the functions alone)
    CardFiles(ProjectCard& card, StcOut* out, CardFilesState& st) : card_(card), out_(out), st_(st) {}

    void cardDirReq(uint16_t req, uint16_t start, const char* path) override;
    void cardRead(uint16_t req, uint32_t offset, const char* path) override;
    void cardSessionLost() override;

    void setBusy(bool busy) { busy_ = busy; }
    void poll();  // every main-loop pass
    uint8_t waiting() const { return st_.count; }

    // One page of a folder: up to maxEntries entries from `start` on in list order. total = the entries the
    // folder lists.
    CardStatus listPage(const char* path, uint16_t start, CardEntryOut* entries, uint8_t maxEntries, uint8_t& count,
                        uint16_t& total);
    // One slice of a file into buf (at most cap <= kImportChunk bytes).
    CardStatus readSlice(const char* path, uint32_t offset, uint8_t* buf, size_t cap, size_t& len, uint32_t& total);

    // absolute, '/' separated, at most kCardPathMax printable ASCII characters, no "." or ".." part, no "//"
    static bool validPath(const char* path);
    static bool listedName(const char* name);
    // < 0, 0, > 0: folders before files, then by name without regard to case, then by byte
    static int compareEntries(bool aDir, const char* a, bool bDir, const char* b);

private:
    void enqueue(uint16_t req, bool dir, uint32_t value, const char* path);
    void answer(const CardFilesState::Request& r);
    void answerStatus(uint16_t req, bool dir, uint32_t value, CardStatus s);
    void closeFile();
    uint8_t collectPage(const char* path, bool haveCursor, bool cursorDir, const char* cursor, CardEntryOut* entries,
                        uint8_t maxEntries, uint16_t& total, bool& opened);

    ProjectCard& card_;
    StcOut* out_;
    CardFilesState& st_;
    bool busy_ = false;
};

}  // namespace stc
