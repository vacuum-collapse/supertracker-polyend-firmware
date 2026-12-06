#include "DeviceModule.h"

#include "app/DeviceSettings.h"
#include "app/SystemActions.h"
#include "app/Version.h"
#include "model/StcDevice.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "Platform.h"
#include "display.h"
#include "mtPadsBacklight.h"
#include "util_string.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>

namespace stc
{

DeviceModule deviceModule;

static constexpr uint8_t kSlotDisplay = 0;
static constexpr uint8_t kSlotPads = 1;
static constexpr uint8_t kSlotFirmware = 2;
static constexpr uint8_t kFirmwareSpan = 4;
static constexpr uint8_t kSlotBack = 6;
static constexpr uint8_t kSlotFlash = 7;
static constexpr uint8_t kFocusCount = 3;

static const char* const kFirmwareDir = "Firmware";

//==================================================================================================
// handlers
static void functSoftButton(uint8_t button)
{
    deviceModule.softButton(button);
}

static void functLeft()
{
    deviceModule.moveFocus(-1);
}

static void functRight()
{
    deviceModule.moveFocus(1);
}

static void functUp()
{
    deviceModule.changeValue(-1);
}

static void functDown()
{
    deviceModule.changeValue(1);
}

static void functEncoder(int16_t value)
{
    deviceModule.changeValue(value);
}

static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    (void)velo;
    if (state == padPress)
    {
        padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), pad);
    }
    else if (state == padRelease)
    {
        padsBacklight.setFrontLayer(0, 0, pad);
    }
}

//==================================================================================================
void DeviceModule::initDisplayControls()
{
    // created first = drawn on top: the confirmation popup
    strControlProperties popup;
    popup.x = 400;
    popup.colors = display.getTheme().configConfirmPopUpLabelColors;
    popup.y = 320;
    popup.h = 100;
    popup.w = 800 - 10;
    popup.style = (controlStyleBackground | controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    popup.text = "Do you want to flash new firmware?";
    popupLabel = display.createControl<cLabel>(&popup);

    frame.init(FocusFrame::kColumns);
    frame.setSpan(kSlotFirmware, kFirmwareSpan);

    strControlProperties msg;
    msg.x = (800 / 8) * kSlotFirmware + (800 / 8) * kFirmwareSpan / 2;
    msg.y = 200;
    msg.w = (800 / 8) * kFirmwareSpan - 6;
    msg.h = 30;
    msg.colors = display.getTheme().activeLabelsColors;
    msg.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;
    msg.text = message;
    firmwareMessage = display.createControl<cLabel>(&msg);

    strControlProperties aboutProp;
    aboutProp.style = controlStyleFont5;
    aboutProp.colors = display.getTheme().configItemEditorTextLabelColors;
    aboutProp.value = 3;
    aboutProp.x = (800 / 8) * 6 + 10;
    aboutProp.y = 40;
    aboutProp.w = 800 / 4 - 20;
    aboutProp.h = 370;
    aboutProp.text = about;
    aboutText = display.createControl<cTextBox>(&aboutProp);

    displayListData.linesCount = 5;
    displayListData.start = 0;
    displayListData.length = DeviceSettings::kLevelCount;
    displayListData.data = (char**)DeviceSettings::levelNames;
    padsListData = displayListData;

    firmwareListData.linesCount = 14;
    firmwareListData.start = 0;
    firmwareListData.length = 0;
    firmwareListData.data = firmwareNames;

    strControlProperties list;
    list.style = controlStyleBackground |
                 (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    list.y = 29;
    list.h = 394;

    list.x = (800 / 8) * kSlotDisplay + 1;
    list.w = 800 / 8 - 3;
    list.data = &displayListData;
    displayList = display.createControl<cList>(&list);

    list.x = (800 / 8) * kSlotPads + 1;
    list.data = &padsListData;
    padsList = display.createControl<cList>(&list);

    list.x = (800 / 8) * kSlotFirmware + 1;
    list.w = (800 / 8) * kFirmwareSpan - 3;
    list.data = &firmwareListData;
    firmwareList = display.createControl<cList>(&list);

    bar.init();
}

void DeviceModule::start(uint32_t options)
{
    (void)options;

    confirmShown = false;
    focus = kFocusDisplay;

    snprintf(about,
             sizeof(about),
             "SuperTracker Controller\nFirmware %s\nBuild %s\n\n%s\nBased on Tracker CE",
             CONTROLLER_VERSION_STRING,
             platform->getSystemInfo()->buildId,
             kDeviceName);

    titleBar->setTitle("Device");
    titleBar->setCentreText("");
    titleBar->setRightLabel("STC " CONTROLLER_VERSION_STRING);
    titleBar->show();

    for (uint8_t i = 0; i < 8; i++)
    {
        ip->setButtonObj(i, buttonPress, functSoftButton);
    }
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functDown);
    ip->setPotObj(interfacePot0, functEncoder, false);
    ip->setPadsGlobal(functPads);

    displayListData.start = deviceSettings.getDisplayBrightness();
    padsListData.start = deviceSettings.getPadsBrightness();
    display.setControlData(displayList, &displayListData);
    display.setControlData(padsList, &padsListData);
    refreshOptionList(kSlotDisplay);
    refreshOptionList(kSlotPads);

    display.setControlShow(aboutText);
    display.refreshControl(aboutText);
    display.setControlHide(popupLabel);
    display.refreshControl(popupLabel);

    cardInserted = platform->getFileSystem()->isSdCardInserted();
    scanFirmware();
    refreshFirmwareColumn();

    refreshLabels();
    bar.show();
    showFocus();
    frame.show();

    display.synchronizeRefresh();
}

void DeviceModule::stop()
{
    deviceSettings.saveIfDirty();
    padsBacklight.clearGlobalPads(1, 0, 0);
}

void DeviceModule::update()
{
    if (cardCheckTimer < 500)
    {
        return;
    }
    cardCheckTimer = 0;

    bool inserted = platform->getFileSystem()->isSdCardInserted();
    if (inserted != cardInserted || (rescanRequested && !confirmShown))
    {
        rescanRequested = false;
        cardInserted = inserted;
        if (confirmShown)
        {
            hideConfirm();
        }
        scanFirmware();
        refreshFirmwareColumn();
        refreshLabels();
        bar.refresh();
        display.synchronizeRefresh();
    }
}

void DeviceModule::onSessionChanged(bool active)
{
    (void)active;
}

//==================================================================================================
void DeviceModule::scanFirmware()
{
    firmwareCount = 0;
    firmwareSelected = 0;
    firmwareScanned = false;

    if (!cardInserted)
    {
        return;
    }

    FileSystem* fs = platform->getFileSystem();
    // stock filter (SD.cpp enListFileFilter_firmware): .ptf files whose name starts with the device's prefix
    // ("PolyendTrac" on the Original, "TrackerPlus", "TrackerMini": model/StcDevice.h kFirmwarePrefix)
    int count = fs->createFilesList(
      kFirmwareDir, 0, firmwareNames, kMaxFirmwareFiles, 6000, FileSystem::enListFileFilter_firmware);
    firmwareScanned = true;

    if (count <= 0)
    {
        return;
    }

    firmwareCount = (uint8_t)count;
    std::sort(firmwareNames,
              firmwareNames + firmwareCount,
              [](char* a, char* b) { return !compareStrings(a, b); }); // as the stock firmware list
}

void DeviceModule::refreshOptionList(uint8_t column)
{
    hControl list = column == kSlotDisplay ? displayList : padsList;
    uint8_t value =
      column == kSlotDisplay ? deviceSettings.getDisplayBrightness() : deviceSettings.getPadsBrightness();

    display.setControlValue(list, value);
    display.setControlShow(list);
    display.refreshControl(list);
}

void DeviceModule::refreshFirmwareColumn()
{
    if (firmwareCount > 0)
    {
        firmwareListData.start = firmwareSelected;
        firmwareListData.length = firmwareCount;
        display.setControlData(firmwareList, &firmwareListData);
        display.setControlValue(firmwareList, firmwareSelected);
        display.setControlShow(firmwareList);
        display.refreshControl(firmwareList);

        display.setControlHide(firmwareMessage);
        display.refreshControl(firmwareMessage);
        return;
    }

    // empty list background with a message over it
    firmwareListData.start = 0;
    firmwareListData.length = 0;
    display.setControlData(firmwareList, &firmwareListData);
    display.setControlValue(firmwareList, -1);
    display.setControlShow(firmwareList);
    display.refreshControl(firmwareList);

    if (!cardInserted)
    {
        snprintf(message, sizeof(message), "Insert SD card");
    }
    else
    {
        snprintf(message, sizeof(message), "No firmware files in /Firmware");
    }
    display.setControlText(firmwareMessage, message);
    display.setControlShow(firmwareMessage);
    display.refreshControl(firmwareMessage);
}

void DeviceModule::refreshLabels()
{
    if (confirmShown)
    {
        return;
    }

    bar.clear();
    bar.setSlot(kSlotDisplay, "Display", DeviceSettings::levelNames[deviceSettings.getDisplayBrightness()]);
    bar.setSlot(kSlotPads, "Pads", DeviceSettings::levelNames[deviceSettings.getPadsBrightness()]);
    bar.setSpan(kSlotFirmware, kFirmwareSpan);
    if (firmwareCount > 0)
    {
        bar.setSlot(kSlotFirmware, "Firmware update", firmwareNames[firmwareSelected]);
    }
    else
    {
        bar.setSlot(kSlotFirmware, "Firmware update", cardInserted ? "No files" : "No SD card");
    }
    bar.setSlot(kSlotBack, "Back");
    bar.setSlot(kSlotFlash, "Flash");
    bar.setState(kSlotFlash, firmwareCount > 0 ? SoftButtonBar::kActive : SoftButtonBar::kInactive);
}

void DeviceModule::showFocus()
{
    static const uint8_t focusSlot[kFocusCount] = { kSlotDisplay, kSlotPads, kSlotFirmware };
    frame.setFocus(focusSlot[focus]);
}

//==================================================================================================
void DeviceModule::softButton(uint8_t button)
{
    if (confirmShown)
    {
        if (button == kSlotBack)
        {
            confirm(false);
        }
        else if (button == kSlotFlash)
        {
            confirm(true);
        }
        return;
    }

    if (button == kSlotDisplay || button == kSlotPads)
    {
        uint8_t target = button == kSlotDisplay ? kFocusDisplay : kFocusPads;
        if (focus == target)
        {
            // pressed again while framed: next value, wrapping
            uint8_t level = button == kSlotDisplay ? deviceSettings.getDisplayBrightness()
                                                   : deviceSettings.getPadsBrightness();
            level = (level + 1) % DeviceSettings::kLevelCount;
            if (button == kSlotDisplay)
            {
                deviceSettings.setDisplayBrightness(level);
            }
            else
            {
                deviceSettings.setPadsBrightness(level);
            }
            refreshOptionList(button);
            refreshLabels();
            bar.refresh();
        }
        else
        {
            focus = target;
            showFocus();
        }
    }
    else if (button >= kSlotFirmware && button < kSlotFirmware + kFirmwareSpan)
    {
        focus = kFocusFirmware;
        showFocus();
    }
    else if (button == kSlotBack)
    {
        ui->closeDevice();
        return;
    }
    else if (button == kSlotFlash)
    {
        if (firmwareCount > 0)
        {
            showConfirm();
        }
    }

    display.synchronizeRefresh();
}

void DeviceModule::moveFocus(int8_t direction)
{
    if (confirmShown)
    {
        return;
    }

    int next = (int)focus + direction;
    if (next < 0 || next >= kFocusCount)
    {
        return;
    }
    focus = (uint8_t)next;
    showFocus();
    display.synchronizeRefresh();
}

void DeviceModule::changeValue(int16_t delta)
{
    if (confirmShown || delta == 0)
    {
        return;
    }

    if (focus == kFocusDisplay || focus == kFocusPads)
    {
        bool isDisplay = focus == kFocusDisplay;
        int level = isDisplay ? deviceSettings.getDisplayBrightness() : deviceSettings.getPadsBrightness();
        level += delta > 0 ? 1 : -1;
        if (level < 0 || level >= DeviceSettings::kLevelCount)
        {
            return;
        }
        if (isDisplay)
        {
            deviceSettings.setDisplayBrightness(level);
        }
        else
        {
            deviceSettings.setPadsBrightness(level);
        }
        refreshOptionList(isDisplay ? kSlotDisplay : kSlotPads);
    }
    else
    {
        if (firmwareCount == 0)
        {
            return;
        }
        int pos = (int)firmwareSelected + delta;
        if (pos < 0)
        {
            pos = 0;
        }
        if (pos >= firmwareCount)
        {
            pos = firmwareCount - 1;
        }
        if (pos == firmwareSelected)
        {
            return;
        }
        firmwareSelected = (uint8_t)pos;
        display.setControlValue(firmwareList, firmwareSelected);
        display.refreshControl(firmwareList);
    }

    refreshLabels();
    bar.refresh();
    display.synchronizeRefresh();
}

//==================================================================================================
void DeviceModule::showConfirm()
{
    confirmShown = true;

    for (uint8_t i = 0; i < 8; i++)
    {
        bar.setVisible(i, false);
    }
    bar.setSpan(kSlotFirmware, 1);
    bar.setVisible(kSlotBack, true);
    bar.setVisible(kSlotFlash, true);
    bar.setSlot(kSlotBack, "Cancel");
    bar.setSlot(kSlotFlash, "Yes");
    bar.setState(kSlotBack, SoftButtonBar::kHighlighted);
    bar.setState(kSlotFlash, SoftButtonBar::kHighlighted);
    bar.refresh();

    frame.hide();

    display.setControlShow(popupLabel);
    display.refreshControl(popupLabel);
    display.synchronizeRefresh();
}

void DeviceModule::hideConfirm()
{
    confirmShown = false;

    display.setControlHide(popupLabel);
    display.refreshControl(popupLabel);

    refreshLabels();
    bar.refresh();
    frame.show();
    display.synchronizeRefresh();
}

void DeviceModule::confirm(bool yes)
{
    if (!yes || firmwareCount == 0)
    {
        hideConfirm();
        return;
    }

    snprintf(message, sizeof(message), "Starting the update...");
    display.setControlText(popupLabel, message);
    display.refreshControl(popupLabel);

    // hands over to the boot loader; returns only if /Firmware/_fwinfo could not be written
    systemRunBootloader(firmwareNames[firmwareSelected]);

    display.setControlText(popupLabel, "Do you want to flash new firmware?");
    hideConfirm();
    snprintf(message, sizeof(message), "Could not write /Firmware/_fwinfo");
    display.setControlText(firmwareMessage, message);
    display.setControlShow(firmwareMessage);
    display.refreshControl(firmwareMessage);
}

} // namespace stc
