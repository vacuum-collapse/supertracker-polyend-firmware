#include "StcFileReceiver.h"

#include "StcOut.h"

#include <string.h>

namespace stc {

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    // reflected polynomial 0xEDB88320, bitwise (a few cycles per bit: ~1 MB/s on the MK66, enough for the read-back)
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

bool FileReceiver::validName(const char* name) {
    if (name == nullptr) return false;
    size_t n = strlen(name);
    static const char kPrefix[] = "PolyendTrac";
    static const char kSuffix[] = ".ptf";
    const size_t np = sizeof(kPrefix) - 1, ns = sizeof(kSuffix) - 1;
    if (n > kFileName || n < np + ns) return false;
    if (strncmp(name, kPrefix, np) != 0) return false;
    if (strcmp(name + n - ns, kSuffix) != 0) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = name[i];
        if (c == '/' || c == '\\' || c == ':' || c < 0x20 || c > 0x7E) return false;
    }
    return true;
}

void FileReceiver::status(FileState s, FileError e) {
    out_.sendFileStatus(s, e, received_);
}

void FileReceiver::fail(FileError e) {
    store_.close();
    store_.removeTemp();
    phase_ = Phase::IDLE;
    flashPending_ = false;
    ++stats_.errors;
    stats_.lastError = static_cast<uint32_t>(e);
    status(FileState::ERROR, e);
}

void FileReceiver::begin(uint8_t kind, uint32_t size, uint32_t crc, const char* name) {
    ++stats_.begins;
    if (phase_ != Phase::IDLE) {
        // only one transfer at a time: the running one goes on, this one is refused
        ++stats_.errors;
        stats_.lastError = static_cast<uint32_t>(FileError::BUSY);
        out_.sendFileStatus(FileState::ERROR, FileError::BUSY, 0);
        return;
    }
    received_ = 0;
    auto refuse = [&](FileError e) {
        ++stats_.errors;
        stats_.lastError = static_cast<uint32_t>(e);
        status(FileState::ERROR, e);
    };
    if (!store_.cardPresent()) return refuse(FileError::NO_CARD);
    if (kind != static_cast<uint8_t>(FileKind::FIRMWARE) || !validName(name)) return refuse(FileError::BAD_NAME);
    if (size == 0 || size > kFileMaxSize) return refuse(FileError::TOO_LARGE);
    store_.close();
    store_.removeTemp();  // a leftover of an interrupted transfer
    if (!store_.makeDir() || !store_.createTemp()) {
        store_.close();
        store_.removeTemp();
        return refuse(FileError::WRITE);
    }
    strncpy(name_, name, kFileName);
    name_[kFileName] = 0;
    size_ = size;
    crc_ = crc;
    phase_ = Phase::RECEIVING;
    flashPending_ = false;
    status(FileState::READY);
}

void FileReceiver::data(uint32_t offset, const uint8_t* data, size_t len) {
    if (phase_ != Phase::RECEIVING) return;  // chunks still in flight after an error or an abort
    if (offset != received_) return fail(FileError::SEQUENCE);
    if (len == 0 || len > kFileChunk || data == nullptr) return fail(FileError::SEQUENCE);
    if (static_cast<uint64_t>(received_) + len > size_) return fail(FileError::TOO_LARGE);
    if (!store_.cardPresent() || !store_.write(data, len)) return fail(FileError::WRITE);
    received_ += static_cast<uint32_t>(len);
    ++stats_.chunks;
    status(FileState::PROGRESS);
}

void FileReceiver::end(uint8_t action) {
    if (phase_ != Phase::RECEIVING) {
        // no transfer (it failed already, or was never begun)
        out_.sendFileStatus(FileState::ERROR, FileError::SEQUENCE, received_);
        return;
    }
    store_.close();
    if (received_ != size_) return fail(FileError::CRC);  // missing bytes: the CRC cannot match
    if (action == static_cast<uint8_t>(FileAction::FLASH) && !store_.cardPresent()) return fail(FileError::NO_CARD);
    if (!store_.openTempRead()) return fail(FileError::WRITE);
    action_ = action;
    verifyRead_ = 0;
    verifyCrc_ = 0;
    firstByte_ = 0;
    tailLen_ = 0;
    phase_ = Phase::VERIFYING;
}

void FileReceiver::poll() {
    if (phase_ != Phase::VERIFYING) return;
    uint8_t buf[512];
    size_t budget = kVerifyStep;
    while (budget > 0) {
        size_t n = store_.read(buf, sizeof buf);
        if (n == 0) {
            finishVerify();
            return;
        }
        if (verifyRead_ == 0) firstByte_ = buf[0];
        verifyCrc_ = crc32Update(verifyCrc_, buf, n);
        verifyRead_ += static_cast<uint32_t>(n);
        // the last bytes of the file
        if (n >= sizeof tail_) {
            memcpy(tail_, buf + n - sizeof tail_, sizeof tail_);
            tailLen_ = sizeof tail_;
        } else {
            size_t keep = tailLen_ + n > sizeof tail_ ? sizeof tail_ - n : tailLen_;
            memmove(tail_, tail_ + (tailLen_ - keep), keep);
            memcpy(tail_ + keep, buf, n);
            tailLen_ = static_cast<uint8_t>(keep + n);
        }
        if (verifyRead_ > size_) break;  // longer than announced: finish now
        budget = budget > n ? budget - n : 0;
    }
    if (verifyRead_ > size_) finishVerify();
}

void FileReceiver::finishVerify() {
    store_.close();
    if (verifyRead_ != size_ || verifyCrc_ != crc_) return fail(FileError::CRC);
    // Intel HEX: starts with a record mark, the last non-empty line is the end-of-file record
    static const char kEnd[] = ":00000001FF";
    const size_t ne = sizeof(kEnd) - 1;
    size_t t = tailLen_;
    while (t > 0 && (tail_[t - 1] == '\r' || tail_[t - 1] == '\n' || tail_[t - 1] == ' ' || tail_[t - 1] == 0 ||
                     tail_[t - 1] == 0x1A))
        --t;
    bool endRecord = t >= ne && memcmp(tail_ + t - ne, kEnd, ne) == 0 &&
                     (t == ne ? verifyRead_ <= sizeof tail_ : (tail_[t - ne - 1] == '\n' || tail_[t - ne - 1] == '\r'));
    if (firstByte_ != ':' || !endRecord) return fail(FileError::NOT_FIRMWARE);
    if (!store_.replace(name_)) return fail(FileError::WRITE);
    phase_ = Phase::IDLE;
    ++stats_.stored;
    storedEvent_ = true;
    flashPending_ = action_ == static_cast<uint8_t>(FileAction::FLASH);
    status(FileState::STORED);
}

void FileReceiver::abort() {
    abortEvent_ = true;
    if (phase_ == Phase::IDLE) {
        if (flashPending_) {
            // stored for FLASH, the countdown not started yet: cancelled (the file stays)
            flashPending_ = false;
            abortEvent_ = false;
            status(FileState::CANCELLED);
        }
        return;
    }
    store_.close();
    store_.removeTemp();
    phase_ = Phase::IDLE;
    flashPending_ = false;
}

void FileReceiver::sessionLost() {
    abort();
    flashPending_ = false;
    abortEvent_ = false;  // not the host's FILE_ABORT
    sessionEvent_ = true;
}

void FileReceiver::cleanupAtBoot() {
    if (store_.cardPresent() && store_.tempExists()) store_.removeTemp();
}

bool FileReceiver::takeFlashRequest(char* nameOut, size_t cap) {
    if (!flashPending_ || cap == 0) return false;
    flashPending_ = false;
    strncpy(nameOut, name_, cap - 1);
    nameOut[cap - 1] = 0;
    return true;
}

}  // namespace stc
