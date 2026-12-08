#include "HostLinkGlue.h"

#include "Host.h"
#include "Version.h"

#include "model/StcDevice.h"
#include "model/StcModel.h"
#include "ui/Interface.h"
#include "ui/InterfaceDefs.h"

#include "Platform.h"

#include <stdio.h>

namespace stc
{

HostLinkGlue hostLinkGlue;

// The link objects: plain data, zero-initialised in .bss, no static constructor (the bridge's constructor is
// constexpr). About 95 KB of the 256 KB internal RAM.
// On the MK66 they go in section .stc_upper, which the controller linker script (mk66fx1m0_controller.ld) places
// in SRAM_U (from 0x20000000), so they do not straddle the SRAM_L/SRAM_U boundary (an access across it faults).
// Zero-initialised objects only: the section is not loaded, the start-up code zeroes it with .bss.
// On the i.MX RT (Tracker+, Tracker Mini) the internal data RAM is one block: they are ordinary .bss there.
#if defined(__arm__) && !defined(PLATFORM_IMX)
#define STC_UPPER_SRAM __attribute__((section(".stc_upper")))
#else
#define STC_UPPER_SRAM
#endif
STC_UPPER_SRAM static StcLink link;
STC_UPPER_SRAM static StcModel model;
static StcModelBridge bridge(&model);
static Timer* timer = nullptr;

StcModel& hostModel()
{
    return model;
}

StcLink& hostLink()
{
    return link;
}

uint32_t hostNowMs()
{
    return timer != nullptr ? timer->millis() : 0;
}

//=======================================================================
// FW-A's hand-typed ids must equal the generated protocol enums
#define STC_SAME_SCREEN(a, b) static_assert((uint8_t)ScreenId::a == (uint8_t)Screen::b, "ScreenId::" #a)
STC_SAME_SCREEN(standby, STANDBY);
STC_SAME_SCREEN(pattern, PATTERN);
STC_SAME_SCREEN(song, SONG);
STC_SAME_SCREEN(instrument, INSTRUMENT);
STC_SAME_SCREEN(samplePlayback, SAMPLE_PLAYBACK);
STC_SAME_SCREEN(sampleEditor, SAMPLE_EDITOR);
STC_SAME_SCREEN(sampleLoader, SAMPLE_LOADER);
STC_SAME_SCREEN(sampleRecorder, SAMPLE_RECORDER);
STC_SAME_SCREEN(file, FILE);
STC_SAME_SCREEN(master, MASTER);
STC_SAME_SCREEN(config, CONFIG);
STC_SAME_SCREEN(plugin, PLUGIN);
STC_SAME_SCREEN(device, DEVICE);
static_assert(kScreenIdCount == kScreenCount, "screen count");
#undef STC_SAME_SCREEN

#define STC_SAME_KEY(a, b) static_assert((uint8_t)a == (uint8_t)Key::b, #a)
STC_SAME_KEY(interfaceButton0, SCREEN0);
STC_SAME_KEY(interfaceButton1, SCREEN1);
STC_SAME_KEY(interfaceButton2, SCREEN2);
STC_SAME_KEY(interfaceButton3, SCREEN3);
STC_SAME_KEY(interfaceButton4, SCREEN4);
STC_SAME_KEY(interfaceButton5, SCREEN5);
STC_SAME_KEY(interfaceButton6, SCREEN6);
STC_SAME_KEY(interfaceButton7, SCREEN7);
STC_SAME_KEY(interfaceButtonParams, PARAMS);
STC_SAME_KEY(interfaceButtonPerformance, PERFORM);
STC_SAME_KEY(interfaceButtonFile, FILE);
STC_SAME_KEY(interfaceButtonConfig, CONFIG);
STC_SAME_KEY(interfaceButtonMaster, MASTER);
STC_SAME_KEY(interfaceButtonSampleLoad, SAMPLE_LOAD);
STC_SAME_KEY(interfaceButtonSamplePlay, SAMPLE_PLAY);
STC_SAME_KEY(interfaceButtonSampleEdit, SAMPLE_EDIT);
STC_SAME_KEY(interfaceButtonSampleRec, SAMPLE_REC);
STC_SAME_KEY(interfaceButtonSong, SONG);
STC_SAME_KEY(interfaceButtonNote, NOTE);
STC_SAME_KEY(interfaceButtonInstr, INSTR);
STC_SAME_KEY(interfaceButtonColumnFx1, FX1);
STC_SAME_KEY(interfaceButtonColumnFx2, FX2);
STC_SAME_KEY(interfaceButtonPattern, PATTERN);
STC_SAME_KEY(interfaceButtonPlay, PLAY);
STC_SAME_KEY(interfaceButtonCopy, COPY);
STC_SAME_KEY(interfaceButtonInsert, INSERT);
STC_SAME_KEY(interfaceButtonUp, UP);
STC_SAME_KEY(interfaceButtonDelete, DELETE);
STC_SAME_KEY(interfaceButtonRec, REC);
STC_SAME_KEY(interfaceButtonShift, SHIFT);
STC_SAME_KEY(interfaceButtonLeft, LEFT);
STC_SAME_KEY(interfaceButtonDown, DOWN);
STC_SAME_KEY(interfaceButtonRight, RIGHT);
static_assert((uint8_t)buttonRelease == (uint8_t)KeyState::RELEASE && (uint8_t)buttonPress == (uint8_t)KeyState::PRESS &&
                  (uint8_t)buttonHold == (uint8_t)KeyState::HOLD,
              "button states");
#undef STC_SAME_KEY

static_assert(HostLinkGlue::kByeQuit == (uint8_t)ByeReason::QUIT && HostLinkGlue::kByeDisabled == (uint8_t)ByeReason::DISABLED &&
                  HostLinkGlue::kByePowerOff == (uint8_t)ByeReason::POWER_OFF &&
                  HostLinkGlue::kByeFirmwareUpdate == (uint8_t)ByeReason::FIRMWARE_UPDATE,
              "BYE reasons");

//=======================================================================
// transport on the USB CDC port
static int usbRead(void* ctx, uint8_t* buf, int max)
{
    return static_cast<HostSerial*>(ctx)->read(buf, max);
}

static int usbWrite(void* ctx, const uint8_t* buf, int len)
{
    return static_cast<HostSerial*>(ctx)->write(buf, len);
}

static int usbWriteAvailable(void* ctx)
{
    return static_cast<HostSerial*>(ctx)->writeAvailable();
}

// The Tracker Mini has no pads; its value keys stand in for the jog wheel (model/StcMiniKeys.h).
// PROJECT_IMPORT and CARD_FILES (protocol 1.7): the device reads stock projects, and lists and reads any file,
// from its card (app/ProjectImport.cpp); the Original Tracker only.
static constexpr uint32_t kBaseCaps = (kDeviceHasPads ? (Caps::PADS | Caps::LEDS) : 0) | Caps::JOG | Caps::DISPLAY_ |
                                      (kDeviceHasProjectImport ? (Caps::PROJECT_IMPORT | Caps::CARD_FILES) : 0);

static uint32_t currentCaps(Platform* platform)
{
    uint32_t caps = kBaseCaps;
    if (platform != nullptr && platform->getFileSystem()->isSdCardInserted())
    {
        caps |= Caps::SD;
    }
    return caps;
}

//=======================================================================
void HostLinkGlue::begin(Platform* platform)
{
    this->platform = platform;
    serial = platform->getHostSerial();
    timer = platform->getTimer();
    patternViewRequested = false;

    StcTransport t{ usbRead, usbWrite, usbWriteAvailable, serial };
    DeviceInfo info{ currentCaps(platform), serial->serialNumber(), CONTROLLER_LINK_VERSION_STRING,
                     platform->getSystemInfo()->buildId };
    link.begin(t, info);
    model.init(&link);
    link.setHandler(&bridge);
}

void HostLinkGlue::poll()
{
    if (serial == nullptr)
    {
        return;
    }
    if (frozen)
    {
        link.flush(); // the update is starting: send what is queued, read nothing
        serial->flush();
        return;
    }
    uint32_t now = timer->millis();
    link.setCaps(currentCaps(platform)); // reported in the next HELLO_ACK
    restarted = false;
    link.poll(now);
    model.tick(now);

    // A new HELLO during a session (resync) may bring the whole burst in the same poll: the model is synced
    // again before the Interface has seen the session drop. Report one pass without a session, so the screens
    // restart (Standby, then Pattern with SCREEN + VIEW_PATTERN), as PROTOCOL.md section 3 wants.
    if (link.counters().sessions != lastSessions)
    {
        lastSessions = link.counters().sessions;
        restarted = true;
        patternViewRequested = false;
    }

    // this glue is the consumer of SESSION (the Interface reads sessionActive() every pass)
    model.takeDirty(Dirty::SESSION);
    if (!link.sessionActive())
    {
        patternViewRequested = false;
    }
}

void HostLinkGlue::flush()
{
    if (serial == nullptr)
    {
        return;
    }
    link.flush();
    serial->flush();
}

void HostLinkGlue::applyRequests(Interface& ui)
{
    model.takeDirty(Dirty::SCREEN_SET); // this glue is the consumer; the request itself is screenSet.pending
    if (!model.screenSet.pending || !sessionActive() || !ui.isSessionActive() ||
        ui.getMode() != Interface::Mode::running)
    {
        return; // a SCREEN_SET of the initial burst waits until the session screens are up
    }
    model.screenSet.pending = false;

    ScreenId target = (ScreenId)model.screenSet.screen;
    if (target == ScreenId::standby || target == ScreenId::device || (uint8_t)target >= kScreenIdCount)
    {
        return; // the local screens are the user's
    }
    if (ui.getScreen() == ScreenId::device)
    {
        return; // the user is on the Device screen: stay
    }
    if (ui.getScreen() == target)
    {
        screenEntered(target, 0); // already there: answer with SCREEN so the host sends its page
        return;
    }
    ui.openScreen(target, 0);
}

//=======================================================================
bool HostLinkGlue::sessionActive() const
{
    return !restarted && link.sessionActive() && model.synced();
}

bool HostLinkGlue::linkActive() const
{
    return link.sessionActive();
}

bool HostLinkGlue::portOpen() const
{
    return serial != nullptr && serial->connected();
}

bool HostLinkGlue::usbConfigured() const
{
    return serial != nullptr && serial->configured();
}

bool HostLinkGlue::versionMismatch() const
{
    return link.versionMismatch();
}

const char* HostLinkGlue::statusText() const
{
    if (link.versionMismatch())
    {
        snprintf(status, sizeof(status), "Protocol version mismatch: host %u.%u, device %u.%u",
                 (unsigned)link.hostProtoMajor(), (unsigned)link.hostProtoMinor(), (unsigned)kProtoMajor,
                 (unsigned)kProtoMinor);
    }
    else if (link.sessionActive())
    {
        snprintf(status, sizeof(status), "Connected to %s %s", link.hostName(), link.hostVersion());
    }
    else if (!usbConfigured())
    {
        snprintf(status, sizeof(status), "Waiting for SuperTracker... (USB not connected)");
    }
    else if (!portOpen())
    {
        snprintf(status, sizeof(status), "Waiting for SuperTracker... (port closed)");
    }
    else
    {
        snprintf(status, sizeof(status), "Waiting for SuperTracker...");
    }
    return status;
}

void HostLinkGlue::screenEntered(ScreenId screen, uint8_t flags)
{
    if (screen == ScreenId::standby || screen == ScreenId::device || (uint8_t)screen >= kScreenIdCount)
    {
        return;
    }
    if (!link.sessionActive())
    {
        return;
    }
    model.enterScreen((Screen)screen, flags);
    if (!patternViewRequested)
    {
        // PROTOCOL.md section 3: SCREEN, then VIEW_PATTERN (follow the active pattern, the first 16 tracks)
        model.viewPattern(0xFFFF, 0, kWindowTracks);
        patternViewRequested = true;
    }
}

void HostLinkGlue::notifyBye(ByeReason reason)
{
    if (serial == nullptr || !link.sessionActive())
    {
        return;
    }
    link.bye((stc::ByeReason)reason);

    // keep the link and the USB going until the BYE frame has left the ring and the USB packet is sent
    uint32_t start = timer->millis();
    while (timer->millis() - start < kByeDrainMs)
    {
        if (frozen)
        {
            link.flush(); // firmware update over the link: nothing is read any more
        }
        else
        {
            link.poll(timer->millis());
        }
        serial->flush();
        if (link.txUsed() == 0)
        {
            break;
        }
    }
    // the frame is in the USB packet queue now: give the host a few polls to take it
    uint32_t sent = timer->millis();
    while (timer->millis() - sent < kByeUsbMs && timer->millis() - start < kByeDrainMs)
    {
        serial->flush();
    }
}

} // namespace stc
