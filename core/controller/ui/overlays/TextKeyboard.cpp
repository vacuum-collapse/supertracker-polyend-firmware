#include "TextKeyboard.h"

#include "app/DeviceSettings.h"
#include "ui/InterfaceDefs.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "keyboardControl.h"
#include "mtPadsBacklight.h"

#include <string.h>

namespace stc
{

// ---- layout tables of the stock keyboard (core/source/mtKeyboardManager.h) ----
// typed characters; 0 = backspace, 1 = caps
static const char kSmall[TextKeyboard::kKeys] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0,
                                                  'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '-',
                                                  '+', 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '@',
                                                  1,   'z', 'x', 'c', 'v', 'b', 'n', 'm', ' ' };
static const char kBig[TextKeyboard::kKeys] = { '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0,
                                                'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '-',
                                                '+', 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', '@',
                                                1,   'Z', 'X', 'C', 'V', 'B', 'N', 'M', ' ' };

// highlight moves: [left, right, up, down][key]
static const uint8_t kMove[4][TextKeyboard::kKeys] = {
    { 10, 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  22, 11, 12, 13, 14, 15, 16, 17, 18, 19,
      20, 21, 33, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 41, 34, 35, 36, 37, 38, 39, 40 },
    { 1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 0,  12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
      22, 11, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 23, 35, 36, 37, 38, 39, 40, 41, 34 },
    { 34, 35, 36, 37, 38, 39, 40, 41, 41, 41, 41, 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
      10, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26, 27, 28, 29, 30 },
    { 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
      33, 33, 34, 35, 36, 37, 38, 39, 40, 41, 41, 41, 41, 0,  1,  2,  3,  4,  5,  6,  7 },
};

// pad -> key
static const uint8_t kPadToKey[interfacePadsCount] = { 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 10,
                                                       11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
                                                       23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 33,
                                                       34, 35, 36, 37, 38, 39, 40, 41, 41, 41, 41, 41 };

// key -> its first pad
static const uint8_t kKeyToPad[TextKeyboard::kKeys] = { 0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10,
                                                        12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
                                                        23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
                                                        34, 36, 37, 38, 39, 40, 41, 42, 43 };

static constexpr uint8_t kBackspaceKey = 10;
static constexpr uint8_t kCapsKey = 33;
static constexpr uint8_t kSpaceKey = 41;
static constexpr uint8_t kPadF = 27;
static constexpr uint8_t kPadJ = 30;
static constexpr uint8_t kCapsPad1 = 34, kCapsPad2 = 35;

enum : uint8_t
{
    kMoveLeft,
    kMoveRight,
    kMoveUp,
    kMoveDown
};

static void keyPads(uint8_t key, uint8_t& first, uint8_t& count)
{
    first = kKeyToPad[key];
    count = 1;
    if (key == kBackspaceKey || key == kCapsKey)
    {
        count = 2;
    }
    else if (key == kSpaceKey)
    {
        count = 5;
    }
}

//==================================================================================================================
void TextKeyboard::initControls()
{
    strControlProperties prop;
    prop.text = "";
    prop.style = (controlStyleBackground | controlStyleCenterX | controlStyleFont2);
    prop.x = 400;
    prop.y = 32;
    prop.w = 795;
    prop.h = 90;
    prop.colors = display.getTheme().editBoxColors;
    prop.data = &editData;
    editName = display.createControl<cEdit>(&prop);

    strControlProperties prop1;
    prop1.x = 13;
    prop1.y = 143;
    prop1.w = 780;
    prop1.h = 260;
    prop1.style = controlStyleFont2;
    prop1.colors = display.getTheme().keyboardColors;
    keyboardControl = display.createControl<cKeyboard>(&prop1);

    // the work area of the screen below (y 29..423), in the background colour
    for (uint32_t& c : coverColors)
    {
        c = display.getTheme().backgroundColor;
    }
    strControlProperties prop2;
    prop2.x = 0;
    prop2.y = 29;
    prop2.w = 800;
    prop2.h = 395;
    prop2.value = 0; // no separator lines
    prop2.style = controlStyleNoTransparency;
    prop2.colors = coverColors;
    cover = display.createControl<cBgLabel>(&prop2);

    editData.isFrame = 0;
    editData.selectionStart = 0;
    editData.selectionWidth = 0;
    name[0] = 0;
}

void TextKeyboard::refreshColors()
{
    display.setControlColors(editName, display.getTheme().editBoxColors);
    display.setControlColors(keyboardControl, display.getTheme().keyboardColors);
    for (uint32_t& c : coverColors)
    {
        c = display.getTheme().backgroundColor;
    }
    display.setControlColors(cover, coverColors);
}

//==================================================================================================================
void TextKeyboard::open(const TextInputState& request, TitleBar* titleBar)
{
    requestId = request.id;
    maxLen = request.maxLen;
    if (maxLen == 0 || maxLen > kTextInputLen)
    {
        maxLen = kTextInputLen;
    }
    buttonCount = request.buttonCount;
    memcpy(buttons, request.buttons, sizeof(buttons));
    strncpy(title, request.title, sizeof(title) - 1);
    title[sizeof(title) - 1] = 0;

    strncpy(name, request.initial, sizeof(name) - 1);
    name[sizeof(name) - 1] = 0;
    name[maxLen] = 0;

    // stock activateKeyboard(): cursor at the end, the whole text selected, the name field framed, the highlight
    // on Backspace. The selection is kept here (replaceInitial), not in the control: cEdit draws a selection as an
    // opaque box over the text, which made the current name unreadable. The text is shown plainly with the cursor
    // at the end; the first key typed replaces all of it, Backspace removes all of it (what the selection did).
    editPosition = (uint8_t)strlen(name);
    keyboardPosition = kBackspaceKey;
    editData.isFrame = 1;
    editData.selectionStart = 0;
    editData.selectionWidth = 0;
    replaceInitial = editPosition > 0;
    caps = false;
    litKey = 0xFF;

    active = true;
    suspended = false;

    if (titleBar != nullptr)
    {
        titleBar->setOverride(title, "");
    }

    padsBacklight.clearGlobalPads(1, 1, 1);
    show();
}

void TextKeyboard::close(TitleBar* titleBar)
{
    if (!active)
    {
        return;
    }
    active = false;
    display.setControlHide(editName);
    display.refreshControl(editName);
    display.setControlHide(keyboardControl);
    display.refreshControl(keyboardControl);
    display.setControlHide(cover);
    display.refreshControl(cover);
    padsBacklight.clearGlobalPads(1, 1, 1);
    if (titleBar != nullptr)
    {
        titleBar->clearOverride();
    }
}

void TextKeyboard::suspend()
{
    if (!active)
    {
        return;
    }
    suspended = true;
    display.setControlHide(editName);
    display.setControlHide(keyboardControl);
    display.setControlHide(cover);
}

void TextKeyboard::resume()
{
    if (!active || !suspended)
    {
        return;
    }
    suspended = false;
    show();
}

const char* TextKeyboard::buttonLabel(uint8_t slot) const
{
    if (slot == 0)
    {
        return "Enter";
    }
    for (uint8_t i = 0; i < buttonCount; i++)
    {
        if (buttons[i].slot == slot)
        {
            return buttons[i].label;
        }
    }
    return nullptr;
}

//==================================================================================================================
void TextKeyboard::show()
{
    display.setControlShow(cover);
    display.refreshControl(cover);
    paintBackLeds();
    if (litKey != 0xFF)
    {
        uint8_t key = litKey;
        litKey = 0xFF;
        lightKey(key);
    }
    showKeys();
    showName();
}

void TextKeyboard::showKeys()
{
    int value = -1;
    if (!editData.isFrame)
    {
        value = keyboardPosition + (caps ? kKeys : 0);
    }
    display.setControlValue(keyboardControl, value);
    display.setControlShow(keyboardControl);
    display.refreshControl(keyboardControl);
}

void TextKeyboard::showName()
{
    display.setControlValue(editName, editPosition);
    display.setControlData(editName, &editData);
    display.setControlText(editName, name);
    display.setControlShow(editName);
    display.refreshControl(editName);
}

void TextKeyboard::paintBackLeds()
{
    padsBacklight.clearGlobalPads(0, 1, 1);
    uint8_t back = deviceSettings.padsLightBack();
    padsBacklight.setBackLayer(1, back, kPadF);
    padsBacklight.setBackLayer(1, back, kPadJ);
    if (caps)
    {
        padsBacklight.setBackLayer(1, back, kCapsPad1);
        padsBacklight.setBackLayer(1, back, kCapsPad2);
    }
}

void TextKeyboard::lightKey(uint8_t key)
{
    uint8_t first, count;
    if (litKey < kKeys)
    {
        keyPads(litKey, first, count);
        for (uint8_t i = 0; i < count; i++)
        {
            padsBacklight.setFrontLayer(0, 0, first + i);
        }
    }
    litKey = key;
    if (key < kKeys)
    {
        keyPads(key, first, count);
        for (uint8_t i = 0; i < count; i++)
        {
            padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), first + i);
        }
    }
}

//==================================================================================================================
void TextKeyboard::typeKey(uint8_t key)
{
    if (key >= kKeys)
    {
        return;
    }
    char ch = caps ? kBig[key] : kSmall[key];
    uint8_t len = (uint8_t)strlen(name);

    if (ch == 1) // caps
    {
        caps = !caps;
        paintBackLeds();
        return;
    }

    // the untouched initial text is replaced by the key, or removed by backspace
    if (replaceInitial)
    {
        replaceInitial = false;
        name[0] = ch;
        name[ch != 0 ? 1 : 0] = 0;
        editPosition = ch != 0 ? 1 : 0;
        return;
    }

    if (ch == 0) // backspace
    {
        if (editPosition == 0)
        {
            return;
        }
        memmove(&name[editPosition - 1], &name[editPosition], len - editPosition + 1);
        editPosition--;
        return;
    }

    if (len >= maxLen)
    {
        return;
    }
    memmove(&name[editPosition + 1], &name[editPosition], len - editPosition + 1);
    name[editPosition] = ch;
    editPosition++;
}

void TextKeyboard::backspace()
{
    uint8_t len = (uint8_t)strlen(name);
    if (replaceInitial)
    {
        replaceInitial = false;
        name[0] = 0;
        editPosition = 0;
        return;
    }
    if (editPosition == 0)
    {
        return;
    }
    memmove(&name[editPosition - 1], &name[editPosition], len - editPosition + 1);
    editPosition--;
}

void TextKeyboard::move(char direction)
{
    if (editData.isFrame)
    {
        // the name field has the highlight: Down goes to the keys, Left / Right move the cursor
        if (direction == 's')
        {
            editData.isFrame = 0;
            keyboardPosition = 0;
        }
        else if (direction == 'a')
        {
            if (editPosition > 0)
            {
                editPosition--;
            }
            replaceInitial = false;
        }
        else if (direction == 'd')
        {
            if (editPosition < strlen(name))
            {
                editPosition++;
            }
            replaceInitial = false;
        }
        return;
    }

    switch (direction)
    {
        case 'w':
            if (keyboardPosition <= 10)
            {
                editData.isFrame = 1;
            }
            else
            {
                keyboardPosition = kMove[kMoveUp][keyboardPosition];
            }
            break;
        case 's': keyboardPosition = kMove[kMoveDown][keyboardPosition]; break;
        case 'a': keyboardPosition = kMove[kMoveLeft][keyboardPosition]; break;
        case 'd': keyboardPosition = kMove[kMoveRight][keyboardPosition]; break;
        default: break;
    }
}

//==================================================================================================================
uint8_t TextKeyboard::button(uint8_t button, uint8_t state, bool shift)
{
    (void)shift;
    if (!active || state != buttonPress)
    {
        return 0xFF;
    }

    switch (button)
    {
        case interfaceButton0:
        case interfaceButtonInsert:
            if (!editData.isFrame)
            {
                lightKey(keyboardPosition);
                typeKey(keyboardPosition);
            }
            break;
        case interfaceButtonDelete: backspace(); break;
        case interfaceButtonUp: move('w'); break;
        case interfaceButtonDown: move('s'); break;
        case interfaceButtonLeft: move('a'); break;
        case interfaceButtonRight: move('d'); break;
        default:
            if (button >= interfaceButton1 && button <= interfaceButton7 && buttonLabel(button) != nullptr &&
                buttonLabel(button)[0] != 0)
            {
                return button;
            }
            return 0xFF;
    }

    showKeys();
    showName();
    return 0xFF;
}

void TextKeyboard::pad(uint8_t pad, uint8_t state)
{
    if (!active || pad >= interfacePadsCount)
    {
        return;
    }
    if (state != padPress && state != padHold)
    {
        return;
    }
    editData.isFrame = 0;
    keyboardPosition = kPadToKey[pad];
    lightKey(keyboardPosition);
    typeKey(keyboardPosition);
    showKeys();
    showName();
}

} // namespace stc
