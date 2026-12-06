#ifdef CONTROLLER_FW

#include "ControllerStoreImpl.h"
#include "EEPROM.h"

bool ControllerStoreImpl::readData(int address, void* data, int size)
{
    if (address < 0 || size < 0 || address + size > kSize)
    {
        return false;
    }

    EEPROM.readData(kEepromBase + address, data, size);
    return true;
}

void ControllerStoreImpl::writeData(int address, void* data, int size)
{
    if (address < 0 || size <= 0 || address + size > kSize)
    {
        return;
    }

    EEPROM.writeData(kEepromBase + address, data, size);
}

#endif // CONTROLLER_FW
