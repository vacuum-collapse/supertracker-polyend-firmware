#ifndef CONTROLLER_MODULES_STANDBY_STANDBYMODULE_H_
#define CONTROLLER_MODULES_STANDBY_STANDBYMODULE_H_

#include "ui/ModuleBase.h"
#include "ui/SoftButtonBar.h"

#include "commonControls.h"
#include "elapsedMillis.h"

namespace stc
{

// Shown after boot and whenever there is no host session (PROTOCOL.md section 8): name, connection state,
// firmware version and build, USB state. Soft button 1: Device.
class StandbyModule : public ModuleBase
{
  public:
    virtual void initDisplayControls() override;
    virtual void start(uint32_t options) override;
    virtual void stop() override;
    virtual void update() override;

    // "USB: ..." line, shared with the Device screen
    static const char* usbStateText();

  private:
    void refreshTexts(bool force);

    SoftButtonBar bar;
    hControl nameLabel = -1;
    hControl statusLabel = -1;
    hControl versionLabel = -1;
    hControl usbLabel = -1;

    char statusText[72];
    char versionText[64];
    const char* lastUsbText = nullptr;
    elapsedMillis refreshTimer;
};

extern StandbyModule standbyModule;

} // namespace stc

#endif /* CONTROLLER_MODULES_STANDBY_STANDBYMODULE_H_ */
