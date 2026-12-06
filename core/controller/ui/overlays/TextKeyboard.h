#ifndef CONTROLLER_UI_OVERLAYS_TEXTKEYBOARD_H_
#define CONTROLLER_UI_OVERLAYS_TEXTKEYBOARD_H_

#include "model/StcModelTypes.h"

#include "commonControls.h"
#include "displayStructs.h"

#include <stdint.h>

namespace stc
{

class TitleBar;

// The stock text-entry keyboard screen (core/source/mtKeyboardManager.cpp, STOCK_UI_REFERENCE B.12) for the
// host's TEXT_INPUT, written against the controller (no mtConfig): the stock cEdit name field (x 400, y 32,
// 795 x 90) and cKeyboard (x 13, y 143, 780 x 260) over an opaque cover of the work area.
//
// - 42 keys on the pads (keyPositionToPads): row 0 = 1..0 + Backspace (pads 10-11), row 1 = q..p - +, row 2 =
//   a..l @ Caps (pads 34-35), row 3 = z..m + Space (pads 43-47). A pad types its key at once.
// - Arrows move the highlight (Up from the top row goes to the name field, where Left / Right move the cursor);
//   Insert or soft button 0 "Enter" types the highlighted key; Delete = backspace.
// - The text starts fully selected (the first key replaces it), as stock. At most maxLen characters.
// - Pad LEDs as stock: F and J (and Caps while on) in the back layer, the last typed key in the front layer.
// - The host's buttons (TEXT_INPUT.buttons, slots 1..7) end the input: the OverlayManager sends TEXT_RESULT.
class TextKeyboard
{
  public:
    void initControls(); // creation order: name field, keyboard, cover
    void refreshColors();

    void open(const TextInputState& request, TitleBar* titleBar);
    void close(TitleBar* titleBar);
    void suspend();
    void resume();
    bool isActive() const { return active; }

    uint16_t id() const { return requestId; }
    const char* text() const { return name; }
    // the label of a soft button ("Enter" on slot 0), nullptr = none
    const char* buttonLabel(uint8_t slot) const;

    // inputs while open. button(): returns the slot of a host button that was pressed (the caller sends
    // TEXT_RESULT and closes), 0xFF otherwise.
    uint8_t button(uint8_t button, uint8_t state, bool shift);
    void pad(uint8_t pad, uint8_t state);

    static constexpr uint8_t kKeys = 42;

  private:
    void show();
    void showName();
    void showKeys();
    void typeKey(uint8_t key); // stock confirmKey / onPadChange body for the key at `key`
    void backspace();
    void move(char direction); // 'a' 'd' 'w' 's'
    void lightKey(uint8_t key);
    void paintBackLeds();

    hControl editName = -1;
    hControl keyboardControl = -1;
    hControl cover = -1;
    uint32_t coverColors[4];

    bool active = false;
    bool suspended = false;
    uint16_t requestId = 0;
    uint8_t maxLen = 0;
    uint8_t buttonCount = 0;
    ButtonState buttons[kMaxDialogButtons];
    char title[kTextInputTitleLen + 1];

    char name[kTextInputLen + 1];
    uint8_t editPosition = 0;
    uint8_t keyboardPosition = 0;
    uint8_t litKey = 0xFF; // key whose pads have the front layer on
    bool caps = false;
    bool replaceInitial = false; // the initial text is untouched: the first key replaces it, Backspace clears it
    strEditData editData;
};

} // namespace stc

#endif /* CONTROLLER_UI_OVERLAYS_TEXTKEYBOARD_H_ */
