#include "StcSongPlayer.h"

#include "FT812.h"
#include "config.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

// stock songPlayer.cpp geometry
static constexpr int16_t kListWidth = 210;
static constexpr int16_t kListTop = 62; // below posY
static constexpr int16_t kRowH = 27;
// the matrix (stock fillBlocks): x posX + 5 .. + 476, rows of 23 px every 27 px from posY + 64
static constexpr int16_t kMatrixMargin = 5;
static constexpr int16_t kMatrixW = 476;
static constexpr int16_t kMatrixTop = 64;
static constexpr int16_t kBlockH = 23;
static constexpr int16_t kRowPitch = 27;

// The narrow matrix's bitmaps live in RAM_G above everything the display uses: fonts and bitmaps below 150000,
// the control slots 150000 .. 150000 + 65 * 8 KB = 682480 (README "Display rules"); the stock image viewer area
// (670000 ..) is not used by this build. Two cell bitmaps (written alternately: the one the shown frame uses is
// never overwritten) of at most kRows x kMaxTexels RGB565 texels, and two gap masks (L1, one line of 476 px).
static constexpr uint32_t kRamBase = 1000000;
static constexpr uint32_t kCellBufBytes = StcSongPlayer::kRows * StcSongPlayer::kMaxTexels * 2; // 2304
static constexpr uint16_t kGapStride = (kMatrixW + 31) / 32 * 4;                                 // 60
static constexpr uint32_t kGapBase = kRamBase + 2 * kCellBufBytes;
static_assert(kGapBase + 2 * 64 <= 1048576, "RAM_G is 1 MB");

namespace
{
uint8_t cellBuf = 0;
bool cellValid[2] = { false, false };
uint32_t cellHash[2] = { 0, 0 };
uint8_t gapBuf = 0;
bool gapValid[2] = { false, false };
uint32_t gapHash[2] = { 0, 0 };

inline void mix(uint32_t& h, uint32_t v)
{
    for (uint8_t i = 0; i < 4; i++)
    {
        h ^= (v >> (8 * i)) & 0xFF;
        h *= 16777619u;
    }
}

inline uint16_t rgb565(uint32_t c)
{
    return (uint16_t)((((c >> 19) & 0x1F) << 11) | (((c >> 10) & 0x3F) << 5) | ((c >> 3) & 0x1F));
}

inline uint32_t blend(uint32_t a, uint32_t b) // halfway between two 0xRRGGBB colours
{
    return (((a >> 1) & 0x7F7F7F) + ((b >> 1) & 0x7F7F7F));
}
} // namespace

void StcSongPlayer::layoutFor(uint16_t tracks, Layout& l)
{
    memset(&l, 0, sizeof(l));
    if (tracks == 0)
    {
        return;
    }
    l.wide = true;
    if (tracks <= kTracks)
    {
        // the stock geometry (fillBlocks: 26 px blocks, 4 px gaps, 30 px pitch): 1024 / 34 = 30.1 px per column,
        // the same width whatever the track count, as stock
        l.cols = (uint8_t)tracks;
        l.texels = 4;
        l.gap = 4;
        l.aRaw = 34;
        l.names = true;
        return;
    }
    l.cols = tracks > kMaxCols ? kMaxCols : (uint8_t)tracks;
    l.texels = l.cols <= 24 ? 4 : (l.cols <= 48 ? 2 : 1);
    uint16_t rough = kMatrixW / l.cols;
    l.gap = rough >= 16 ? 3 : (rough >= 8 ? 2 : 1);
    // the widest columns that fit: colX(cols) - gap <= kMatrixW
    uint32_t num = 256u * l.texels * l.cols;
    uint32_t span = (uint32_t)(kMatrixW + l.gap);
    l.aRaw = (uint16_t)((num + span - 1) / span);
    while (colX(l, l.cols) - l.gap > kMatrixW)
    {
        l.aRaw++;
    }
    l.names = (256u * l.texels) / l.aRaw >= kNamesPitch;
}

int16_t StcSongPlayer::colX(const Layout& l, uint16_t col)
{
    if (!l.wide || l.aRaw == 0)
    {
        return 0;
    }
    // the first pixel x with (x * aRaw) >> 8 >= col * texels
    return (int16_t)(((uint32_t)col * l.texels * 256u + l.aRaw - 1) / l.aRaw);
}

StcSongPlayer::StcSongPlayer(strControlProperties* properties)
  : cSongPlayer(properties)
{
}

void StcSongPlayer::initData(Data& d)
{
    memset(&d, 0, sizeof(d));
    d.list.start = 0;
    d.list.length = 0;
    d.list.linesCount = kRows;
    d.list.data = d.songData;
    d.list.names = nullptr;
    d.list.icon.useSpecialIcons = 0;

    d.base.songLength = 0;
    d.base.songData = d.songData;
    d.base.isEditMode = &d.isEditMode;
    d.base.isListActive = 1;
    d.base.list = &d.list;
    d.base.normalTracksCount = 0;
    d.base.midiTracksCount = 0;
    d.base.normalPatternsBitmask = d.normalMask;
    d.base.midiPatternsBitmask = d.midiMask;
    d.base.normalTracksMute = d.normalMute;
    d.base.midiTracksMute = d.midiMute;
    d.base.normalTracksNames = &d.normalNames[0][0];
    d.base.midiTracksNames = &d.midiNames[0][0];
    d.base.normalTracksNamesBuffLen = kTrackNameLen + 1;
    d.base.midiTracksNamesBuffLen = kTrackNameLen + 1;
    d.base.progress.trackPreview = 255;
    d.selectedRow = -1;
    d.selRow0 = -1;
}

void StcSongPlayer::setData(void* data)
{
    songData = (Data*)data;
    if (songData != nullptr)
    {
        // the stock part keeps its list position at 0: the rows given to it are the visible ones
        songData->list.start = 0;
        cSongPlayer::setData(&songData->base);
        textListPos = 0;
    }
}

void StcSongPlayer::update()
{
    // background and header: stock cSongPlayer::update()
    if (style & controlStyleBackground)
    {
        API_COLOR(colors[3]);
        API_LINE_WIDTH(16);
        API_BEGIN(RECTS);
        API_VERTEX2F(posX, posY);
        API_VERTEX2F(posX + width, posY + height);
        API_END();

        API_BLEND_FUNC(SRC_ALPHA, ZERO);
        if (style & controlStyleBottomShadow)
        {
            API_SAVE_CONTEXT();
            uint16_t grad_y = posY + height - 10;
            uint16_t grad_h = 12;
            API_SCISSOR_XY(posX, grad_y);
            API_SCISSOR_SIZE(width + 1, grad_h);
            API_CMD_GRADIENT(0, grad_y, colors[3], 0, grad_y + grad_h, 0x0);
            API_RESTORE_CONTEXT();
        }
        API_BLEND_FUNC(SRC_ALPHA, ONE_MINUS_SRC_ALPHA);
    }

    const strFont* listFont = &fonts[0];

    API_COLOR(colors[0]);
    API_CMD_TEXT(600, posY + 30, listFont->handle, OPT_CENTERY | OPT_CENTERX, "Pattern");

    if (songData == nullptr)
    {
        return;
    }
    Data& d = *songData;

    int16_t listX = (posX + width) - kListWidth;
    int16_t listY = posY + kListTop;
    int16_t listH = height - 30;
    bool scroll = d.total > kRows;
    uint16_t barW = scroll ? kListWidth - 13 : kListWidth - 6;

    // selection frame: white = list not focused, red = edit mode, green = navigation
    if (d.selectedRow >= 0 && d.selectedRow < d.rows)
    {
        int16_t x = listX + 3;
        int16_t y = listY + d.selectedRow * kRowH;
        if (d.base.isListActive == 0)
        {
            API_COLOR(colors[1]);
        }
        else if (d.isEditMode)
        {
            API_COLOR(colors[5]);
        }
        else
        {
            API_COLOR(colors[9]);
        }
        API_LINE_WIDTH(kRedFrameWidth);
        API_BEGIN(LINE_STRIP);
        API_VERTEX2F(x, y);
        API_VERTEX2F(x + barW, y);
        API_VERTEX2F(x + barW, y + kRowH);
        API_VERTEX2F(x, y + kRowH);
        API_VERTEX2F(x, y);
        API_END();
    }

    // loop range bracket, left of the rows
    API_COLOR(colors[2]);
    API_LINE_WIDTH(16);
    API_BEGIN(LINES);
    for (uint8_t i = 0; i < d.rows; i++)
    {
        const Row& r = d.row[i];
        if (!r.inLoop)
        {
            continue;
        }
        int16_t y0 = listY + i * kRowH + (r.loopFirst ? 5 : 0);
        int16_t y1 = listY + (i + 1) * kRowH - (r.loopLast ? 5 : 0);
        API_VERTEX2F(listX + 1, y0);
        API_VERTEX2F(listX + 1, y1);
        if (r.loopFirst)
        {
            API_VERTEX2F(listX + 1, y0);
            API_VERTEX2F(listX + 5, y0);
        }
        if (r.loopLast)
        {
            API_VERTEX2F(listX + 1, y1);
            API_VERTEX2F(listX + 5, y1);
        }
    }
    API_END();

    API_SAVE_CONTEXT();
    API_SCISSOR_XY(listX, listY);
    API_SCISSOR_SIZE(barW, kRowH * kRows);

    int16_t textX = listX + 7;
    char number[8];
    for (uint8_t i = 0; i < d.rows; i++)
    {
        const Row& r = d.row[i];
        int16_t y = listY + kRowH / 2 + i * kRowH;

        if (r.icon != kIconNone)
        {
            uint8_t idx = displayPlayIcon + (r.icon == kIconLoop ? 1 : 0);
            API_COLOR(colors[0]);
            API_BITMAP_SOURCE(bitmaps[idx].address);
            API_BITMAP_LAYOUT(bitmaps[idx].format, bitmaps[idx].linestride, bitmaps[idx].height);
            API_BITMAP_SIZE(NEAREST, BORDER, BORDER, bitmaps[idx].width, bitmaps[idx].height);
            API_BEGIN(BITMAPS);
            API_VERTEX2F(textX - 3, y - bitmaps[idx].height / 2 + 1);
            API_END();
        }

        // slot number (grey, right-aligned), pattern number, name
        snprintf(number, sizeof(number), "%02u", (unsigned)(r.slot + 1));
        API_COLOR(colors[2]);
        API_CMD_TEXT(textX + 41, y, listFont->handle, OPT_CENTERY | OPT_RIGHTX, number);

        API_COLOR(colors[0]);
        if (r.patternNumber > 0)
        {
            snprintf(number, sizeof(number), "%u", (unsigned)r.patternNumber);
        }
        else
        {
            snprintf(number, sizeof(number), "?");
        }
        API_CMD_TEXT(textX + 48, y, listFont->handle, OPT_CENTERY, number);
        API_CMD_TEXT(textX + 80, y, listFont->handle, OPT_CENTERY, r.name);
    }

    API_RESTORE_CONTEXT();

    // scroll bar (stock)
    if (scroll)
    {
        int16_t lines = d.rows;
        int16_t yBase = d.total + kRows - lines;
        int16_t yLength = (listH - 46) * kRows / yBase;
        uint16_t maxTop = d.total - kRows;
        int16_t yPos = listY + 6 + (int32_t)d.top * ((listH - 46) - yLength) / (maxTop > 0 ? maxTop : 1);

        API_COLOR(colors[6]);
        API_LINE_WIDTH(kRedFrameWidth);
        API_BEGIN(RECTS);
        API_VERTEX2F(listX + (kListWidth - 6), listY + 4);
        API_VERTEX2F(listX + (kListWidth - 3), (listY + listH) - 42);
        API_END();

        API_COLOR(colors[2]);
        API_LINE_WIDTH(kRedFrameWidth);
        API_BEGIN(LINES);
        API_VERTEX2F(listX + (kListWidth - 5), yPos);
        API_VERTEX2F(listX + (kListWidth - 5), yPos + yLength);
        API_VERTEX2F(listX + (kListWidth - 4), yPos);
        API_VERTEX2F(listX + (kListWidth - 4), yPos + yLength);
        API_END();
    }
}

void StcSongPlayer::update2()
{
    if (songData != nullptr && songData->lay.wide)
    {
        drawWideNames();
        return;
    }
    cSongPlayer::update2();
}

uint16_t StcSongPlayer::cellColor565(uint8_t cell) const
{
    switch (cell)
    {
        case kCellUsed: return rgb565(colors[1]);
        case kCellMuted: return rgb565(colors[7]);
        case kCellUnknown: return rgb565(blend(colors[8], colors[3])); // dimmer than an empty cell
        default: return rgb565(colors[8]);
    }
}

// Stage 2 of the narrow matrix: rotated names (the stock drawTrackNames glyph by glyph, with the rotation set
// once for all columns and the text cut at the top of the header), or the numbers of every few tracks when the
// columns are too narrow for names (the cursor track's name is then in the title bar, SongModule).
void StcSongPlayer::drawWideNames()
{
    const Data& d = *songData;
    const Layout& L = d.lay;
    const int16_t x0 = posX + kMatrixMargin;
    uint32_t last = 0xFFFFFFFF;

    if (L.names)
    {
        const strFont* f = &fonts[4];
        API_SAVE_CONTEXT();
        API_BITMAP_HANDLE(f->handle);
        API_BEGIN(BITMAPS);
        API_BITMAP_SIZE(NEAREST, BORDER, BORDER, f->height, f->height);
        API_CMD_LOADIDENTITY();
        API_CMD_TRANSLATE(65536 * (f->height / 2), 65536 * (f->height / 2));
        API_CMD_ROTATE(270 * 65536 / 360);
        API_CMD_TRANSLATE(65536 * (-f->height / 2), 65536 * (-f->height / 2));
        API_CMD_SETMATRIX();
        API_BEGIN(BITMAPS);
        for (uint8_t c = 0; c < L.cols; c++)
        {
            const char* text = d.colName[c];
            if (text == nullptr || text[0] == 0)
            {
                continue;
            }
            uint32_t colour = d.colMuted[c] ? colors[4] : colors[0];
            if (colour != last)
            {
                API_COLOR(colour);
                last = colour;
            }
            int16_t left = colX(L, c);
            int16_t w = colX(L, c + 1) - L.gap - left;
            int16_t x = x0 + left + w / 2 - f->height / 2;
            int16_t y = posY + 42;
            // a name taller than the header is shortened: spaces and lower-case vowels after the first letter
            // dropped ("Track 13" -> "Trck13"), then cut at the top
            char shortName[kTrackNameLen + 1];
            int16_t tall = 0;
            for (uint8_t i = 0; text[i] != 0; i++)
            {
                uint8_t ch = (uint8_t)text[i];
                tall += (ch < 148 ? f->data[ch] : 0) + 1;
            }
            if (tall > 42)
            {
                uint8_t n = 0;
                for (uint8_t i = 0; text[i] != 0 && n < kTrackNameLen; i++)
                {
                    char ch = text[i];
                    if (i > 0 && (ch == ' ' || ch == 'a' || ch == 'e' || ch == 'i' || ch == 'o' || ch == 'u'))
                    {
                        continue;
                    }
                    shortName[n++] = ch;
                }
                shortName[n] = 0;
                text = shortName;
            }
            for (uint8_t i = 0; text[i] != 0 && y >= posY; i++)
            {
                uint8_t ch = (uint8_t)text[i];
                if (ch >= 32 && x >= 0)
                {
                    API_VERTEX2II(x, y, f->handle, ch);
                }
                if (ch < 148)
                {
                    y -= f->data[ch] + 1;
                }
            }
        }
        API_END();
        API_RESTORE_CONTEXT();
        return;
    }

    // numbers: every k-th track, k so that the labels do not touch
    const strFont* f = &fonts[0];
    uint16_t pitch10 = (uint16_t)((2560u * L.texels) / L.aRaw); // column pitch in 1/10 px
    static const uint8_t kSteps[] = { 1, 2, 4, 5, 10, 20 };
    uint8_t k = 20;
    for (uint8_t step : kSteps)
    {
        if (step * pitch10 >= 220)
        {
            k = step;
            break;
        }
    }
    char number[6];
    for (uint8_t c = 0; c < L.cols; c++)
    {
        uint16_t track = d.colStart + c;
        if ((track + 1) % k != 0)
        {
            continue;
        }
        uint32_t colour = d.colMuted[c] ? colors[4] : colors[0];
        if (colour != last)
        {
            API_COLOR(colour);
            last = colour;
        }
        int16_t left = colX(L, c);
        int16_t w = colX(L, c + 1) - L.gap - left;
        snprintf(number, sizeof(number), "%u", (unsigned)(track + 1));
        API_CMD_TEXT(x0 + left + w / 2, posY + 48, f->handle, OPT_CENTERX | OPT_CENTERY, number);
    }
}

// Stage 3 of the narrow matrix: the cells as one RGB565 bitmap of kRows lines (one texel line per song row,
// `texels` texels per column) scaled across the matrix with BITMAP_TRANSFORM_A and drawn 23 px high per row
// (REPEAT of the one line), the gaps between columns as an L1 mask in the background colour on top, then the
// cell cursor and the playhead line. Display-list cost: about 30 words + one vertex per row, whatever the number
// of tracks (the stock rectangles cost 2 words per cell). The bitmap is written (CMD_MEMWRITE in this stage's
// command list) only when its content changed, into the buffer the shown frame does not use.
void StcSongPlayer::drawWideCells()
{
    Data& d = *songData;
    const Layout& L = d.lay;
    const int16_t x0 = posX + kMatrixMargin;
    const int16_t y0 = posY + kMatrixTop;
    const uint8_t rows = d.rows;
    const uint16_t texW = (uint16_t)(L.cols * L.texels);
    const uint16_t stride = (uint16_t)((texW * 2 + 3) & ~3u);
    const int16_t drawW = colX(L, L.cols) - L.gap;

    if (rows > 0 && texW > 0)
    {
        DisplayDriver* drv = display.getDisplayDriver();

        // cells
        uint32_t h = 2166136261u;
        mix(h, stride);
        mix(h, rows);
        mix(h, L.texels);
        mix(h, colors[1]);
        mix(h, colors[7]);
        mix(h, colors[8]);
        mix(h, colors[3]);
        for (uint8_t r = 0; r < rows; r++)
        {
            for (uint8_t c = 0; c < L.cols; c += 4)
            {
                uint32_t v = 0;
                for (uint8_t i = 0; i < 4 && c + i < L.cols; i++)
                {
                    v |= (uint32_t)d.cells[r][c + i] << (8 * i);
                }
                mix(h, v);
            }
        }
        if (!cellValid[cellBuf] || cellHash[cellBuf] != h)
        {
            cellBuf ^= 1;
            uint32_t addr = kRamBase + cellBuf * kCellBufBytes;
            uint32_t bytes = (uint32_t)stride * rows;
            const uint16_t colour[4] = { cellColor565(kCellEmpty), cellColor565(kCellUsed), cellColor565(kCellMuted),
                                         cellColor565(kCellUnknown) };
            API_CMD_MEMWRITE(addr, bytes);
            for (uint8_t r = 0; r < rows; r++)
            {
                for (uint16_t x = 0; x < stride / 2; x += 2)
                {
                    uint16_t a = x < texW ? colour[d.cells[r][x / L.texels] & 3] : 0;
                    uint16_t b = (x + 1) < texW ? colour[d.cells[r][(x + 1) / L.texels] & 3] : 0;
                    drv->WriteData32((uint32_t)a | ((uint32_t)b << 16));
                }
            }
            drv->IncCMDOffset((uint16_t)bytes);
            cellHash[cellBuf] = h;
            cellValid[cellBuf] = true;
        }

        // gap mask: pixel x is a gap when it is one of the `gap` pixels before a column's first pixel
        uint32_t g = 2166136261u;
        mix(g, L.aRaw);
        mix(g, L.texels);
        mix(g, L.gap);
        mix(g, L.cols);
        if (!gapValid[gapBuf] || gapHash[gapBuf] != g)
        {
            gapBuf ^= 1;
            API_CMD_MEMWRITE(kGapBase + gapBuf * 64, kGapStride);
            uint8_t bits[kGapStride];
            memset(bits, 0, sizeof(bits));
            for (uint16_t c = 1; c < L.cols; c++)
            {
                int16_t first = colX(L, c);
                for (int16_t x = first - L.gap; x < first; x++)
                {
                    if (x >= 0 && x < kMatrixW)
                    {
                        bits[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
                    }
                }
            }
            for (uint16_t i = 0; i < kGapStride; i += 4)
            {
                drv->WriteData32((uint32_t)bits[i] | ((uint32_t)bits[i + 1] << 8) | ((uint32_t)bits[i + 2] << 16) |
                                 ((uint32_t)bits[i + 3] << 24));
            }
            drv->IncCMDOffset(kGapStride);
            gapHash[gapBuf] = g;
            gapValid[gapBuf] = true;
        }

        API_SAVE_CONTEXT();
        API_COLOR(0xFFFFFF);
        API_BITMAP_HANDLE(0);
        API_BITMAP_SOURCE(kRamBase + cellBuf * kCellBufBytes);
        API_BITMAP_LAYOUT(RGB565, stride, 1);
        API_BITMAP_LAYOUT_H(0, 0);
        API_BITMAP_SIZE(NEAREST, BORDER, REPEAT, drawW, kBlockH);
        API_BITMAP_SIZE_H(0, 0);
        API_BITMAP_TRANSFORM_A(L.aRaw);
        API_BITMAP_TRANSFORM_B(0);
        API_BITMAP_TRANSFORM_C(0);
        API_BITMAP_TRANSFORM_D(0);
        API_BITMAP_TRANSFORM_E(256);
        API_BITMAP_TRANSFORM_F(0);
        API_BEGIN(BITMAPS);
        for (uint8_t r = 0; r < rows; r++)
        {
            API_VERTEX2II(x0, y0 + r * kRowPitch, 0, r);
        }
        API_END();

        API_COLOR(colors[3]);
        API_BITMAP_SOURCE(kGapBase + gapBuf * 64);
        API_BITMAP_LAYOUT(L1, kGapStride, 1);
        API_BITMAP_SIZE(NEAREST, BORDER, REPEAT, drawW, rows * kRowPitch - (kRowPitch - kBlockH));
        API_BITMAP_TRANSFORM_A(256);
        API_BEGIN(BITMAPS);
        API_VERTEX2II(x0, y0, 0, 0);
        API_END();
        API_RESTORE_CONTEXT();
    }

    // cell cursor or selection rectangle (stock drawSelection colour and width): one frame whatever its size, so
    // the display-list cost is constant at every track count
    const player_data_t& b = d.base;
    if (b.selection.isActive && d.selRow0 >= 0 && d.selRow0 <= d.selRow1 && d.selRow1 < rows && d.selCol0 >= 0 &&
        d.selCol0 <= d.selCol1 && d.selCol1 < L.cols)
    {
        int16_t x = x0 + colX(L, d.selCol0);
        int16_t x1 = x0 + colX(L, d.selCol1 + 1) - L.gap;
        int16_t y = y0 + d.selRow0 * kRowPitch;
        int16_t y1 = y0 + d.selRow1 * kRowPitch + kBlockH;
        API_COLOR(colors[5]);
        API_LINE_WIDTH(kRedFrameWidth);
        API_BEGIN(LINE_STRIP);
        API_VERTEX2F(x, y);
        API_VERTEX2F(x1, y);
        API_VERTEX2F(x1, y1);
        API_VERTEX2F(x, y1);
        API_VERTEX2F(x, y);
        API_END();
    }

    // playhead line (stock drawProgressLine over the drawn width)
    if (b.progress.isPlaying && b.progress.currentSongPosition < rows && b.progress.patternLength > 0)
    {
        API_BLEND_FUNC(SRC_ALPHA, ZERO);
        API_COLOR(*b.isEditMode == 1 ? colors[5] : colors[9]);
        API_LINE_WIDTH(kRedFrameWidth);
        API_BEGIN(LINES);
        int16_t y = y0 + b.progress.currentSongPosition * kRowPitch +
                    (int16_t)(b.progress.positionInPattern * (kBlockH / (float)b.progress.patternLength) + 0.5f);
        API_VERTEX2F(x0, y);
        API_VERTEX2F(x0 + drawW, y);
        API_END();
        API_BLEND_FUNC(SRC_ALPHA, ONE_MINUS_SRC_ALPHA);
    }
}

// Stage 3: the stock blocks (cSongPlayer::fillBlocks, same geometry and colours) with a colour command only where
// the colour changes. Stock sends COLOR before every block; with 16 tracks x 12 rows that is 768 bytes of the 8 KB
// display list, and a dialog over a full matrix did not fit (the frame was cut, the dialog text missing).
void StcSongPlayer::update3()
{
    if (songData != nullptr && songData->lay.wide)
    {
        drawWideCells();
        return;
    }
    if (controlData->songData != nullptr && controlData->normalPatternsBitmask != nullptr && controlData->midiPatternsBitmask != nullptr)
    {
        fillBlocks16();
    }
    drawProgressLine();
}

void StcSongPlayer::fillBlocks16()
{
    static constexpr int16_t kBlocksWidth = 486, kMargin = 5, kSpacing = 4, kBlockH = 23;
    static constexpr uint16_t kBlockW = ((kBlocksWidth - kMargin * 2) - ((kAllTracks - 1) * kSpacing)) / kAllTracks;

    API_LINE_WIDTH(kRedFrameWidth);
    API_BEGIN(RECTS);

    int rowsVisible = controlData->songLength > textListPos ? controlData->songLength - textListPos : 0;
    if (rowsVisible > kRows)
    {
        rowsVisible = kRows;
    }
    selectionCalcInit = 0;
    const int tracks = controlData->normalTracksCount + controlData->midiTracksCount;
    uint32_t last = 0;
    bool any = false;
    auto color = [&](uint32_t c) {
        if (!any || c != last)
        {
            API_COLOR(c);
            last = c;
            any = true;
        }
    };

    for (int row = 0; row < rowsVisible; row++)
    {
        uint8_t entry = controlData->songData[textListPos + row] - 1;
        uint16_t data = controlData->normalPatternsBitmask[entry] | controlData->midiPatternsBitmask[entry] << 8;
        uint16_t y = posY + row * (kBlockH + kSpacing) + 64;
        for (int track = 0; track < tracks; track++)
        {
            uint16_t x = posX + kMargin + track * (kBlockW + kSpacing);
            if (!(data & (1 << track)))
            {
                color(colors[8]);
                API_VERTEX2F(x, y);
                API_VERTEX2F(x + kBlockW, y + kBlockH);
            }
            else
            {
                bool muted = track < controlData->normalTracksCount ? controlData->normalTracksMute[track]
                                                                    : controlData->midiTracksMute[track - controlData->normalTracksCount];
                color(muted ? colors[7] : colors[1]);
                API_VERTEX2F(x, y + 1);
                API_VERTEX2F(x + kBlockW - 1, y + kBlockH - 1);
            }
            calculateSelection(row, track, x, y, x + kBlockW, y + kBlockH);
        }
    }

    API_END();
    drawSelection();
}

} // namespace stc
