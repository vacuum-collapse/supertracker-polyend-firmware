#ifndef CONTROLLER_APP_HOSTLINKGLUE_H_
#define CONTROLLER_APP_HOSTLINKGLUE_H_

#include <stdint.h>

#include "ui/ScreenIds.h"

class Platform;
class HostSerial;

namespace stc
{

class Interface;

// The one place where the link layer (core/controller/link, core/controller/model) is driven from the main loop.
// It owns the StcLink, StcModel and StcModelBridge (statics in internal RAM, app/Host.h has the accessors).
//
// Main loop (app/ControllerApp.cpp, TrackerImpl::update):
//   hostLinkGlue.poll();                       // serial -> link -> model, model.tick, caps (SD)
//   controllerUi.setSessionActive(hostLinkGlue.sessionActive());
//   hostLinkGlue.applyRequests(controllerUi);  // SCREEN_SET from the host
//   controllerUi.update();                     // the screen reads the model, queues edits
//   ...
//   hostLinkGlue.flush();                      // link TX ring -> USB, partial packet pushed out
//
// Session: sessionActive() = the link has a session AND the model is synced (FX_TABLE ... TRANSPORT all
// arrived). Until then the Interface stays on Standby. SCREEN is sent only from screenEntered(), which the
// Interface calls when it shows a protocol screen (everything except Standby and Device).
class HostLinkGlue
{
  public:
    // BYE reasons (protocol.json enum ByeReason; checked against the generated enum in HostLinkGlue.cpp)
    enum ByeReason : uint8_t
    {
        kByeQuit = 0,
        kByeDisabled = 1,
        kByePowerOff = 2,
        kByeFirmwareUpdate = 3,
    };

    void begin(Platform* platform);
    void poll();                       // every main-loop pass, first; never blocks
    void flush();                      // every main-loop pass, last: pushes what the screens queued
    void applyRequests(Interface& ui); // after setSessionActive(): the host's SCREEN_SET

    bool sessionActive() const; // a host session is running and the initial state arrived
    bool linkActive() const;    // HELLO .. BYE / timeout (may still be syncing)
    bool portOpen() const;      // the host holds the CDC port open (DTR)
    bool usbConfigured() const; // the device is enumerated by a host
    bool versionMismatch() const;
    // the Standby status line: link state, host name or the version mismatch text (never nullptr; the
    // buffer is rewritten by every call)
    const char* statusText() const;
    // the Interface shows `screen` (flags = protocol SCREEN.flags: bit 0 again, bit 1 Shift)
    void screenEntered(ScreenId screen, uint8_t flags);
    // called before the device powers off or hands over to the boot loader: sends BYE with the reason and
    // polls until it is out (at most kByeDrainMs)
    void notifyBye(ByeReason reason);
    // the firmware update starts (FILE_STATUS FLASHING sent): from now on nothing is read from the host (no new
    // HELLO is answered by the old firmware), only what is queued goes out (BYE); thaw() if it did not start
    void freeze() { frozen = true; }
    void thaw() { frozen = false; }
    bool isFrozen() const { return frozen; }

    static constexpr uint32_t kByeDrainMs = 200; // upper bound of notifyBye()
    static constexpr uint32_t kByeUsbMs = 20;    // after the frame left the link: USB IN polls

  private:
    Platform* platform = nullptr;
    HostSerial* serial = nullptr;
    bool frozen = false;               // freeze(): TX only
    bool patternViewRequested = false; // VIEW_PATTERN sent in this session
    bool restarted = false;            // a session (re)started in this pass: report none for one pass
    uint32_t lastSessions = 0;
    mutable char status[72];
};

extern HostLinkGlue hostLinkGlue;

} // namespace stc

#endif /* CONTROLLER_APP_HOSTLINKGLUE_H_ */
