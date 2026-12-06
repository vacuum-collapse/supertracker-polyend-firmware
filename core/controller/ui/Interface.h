#ifndef CONTROLLER_UI_INTERFACE_H_
#define CONTROLLER_UI_INTERFACE_H_

#include "InputProcessor.h"
#include "InterfaceDefs.h"
#include "ModuleBase.h"
#include "ScreenIds.h"
#include "TitleBar.h"
#include "overlays/SongTimer.h"

#include "commonControls.h"
#include "elapsedMillis.h"

#include <stdint.h>

class Platform;

namespace stc
{

// The controller UI: module registry, switching by module key, operating modes and the global keys.
//
// Operating modes:
//   boot     global controls are created, settings applied; then standby
//   standby  no host session: the Standby screen (or Device, or a screen the user opened offline)
//   running  a host session is active (HostLinkGlue::sessionActive()); starts on the Pattern screen
//   powerOff the stock shutdown progress (power button held 1.5 s); released early = back to the screen
//
// Global keys (handled here, before the module's handlers):
//   - Shift is tracked (isShiftPressed()) and passed to the InputProcessor for the jog acceleration.
//   - A module key whose screen is not on show switches to it (Shift + Config = Device). The key that switched
//     is not delivered to the new module (its hold / release are dropped).
//   - The key of the screen on show goes to the module's handler if it registered one (e.g. Pattern as a
//     modifier, Song for the tempo), otherwise the module gets reselect(options | kAgain [| kShift]).
//   - Holding Insert, Up, Delete, Left, Down or Right repeats "press" (stock auto-repeat).
//   - Power: Shift + power = screenshot to the SD card (stock); a module may take the power button with
//     ip->setPowerButtonObj(); otherwise press = start the shutdown sequence, release = cancel it.
//
// Overlays (ui/overlays/Overlays.h) sit above every screen: the Interface creates their controls at boot (before
// the title bar, so they are drawn on top), runs overlays.update() after the module's update() and, while a modal
// overlay (dialog, keyboard) is shown, gives it every key, pad and jog event instead of the module (module keys
// do not switch screens then; the power button keeps working). When a modal overlay opens, the keys and pads the
// module saw pressed get a release; keys pressed during the overlay are swallowed until they are released; after
// it closes the module gets overlayClosed() (and a Shift press if Shift is still held).
// The title bar centre is the stock song timer (overlays/SongTimer.h), rewritten whenever its text changes.
class Interface
{
  public:
    enum class Mode : uint8_t
    {
        boot,
        standby,
        running,
        powerOff,
    };

    void begin(Platform* platform);
    void update(); // every main-loop pass

    void registerModule(ScreenId screen, ModuleBase* module);
    bool openScreen(ScreenId screen, uint32_t flags = 0);
    void closeDevice(); // Device "Back": the previous screen during a session, Standby otherwise

    ScreenId getScreen() const { return screen; }
    ScreenId getPreviousScreen() const { return previousScreen; }
    ModuleBase* getModule() const { return module; }
    Mode getMode() const { return mode; }
    Platform* getPlatform() const { return platform; }
    TitleBar& getTitleBar() { return titleBar; }
    InputProcessor& getInputProcessor() { return ip; }

    // host session state, set by the application from HostLinkGlue every loop
    void setSessionActive(bool active);
    bool isSessionActive() const { return sessionActive; }

    bool isShiftPressed() const { return isButtonPressed(interfaceButtonShift); }
    bool isButtonPressed(uint8_t button) const;

    // the screen a module key opens (ScreenId::count = not a module key); Shift + Config gives Device
    static ScreenId screenForKey(uint8_t button, bool shift);

    // inputs, from the platform callbacks (app/InputRouting.cpp)
    void buttonChange(uint8_t button, uint8_t state);
    void potChange(uint8_t pot, int16_t value);
    void padChange(uint8_t pad, uint8_t state);
    void powerButtonChange(uint8_t state);

    // true: module keys open their screens also without a session (each shows its empty frame / last page);
    // the Standby screen returns when a session ends. false (the default): only Shift + Config (Device) works
    // in standby.
    bool moduleKeysWithoutSession = false;

    // Called whenever a screen is shown during a session, or its own module key is pressed again: the one
    // place SCREEN is reported to the host (app/HostLinkGlue::screenEntered). flags = protocol SCREEN.flags.
    using ScreenListener = void (*)(ScreenId screen, uint8_t flags);
    void setScreenListener(ScreenListener listener) { screenListener = listener; }
    // For a module that registered a handler for its own module key (so it gets no reselect()): call this on the
    // key's press to report "pressed again" to the host (SCREEN flags bit 0, + bit 1 with Shift).
    void reportScreenAgain(bool shift) { reportScreen((uint8_t)(1 | (shift ? 2 : 0))); }

  private:
    void bootTasks();
    void activate(ScreenId newScreen, uint32_t options);
    void deactivate();
    void startPowerOff();
    void cancelPowerOff();
    void processPowerOff();
    void reportScreen(uint8_t flags);
    void onModalOpened();
    void onModalClosed();

    Platform* platform = nullptr;
    InputProcessor ip;
    TitleBar titleBar;

    ModuleBase* modules[kScreenIdCount] = { nullptr };
    ModuleBase* module = nullptr;
    ScreenId screen = ScreenId::count;
    ScreenId previousScreen = ScreenId::standby;
    uint32_t options = 0;

    Mode mode = Mode::boot;
    Mode modeBeforePowerOff = Mode::standby;
    ScreenId screenBeforePowerOff = ScreenId::standby;
    uint32_t optionsBeforePowerOff = 0;

    bool sessionActive = false;
    ScreenListener screenListener = nullptr;
    uint64_t pressedButtons = 0;
    uint64_t pressedPads = 0;
    uint64_t swallowButtons = 0; // pressed while a modal overlay was shown: hold / release dropped
    uint64_t swallowPads = 0;
    SongTimer songTimer;
    uint8_t switchKey = 0xFF; // module key that just switched screens: its hold / release are dropped

    hControl shutdownBar = -1;
    elapsedMillis shutdownTimer;
    elapsedMillis shutdownRefreshTimer;
    char shutdownText[20];
};

extern Interface controllerUi;

} // namespace stc

#endif /* CONTROLLER_UI_INTERFACE_H_ */
