#include "PageListControl.h"

#include "FT812.h"
#include "display.h"

#include "link/StcProtocolGen.h"

#include <string.h>

namespace stc
{

static constexpr int16_t kRowHeight = 27; // stock cList h_row
static constexpr uint8_t kFrameWidth = 32; // stock kRedFrameWidth (list.cpp draws the selection box with it)

PageListControl::PageListControl(strControlProperties* properties)
  : cDisplayControl(controlIdList, 1)
{
    colorsCount = 7;
    colors = display.getTheme().activeListColors;
    if (properties == nullptr)
    {
        return;
    }
    colors = (properties->colors == nullptr) ? colors : properties->colors;
    posX = properties->x;
    posY = properties->y;
    value = properties->value;
    width = properties->w;
    height = properties->h;
    setStyle(properties->style);
    setData(properties->data);
}

void PageListControl::setStyle(uint32_t style)
{
    this->style = style;
    int8_t textFont = FONT_INDEX_FROM_STYLE;
    textFont = (textFont >= 0) ? textFont : 0;
    font = &fonts[textFont];
}

void PageListControl::update()
{
    // background (stock: colours[3], bottom shadow)
    if (style & controlStyleBackground)
    {
        API_COLOR(colors[3]);
        API_LINE_WIDTH(16);
        API_BEGIN(RECTS);
        API_VERTEX2F(posX, posY);
        API_VERTEX2F(posX + width, posY + height);
        API_END();

        if (style & controlStyleBottomShadow)
        {
            API_BLEND_FUNC(SRC_ALPHA, ZERO);
            API_SAVE_CONTEXT();
            uint16_t grad_y = posY + height - 10;
            uint16_t grad_h = 12;
            API_SCISSOR_XY(posX, grad_y);
            API_SCISSOR_SIZE(width + 1, grad_h);
            API_CMD_GRADIENT(0, grad_y, colors[3], 0, grad_y + grad_h, 0x0);
            API_RESTORE_CONTEXT();
            API_BLEND_FUNC(SRC_ALPHA, ONE_MINUS_SRC_ALPHA);
        }
    }

    if (rows == nullptr)
    {
        return;
    }

    const bool scrollBar = rows->total > rows->lines;
    const int16_t top = posY + 4;
    int16_t boxW = width - (scrollBar ? 13 : 6);
    uint8_t n = rows->rows < PageListRows::kMaxRows ? rows->rows : PageListRows::kMaxRows;

    // selection box (stock: colours[0])
    if (rows->selected >= 0 && rows->selected < n)
    {
        int16_t x = posX + 3;
        int16_t y = top + rows->selected * kRowHeight;
        API_COLOR(colors[0]);
        API_LINE_WIDTH(kFrameWidth);
        API_BEGIN(LINE_STRIP);
        API_VERTEX2F(x, y);
        API_VERTEX2F(x + boxW, y);
        API_VERTEX2F(x + boxW, y + kRowHeight);
        API_VERTEX2F(x, y + kRowHeight);
        API_VERTEX2F(x, y);
        API_END();
        API_LINE_WIDTH(8);
    }

    API_SAVE_CONTEXT();
    API_SCISSOR_XY(posX, top);
    API_SCISSOR_SIZE(boxW, kRowHeight * rows->lines);

    const Theme& theme = display.getTheme();
    const int16_t textX = posX + 13;
    const int16_t rightX = posX + boxW - 6;

    for (uint8_t i = 0; i < n; i++)
    {
        const int16_t y = top + kRowHeight / 2 + i * kRowHeight;
        const uint8_t f = rows->flags[i];
        const bool selected = i == rows->selected;

        uint32_t colour = selected ? colors[5] : colors[4];
        if (f & PageListRows::kRowLoading)
        {
            colour = theme.inactiveLabelsColors[0];
        }
        else if (f & ItemFlags::MARKED)
        {
            colour = colors[5] != colors[4] ? colors[5] : theme.red;
            if (!selected)
            {
                colour = theme.red;
            }
        }
        else if (f & ItemFlags::PLAYING)
        {
            colour = theme.green;
        }
        else if ((f & ItemFlags::DIM) && !selected)
        {
            colour = theme.inactiveLabelsColors[0];
        }

        // right text first: the left text is cut where it starts
        const int16_t rx = (f & ItemFlags::CHECKED) ? rightX - 14 : rightX;
        int16_t leftLimit = rx - textX;
        const char* right = rows->right[i];
        if (right != nullptr && right[0] != 0 && !(f & PageListRows::kRowLoading))
        {
            uint16_t rw = getTextWidth(font, right, (uint16_t)strlen(right));
            if (rw > (uint16_t)(boxW / 2))
            {
                rw = boxW / 2;
            }
            API_COLOR(colour);
            uint16_t rlen = getMaxTextLengthThatFitSpecificWidth(font, right, rw + 1);
            API_CMD_TEXT(rx, y, font->handle, OPT_RIGHTX | OPT_CENTERY, right, rlen ? rlen : 1);
            leftLimit -= rw + 8;
        }

        API_COLOR(colour);
        int16_t x = textX;
        if (f & ItemFlags::CHECKED)
        {
            // a dot at the right end of the row (the right text, if any, moves left of it)
            API_POINT_SIZE(4 * 16);
            API_BEGIN(FTPOINTS);
            API_VERTEX2F(rightX - 2, y);
            API_END();
        }
        if (rows->numbered)
        {
            char number[12];
            uint32_t idx = rows->top + i + 1;
            int k = 0;
            char rev[11];
            int m = 0;
            do
            {
                rev[m++] = (char)('0' + idx % 10);
                idx /= 10;
            } while (idx && m < 10);
            while (m)
            {
                number[k++] = rev[--m];
            }
            number[k++] = '.';
            number[k] = 0;
            API_CMD_TEXT(x, y, font->handle, OPT_CENTERY, number, k);
            x += getTextWidth(font, number, k) + 5;
        }
        if ((f & ItemFlags::FOLDER) && !(f & PageListRows::kRowLoading))
        {
            API_CMD_TEXT(x, y, font->handle, OPT_CENTERY, "/", 1);
            x += getTextWidth(font, "/", 1) + 1;
        }
        const char* t = rows->text[i];
        if (t != nullptr && t[0] != 0)
        {
            int16_t avail = leftLimit - (x - textX);
            if (avail > 4)
            {
                uint16_t len = getMaxTextLengthThatFitSpecificWidth(font, t, avail);
                if (len > 0)
                {
                    API_CMD_TEXT(x, y, font->handle, OPT_CENTERY, t, len);
                }
            }
        }
    }

    API_RESTORE_CONTEXT();

    // scroll bar (stock: track colours[6], thumb colours[2])
    if (scrollBar && rows->total > 0)
    {
        int16_t trackH = height - 14;
        int32_t thumbH = ((int32_t)trackH * rows->lines) / (int32_t)rows->total;
        if (thumbH < 6)
        {
            thumbH = 6;
        }
        uint32_t maxTop = rows->total - rows->lines;
        uint32_t t = rows->top < maxTop ? rows->top : maxTop;
        int16_t y = posY + 6 + (int16_t)(((uint64_t)t * (uint32_t)(trackH - thumbH)) / (maxTop ? maxTop : 1));

        API_COLOR(colors[6]);
        API_LINE_WIDTH(16);
        API_BEGIN(RECTS);
        API_VERTEX2F(posX + (width - 6), posY + 4);
        API_VERTEX2F(posX + (width - 3), (posY + height) - 10);
        API_END();

        API_COLOR(colors[2]);
        API_LINE_WIDTH(8);
        API_BEGIN(LINES);
        API_VERTEX2F(posX + (width - 5), y);
        API_VERTEX2F(posX + (width - 5), y + thumbH);
        API_VERTEX2F(posX + (width - 4), y);
        API_VERTEX2F(posX + (width - 4), y + thumbH);
        API_END();
    }
}

} // namespace stc
