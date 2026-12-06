#ifndef CONTROLLER_UI_INPUTPROCESSOR_H_
#define CONTROLLER_UI_INPUTPROCESSOR_H_

#include "InterfaceDefs.h"

#include <stdint.h>

namespace stc
{

// Handler registry for buttons, the jog wheel, pads and the power button. Same registration style as the stock
// InputProcessor (core/interface/core/modulesBase.h) without the sequencer headers and without heap memory:
//
//   ip->setButtonObj(interfaceButton0, buttonPress, functButton0);   // void f(), called on that state only
//   ip->setButtonObj(interfaceButton0, buttonPress, functScreenButton);// void f(uint8_t button), that state only
//   ip->setButtonObj(interfaceButtonUp, functUp);                    // void f(uint8_t state), every state
//   ip->setButtonObj(interfaceButton1, functButtons);                // void f(uint8_t button, uint8_t state)
//   ip->setPotObj(interfacePot0, functEncoder);                      // void f(int16_t value)
//   ip->setPadsGlobal(functPads);                                    // void f(uint8_t pad, uint8_t state, int16_t velo)
//
// The Interface clears every handler when it switches modules; a module registers its handlers in start().
class InputProcessor
{
  public:
    InputProcessor();

    //----------------------
    void clearAll();
    void clearAllPots();
    void clearGlobalPads();
    void clearAllButtons();
    void clearButton(uint8_t button);
    void clearButtonsRange(uint8_t from, uint8_t to);

    //----------------------
    void blockAllInputs();
    void blockAllInputsExcept(uint8_t btn);
    void blockAllInputsExcept(uint8_t btn1, uint8_t btn2);
    void blockAllInputsExceptScreenButtons();
    void unblockAllInputs();
    uint8_t isPowerButtonBlocked() { return blockPowerButton; }

    //----------------------
    // shiftBoost: Shift + jog uses the stock acceleration table (stock default). Page screens pass false: the
    // host decides what Shift means there (PROTOCOL.md section 7).
    void setPotObj(uint8_t objectID, void (*funct)(int16_t), bool shiftBoost = true);
    void setPotObj(uint8_t objectID, void (*funct)(int16_t, uint8_t), bool shiftBoost = true);

    void setButtonObj(uint8_t objectID, uint8_t state, void (*funct)(void));
    void setButtonObj(uint8_t objectID, uint8_t state, void (*funct)(uint8_t));
    void setButtonObj(uint8_t objectID, void (*funct)(uint8_t));
    void setButtonObj(uint8_t objectID, void (*funct)(uint8_t, uint8_t));

    void setPowerButtonObj(void (*funct)(uint8_t));

    void setPadsGlobal(void (*funct)(uint8_t, uint8_t, int16_t));

    bool isButtonObjSet(uint8_t button) const;

    //----------------------
    void processButtonsInput(uint8_t button, uint8_t state);
    void processPotsInput(uint8_t pot, int16_t value, uint8_t state = 255);
    void processPadsInput(uint8_t pad, uint8_t state, int16_t velo);
    bool processPowerButton(uint8_t state);

    void setShiftState(bool pressed) { shiftPressed = pressed; }

  private:
    struct strButtonObject
    {
        uint8_t mode = 0;
        void (*funct1)(void) = nullptr;
        void (*funct2)(uint8_t) = nullptr;
        void (*funct3)(uint8_t, uint8_t) = nullptr;
        uint8_t state = 0;
    };

    struct strPotObject
    {
        uint8_t mode = 0;
        void (*funct1)(int16_t) = nullptr;
        void (*funct2)(int16_t, uint8_t) = nullptr;
        bool boost = false;
    };

    void (*padsGlobalFunct)(uint8_t, uint8_t, int16_t) = nullptr;
    void (*powerButtonFunct)(uint8_t) = nullptr;

    uint8_t blockPots[interfacePotsCount];
    uint8_t blockButtons[interfaceButtonsCount];
    uint8_t blockPads[interfacePadsCount];
    uint8_t blockPowerButton = 0;

    strPotObject pots[interfacePotsCount];
    strButtonObject buttons[interfaceButtonsCount];

    bool shiftPressed = false;
};

} // namespace stc

#endif /* CONTROLLER_UI_INPUTPROCESSOR_H_ */
