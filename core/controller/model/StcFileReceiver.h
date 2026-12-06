#pragma once

// Firmware update over the link (protocol 1.1, PROTOCOL.md section 9 "Firmware update over the link"): receives a
// file in FILE_BEGIN / FILE_DATA / FILE_END chunks into a temporary file in /Firmware/ on the SD card, verifies it
// (size, CRC-32, Intel HEX) and renames it to its final name. Portable: the card is reached through FileStore
// (app/SdFileStore on the device, a memory store in the native tests); the replies go out through StcOut.
//
//   FILE_BEGIN  -> checks (BUSY, NO_CARD, BAD_NAME, TOO_LARGE), leftover temporary file deleted, /Firmware created,
//                  temporary file created: READY, else ERROR
//   FILE_DATA   -> in order only (SEQUENCE), written at once (WRITE): PROGRESS + received; ignored without a transfer
//   FILE_END    -> all bytes there (else CRC), file closed; then poll() reads it back kVerifyStep bytes per main-loop
//                  pass (size, CRC-32, first byte ':' and the Intel HEX end record as the last line, else CRC /
//                  NOT_FIRMWARE), replaces /Firmware/<name>: STORED (+ flashRequested() with action FLASH)
//   FILE_ABORT, session loss -> the transfer is dropped, the temporary file deleted (no reply)
// Any error deletes the temporary file. Nothing is ever written outside /Firmware/_stcup.tmp and /Firmware/<name>.

#include "link/StcProtocolGen.h"
#include "model/StcDevice.h"

#include <stddef.h>
#include <stdint.h>

namespace stc {

class StcOut;

// CRC-32 (IEEE 802.3, zlib): crc32Update(0, data, n) over the whole data; chainable (pass the previous result).
uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len);

// The SD card as the receiver needs it. Paths are fixed: the temporary file and /Firmware/<name>.
class FileStore {
public:
    virtual ~FileStore() = default;
    virtual bool cardPresent() = 0;
    virtual bool makeDir() = 0;                                 // /Firmware (true when it exists)
    virtual bool tempExists() = 0;
    virtual bool removeTemp() = 0;                              // true when it is gone
    virtual bool createTemp() = 0;                              // create / truncate and open for writing
    virtual bool write(const uint8_t* data, size_t len) = 0;    // append to the open temporary file
    virtual void close() = 0;                                   // close whatever is open
    virtual bool openTempRead() = 0;
    virtual size_t read(uint8_t* buf, size_t max) = 0;          // 0 at the end or on an error
    virtual bool replace(const char* name) = 0;                 // remove /Firmware/<name>, rename the temp to it
};

class FileReceiver {
public:
    static constexpr const char* kTempName = "_stcup.tmp";
    static constexpr size_t kVerifyStep = 8192;  // bytes read back per poll()

    enum class Phase : uint8_t { IDLE, RECEIVING, VERIFYING };

    FileReceiver(FileStore& store, StcOut& out) : store_(store), out_(out) {}

    // inbound messages (StcModel decodes them)
    void begin(uint8_t kind, uint32_t size, uint32_t crc, const char* name);
    void data(uint32_t offset, const uint8_t* data, size_t len);
    void end(uint8_t action);
    void abort();

    void poll();            // the read-back after FILE_END; call every main-loop pass
    void sessionLost();     // as abort(); also drops a flash request (takeSessionLost() then says so once)
    void cleanupAtBoot();   // a temporary file left by an interrupted transfer is deleted

    Phase phase() const { return phase_; }
    bool active() const { return phase_ != Phase::IDLE; }
    uint32_t size() const { return size_; }
    uint32_t received() const { return received_; }
    const char* name() const { return name_; }

    // FILE_ABORT arrived (also without a transfer: a FLASH countdown is cancelled by it); taken once
    bool takeAbortEvent() {
        bool a = abortEvent_;
        abortEvent_ = false;
        return a;
    }
    // a session ended or a new one started (HELLO) since the last call: a FLASH countdown of the old session ends
    bool takeSessionLost() {
        bool s = sessionEvent_;
        sessionEvent_ = false;
        return s;
    }
    // a file was stored (the Device screen rescans its list); taken once
    bool takeStored() {
        bool s = storedEvent_;
        storedEvent_ = false;
        return s;
    }
    // FILE_END FLASH and the file verified and stored: the name to flash; taken once
    bool takeFlashRequest(char* nameOut, size_t cap);

    // A firmware file name this device takes: it starts with the device's prefix (model/StcDevice.h
    // kFirmwarePrefix: an image for another Tracker is refused), ends with ".ptf", has at most kFileName
    // characters, printable ASCII without a path separator.
    static bool validName(const char* name, const char* prefix = kFirmwarePrefix);

    struct Stats {
        uint32_t begins, chunks, errors, stored, lastError;
    };
    const Stats& stats() const { return stats_; }

private:
    void fail(FileError e);
    void status(FileState s, FileError e = FileError::NONE);
    void finishVerify();

    FileStore& store_;
    StcOut& out_;
    Phase phase_ = Phase::IDLE;
    uint32_t size_ = 0, crc_ = 0, received_ = 0;
    uint32_t verifyRead_ = 0, verifyCrc_ = 0;
    uint8_t firstByte_ = 0;
    char tail_[32] = {0};  // the last bytes read back (Intel HEX end record check)
    uint8_t tailLen_ = 0;
    uint8_t action_ = 0;
    char name_[kFileName + 1] = {0};
    bool storedEvent_ = false, flashPending_ = false, abortEvent_ = false, sessionEvent_ = false;
    Stats stats_ = {};
};

}  // namespace stc
