#include "Interface.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "app/SystemActions.h"
#include "common/PadNotes.h"
#include "overlays/Overlays.h"

#include "Platform.h"
#include "display.h"

#include <stdio.h>

namespace stc
{

Interface controllerUi;

static constexpr uint16_t kTurnOffTimeMs = 1500; // stock TURN_OFF_TIME (mtSleep.h)

//=======================================================================
void Interface::begin(Platform* platform)
{
    this->platform = platform;

    ModuleBase::setPlatform(platform);
    ModuleBase::setInputProcessor(&ip);
    ModuleBase::setInterface(this);
    ModuleBase::setTitleBar(&titleBar);

    ip.clearAll();
    ip.unblockAllInputs();

    mode = Mode::boot;
}

void Interface::registerModule(ScreenId id, ModuleBase* newModule)
{
    if ((uint8_t)id < kScreenIdCount)
    {
        modules[(uint8_t)id] = newModule;
    }
}

//=======================================================================
void Interface::update()
{
    switch (mode)
    {
        case Mode::boot: bootTasks(); break;
        case Mode::powerOff: processPowerOff(); break;
        default: break;
    }

    if (module != nullptr && mode != Mode::powerOff)
    {
        module->update();
    }

    if (mode == Mode::standby || mode == Mode::running)
    {
        uint8_t events = overlays.update(sessionActive, hostNowMs());
        if (events & OverlayManager::kModalOpened)
        {
            onModalOpened();
        }
        if (events & OverlayManager::kModalClosed)
        {
            onModalClosed();
        }
        songTimer.update(titleBar, sessionActive, hostNowMs());
        // the keyboard's opaque cover hides the whole module: leave its controls out of the frame (stock hides
        // the module behind its keyboard too), so keyboard + dialog fit in the 8 KB display list on every screen
        display.hideModulesControls(overlays.isKeyboardShown());
    }
}

// the module loses the keys and pads it saw pressed: they get a release now (the overlay takes them)
void Interface::onModalOpened()
{
    for (uint8_t b = 0; b < interfaceButtonsCount; b++)
    {
        if (isButtonPressed(b) && b != switchKey)
        {
            ip.processButtonsInput(b, buttonRelease);
        }
    }
    for (uint8_t p = 0; p < interfacePadsCount; p++)
    {
        if ((pressedPads >> p) & 1)
        {
            ip.processPadsInput(p, padRelease, 0);
        }
    }
    swallowButtons = 0;
    swallowPads = 0;
}

// keys and pads still held belong to the overlay: their hold / release are dropped; Shift is given back
void Interface::onModalClosed()
{
    swallowButtons = pressedButtons & ~(1ull << interfaceButtonShift);
    swallowPads = pressedPads;
    if (isShiftPressed())
    {
        ip.processButtonsInput(interfaceButtonShift, buttonPress);
    }
    PadNotes::invalidate();
    if (module != nullptr)
    {
        module->overlayClosed();
    }
}

void Interface::bootTasks()
{
    // controls that live for the whole run: created before the destroy point; the overlays first, so that they
    // are drawn above everything else
    overlays.setTitleBar(&titleBar);
    overlays.initControls();
    titleBar.initControls();
    display.setModulesControlDestroyPoint();

    deviceSettings.apply();

    mode = sessionActive ? Mode::running : Mode::standby;
    openScreen(sessionActive ? ScreenId::pattern : ScreenId::standby, ModuleOptions::kSession);
}

//=======================================================================
void Interface::setSessionActive(bool active)
{
    if (active == sessionActive)
    {
        return;
    }
    sessionActive = active;

    if (mode == Mode::boot)
    {
        return; // bootTasks() opens the right screen
    }

    if (mode == Mode::powerOff)
    {
        modeBeforePowerOff = active ? Mode::running : Mode::standby;
        screenBeforePowerOff = active ? ScreenId::pattern : ScreenId::standby;
        optionsBeforePowerOff = (uint32_t)screenBeforePowerOff | ModuleOptions::kSession;
        return;
    }

    mode = active ? Mode::running : Mode::standby;

    // overlays never outlive the session
    if (!active && (overlays.isModal() || overlays.isToastShown()))
    {
        bool modal = overlays.isModal();
        overlays.closeAll(true); // a device notice (firmware update countdown) is FileTransfer's to end
        if (modal && !overlays.isModal())
        {
            onModalClosed();
        }
    }

    // PROTOCOL.md section 3: a new session opens the Pattern screen; without a session Standby is shown.
    // The Device screen stays open over a session change.
    if (screen == ScreenId::device)
    {
        if (module != nullptr)
        {
            module->onSessionChanged(active);
        }
        return;
    }

    openScreen(active ? ScreenId::pattern : ScreenId::standby, ModuleOptions::kSession);
}

//=======================================================================
bool Interface::openScreen(ScreenId newScreen, uint32_t flags)
{
    if ((uint8_t)newScreen >= kScreenIdCount || modules[(uint8_t)newScreen] == nullptr)
    {
        return false;
    }
    if (mode == Mode::boot || mode == Mode::powerOff)
    {
        return false;
    }

    uint32_t newOptions = (uint32_t)newScreen | (flags & ~ModuleOptions::kScreenMask);

    if (module != nullptr)
    {
        if (screen != ScreenId::device)
        {
            previousScreen = screen;
        }
        deactivate();
    }

    activate(newScreen, newOptions);
    reportScreen(ModuleOptions::screenFlags(newOptions));
    return true;
}

void Interface::reportScreen(uint8_t flags)
{
    if (screenListener != nullptr && sessionActive && module != nullptr)
    {
        screenListener(screen, flags); // ignores Standby and Device
    }
}

void Interface::closeDevice()
{
    if (sessionActive && previousScreen != ScreenId::standby && previousScreen != ScreenId::device)
    {
        openScreen(previousScreen);
    }
    else if (sessionActive)
    {
        openScreen(ScreenId::pattern);
    }
    else
    {
        openScreen(ScreenId::standby);
    }
}

void Interface::activate(ScreenId newScreen, uint32_t newOptions)
{
    ip.clearAll();

    screen = newScreen;
    options = newOptions;
    module = modules[(uint8_t)newScreen];

    module->initDisplayControls();
    module->start(newOptions);
    songTimer.invalidate(); // start() may have written the title bar centre
}

void Interface::deactivate()
{
    ModuleBase* old = module;

    old->stop();

    ip.clearAll();

    display.resetControlQueue();
    old->destroyDisplayControls();
    display.destroyModulesControls();

    module = nullptr;
}

//=======================================================================
bool Interface::isButtonPressed(uint8_t button) const
{
    return button < 64 && ((pressedButtons >> button) & 1);
}

ScreenId Interface::screenForKey(uint8_t button, bool shift)
{
    switch (button)
    {
        case interfaceButtonPattern: return ScreenId::pattern;
        case interfaceButtonSong: return ScreenId::song;
        case interfaceButtonParams: return ScreenId::instrument;
        case interfaceButtonSamplePlay: return ScreenId::samplePlayback;
        case interfaceButtonSampleEdit: return ScreenId::sampleEditor;
        case interfaceButtonSampleLoad: return ScreenId::sampleLoader;
        case interfaceButtonSampleRec: return ScreenId::sampleRecorder;
        case interfaceButtonFile: return ScreenId::file;
        case interfaceButtonMaster: return ScreenId::master;
        case interfaceButtonConfig: return shift ? ScreenId::device : ScreenId::config;
        case interfaceButtonPerformance: return ScreenId::plugin; // Perform key = plug-in chain
        default: return ScreenId::count;
    }
}

void Interface::buttonChange(uint8_t button, uint8_t state)
{
    if (button >= interfaceButtonsCount)
    {
        return;
    }

    if (state == buttonPress)
    {
        pressedButtons |= (1ull << button);
    }
    else if (state == buttonRelease)
    {
        pressedButtons &= ~(1ull << button);
    }
    ip.setShiftState(isShiftPressed());

    if (mode == Mode::boot || mode == Mode::powerOff)
    {
        return;
    }

    // pressed while a modal overlay was shown: the rest of that press is the overlay's
    if ((swallowButtons >> button) & 1)
    {
        if (state == buttonRelease)
        {
            swallowButtons &= ~(1ull << button);
        }
        return;
    }

    if (overlays.isModal())
    {
        if (button == switchKey && state == buttonRelease)
        {
            switchKey = 0xFF;
        }
        bool repeat = state == buttonHold && ((button >= interfaceButtonInsert && button <= interfaceButtonDelete) ||
                                              (button >= interfaceButtonLeft && button <= interfaceButtonRight));
        overlays.buttonChange(button, repeat ? (uint8_t)buttonPress : state, isShiftPressed());
        return;
    }

    // the key that switched screens: its hold and release belong to the old screen
    if (button == switchKey)
    {
        if (state == buttonRelease)
        {
            switchKey = 0xFF;
        }
        return;
    }

    ScreenId target = screenForKey(button, isShiftPressed());
    if (target != ScreenId::count)
    {
        if (target != screen)
        {
            if (state != buttonPress)
            {
                return;
            }
            bool allowed = sessionActive || moduleKeysWithoutSession || target == ScreenId::device;
            if (!allowed)
            {
                return;
            }

            uint32_t flags = isShiftPressed() ? ModuleOptions::kShift : 0;
            if (openScreen(target, flags))
            {
                switchKey = button;
            }
            return;
        }

        // the key of the screen on show
        if (!ip.isButtonObjSet(button))
        {
            if (state == buttonPress && module != nullptr)
            {
                uint32_t again = options | ModuleOptions::kAgain;
                if (isShiftPressed())
                {
                    again |= ModuleOptions::kShift;
                }
                module->reselect(again);
                reportScreen(ModuleOptions::screenFlags(again));
            }
            return;
        }
    }

    // stock auto-repeat: holding Insert, Up, Delete, Left, Down, Right repeats "press"
    if (state == buttonHold && ((button >= interfaceButtonInsert && button <= interfaceButtonDelete) ||
                                (button >= interfaceButtonLeft && button <= interfaceButtonRight)))
    {
        ip.processButtonsInput(button, buttonPress);
    }
    else
    {
        ip.processButtonsInput(button, state);
    }
}

void Interface::potChange(uint8_t pot, int16_t value)
{
    if (mode == Mode::boot || mode == Mode::powerOff)
    {
        return;
    }
    if (overlays.isModal())
    {
        overlays.potChange(value);
        return;
    }
    ip.processPotsInput(pot, value);
}

void Interface::padChange(uint8_t pad, uint8_t state)
{
    if (pad < 64)
    {
        if (state == padPress)
        {
            pressedPads |= (1ull << pad);
        }
        else if (state == padRelease)
        {
            pressedPads &= ~(1ull << pad);
        }
    }

    if (mode == Mode::boot || mode == Mode::powerOff)
    {
        return;
    }

    if (pad < 64 && ((swallowPads >> pad) & 1))
    {
        if (state == padRelease)
        {
            swallowPads &= ~(1ull << pad);
        }
        return;
    }

    if (overlays.isModal())
    {
        overlays.padChange(pad, state);
        return;
    }
    ip.processPadsInput(pad, state, 0);
}

//=======================================================================
// power button: stock behaviour (core/interface/core/interface.cpp, interfaceMisc.cpp)
void Interface::powerButtonChange(uint8_t state)
{
    if (ip.isPowerButtonBlocked())
    {
        return;
    }

    if (mode == Mode::powerOff)
    {
        if (state == powerButtonRelease)
        {
            cancelPowerOff();
        }
        return;
    }

    if (mode == Mode::boot)
    {
        return;
    }

    if (state == powerButtonPress && isShiftPressed())
    {
        if (platform->getFileSystem()->isSdCardInserted())
        {
            display.scheduleScreenShot(1);
        }
        return;
    }

    if (ip.processPowerButton(state))
    {
        return;
    }

    if (state == powerButtonPress)
    {
        startPowerOff();
    }
}

void Interface::startPowerOff()
{
    modeBeforePowerOff = mode;
    screenBeforePowerOff = screen;
    optionsBeforePowerOff = options;

    if (module != nullptr)
    {
        deactivate();
    }
    titleBar.hide();
    overlays.suspend();
    display.hideModulesControls(false); // the shutdown bar is created after the destroy point

    mode = Mode::powerOff;
    shutdownTimer = 0;
    shutdownRefreshTimer = 30;

    strControlProperties prop;
    prop.x = 190;
    prop.y = 170;
    prop.style = controlStyleValue_0_100 | controlStyleBackground;
    prop.h = 100;
    prop.w = 420;
    shutdownBar = display.createControl<cHorizontalBar>(&prop);

    processPowerOff();
}

void Interface::processPowerOff()
{
    uint32_t elapsed = shutdownTimer;
    uint8_t progress = elapsed < kTurnOffTimeMs ? ((kTurnOffTimeMs - elapsed) * 100) / kTurnOffTimeMs : 0;

    if (shutdownRefreshTimer >= 30)
    {
        shutdownRefreshTimer = 0;
        snprintf(shutdownText, sizeof(shutdownText), "Shutting down");
        display.setControlValue(shutdownBar, progress);
        display.setControlText(shutdownBar, shutdownText);
        display.setControlShow(shutdownBar);
        display.refreshControl(shutdownBar);
    }

    if (elapsed >= kTurnOffTimeMs)
    {
        systemPowerOff(); // BYE POWER_OFF, then the stock power-off path; does not return on hardware
    }
}

void Interface::cancelPowerOff()
{
    display.resetControlQueue();
    display.destroyControl(shutdownBar); // the last control created: no other handle moves
    shutdownBar = -1;

    mode = modeBeforePowerOff;
    // the session may have changed meanwhile: setSessionActive() updated the saved screen
    if (sessionActive && mode != Mode::running)
    {
        mode = Mode::running;
    }
    module = nullptr;
    activate(screenBeforePowerOff, optionsBeforePowerOff);
    overlays.resume();
    songTimer.invalidate();
    reportScreen(0); // the host may have missed it (session started during the power-off sequence)
}

} // namespace stc
