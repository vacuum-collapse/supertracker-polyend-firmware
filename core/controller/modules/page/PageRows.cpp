#include "PageRows.h"

#include <string.h>

namespace stc
{

void PageLabelRowData::clear()
{
    for (uint8_t i = 0; i < kMax; i++)
    {
        entry[i].shown = false;
    }
}

uint8_t PageLabelRowData::shownCount() const
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < kMax; i++)
    {
        n += entry[i].shown ? 1 : 0;
    }
    return n;
}

PageLabelRow::PageLabelRow(strControlProperties* properties)
  : cLabel(properties)
{
    rowData = properties ? (PageLabelRowData*)properties->data : nullptr;
    data = nullptr; // cLabel's own data (bitmaps, special fx) is not used
}

void PageLabelRow::update()
{
    if (rowData == nullptr)
    {
        return;
    }
    const uint32_t keepStyle = style;
    const uint32_t* keepColors = colors;
    const char* keepText = text;
    const int16_t keepX = posX, keepY = posY, keepW = width, keepH = height;
    for (uint8_t i = 0; i < PageLabelRowData::kMax; i++)
    {
        const PageLabelRowData::Entry& e = rowData->entry[i];
        if (!e.shown)
        {
            continue;
        }
        posX = e.x;
        posY = e.y;
        width = e.w;
        height = e.h;
        colors = e.colors ? e.colors : keepColors;
        text = e.text ? e.text : "";
        value = 0;
        cLabel::setStyle(e.style);
        cLabel::update();
    }
    posX = keepX;
    posY = keepY;
    width = keepW;
    height = keepH;
    colors = keepColors;
    text = keepText;
    cLabel::setStyle(keepStyle);
}

void PageMeterRowData::clear()
{
    for (uint8_t i = 0; i < kMax; i++)
    {
        entry[i].shown = false;
    }
}

uint8_t PageMeterRowData::shownCount() const
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < kMax; i++)
    {
        n += entry[i].shown ? 1 : 0;
    }
    return n;
}

PageMeterRow::PageMeterRow(strControlProperties* properties)
  : cBar(properties)
{
    rowData = properties ? (PageMeterRowData*)properties->data : nullptr;
    data = nullptr;
}

void PageMeterRow::update()
{
    if (rowData == nullptr)
    {
        return;
    }
    const uint32_t keepStyle = style;
    const uint32_t* keepColors = colors;
    const int keepValue = value;
    const int16_t keepX = posX, keepY = posY, keepW = width, keepH = height;
    for (uint8_t i = 0; i < PageMeterRowData::kMax; i++)
    {
        PageMeterRowData::Entry& e = rowData->entry[i];
        if (!e.shown)
        {
            continue;
        }
        posX = e.x;
        posY = e.y;
        width = e.w;
        height = e.h;
        colors = e.colors ? e.colors : keepColors;
        value = e.value;
        data = &e.bar;
        cBar::setStyle(e.style);
        cBar::update();
    }
    data = nullptr;
    posX = keepX;
    posY = keepY;
    width = keepW;
    height = keepH;
    colors = keepColors;
    value = keepValue;
    cBar::setStyle(keepStyle);
}

} // namespace stc
