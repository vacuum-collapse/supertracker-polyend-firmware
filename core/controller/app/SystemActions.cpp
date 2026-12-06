#include "SystemActions.h"

#include "DeviceSettings.h"
#include "HostLinkGlue.h"
#include "TrackerImpl.h"

#include "Platform.h"
#include "display.h"

#include <string.h>

namespace stc
{

void systemPowerOff()
{
    deviceSettings.saveIfDirty();
    hostLinkGlue.notifyBye(HostLinkGlue::kByePowerOff);

    TrackerImpl::getInstance()->getPlatform()->setPowerMode(false);
}

bool systemRunBootloader(const char* fileName)
{
    // the boot loader reads /Firmware/_fwinfo into char[32]: names longer than 31 characters break it
    static char name[32];
    if (fileName == nullptr || strlen(fileName) > sizeof(name) - 1)
    {
        return false;
    }
    strcpy(name, fileName);

    deviceSettings.saveIfDirty();
    hostLinkGlue.notifyBye(HostLinkGlue::kByeFirmwareUpdate);

    Platform* platform = TrackerImpl::getInstance()->getPlatform();
    display.processDisplayUpdateImmediate();
    platform->runBootloader(name); // returns only when /Firmware/_fwinfo could not be written
    return false;
}

} // namespace stc
