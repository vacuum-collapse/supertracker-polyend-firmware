#ifndef CONTROLLER_UI_POPUPS_STEPPOPUP_H_
#define CONTROLLER_UI_POPUPS_STEPPOPUP_H_

#include "commonControls.h"
#include "list.h"
#include "notePopoutControl.h"

#include <stdint.h>

namespace stc
{

// The stock step popups (core/interface/core/interfacePopups.cpp, STOCK_UI_REFERENCE B.13) on the host's data:
//   note        full screen " Notes": the 48-pad grid (cNotePopout) with the pad map's note names; the current
//               instrument "N. name" at the right of the title
//   instrument  right column x 600..800, "  Instruments": "N. name" of the host's INSTRUMENTS
//   fx          right column, "  Fx": "L - name" of the host's FX_TABLE, in table order (= pad order)
// One set of controls serves all three, like the stock InterfacePopups. Values are local until the screen reads
// them: the popup never sends anything.
//
//   popup.init();                       // in initDisplayControls(), FIRST: created first = drawn on top
//   popup.showInstrument(model.project.currentInstrument);
//   popup.jog(d); popup.arrow(StepPopup::kDown); popup.pickPad(pad);   // B.13 input
//   uint16_t i = popup.instrument(); popup.hide();
//
// The screen routes jog, arrows and pads to the popup while it is visible() and repaints the pad LEDs with
// lightPads(). Hide the shared title bar (titleBar->hide()) while a popup shows and show it again after hide():
// the title bar is created at boot and would be drawn over the popup's title row. The note popup has its own
// full-width " Notes" row; the list popups draw a title bar of their own with the screen title on the left
// (setScreenTitle(), like the stock title bar under InterfacePopups) and their title at x 600.
class StepPopup
{
  public:
    enum Kind : uint8_t
    {
        kNone,
        kNote,
        kInstrument,
        kFx,
    };

    enum Dir : uint8_t
    {
        kUp,
        kDown,
        kLeft,
        kRight,
    };

    void init();
    void setScreenTitle(const char* text); // the left title the list popups show (copied)

    void showNote(int8_t pad);          // pad -1: nothing framed (the cell has no note on the pads)
    void showInstrument(uint16_t index); // instrument index (INSTRUMENTS order)
    void showFx(uint8_t fxType);         // wire type; 0 / unknown: the first entry
    void hide();

    Kind kind() const { return shown; }
    bool visible() const { return shown != kNone; }

    // input while visible (stock InterfacePopups::changeStepPopupValue / setStepPopupValue)
    void jog(int16_t delta);   // +-1 per detent
    void arrow(Dir dir);       // note: Left/Right -+1, Up/Down -+12 (a pad row); lists: Up/Down -+1, Left/Right -+12
    void pickPad(uint8_t pad); // pad index = list index / pad

    // the pick
    int16_t value() const { return selected; } // pad (note popup), list index (instrument / fx)
    uint8_t note() const;                       // the pad map note of the picked pad, 0xFF if none
    uint16_t instrument() const;                // instrument index (instrument popup)
    uint8_t fxType() const;                     // wire FX type (fx popup), 0 if the table is empty

    // pad LEDs: the pick on the back layer (stock InterfacePopups::lightUpPads); the caller clears first
    void lightPads(uint8_t level) const;

    // the last pad whose pad map note is `note` (stock showNotePopup), -1 if none
    static int8_t padForNote(uint8_t note);

    // "N. name" of every instrument (shared with the Pattern screen's fill popup); count = instruments listed
    static char** instrumentNames(uint16_t* count);

  private:
    void setValue(int16_t v);
    void refreshValue();
    void showListFrame(const char* title, uint16_t listHeight, uint8_t lines);
    int16_t maxValue() const;

    hControl list = -1;
    hControl keyboard = -1;
    hControl bgLabel = -1;
    hControl titleLabel = -1;
    hControl rightLabel = -1;
    hControl leftLabel = -1;
    hControl barLabel = -1;
    strLabelData barData;
    char screenTitle[48];

    strList listData;
    strPadNames padNames;
    Kind shown = kNone;
    int16_t selected = 0;
    char rightText[40];
};

} // namespace stc

#endif /* CONTROLLER_UI_POPUPS_STEPPOPUP_H_ */
