#include "SoftButtonBar.h"

#include "display.h"

#include <string.h>

namespace stc
{

static constexpr uint32_t kTopStyle = controlStyleCenterX | controlStyleCenterY | controlStyleFont3;
static constexpr uint32_t kBottomStyle = controlStyleCenterX | controlStyleCenterY | controlStyleFont2;

void SoftButtonBar::copyText(char* dest, const char* src)
{
    if (src == nullptr)
    {
        dest[0] = 0;
        return;
    }
    strncpy(dest, src, kTextSize - 1);
    dest[kTextSize - 1] = 0;
}

void SoftButtonBar::init()
{
    clear();

    for (uint8_t i = 0; i < kSlots; i++)
    {
        strControlProperties prop;
        prop.text = slots[i].top;
        prop.colors = display.getTheme().activeLabelsColors;
        prop.style = kTopStyle;
        prop.x = (800 / 8) * i + (800 / 16);
        prop.w = 800 / 8 - 6;
        prop.y = 424;
        prop.h = 55;
        prop.data = &slots[i].data;
        labels[i] = display.createControl<cLabel>(&prop);
        display.setControlStyle2(labels[i], kBottomStyle);
        display.setControlText2(labels[i], slots[i].bottom);
    }

    // created after the labels like in the stock modules
    strControlProperties prop2;
    prop2.text = nullptr;
    prop2.colors = nullptr;
    prop2.value = 255;
    prop2.style = controlStyleNoTransparency;
    prop2.x = 0;
    prop2.w = 800;
    prop2.y = 425;
    prop2.h = 54;
    strip = display.createControl<cBgLabel>(&prop2);

    shown = false;
}

void SoftButtonBar::clear()
{
    for (uint8_t i = 0; i < kSlots; i++)
    {
        Slot& s = slots[i];
        s.top[0] = 0;
        s.bottom[0] = 0;
        s.state = kActive;
        s.span = 1;
        s.visible = true;
        s.arrows = false;
        s.dirty = true;
        s.data = strLabelData();
        s.data.bitmaps[0].bitmapIndex = 0;
        s.data.bitmaps[1].bitmapIndex = 0;
        s.data.dotIndicator.count = 0;
        s.data.dotIndicator.current = 0;
    }
    stripDirty = true;
}

bool SoftButtonBar::isCovered(uint8_t slot) const
{
    for (uint8_t i = 0; i < slot && i < kSlots; i++)
    {
        if (slots[i].visible && i + slots[i].span > slot)
        {
            return true;
        }
    }
    return false;
}

void SoftButtonBar::setSlot(uint8_t slot, const char* top, const char* bottom)
{
    if (slot >= kSlots)
    {
        return;
    }
    copyText(slots[slot].top, top);
    copyText(slots[slot].bottom, bottom);
    slots[slot].dirty = true;
}

void SoftButtonBar::setTop(uint8_t slot, const char* top)
{
    if (slot >= kSlots)
    {
        return;
    }
    copyText(slots[slot].top, top);
    slots[slot].dirty = true;
}

void SoftButtonBar::setBottom(uint8_t slot, const char* bottom)
{
    if (slot >= kSlots)
    {
        return;
    }
    copyText(slots[slot].bottom, bottom);
    slots[slot].dirty = true;
}

void SoftButtonBar::setState(uint8_t slot, SlotState state)
{
    if (slot >= kSlots || slots[slot].state == state)
    {
        return;
    }
    slots[slot].state = state;
    slots[slot].dirty = true;
}

void SoftButtonBar::setSpan(uint8_t slot, uint8_t span)
{
    if (slot >= kSlots)
    {
        return;
    }
    if (span < 1)
    {
        span = 1;
    }
    if (slot + span > kSlots)
    {
        span = kSlots - slot;
    }
    if (slots[slot].span == span)
    {
        return;
    }
    slots[slot].span = span;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        slots[i].dirty = true;
    }
    stripDirty = true;
}

void SoftButtonBar::setDots(uint8_t slot, uint8_t count, uint8_t current)
{
    if (slot >= kSlots)
    {
        return;
    }
    slots[slot].data.dotIndicator.count = count;
    slots[slot].data.dotIndicator.current = current;
    slots[slot].dirty = true;
}

void SoftButtonBar::setArrows(uint8_t slot, bool arrows)
{
    if (slot >= kSlots)
    {
        return;
    }
    slots[slot].arrows = arrows;
    slots[slot].dirty = true;
}

void SoftButtonBar::setVisible(uint8_t slot, bool visible)
{
    if (slot >= kSlots || slots[slot].visible == visible)
    {
        return;
    }
    slots[slot].visible = visible;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        slots[i].dirty = true;
    }
    stripDirty = true;
}

void SoftButtonBar::applySlot(uint8_t slot)
{
    Slot& s = slots[slot];
    hControl label = labels[slot];

    if (!s.visible || isCovered(slot))
    {
        display.setControlHide(label);
        display.refreshControl(label);
        return;
    }

    const uint32_t* colors = display.getTheme().activeLabelsColors;
    uint32_t style = kTopStyle | controlStyleShow;

    switch (s.state)
    {
        case kInactive: colors = display.getTheme().inactiveLabelsColors; break;
        case kAccent:
            colors = display.getTheme().redButtonLabelsColors;
            style |= controlStyleBackground;
            break;
        case kHighlighted:
            colors = display.getTheme().highlightedButtonLabelsColors;
            style |= controlStyleBackground;
            break;
        default: break;
    }

    if (s.data.dotIndicator.count > 0)
    {
        style |= controlStyleSpecialFx2;
    }

    // double arrows: stock bitmaps displayDoubleArrowL / R (gImageViewer.cpp), one in each half of the label
    if (s.arrows)
    {
        style |= controlStyleShowBitmap;
        int left = (800 / 8) * slot;
        int width = (800 / 8) * s.span;
        s.data.bitmaps[0].bitmapIndex = displayDoubleArrowL;
        s.data.bitmaps[0].xValue = left + width / 4;
        s.data.bitmaps[0].yValue = 445;
        s.data.bitmaps[1].bitmapIndex = displayDoubleArrowR;
        s.data.bitmaps[1].xValue = left + (width * 3) / 4;
        s.data.bitmaps[1].yValue = 445;
    }
    else
    {
        s.data.bitmaps[0].bitmapIndex = 0;
        s.data.bitmaps[1].bitmapIndex = 0;
    }

    display.setControlPosition(label, (800 / 8) * slot + (800 / 16) * s.span, 424);
    display.setControlSize(label, (800 / 8) * s.span - 6, 55);
    display.setControlColors(label, colors);
    display.setControlStyle(label, style);
    display.setControlStyle2(label, kBottomStyle);
    display.setControlValue(label, s.bottom[0] != 0 ? 1 : 0);
    display.setControlText(label, s.top);
    display.setControlText2(label, s.bottom);
    display.setControlData(label, &s.data);
    display.refreshControl(label);
}

void SoftButtonBar::applyStrip()
{
    // separator lines between the slots (bit i = line left of slot i), none inside a span
    int lines = 0xFE;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        if (!slots[i].visible || isCovered(i))
        {
            continue;
        }
        for (uint8_t j = i + 1; j < i + slots[i].span; j++)
        {
            lines &= ~(1 << j);
        }
    }

    display.setControlValue(strip, lines);
    display.setControlShow(strip);
    display.refreshControl(strip);
}

void SoftButtonBar::show()
{
    applyStrip();
    for (uint8_t i = 0; i < kSlots; i++)
    {
        applySlot(i);
        slots[i].dirty = false;
    }
    stripDirty = false;
    shown = true;
}

void SoftButtonBar::hide()
{
    for (uint8_t i = 0; i < kSlots; i++)
    {
        display.setControlHide(labels[i]);
        display.refreshControl(labels[i]);
    }
    display.setControlHide(strip);
    display.refreshControl(strip);
    shown = false;
}

void SoftButtonBar::refresh()
{
    if (!shown)
    {
        show();
        return;
    }

    if (stripDirty)
    {
        applyStrip();
        stripDirty = false;
    }
    for (uint8_t i = 0; i < kSlots; i++)
    {
        if (slots[i].dirty)
        {
            applySlot(i);
            slots[i].dirty = false;
        }
    }
}

} // namespace stc
