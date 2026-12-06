#include "FocusFrame.h"

#include "display.h"

#include <string.h>

namespace stc
{

void FocusFrame::init(Area newArea)
{
    memset(&data, 0, sizeof(data));
    area = newArea;
    focus = 0;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        spans[i] = 1;
        rebuild(i);
        data.places[i] = &places[i][0];
    }
    data.placesCount = kSlots;
    data.startPlace = 0;

    strControlProperties prop;
    prop.x = 0;
    prop.y = 0;
    prop.w = 0;
    prop.h = 0;
    prop.style = 0;
    prop.value = 0;
    prop.data = &data;
    frame = display.createControl<cFrame>(&prop);
}

void FocusFrame::rebuild(uint8_t slot)
{
    uint8_t span = spans[slot];
    places[slot][0] = (800 / 8) * slot + 1;
    places[slot][2] = (800 / 8) * span - 3;
    if (area == kColumns)
    {
        places[slot][1] = 31;
        places[slot][3] = 391;
    }
    else
    {
        places[slot][1] = 424;
        places[slot][3] = 55;
    }
}

void FocusFrame::setArea(Area newArea)
{
    area = newArea;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        rebuild(i);
    }
}

void FocusFrame::setSpan(uint8_t slot, uint8_t span)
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
    spans[slot] = span;
    rebuild(slot);
}

void FocusFrame::setPlace(uint8_t slot, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    if (slot >= kSlots)
    {
        return;
    }
    places[slot][0] = x;
    places[slot][1] = y;
    places[slot][2] = w;
    places[slot][3] = h;
}

void FocusFrame::setFocus(uint8_t slot)
{
    if (slot >= kSlots)
    {
        return;
    }
    focus = slot;
    display.setControlValue(frame, focus);
    display.refreshControl(frame);
}

void FocusFrame::setMultiSelection(uint8_t slotMask)
{
    data.multiSelActiveNum = 0;
    for (uint8_t i = 0; i < kSlots; i++)
    {
        data.multisel[i].isActive = (slotMask >> i) & 1;
        data.multisel[i].frameNum = i;
        if (data.multisel[i].isActive)
        {
            data.multiSelActiveNum++;
        }
    }
    display.refreshControl(frame);
}

void FocusFrame::show()
{
    display.setControlValue(frame, focus);
    display.setControlShow(frame);
    display.refreshControl(frame);
}

void FocusFrame::hide()
{
    display.setControlHide(frame);
    display.refreshControl(frame);
}

void FocusFrame::refresh()
{
    display.refreshControl(frame);
}

} // namespace stc
