#ifndef CONTROLLER_APP_SYSTEMACTIONS_H_
#define CONTROLLER_APP_SYSTEMACTIONS_H_

namespace stc
{

// Leaving the application. Both tell the host first (HostLinkGlue::notifyBye) and save changed settings.

// The stock power-off path: Platform::setPowerMode(false) (start state 0 in EEPROM byte 0, hardware off,
// sleep until the power button; waking up resets the MCU). Does not return on the hardware.
void systemPowerOff();

// The stock firmware update: Platform::runBootloader() writes /Firmware/_fwinfo with the bare file name and
// pulls the boot loader trigger. Returns false only when /Firmware/_fwinfo could not be written.
bool systemRunBootloader(const char* fileName);

} // namespace stc

#endif /* CONTROLLER_APP_SYSTEMACTIONS_H_ */
