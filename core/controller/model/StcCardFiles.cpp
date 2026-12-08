#include "StcCardFiles.h"

#include "StcFileReceiver.h"  // crc32Update
#include "StcOut.h"

#include "link/StcCodec.h"

#include <string.h>

namespace stc {

namespace {

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

uint32_t pathCrc(const char* path) {
    return crc32Update(0, reinterpret_cast<const uint8_t*>(path), strlen(path));
}

}  // namespace

// ---------------------------------------------------------------- names

bool CardFiles::validPath(const char* path) {
    if (path == nullptr || path[0] != '/') return false;
    size_t n = strlen(path);
    if (n > kCardPathMax) return false;
    size_t partStart = 1;
    for (size_t i = 1; i <= n; ++i) {
        char c = path[i];
        if (c == '/' || c == 0) {
            size_t len = i - partStart;
            if (len == 0 && c == '/') return false;                                   // "//"
            if (len == 0 && n > 1) return false;                                      // a trailing '/'
            if (len == 1 && path[partStart] == '.') return false;                     // "."
            if (len == 2 && path[partStart] == '.' && path[partStart + 1] == '.') return false;  // ".."
            partStart = i + 1;
        } else if (c < 0x20 || c > 0x7E || c == '\\') {
            return false;
        }
    }
    return true;
}

bool CardFiles::listedName(const char* name) {
    if (name == nullptr || name[0] == 0 || name[0] == '.') return false;
    size_t n = strlen(name);
    if (n > kCardNameMax) return false;
    for (size_t i = 0; i < n; ++i)
        if (name[i] < 0x20 || name[i] > 0x7E) return false;
    return true;
}

int CardFiles::compareEntries(bool aDir, const char* a, bool bDir, const char* b) {
    if (aDir != bDir) return aDir ? -1 : 1;
    for (size_t i = 0;; ++i) {
        unsigned char ca = static_cast<unsigned char>(lower(a[i])), cb = static_cast<unsigned char>(lower(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
        if (ca == 0) break;
    }
    return strcmp(a, b);
}

// ---------------------------------------------------------------- listing

// One pass over the folder: the maxEntries smallest entries after the cursor, sorted; total = all listed entries.
uint8_t CardFiles::collectPage(const char* path, bool haveCursor, bool cursorDir, const char* cursor,
                               CardEntryOut* entries, uint8_t maxEntries, uint16_t& total, bool& opened) {
    total = 0;
    uint8_t n = 0;
    opened = card_.dirOpen(path);
    if (!opened) return 0;
    char entry[256];
    bool isDir = false;
    uint32_t size = 0;
    while (card_.dirNext(entry, sizeof entry, isDir, size)) {
        if (!listedName(entry)) continue;
        if (total < 0xFFFF) ++total;
        if (haveCursor && compareEntries(isDir, entry, cursorDir, cursor) <= 0) continue;
        uint8_t at = n;
        while (at > 0 && compareEntries(isDir, entry, (entries[at - 1].flags & CardEntryFlags::DIR) != 0,
                                        entries[at - 1].name) < 0)
            --at;
        if (at >= maxEntries) continue;
        uint8_t last = n < maxEntries ? n : static_cast<uint8_t>(maxEntries - 1);
        for (uint8_t i = last; i > at; --i) entries[i] = entries[i - 1];
        entries[at].flags = isDir ? CardEntryFlags::DIR : 0;
        entries[at].size = isDir ? 0 : size;
        copyText(entries[at].name, sizeof entries[at].name, entry);
        if (n < maxEntries) ++n;
    }
    card_.dirClose();
    return n;
}

CardStatus CardFiles::listPage(const char* path, uint16_t start, CardEntryOut* entries, uint8_t maxEntries,
                               uint8_t& count, uint16_t& total) {
    count = 0;
    total = 0;
    if (!card_.cardPresent()) return CardStatus::NO_CARD;
    if (!validPath(path) || maxEntries == 0) return CardStatus::NOT_FOUND;
    const uint32_t crc = pathCrc(path);
    bool haveCursor = false, cursorDir = false;
    char cursor[kCardNameMax + 1] = {0};
    uint16_t pos = 0;
    if (start != 0 && start == st_.listNext && crc == st_.listPathCrc) {
        // the host asks on from where the last message ended: one pass
        haveCursor = true;
        cursorDir = st_.listCursorDir != 0;
        memcpy(cursor, st_.listCursor, sizeof cursor);
        pos = start;
    }
    uint8_t n = 0;
    for (;;) {
        bool opened = false;
        n = collectPage(path, haveCursor, cursorDir, cursor, entries, maxEntries, total, opened);
        if (!opened) {
            st_.listNext = 0;
            // not a folder: a file of that name, or nothing
            return card_.exists(path) ? CardStatus::WRONG_KIND : CardStatus::NOT_FOUND;
        }
        if (n == maxEntries && pos + n <= start) {  // the whole page lies before start: go on after it
            haveCursor = true;
            cursorDir = (entries[n - 1].flags & CardEntryFlags::DIR) != 0;
            memcpy(cursor, entries[n - 1].name, sizeof cursor);
            pos = static_cast<uint16_t>(pos + n);
            continue;
        }
        break;
    }
    uint8_t skip = start > pos ? static_cast<uint8_t>(start - pos > n ? n : start - pos) : 0;
    if (skip) {
        for (uint8_t i = skip; i < n; ++i) entries[i - skip] = entries[i];
        n = static_cast<uint8_t>(n - skip);
    }
    if (n) {
        st_.listPathCrc = crc;
        st_.listNext = static_cast<uint16_t>(start + n);
        st_.listCursorDir = (entries[n - 1].flags & CardEntryFlags::DIR) ? 1 : 0;
        memcpy(st_.listCursor, entries[n - 1].name, sizeof st_.listCursor);
    } else {
        st_.listNext = 0;
    }
    count = n;
    return CardStatus::OK;
}

// ---------------------------------------------------------------- reading

void CardFiles::closeFile() {
    if (st_.fileOpen) card_.close();
    st_.fileOpen = false;
    st_.openPath[0] = 0;
}

CardStatus CardFiles::readSlice(const char* path, uint32_t offset, uint8_t* buf, size_t cap, size_t& len,
                                uint32_t& total) {
    len = 0;
    total = 0;
    if (!card_.cardPresent()) {
        closeFile();
        return CardStatus::NO_CARD;
    }
    if (!validPath(path) || path[1] == 0) return path && path[0] == '/' && path[1] == 0 ? CardStatus::WRONG_KIND
                                                                                        : CardStatus::NOT_FOUND;
    if (!st_.fileOpen || strcmp(st_.openPath, path) != 0) {
        closeFile();
        if (!card_.open(path, st_.fileSize)) {
            // a folder of that name, or nothing
            bool folder = card_.dirOpen(path);
            if (folder) card_.dirClose();
            return folder ? CardStatus::WRONG_KIND : CardStatus::NOT_FOUND;
        }
        st_.fileOpen = true;
        copyText(st_.openPath, sizeof st_.openPath, path);
    }
    total = st_.fileSize;
    if (offset > total || (offset == total && total != 0)) return CardStatus::BAD_OFFSET;
    if (cap > kImportChunk) cap = kImportChunk;
    size_t want = total - offset < cap ? total - offset : cap;
    if (want && card_.read(offset, buf, want) != want) {
        closeFile();  // the next read opens the file again
        return CardStatus::READ_ERROR;
    }
    len = want;
    return CardStatus::OK;
}

// ---------------------------------------------------------------- requests

void CardFiles::answerStatus(uint16_t req, bool dir, uint32_t value, CardStatus s) {
    if (!out_) return;
    if (dir)
        out_->sendCardDir(req, static_cast<uint16_t>(value), 0, s, nullptr, 0);
    else
        out_->sendCardData(req, value, 0, s, 0);
}

void CardFiles::enqueue(uint16_t req, bool dir, uint32_t value, const char* path) {
    if (busy_) return answerStatus(req, dir, value, CardStatus::BUSY);
    if (path == nullptr || strlen(path) > kCardPathMax) return answerStatus(req, dir, value, CardStatus::NOT_FOUND);
    if (st_.count >= kCardQueue) return;  // more than the host may have in flight: it asks again
    if (st_.count == 0) {
        copyText(st_.queuePath, sizeof st_.queuePath, path);
    } else if (strcmp(st_.queuePath, path) != 0) {
        return answerStatus(req, dir, value, CardStatus::BUSY);  // one path at a time
    }
    CardFilesState::Request& r = st_.queue[(st_.head + st_.count) % kCardQueue];
    r.req = req;
    r.dir = dir ? 1 : 0;
    r.value = value;
    ++st_.count;
}

void CardFiles::cardDirReq(uint16_t req, uint16_t start, const char* path) {
    enqueue(req, true, start, path);
}

void CardFiles::cardRead(uint16_t req, uint32_t offset, const char* path) {
    enqueue(req, false, offset, path);
}

void CardFiles::cardSessionLost() {
    closeFile();
    memset(&st_, 0, sizeof st_);
}

void CardFiles::poll() {
    if (st_.fileOpen && !card_.cardPresent()) closeFile();
    for (uint8_t i = 0; i < kCardPerPoll && st_.count; ++i) {
        // the largest answer (a full CARD_DIR or CARD_DATA) must fit the send buffer now
        const uint16_t worst = kMaxPayload;
        if (out_ && out_->link() && !out_->link()->canSend(worst)) {
            out_->link()->flush();
            if (!out_->link()->canSend(worst)) break;
        }
        CardFilesState::Request r = st_.queue[st_.head];
        st_.head = static_cast<uint8_t>((st_.head + 1) % kCardQueue);
        --st_.count;
        answer(r);
    }
}

void CardFiles::answer(const CardFilesState::Request& r) {
    if (!out_) return;
    if (busy_) return answerStatus(r.req, r.dir != 0, r.value, CardStatus::BUSY);
    if (r.dir) {
        CardEntryOut entries[kMaxListItemsPerMessage];
        uint8_t n = 0;
        uint16_t total = 0;
        CardStatus s = listPage(st_.queuePath, static_cast<uint16_t>(r.value), entries, kMaxListItemsPerMessage, n, total);
        out_->sendCardDir(r.req, static_cast<uint16_t>(r.value), total, s, entries, s == CardStatus::OK ? n : 0);
        return;
    }
    size_t len = 0;
    uint32_t total = 0;
    CardStatus s = readSlice(st_.queuePath, r.value, out_->cardDataBuffer(), kImportChunk, len, total);
    out_->sendCardData(r.req, r.value, total, s, s == CardStatus::OK ? len : 0);
}

}  // namespace stc
