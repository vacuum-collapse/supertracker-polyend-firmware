#include "InputProcessor.h"

#include <string.h>

namespace stc
{

// Shift + jog acceleration of the stock firmware (core/interface/core/modulesBase.cpp)
static const uint16_t encoderBoost[50] = { 0,   1,   4,   12,  20,  32,  64,  100, 100, 100,
                                           100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
                                           100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
                                           100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
                                           200, 200, 200, 200, 200, 200, 200, 200, 200, 200 };

InputProcessor::InputProcessor()
{
    clearAll();
    unblockAllInputs();
}

void InputProcessor::clearAll()
{
    clearGlobalPads();
    clearAllPots();
    clearAllButtons();
    powerButtonFunct = nullptr;
}

void InputProcessor::clearAllPots()
{
    for (auto& pot : pots)
    {
        pot = strPotObject();
    }
}

void InputProcessor::clearGlobalPads()
{
    padsGlobalFunct = nullptr;
}

void InputProcessor::clearAllButtons()
{
    for (auto& button : buttons)
    {
        button = strButtonObject();
    }
}

void InputProcessor::clearButtonsRange(uint8_t from, uint8_t to)
{
    if (from >= interfaceButtonsCount || to >= interfaceButtonsCount || from > to)
    {
        return;
    }

    for (uint8_t i = from; i <= to; i++)
    {
        buttons[i] = strButtonObject();
    }
}

void InputProcessor::clearButton(uint8_t button)
{
    if (button >= interfaceButtonsCount)
    {
        return;
    }

    buttons[button] = strButtonObject();
}

//==================================================================================================================
void InputProcessor::blockAllInputs()
{
    memset(blockButtons, 1, sizeof(blockButtons));
    memset(blockPots, 1, sizeof(blockPots));
    memset(blockPads, 1, sizeof(blockPads));
    blockPowerButton = 1;
}

void InputProcessor::blockAllInputsExcept(uint8_t btn)
{
    blockAllInputs();
    if (btn < interfaceButtonsCount)
    {
        blockButtons[btn] = 0;
    }
}

void InputProcessor::blockAllInputsExcept(uint8_t btn1, uint8_t btn2)
{
    blockAllInputs();
    if (btn1 < interfaceButtonsCount)
    {
        blockButtons[btn1] = 0;
    }
    if (btn2 < interfaceButtonsCount)
    {
        blockButtons[btn2] = 0;
    }
}

void InputProcessor::blockAllInputsExceptScreenButtons()
{
    blockAllInputs();
    memset(blockButtons, 0, 8); // the 8 buttons under the screen stay open
}

void InputProcessor::unblockAllInputs()
{
    memset(blockButtons, 0, sizeof(blockButtons));
    memset(blockPots, 0, sizeof(blockPots));
    memset(blockPads, 0, sizeof(blockPads));
    blockPowerButton = 0;
}

//==================================================================================================================
void InputProcessor::setPotObj(uint8_t objectID, void (*funct)(int16_t), bool shiftBoost)
{
    if (objectID >= interfacePotsCount)
    {
        return;
    }

    pots[objectID].funct1 = funct;
    pots[objectID].mode = 1;
    pots[objectID].boost = shiftBoost;
}

void InputProcessor::setPotObj(uint8_t objectID, void (*funct)(int16_t, uint8_t), bool shiftBoost)
{
    if (objectID >= interfacePotsCount)
    {
        return;
    }

    pots[objectID].funct2 = funct;
    pots[objectID].mode = 2;
    pots[objectID].boost = shiftBoost;
}

//==================================================================================================================
void InputProcessor::setButtonObj(uint8_t objectID, uint8_t state, void (*funct)(void))
{
    if (objectID >= interfaceButtonsCount)
    {
        return;
    }

    buttons[objectID].funct1 = funct;
    buttons[objectID].state = state;
    buttons[objectID].mode = 1;
}

void InputProcessor::setButtonObj(uint8_t objectID, uint8_t state, void (*funct)(uint8_t))
{
    if (objectID >= interfaceButtonsCount)
    {
        return;
    }

    buttons[objectID].funct2 = funct;
    buttons[objectID].state = state;
    buttons[objectID].mode = 2;
}

void InputProcessor::setButtonObj(uint8_t objectID, void (*funct)(uint8_t))
{
    if (objectID >= interfaceButtonsCount)
    {
        return;
    }

    buttons[objectID].funct2 = funct;
    buttons[objectID].state = 255;
    buttons[objectID].mode = 3;
}

void InputProcessor::setButtonObj(uint8_t objectID, void (*funct)(uint8_t, uint8_t))
{
    if (objectID >= interfaceButtonsCount)
    {
        return;
    }

    buttons[objectID].funct3 = funct;
    buttons[objectID].state = 255;
    buttons[objectID].mode = 4;
}

void InputProcessor::setPowerButtonObj(void (*funct)(uint8_t))
{
    powerButtonFunct = funct;
}

void InputProcessor::setPadsGlobal(void (*funct)(uint8_t, uint8_t, int16_t))
{
    padsGlobalFunct = funct;
}

bool InputProcessor::isButtonObjSet(uint8_t button) const
{
    return button < interfaceButtonsCount && buttons[button].mode != 0;
}

//==================================================================================================================
void InputProcessor::processButtonsInput(uint8_t button, uint8_t state)
{
    if (button >= interfaceButtonsCount || blockButtons[button])
    {
        return;
    }

    strButtonObject& obj = buttons[button];

    switch (obj.mode)
    {
        case 1:
            if (obj.funct1 != nullptr && state == obj.state)
            {
                obj.funct1();
            }
            break;
        case 2:
            if (obj.funct2 != nullptr && state == obj.state)
            {
                obj.funct2(button);
            }
            break;
        case 3:
            if (obj.funct2 != nullptr)
            {
                obj.funct2(state);
            }
            break;
        case 4:
            if (obj.funct3 != nullptr)
            {
                obj.funct3(button, state);
            }
            break;
        default: break;
    }
}

void InputProcessor::processPotsInput(uint8_t pot, int16_t value, uint8_t state)
{
    if (pot >= interfacePotsCount || blockPots[pot])
    {
        return;
    }

    strPotObject& obj = pots[pot];

    if (obj.boost && shiftPressed)
    {
        bool upDir = value >= 0;
        int16_t boostVal = upDir ? value : -value;
        boostVal = boostVal > 49 ? 49 : boostVal;

        value = upDir ? encoderBoost[boostVal] : -encoderBoost[boostVal];
    }

    if (obj.mode == 1 && state != buttonRelease)
    {
        if (obj.funct1 != nullptr)
        {
            obj.funct1(value);
        }
    }
    else if (obj.mode == 2)
    {
        if (obj.funct2 != nullptr)
        {
            obj.funct2(value, state);
        }
    }
}

void InputProcessor::processPadsInput(uint8_t pad, uint8_t state, int16_t velo)
{
    if (pad >= interfacePadsCount || blockPads[pad])
    {
        return;
    }

    if (padsGlobalFunct != nullptr)
    {
        padsGlobalFunct(pad, state, velo);
    }
}

bool InputProcessor::processPowerButton(uint8_t state)
{
    if (powerButtonFunct != nullptr)
    {
        powerButtonFunct(state);
        return true;
    }

    return false;
}

} // namespace stc
