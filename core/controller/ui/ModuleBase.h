#ifndef CONTROLLER_UI_MODULEBASE_H_
#define CONTROLLER_UI_MODULEBASE_H_

#include "InputProcessor.h"
#include "InterfaceDefs.h"
#include "ScreenIds.h"

#include <stdint.h>

class Platform;

namespace stc
{

class Interface;
class TitleBar;

// A screen of the controller. One instance per module, registered with the Interface for one or more ScreenIds
// (the Page module serves nine). Life cycle, driven by the Interface:
//
//   initDisplayControls()  create the display controls (display.createControl<...>); they are destroyed by the
//                          Interface when the module is switched away (display.destroyModulesControls())
//   start(options)         register input handlers on ip, draw the first state; options = ScreenId | flags
//   update()               every main-loop pass while the module is on screen
//   reselect(options)      the module key of the screen on show was pressed again (options has kAgain)
//   onSessionChanged(a)    the host session started (a = true) or ended while the module is on screen
//   stop()                 the module is switched away; handlers are cleared after it returns
//   overlayClosed()        a modal overlay (host dialog, text keyboard) that covered the module and took its
//                          inputs closed: repaint the pad LEDs if the module sets them (ui/common/PadNotes does
//                          this by itself), refresh state that depends on held keys
//
// Handlers are static functions (stock style); reach the module through a file-level pointer.
class ModuleBase
{
    friend class Interface;

  public:
    ModuleBase() {}
    virtual ~ModuleBase() {}

    virtual void initDisplayControls() = 0;
    virtual void destroyDisplayControls() {}
    virtual void start(uint32_t options) = 0;
    virtual void stop() = 0;
    virtual void update() {}
    virtual void reselect(uint32_t options) { (void)options; }
    virtual void onSessionChanged(bool active) { (void)active; }
    virtual void overlayClosed() {}

    static void setInputProcessor(InputProcessor* ip) { ModuleBase::ip = ip; }
    static void setPlatform(Platform* platform) { ModuleBase::platform = platform; }
    static void setInterface(Interface* ui) { ModuleBase::ui = ui; }
    static void setTitleBar(TitleBar* titleBar) { ModuleBase::titleBar = titleBar; }

    static InputProcessor* ip;
    static Interface* ui;
    static TitleBar* titleBar;

  protected:
    static Platform* platform;
};

} // namespace stc

#endif /* CONTROLLER_UI_MODULEBASE_H_ */
