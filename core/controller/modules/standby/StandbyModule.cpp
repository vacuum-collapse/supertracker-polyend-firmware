#include "StandbyModule.h"

#include "app/DeviceSettings.h"
#include "app/HostLinkGlue.h"
#include "app/Version.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "Platform.h"
#include "display.h"
#include "mtPadsBacklight.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

StandbyModule standbyModule;

static const char kName[] = "SuperTracker Controller";

static void functDevice()
{
    standbyModule.ui->openScreen(ScreenId::device);
}

static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    (void)velo;
    // pressed pads light up as on the stock screens
    if (state == padPress)
    {
        padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), pad);
    }
    else if (state == padRelease)
    {
        padsBacklight.setFrontLayer(0, 0, pad);
    }
}

const char* StandbyModule::usbStateText()
{
    if (!hostLinkGlue.usbConfigured())
    {
        return "USB: not connected";
    }
    if (!hostLinkGlue.portOpen())
    {
        return "USB: connected, port closed";
    }
    return "USB: port open";
}

void StandbyModule::initDisplayControls()
{
    strControlProperties prop;
    prop.x = 400;
    prop.w = 700;
    prop.h = 30;
    prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont4;
    prop.colors = display.getTheme().topBarLabelColors;

    prop.y = 160;
    prop.text = kName;
    nameLabel = display.createControl<cLabel>(&prop);

    prop.colors = display.getTheme().activeLabelsColors;

    prop.y = 210;
    prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;
    prop.text = statusText;
    statusLabel = display.createControl<cLabel>(&prop);

    prop.y = 290;
    prop.style = controlStyleCenterX | controlStyleCenterY | controlStyleFont1;
    prop.text = versionText;
    versionLabel = display.createControl<cLabel>(&prop);

    prop.y = 320;
    prop.text = "";
    usbLabel = display.createControl<cLabel>(&prop);

    bar.init();
}

void StandbyModule::start(uint32_t options)
{
    (void)options;

    snprintf(versionText,
             sizeof(versionText),
             "Firmware %s  build %s",
             CONTROLLER_VERSION_STRING,
             platform->getSystemInfo()->buildId);

    titleBar->setTitle(kName);
    titleBar->setCentreText("");
    titleBar->setRightLabel("STC " CONTROLLER_VERSION_STRING);
    titleBar->show();

    bar.clear();
    bar.setSlot(0, "Device");
    bar.show();

    ip->setButtonObj(interfaceButton0, buttonPress, functDevice);
    ip->setPadsGlobal(functPads);

    display.setControlShow(nameLabel);
    display.refreshControl(nameLabel);
    display.setControlShow(versionLabel);
    display.refreshControl(versionLabel);

    lastUsbText = nullptr;
    statusText[0] = 0;
    refreshTexts(true);

    display.synchronizeRefresh();
}

void StandbyModule::stop()
{
    padsBacklight.clearGlobalPads(1, 0, 0);
}

void StandbyModule::update()
{
    if (refreshTimer < 100)
    {
        return;
    }
    refreshTimer = 0;
    refreshTexts(false);
}

void StandbyModule::refreshTexts(bool force)
{
    const char* status = hostLinkGlue.statusText(); // link state, host name or version mismatch
    if (force || strncmp(status, statusText, sizeof(statusText) - 1) != 0)
    {
        strncpy(statusText, status, sizeof(statusText) - 1);
        statusText[sizeof(statusText) - 1] = 0;
        display.setControlText(statusLabel, statusText);
        display.setControlShow(statusLabel);
        display.refreshControl(statusLabel);
    }

    const char* usb = usbStateText();
    if (force || usb != lastUsbText)
    {
        lastUsbText = usb;
        display.setControlText(usbLabel, usb);
        display.setControlShow(usbLabel);
        display.refreshControl(usbLabel);
    }
}

} // namespace stc
