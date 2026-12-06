#ifndef CONTROLLER_UI_FOCUSFRAME_H_
#define CONTROLLER_UI_FOCUSFRAME_H_

#include "commonControls.h"

#include <stdint.h>

namespace stc
{

// The stock highlight frame (cFrame, theme frameColors) over one of the 8 columns. Places are the stock ones:
// kColumns = the work area above the labels { (800/8)*i + 1, 31, 800/8 - 3, 391 } (gInstrEdit.cpp),
// kLabels = the label row { (800/8)*i + 1, 424, 800/8 - 3, 55 } (gConfigEdit.cpp grid screen).
// A column can span several slots; several columns can be marked at once (multi-select, as when holding several
// soft buttons).
//
//   frame.init(FocusFrame::kColumns);   // in initDisplayControls()
//   frame.setSpan(2, 4);                // the place of slot 2 covers slots 2..5
//   frame.setFocus(2); frame.show();
class FocusFrame
{
  public:
    static constexpr uint8_t kSlots = 8;

    enum Area : uint8_t
    {
        kColumns,
        kLabels,
    };

    void init(Area area = kColumns);
    void setArea(Area area);
    void setSpan(uint8_t slot, uint8_t span);
    void setPlace(uint8_t slot, uint16_t x, uint16_t y, uint16_t w, uint16_t h); // custom rectangle
    void setFocus(uint8_t slot);
    uint8_t getFocus() const { return focus; }

    void setMultiSelection(uint8_t slotMask); // 0 = only the focused slot
    void show();
    void hide();
    void refresh();

  private:
    void rebuild(uint8_t slot);

    hControl frame = -1;
    Area area = kColumns;
    uint8_t focus = 0;
    uint8_t spans[kSlots] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    uint16_t places[kSlots][4];
    strFrameData data;
};

} // namespace stc

#endif /* CONTROLLER_UI_FOCUSFRAME_H_ */
