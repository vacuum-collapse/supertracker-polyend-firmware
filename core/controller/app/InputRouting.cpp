// The input callbacks the platform calls (platforms/mk66/source/hardware.cpp, EncoderImpl.cpp; the stock
// definitions are in core/source/mtActions.cpp, which the controller does not build). Everything goes to the
// controller Interface.

#include "ui/Interface.h"

#include <stdint.h>

using namespace stc;

void onPotChange(uint8_t n, int16_t value)
{
    controllerUi.potChange(n, value);
}

void onButtonPush(uint8_t n)
{
    controllerUi.buttonChange(n, buttonPress);
}

void onButtonRelease(uint8_t n)
{
    controllerUi.buttonChange(n, buttonRelease);
}

void onButtonHold(uint8_t n)
{
    controllerUi.buttonChange(n, buttonHold);
}

void onPadPush(uint8_t n)
{
    controllerUi.padChange(n, padPress);
}

void onPadRelease(uint8_t n)
{
    controllerUi.padChange(n, padRelease);
}

void onPadHold(uint8_t n)
{
    controllerUi.padChange(n, padHold);
}

void onPowerButtonChange(int value)
{
    controllerUi.powerButtonChange(value ? powerButtonPress : powerButtonRelease);
}

void onSDCardSlotChange(bool state)
{
    (void)state; // screens that list files poll FileSystem::isSdCardInserted()
}

// Tracker Mini battery callbacks (declared by the platform, not used on the Original Tracker)
void onBatteryCharging()
{
}

void onBatteryEmpty()
{
}

void onBatteryLow()
{
}
