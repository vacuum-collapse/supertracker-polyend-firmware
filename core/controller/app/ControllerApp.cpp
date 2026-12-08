// The controller application: the TrackerImpl the platform's TrackerMain.cpp drives (init once, update every
// main-loop pass). It replaces core/source/Tracker.cpp in the controller build: no audio engine, sequencer,
// file manager or stock modules.

#include "TrackerImpl.h"

#include "DeviceSettings.h"
#include "FileTransfer.h"
#include "ProjectImport.h"
#include "HostLinkGlue.h"
#include "Version.h"

#include "modules/page/PageModule.h"
#include "modules/pattern/PatternModule.h"
#include "modules/song/SongModule.h"
#include "modules/standby/DeviceModule.h"
#include "modules/standby/StandbyModule.h"
#include "ui/Interface.h"

#include "ConfigManager.h"
#include "Platform.h"
#include "display.h"
#include "elapsedMillis.h"
#include "mtPadsBacklight.h"

using namespace stc;

static TrackerImpl instance;

extern void onPowerButtonChange(int value);
extern void onSDCardSlotChange(bool state);

// at most this many USB-MIDI / DIN MIDI messages are read (and dropped) per main-loop pass
static constexpr int kMidiDrainPerLoop = 32;

// As the stock startDisplay (core/source/Tracker.cpp), device by device.
static void startDisplay(Platform* platform)
{
    [[maybe_unused]] bool powerButtonState = platform->getPowerButtonState();

    display.begin(platform->getDisplayDriver(), platform->getTimer()); // fonts, bitmaps, Polyend logo
#ifdef PLATFORM_IMX
    // stock: a delay that hides the white screen before the driver has set the panel up
    platform->getTimer()->delay(200);
#endif

#ifdef TRACKER_MINI
#if !defined(DEBUG) && !defined(FORCED_AUTOSTART)
    // Tracker Mini, stock behaviour: USB power alone starts the processor. Unless the power button is held (or the
    // boot loader asked for a start after flashing, /Firmware/_turnon), or when the battery is empty, show the
    // battery screen for two seconds and switch off again.
    if (platform->readForceStartUp() == false && (!powerButtonState || platform->getBattery()->isEmpty()))
    {
        Battery* battery = platform->getBattery();
        display.showBatteryScreen(
          battery->isEmpty(), battery->getCharging(), battery->getLevel(), battery->getVoltage());
        platform->getTimer()->delay(100);
        display.turnOn();
        display.showBatteryScreen(
          battery->isEmpty(), battery->getCharging(), battery->getLevel(), battery->getVoltage());
        platform->getTimer()->delay(2000);
        platform->setPowerMode(false);
    }
#endif
#endif

    display.turnOn();
}

static void registerModules()
{
    controllerUi.registerModule(ScreenId::standby, &standbyModule);
    controllerUi.registerModule(ScreenId::device, &deviceModule);
    controllerUi.registerModule(ScreenId::pattern, &patternModule);
    controllerUi.registerModule(ScreenId::song, &songModule);

    // one Page module serves every host-described screen
    controllerUi.registerModule(ScreenId::instrument, &pageModule);
    controllerUi.registerModule(ScreenId::samplePlayback, &pageModule);
    controllerUi.registerModule(ScreenId::sampleEditor, &pageModule);
    controllerUi.registerModule(ScreenId::sampleLoader, &pageModule);
    controllerUi.registerModule(ScreenId::sampleRecorder, &pageModule);
    controllerUi.registerModule(ScreenId::file, &pageModule);
    controllerUi.registerModule(ScreenId::master, &pageModule);
    controllerUi.registerModule(ScreenId::config, &pageModule);
    controllerUi.registerModule(ScreenId::plugin, &pageModule);
}

// USB-MIDI and DIN MIDI input is not used by the controller. The stock firmware reads it in the audio
// interrupt, which this build does not have; reading it here keeps the USB-MIDI OUT endpoint from stalling
// (and the shared USB buffer pool from filling).
static void drainMidi(Platform* platform)
{
    UsbMidi* usbMidi = platform->getUsbMidi();
    for (int i = 0; i < kMidiDrainPerLoop && usbMidi->isReadAvailable(); i++)
    {
        usbMidi->read();
    }

    UartMidi* uartMidi = platform->getUartMidi();
    for (int i = 0; i < kMidiDrainPerLoop && uartMidi->isReadAvailable(); i++)
    {
        uartMidi->read();
    }
}

// the Interface's screen changes during a session: SCREEN to the host, from this one place
static void onScreenShown(ScreenId screen, uint8_t flags)
{
    hostLinkGlue.screenEntered(screen, flags);
}

//=======================================================================
Tracker* Tracker::getInstance()
{
    return &instance;
}

TrackerImpl* TrackerImpl::getInstance()
{
    return &instance;
}

const char* Tracker::getVersion()
{
    return CONTROLLER_VERSION_STRING;
}

Platform* TrackerImpl::getPlatform()
{
    return platform;
}

void (*TrackerImpl::getStartDisplayFunc())(Platform*)
{
    return startDisplay;
}

void TrackerImpl::updateAudioBuffers(void* left, void* right, int length)
{
    (void)left;
    (void)right;
    (void)length;
}

void TrackerImpl::updateInputAudioBuffers(void* dataI2s, void* dataUsb, int length)
{
    (void)dataI2s;
    (void)dataUsb;
    (void)length;
}

void TrackerImpl::init(Platform* platform)
{
    this->platform = platform;

    Timer* timer = platform->getTimer();
    elapsedMicros::init(timer);
    elapsedMillis::init(timer);
    elapsedMicrosAudio::init(timer);
    elapsedMillisAudio::init(timer);

    platform->setPowerButtonCallback(onPowerButtonChange);
    platform->getFileSystem()->setMountEventCallback(onSDCardSlotChange);

    padsBacklight.init(500, platform->getLeds());

    deviceSettings.init(platform->getControllerStore());
    deviceSettings.load();

    hostLinkGlue.begin(platform);
    fileTransfer.begin(platform); // after the model's init(): attaches the firmware receiver
    projectImport.begin(platform); // attaches the project reader (Original Tracker; nothing on the others)

    registerModules();
    controllerUi.begin(platform);
    controllerUi.setScreenListener(onScreenShown);
}

void TrackerImpl::update()
{
    hostLinkGlue.poll();
    drainMidi(platform);

    controllerUi.setSessionActive(hostLinkGlue.sessionActive());
    hostLinkGlue.applyRequests(controllerUi);
    controllerUi.update();
    fileTransfer.update(hostLinkGlue.linkActive(), hostLinkGlue.sessionActive(), platform->getTimer()->millis());
    projectImport.update();

    deviceSettings.update();
    padsBacklight.update();
    display.update();

    hostLinkGlue.flush();
}
