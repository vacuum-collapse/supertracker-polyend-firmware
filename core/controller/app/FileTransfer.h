#ifndef CONTROLLER_APP_FILETRANSFER_H_
#define CONTROLLER_APP_FILETRANSFER_H_

#include <stdint.h>

#include "app/Host.h"
#include "model/StcFileReceiver.h"

class Platform;
class FileSystem;

namespace stc
{

// Firmware update over the link (protocol 1.1; README "Firmware update over USB"): the device side around the
// portable FileReceiver (model/StcFileReceiver.h).
//
//   SdFileStore   the receiver's card access through Platform::getFileSystem(): only /Firmware/_stcup.tmp and
//                 /Firmware/<name> are ever written
//   FileTransfer  begin(): leftover temporary file deleted, the receiver attached to the model;
//                 update() every main-loop pass: the read-back after FILE_END, the "Receiving firmware n%"
//                 progress popup (session), the Device screen's list refresh, and for FILE_END FLASH the 5 s countdown
//                 (from the moment the link is up, 0.1.2; ended by a session end or a new HELLO)
//                 notice (any key / pad / jog cancels: FILE_STATUS CANCELLED, the file stays) that ends in
//                 FILE_STATUS FLASHING + systemRunBootloader(name) (BYE FIRMWARE_UPDATE, /Firmware/_fwinfo, the
//                 boot loader), exactly the Device screen's "Flash" path.
class SdFileStore : public FileStore
{
  public:
    void begin(FileSystem* fs) { this->fs = fs; }
    bool cardPresent() override;
    bool makeDir() override;
    bool tempExists() override;
    bool removeTemp() override;
    bool createTemp() override;
    bool write(const uint8_t* data, size_t len) override;
    void close() override;
    bool openTempRead() override;
    size_t read(uint8_t* buf, size_t max) override;
    bool replace(const char* name) override;

  private:
    FileSystem* fs = nullptr;
    void* file = nullptr; // FileSystem::FileHandle
};

class FileTransfer
{
  public:
    static constexpr uint32_t kCountdownMs = 5000;

    void begin(Platform* platform);
    void update(bool link, bool session, uint32_t nowMs); // link: HELLO .. BYE; session: synced as well

    FileReceiver& receiver() { return rx; }
    bool countdownActive() const { return countdown; }

  private:
    void showProgress(uint32_t nowMs);
    void showCountdown(uint32_t nowMs);
    void endCountdown();

    SdFileStore store;
    FileReceiver rx{store, hostModel().out}; // the model is a static: its address is fixed before main()

    bool progressShown = false;
    uint8_t shownPercent = 0xFF;
    uint32_t lastProgressMs = 0;
    bool countdown = false;
    uint32_t countdownStartMs = 0;
    uint8_t shownSeconds = 0xFF;
    char flashName[kFileName + 1] = {0};
    char noticeText[96] = {0};
    char progressText[48] = {0};
};

extern FileTransfer fileTransfer;

} // namespace stc

#endif /* CONTROLLER_APP_FILETRANSFER_H_ */
