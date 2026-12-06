#ifndef CONTROLLER_UI_SOFTBUTTONBAR_H_
#define CONTROLLER_UI_SOFTBUTTONBAR_H_

#include "commonControls.h"
#include "displayStructs.h"

#include <stdint.h>

namespace stc
{

// The 8 two-line labels above the soft buttons plus the background strip, at the stock geometry
// (labels: y 424, h 55, x = (800/8)*i + 50, w 94; strip: y 425, h 54; see gPatternEdit.cpp). Each slot has a top
// line (name, 14 px bold) and an optional bottom line (value, 17 px regular). Texts are copied into the bar.
//
//   bar.init();                                  // in initDisplayControls()
//   bar.setSlot(0, "Display", "High");           // top / bottom line
//   bar.setState(7, SoftButtonBar::kAccent);     // red, e.g. Record
//   bar.setSpan(2, 4);                           // slot 2 covers slots 2..5, 3..5 are hidden
//   bar.setDots(7, 3, 0);                        // page dots under slot 7: page 1 of 3
//   bar.show();                                  // or refresh() after changes
class SoftButtonBar
{
  public:
    static constexpr uint8_t kSlots = 8;
    static constexpr int kTextSize = 32;

    enum SlotState : uint8_t
    {
        kActive,      // normal (activeLabelsColors)
        kInactive,    // greyed out (inactiveLabelsColors)
        kAccent,      // red background (redButtonLabelsColors), e.g. Record
        kHighlighted, // light background as the stock Yes / Cancel buttons of confirmation popups
    };

    void init();

    void setSlot(uint8_t slot, const char* top, const char* bottom = nullptr);
    void setTop(uint8_t slot, const char* top);
    void setBottom(uint8_t slot, const char* bottom);
    void setState(uint8_t slot, SlotState state);
    void setSpan(uint8_t slot, uint8_t span); // 1..8 - slot; the covered slots are hidden
    void setDots(uint8_t slot, uint8_t count, uint8_t current); // count 0 = no dots
    void setArrows(uint8_t slot, bool arrows); // double arrows (left half previous, right half next), span 2
    void setVisible(uint8_t slot, bool visible);
    void clear(); // all slots: empty text, active, span 1, no dots, visible

    void show();    // shows the strip and all visible slots
    void hide();    // hides everything
    void refresh(); // redraws slots changed since the last show() / refresh()

    uint8_t getSpan(uint8_t slot) const { return slot < kSlots ? slots[slot].span : 1; }
    bool isCovered(uint8_t slot) const; // inside the span of a slot to its left
    hControl getLabel(uint8_t slot) const { return slot < kSlots ? labels[slot] : -1; }

  private:
    struct Slot
    {
        char top[kTextSize];
        char bottom[kTextSize];
        uint8_t state;
        uint8_t span;
        bool visible;
        bool arrows;
        bool dirty;
        strLabelData data;
    };

    void applySlot(uint8_t slot);
    void applyStrip();
    static void copyText(char* dest, const char* src);

    Slot slots[kSlots];
    hControl labels[kSlots] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl strip = -1;
    bool stripDirty = false;
    bool shown = false;
};

} // namespace stc

#endif /* CONTROLLER_UI_SOFTBUTTONBAR_H_ */
