#ifndef CONTROLLER_MODULES_STANDBY_DEVICEMODULE_H_
#define CONTROLLER_MODULES_STANDBY_DEVICEMODULE_H_

#include "ui/FocusFrame.h"
#include "ui/ModuleBase.h"
#include "ui/SoftButtonBar.h"

#include "commonControls.h"
#include "elapsedMillis.h"
#include "list.h"

namespace stc
{

// Local Device screen (from Standby, and Shift + Config): display brightness, pads brightness, firmware update
// from /Firmware/PolyendTrac*.ptf on the SD card through the stock boot loader hand-over, about.
//
// Columns / soft buttons: 1 Display, 2 Pads, 3-6 Firmware update (list), 7 Back, 8 Flash.
// Left / Right move the frame, jog and Up / Down change the framed value or list position, a soft button frames
// its column (pressed again on Display or Pads: next value). Flash asks "Do you want to flash new firmware?"
// (Cancel / Yes on buttons 7 / 8) as the stock Config > Firmware update does.
class DeviceModule : public ModuleBase
{
  public:
    static constexpr uint8_t kMaxFirmwareFiles = 48;

    enum Focus : uint8_t
    {
        kFocusDisplay = 0,
        kFocusPads = 1,
        kFocusFirmware = 2,
    };

    virtual void initDisplayControls() override;
    virtual void start(uint32_t options) override;
    virtual void stop() override;
    virtual void update() override;
    virtual void onSessionChanged(bool active) override;
    // a firmware file was stored on the card (firmware update over the link): the list is rescanned when the
    // screen is on show (now or when it opens)
    void firmwareFilesChanged() { rescanRequested = true; }

    // input (called by the handlers)
    void softButton(uint8_t button);
    void moveFocus(int8_t direction);
    void changeValue(int16_t delta);
    void confirm(bool yes);

    bool isConfirmShown() const { return confirmShown; }
    uint8_t getFirmwareCount() const { return firmwareCount; }

  private:
    void scanFirmware();
    void showFocus();
    void refreshOptionList(uint8_t column);
    void refreshFirmwareColumn();
    void refreshLabels();
    void showConfirm();
    void hideConfirm();

    SoftButtonBar bar;
    FocusFrame frame;

    hControl displayList = -1;
    hControl padsList = -1;
    hControl firmwareList = -1;
    hControl firmwareMessage = -1;
    hControl aboutText = -1;
    hControl popupLabel = -1;

    strList displayListData;
    strList padsListData;
    strList firmwareListData;

    char* firmwareNames[kMaxFirmwareFiles] = { nullptr };
    uint8_t firmwareCount = 0;
    uint8_t firmwareSelected = 0;
    bool cardInserted = false;
    bool rescanRequested = false;
    bool firmwareScanned = false;

    uint8_t focus = kFocusDisplay;
    bool confirmShown = false;

    char about[160];
    char message[48];
    elapsedMillis cardCheckTimer;
};

extern DeviceModule deviceModule;

} // namespace stc

#endif /* CONTROLLER_MODULES_STANDBY_DEVICEMODULE_H_ */
