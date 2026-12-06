#include "FileTransfer.h"

#include "Host.h"
#include "HostLinkGlue.h"
#include "SystemActions.h"

#include "modules/standby/DeviceModule.h"
#include "ui/overlays/Overlays.h"

#include "Platform.h"
#include "display.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

FileTransfer fileTransfer;

namespace
{
constexpr const char* kDir = "/Firmware";
constexpr const char* kTempPath = "/Firmware/_stcup.tmp";
constexpr uint32_t kProgressIntervalMs = 200; // the progress popup: at most 5 redraws per second
} // namespace

//======================================================================================================================
// SdFileStore

bool SdFileStore::cardPresent()
{
    return fs != nullptr && fs->isSdCardInserted();
}

bool SdFileStore::makeDir()
{
    if (!cardPresent())
    {
        return false;
    }
    return fs->exists(kDir) || fs->mkdir(0, kDir);
}

bool SdFileStore::tempExists()
{
    return cardPresent() && fs->exists(kTempPath);
}

bool SdFileStore::removeTemp()
{
    if (!cardPresent())
    {
        return false;
    }
    return !fs->exists(kTempPath) || fs->remove(kTempPath);
}

bool SdFileStore::createTemp()
{
    close();
    if (!cardPresent())
    {
        return false;
    }
    auto r = fs->openFile(kTempPath, FileSystem::kWriteCreateNew);
    if (!std::get<0>(r))
    {
        return false;
    }
    file = std::get<1>(r);
    return true;
}

bool SdFileStore::write(const uint8_t* data, size_t len)
{
    if (file == nullptr)
    {
        return false;
    }
    return fs->writeFile(data, len, file) == len;
}

void SdFileStore::close()
{
    if (file != nullptr)
    {
        fs->closeFile(file); // closes and frees the handle; the file stays on the card
        file = nullptr;
    }
}

bool SdFileStore::openTempRead()
{
    close();
    if (!cardPresent())
    {
        return false;
    }
    auto r = fs->openFile(kTempPath, FileSystem::kRead);
    if (!std::get<0>(r))
    {
        return false;
    }
    file = std::get<1>(r);
    return true;
}

size_t SdFileStore::read(uint8_t* buf, size_t max)
{
    if (file == nullptr)
    {
        return 0;
    }
    return fs->readFile(buf, max, file);
}

bool SdFileStore::replace(const char* name)
{
    close();
    if (!cardPresent() || !FileReceiver::validName(name))
    {
        return false;
    }
    char path[48];
    snprintf(path, sizeof(path), "%s/%s", kDir, name);
    if (fs->exists(path) && !fs->remove(path))
    {
        return false;
    }
    return fs->rename(kTempPath, path);
}

//======================================================================================================================
// FileTransfer

void FileTransfer::begin(Platform* platform)
{
    store.begin(platform->getFileSystem());
    rx.cleanupAtBoot(); // a temporary file of an interrupted transfer
    hostModel().setFileReceiver(&rx);
}

void FileTransfer::update(bool link, bool session, uint32_t nowMs)
{
    rx.poll(); // the read-back after FILE_END (kVerifyStep bytes per pass)

    if (rx.takeStored())
    {
        deviceModule.firmwareFilesChanged();
    }

    // progress popup while a file comes in (it takes no inputs: the screens keep working)
    if (session && rx.active() && !countdown)
    {
        showProgress(nowMs);
    }
    else if (progressShown)
    {
        overlays.hideLocalProgress();
        progressShown = false;
        shownPercent = 0xFF;
    }

    if (rx.takeSessionLost() && countdown)
    {
        // the session ended or a new HELLO came: the flash request belonged to the old one (the file stays)
        endCountdown();
    }
    if (!countdown)
    {
        rx.takeAbortEvent(); // FILE_ABORT outside a countdown: the receiver handled it
    }
    // 0.1.2: the countdown starts as soon as the link is up, also before the session's first full sync (0.1.1
    // waited for the sync and kept the request pending meanwhile)
    if (!countdown && link && rx.takeFlashRequest(flashName, sizeof(flashName)))
    {
        // FILE_END FLASH, the file verified and stored: the countdown
        countdown = true;
        countdownStartMs = nowMs;
        shownSeconds = 0xFF;
    }
    if (!countdown)
    {
        return;
    }
    if (!link)
    {
        // the host went away: no update without it (the file stays on the card for the Device screen)
        endCountdown();
        return;
    }
    if (overlays.takeNoticeCancel() || rx.takeAbortEvent())
    {
        // a key, pad or jog turn on the device, or FILE_ABORT from the host
        hostModel().out.sendFileStatus(FileState::CANCELLED, FileError::NONE, rx.received());
        endCountdown();
        return;
    }
    if ((uint32_t)(nowMs - countdownStartMs) < kCountdownMs)
    {
        showCountdown(nowMs);
        return;
    }
    // time is up: only a stored, verified file of a valid name on a card present goes to the boot loader
    endCountdown();
    if (!FileReceiver::validName(flashName) || !store.cardPresent())
    {
        hostModel().out.sendFileStatus(FileState::ERROR, FileError::NO_CARD, rx.received());
        return;
    }
    hostModel().out.sendFileStatus(FileState::FLASHING, FileError::NONE, rx.received());
    hostLinkGlue.freeze(); // the old firmware answers no HELLO any more: only FLASHING and BYE go out
    hostLinkGlue.flush();
    overlays.showNotice("Updating firmware", flashName);
    display.processDisplayUpdateImmediate();
    systemRunBootloader(flashName); // BYE FIRMWARE_UPDATE, /Firmware/_fwinfo, the boot loader
    // returns only when /Firmware/_fwinfo could not be written: the link works again
    hostLinkGlue.thaw();
    overlays.hideNotice();
}

void FileTransfer::showProgress(uint32_t nowMs)
{
    uint32_t size = rx.size();
    uint8_t percent = size ? (uint8_t)(((uint64_t)rx.received() * 100u) / size) : 0;
    if (rx.phase() == FileReceiver::Phase::VERIFYING)
    {
        percent = 100;
    }
    if (progressShown && (percent == shownPercent || (uint32_t)(nowMs - lastProgressMs) < kProgressIntervalMs))
    {
        return;
    }
    lastProgressMs = nowMs;
    shownPercent = percent;
    if (rx.phase() == FileReceiver::Phase::VERIFYING)
    {
        snprintf(progressText, sizeof(progressText), "Checking firmware");
    }
    else
    {
        snprintf(progressText, sizeof(progressText), "Receiving firmware %u%%", (unsigned)percent);
    }
    overlays.showLocalProgress(progressText, percent);
    progressShown = true;
}

void FileTransfer::showCountdown(uint32_t nowMs)
{
    uint32_t left = kCountdownMs - (uint32_t)(nowMs - countdownStartMs);
    uint8_t seconds = (uint8_t)((left + 999) / 1000);
    if (seconds == shownSeconds)
    {
        return;
    }
    shownSeconds = seconds;
    snprintf(noticeText, sizeof(noticeText), "%s\nStarting in %u s\nPress any key to cancel", flashName,
             (unsigned)seconds);
    overlays.showNotice("Updating firmware", noticeText);
}

void FileTransfer::endCountdown()
{
    countdown = false;
    overlays.takeNoticeCancel();
    overlays.hideNotice();
}

} // namespace stc
