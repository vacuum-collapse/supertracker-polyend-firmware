// The input callbacks the platform calls (platforms/*/source/hardware.cpp, EncoderImpl.cpp; the stock
// definitions are in core/source/mtActions.cpp, which the controller does not build). Everything goes to the
// controller Interface.

#include "ui/Interface.h"

#ifdef TRACKER_MINI
#include "app/SystemActions.h"
#include "model/StcMiniKeys.h"
#endif

#include <stdint.h>

using namespace stc;

void onPotChange(uint8_t n, int16_t value)
{
    controllerUi.potChange(n, value);
}

#ifdef TRACKER_MINI
// Tracker Mini: its function, menu and value keys become the Original's module keys and jog wheel
// (model/StcMiniKeys.h has the table).
static MiniKeys miniKeys;

static void buttonEvent(uint8_t n, uint8_t state)
{
    MiniKeyEvent e = miniKeys.translate(n, state);
    if (e.kind == MiniKeyEvent::kButton)
    {
        controllerUi.buttonChange(e.button, e.state);
    }
    else if (e.kind == MiniKeyEvent::kJog)
    {
        controllerUi.potChange(interfacePot0, e.jog);
    }
}
#else
static void buttonEvent(uint8_t n, uint8_t state)
{
    controllerUi.buttonChange(n, state);
}
#endif

void onButtonPush(uint8_t n)
{
    buttonEvent(n, buttonPress);
}

void onButtonRelease(uint8_t n)
{
    buttonEvent(n, buttonRelease);
}

void onButtonHold(uint8_t n)
{
    buttonEvent(n, buttonHold);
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

// Tracker Mini battery callbacks (the platform calls them; the Original Tracker and the Tracker+ have no battery)
void onBatteryCharging()
{
}

void onBatteryEmpty()
{
#ifdef TRACKER_MINI
    // the stock firmware shows a popup and powers down (core/source/mtActions.cpp); the controller powers down
    systemPowerOff();
#endif
}

void onBatteryLow()
{
}
