#include "StcOverviewGrid.h"

#include "link/StcProtocolGen.h"
#include "model/StcFormat.h"

#include "FT812.h"
#include "display.h"

#include <string.h>

namespace stc
{

// The atlas lives in RAM_G between the control slots (150000 .. 682480, README "Display rules") and the Song
// screen's matrix bitmaps (1000000 ..): two buffers written alternately, so the one the frame on screen uses is never
// overwritten. A cell is 3 characters wide and one font line high, L4 (the fonts' format): at most 30 x 22 px = 330
// bytes. Three sets of cells (a VERTEX2II names cell 0..127 of the bitmap source): the 128 notes, the 128 notes with
// the '+' of a step with more note columns ("C4+"; "C#4" has no room and stays as it is), the special ones.
static constexpr uint32_t kAtlasBase = 700000;
static constexpr uint32_t kAtlasBufBytes = 90000;
static constexpr uint16_t kNoteCells = 128;
static constexpr uint8_t kSets = 3;
enum Special : uint8_t
{
    kCellEmpty = 0, // an empty step: dashes
    kCellOff,       // "OFF"
    kCellCut,       // "CUT"
    kCellBar,       // a small rounded bar: a step with content but no note
    kCellBlock,     // a rounded block as wide as the cell (the block tier)
    kSpecialCells
};
static constexpr uint16_t kMaxCellW = 30, kMaxCellH = 22;
static constexpr uint16_t kMaxCellBytes = (kMaxCellW / 2) * kMaxCellH;
static_assert(kAtlasBase >= 682480 && kAtlasBase + 2 * kAtlasBufBytes <= 1000000, "free RAM_G");
static_assert((uint32_t)(2 * kNoteCells + kSpecialCells) * kMaxCellBytes <= kAtlasBufBytes, "atlas size");

// the stock grid's geometry (libs/NewDisplay/tracker.cpp)
static constexpr int16_t kLeft = kGridRowNumbers;       // x of the first track's line
static constexpr int16_t kRight = 799 - kGridRowNumbers; // x of the line before the right row numbers
static constexpr int16_t kSplitX = 300;                  // cells right of x 511 are drawn translated by this

namespace
{
uint8_t curBuf = 1;      // the buffer of the last write
bool written = false;    // some atlas was written since the last invalidate()
uint32_t curKey = 0;     // what it holds
bool drawnLatest = true; // update() has drawn from the buffer of the last write
uint32_t drawnFrame = 0; // displayStats.frames when it did

struct CellGeom
{
    uint8_t w, h, stride; // px, px, bytes per line
    uint16_t bytes;       // per cell
};

CellGeom cellGeom(const OverviewLayout& L, const strFont* f)
{
    CellGeom g;
    g.w = (uint8_t)(kOverviewNoteChars * L.advance);
    g.h = (uint8_t)f->height;
    g.stride = (uint8_t)((g.w + 1) / 2);
    g.bytes = (uint16_t)(g.stride * g.h);
    return g;
}

inline uint32_t bufAddr(uint8_t buf)
{
    return kAtlasBase + buf * kAtlasBufBytes;
}

inline uint32_t blend(uint32_t a, uint32_t b) // halfway between two 0xRRGGBB colours
{
    return (((a >> 1) & 0x7F7F7F) + ((b >> 1) & 0x7F7F7F));
}

inline void setPx(uint8_t* cell, const CellGeom& g, int x, int y, uint8_t v) // v 0..15, the brighter one stays
{
    if (x < 0 || y < 0 || x >= g.w || y >= g.h)
    {
        return;
    }
    uint8_t& b = cell[y * g.stride + (x >> 1)];
    const uint8_t old = (x & 1) ? (b & 0x0F) : (b >> 4);
    if (v > old)
    {
        b = (x & 1) ? (uint8_t)((b & 0xF0) | v) : (uint8_t)((b & 0x0F) | (v << 4));
    }
}

// one glyph of the font block (its metrics and bitmaps as in RAM_G) into the cell at x
void blitGlyph(uint8_t* cell, const CellGeom& g, const uint8_t* block, const strFont* f, uint8_t first, char ch, int x)
{
    const uint8_t c = (uint8_t)ch;
    if (c < first || c > 127 || block[c] == 0)
    {
        return;
    }
    // the bitmaps follow the 148 metric bytes, one per character from `first` on (the legacy font block layout)
    const uint8_t* src = block + 148 + (uint32_t)(c - first) * f->linestride * f->height;
    for (uint16_t y = 0; y < f->height; y++)
    {
        const uint8_t* line = src + y * f->linestride;
        for (uint16_t px = 0; px < f->width; px++)
        {
            const uint8_t v = (px & 1) ? (line[px >> 1] & 0x0F) : (line[px >> 1] >> 4);
            if (v)
            {
                setPx(cell, g, x + px, y, v);
            }
        }
    }
}

// a filled rectangle [x0, x1) x [y0, y1) with softened corners
void roundRect(uint8_t* cell, const CellGeom& g, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; y++)
    {
        for (int x = x0; x < x1; x++)
        {
            const bool corner = (x == x0 || x == x1 - 1) && (y == y0 || y == y1 - 1);
            setPx(cell, g, x, y, corner ? 5 : 15);
        }
    }
}

// up to three characters from the cell's left edge. tight (the small tier): a '#' and the octave behind it move
// 1 px closer each, so a sharp note is 19 px of ink instead of 21 and keeps a gap to the next track
void text3(uint8_t* cell, const CellGeom& g, const uint8_t* block, const strFont* f, uint8_t first, const char* s,
           uint8_t advance, bool tight)
{
    const bool sharp = tight && s[0] && s[1] == '#';
    for (uint8_t i = 0; i < kOverviewNoteChars && s[i]; i++)
    {
        blitGlyph(cell, g, block, f, first, s[i], i * advance - (sharp ? i : 0));
    }
}

void specialCell(uint8_t* cell, const CellGeom& g, const uint8_t* block, const strFont* f, uint8_t first,
                 const OverviewLayout& L, uint8_t which)
{
    // the middle of the text's ink: the glyph lines are centred on the font line
    const int mid = g.h / 2;
    switch (which)
    {
        // the small tier: two dashes under a note's two characters, so the tracks stay apart
        case kCellEmpty: text3(cell, g, block, f, first, L.tier == kOverviewSmall ? "--" : "---", L.advance, false); break;
        case kCellOff: text3(cell, g, block, f, first, "OFF", L.advance, false); break;
        case kCellCut: text3(cell, g, block, f, first, "CUT", L.advance, false); break;
        case kCellBar:
        {
            // where a two-character note would be, the height of a third of the capitals
            const int h = L.tier == kOverviewLarge ? 5 : 4;
            roundRect(cell, g, 1, mid - h / 2, 2 * L.advance - 2, mid - h / 2 + h);
            break;
        }
        case kCellBlock:
        {
            // from 2 px right of the track's line to 2 px before the next one, 3 px free above and below in the row
            int w = L.pitch - 3;
            if (w > g.w)
            {
                w = g.w;
            }
            const int half = (L.rowPitch - 7) / 2;
            roundRect(cell, g, 0, mid - half, w, mid + half + 1);
            break;
        }
        default: break;
    }
}

// glyphs of a stock font from (x, y), inside an open BEGIN(BITMAPS) with the font's handle set
void glyphs(const strFont* f, int16_t x, int16_t y, const char* s, uint8_t count = 255)
{
    for (; *s && count; s++, count--)
    {
        uint8_t ch = (uint8_t)*s;
        if (ch > 127)
        {
            continue;
        }
        if (f->data[ch] && x >= 0 && x <= 799 && y >= 0 && y <= 479)
        {
            if (x > 511 || y > 511)
            {
                API_CELL(ch);
                API_VERTEX2F(x, y);
            }
            else
            {
                API_VERTEX2II(x, y, f->handle, ch);
            }
        }
        x += f->data[ch];
    }
}

// a row number as the stock grid prints it (font 0: 7 px per digit, 6 after a hundreds digit), left-aligned at x
void rowNumber(const strFont* f, int16_t x, int16_t y, uint16_t n)
{
    char t[2] = { 0, 0 };
    bool lead = false;
    if (n >= 100)
    {
        t[0] = (char)('0' + (n / 100) % 10);
        glyphs(f, x, y, t);
        x += 6;
        lead = true;
    }
    if (n >= 10 || lead)
    {
        t[0] = (char)('0' + (n / 10) % 10);
        glyphs(f, x, y, t);
        x += 7;
    }
    t[0] = (char)('0' + n % 10);
    glyphs(f, x, y, t);
}

// RECTS cover [x, x1) x [y, y1) here (VERTEX_FORMAT 0, LINE_WIDTH 16)
inline void rect(int16_t x, int16_t y, int16_t x1, int16_t y1)
{
    API_VERTEX2F(x, y);
    API_VERTEX2F(x1, y1);
}

// what a cell shows: which atlas image in which colour
struct CellLook
{
    uint8_t set;   // 0 notes, 1 notes with '+', 2 special cells; 0xFF nothing
    uint8_t image; // the cell in that set
    uint8_t color; // index into the pass colours below
};
enum PassColor : uint8_t
{
    kColEmpty = 0,
    kColNote,
    kColOff,
    kColOther,
    kColMuted,
    kColMarked,
    kPassColors
};

CellLook lookOf(uint8_t v, bool muted, bool marked, uint8_t tier)
{
    const bool blocks = tier == kOverviewBlocks;
    CellLook k;
    k.set = 2;
    if (v <= 127 || (v >= (uint8_t)OverviewNote::EXTRA && v <= (uint8_t)OverviewNote::EXTRA_MAX))
    {
        if (blocks)
        {
            k.image = kCellBlock;
        }
        else
        {
            k.set = v > 127 ? 1 : 0;
            k.image = v & 127;
        }
        k.color = kColNote;
    }
    else if (v == (uint8_t)OverviewNote::OFF || v == (uint8_t)OverviewNote::CUT)
    {
        k.image = blocks ? kCellBlock : (v == (uint8_t)OverviewNote::OFF ? kCellOff : kCellCut);
        k.color = kColOff;
    }
    else if (v == (uint8_t)OverviewNote::OTHER)
    {
        k.image = kCellBar;
        k.color = kColOther;
    }
    else
    {
        k.image = kCellEmpty;
        k.set = blocks ? 0xFF : 2;
        k.color = kColEmpty;
    }
    if (marked)
    {
        k.color = kColMarked;
    }
    else if (muted)
    {
        k.color = kColMuted;
    }
    return k;
}
} // namespace

StcOverviewGrid::StcOverviewGrid(strControlProperties* properties)
  : cDisplayControl(controlIdTracker, 1)
{
    colorsCount = 21;
    colors = display.getTheme().patternTrackerColors;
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

void StcOverviewGrid::invalidate()
{
    written = false;
}

bool StcOverviewGrid::prepare(OverviewGridData& d)
{
    const OverviewLayout& L = d.lay;
    if (L.font >= displayFontCount)
    {
        d.atlasValid = false;
        return true;
    }
    const strFont* f = &fonts[L.font];
    const CellGeom g = cellGeom(L, f);
    if (g.bytes == 0 || g.bytes > kMaxCellBytes)
    {
        d.atlasValid = false;
        return true;
    }
    // everything the cell images depend on (the block's size follows the track and row pitch)
    const uint32_t key = (uint32_t)L.font | ((uint32_t)L.advance << 4) | ((uint32_t)L.tier << 8) |
                         ((uint32_t)(L.tier == kOverviewBlocks ? L.pitch : 0) << 12) | ((uint32_t)L.rowPitch << 20);
    if (written && key == curKey)
    {
        d.atlasValid = true;
        d.atlasAddr = bufAddr(curBuf);
        return true;
    }
    // the other buffer may still be on screen until a frame drawn from the last write was composed
    if (written && !(drawnLatest && displayStats.frames > drawnFrame))
    {
        return false;
    }

    const uint8_t* block = display.fontBlock(L.font);
    if (block == nullptr)
    {
        d.atlasValid = false;
        return true;
    }
    uint8_t first = 0;
    while (first < 127 && block[first] == 0)
    {
        first++;
    }
    DisplayDriver* drv = display.getDisplayDriver();
    const uint8_t target = written ? (uint8_t)(curBuf ^ 1) : 0;
    uint8_t cell[kMaxCellBytes];
    for (uint16_t i = 0; i < 2 * kNoteCells + kSpecialCells; i++)
    {
        memset(cell, 0, g.bytes);
        if (i < 2 * kNoteCells)
        {
            char t[5];
            formatNoteCell((uint8_t)(i % kNoteCells), true, i >= kNoteCells, t);
            text3(cell, g, block, f, first, t, L.advance, L.tier == kOverviewSmall);
        }
        else
        {
            specialCell(cell, g, block, f, first, L, (uint8_t)(i - 2 * kNoteCells));
        }
        drv->writeDataRAMG(cell, g.bytes, bufAddr(target) + (uint32_t)i * g.bytes);
    }
    curBuf = target;
    curKey = key;
    written = true;
    drawnLatest = false;
    d.atlasValid = true;
    d.atlasAddr = bufAddr(curBuf);
    return true;
}

void StcOverviewGrid::update()
{
    // background of the whole grid area (cTracker backgroundDivider: colour 1)
    API_COLOR(colors[1]);
    API_LINE_WIDTH(16);
    API_BEGIN(RECTS);
    API_VERTEX2F(posX + 1, posY);
    API_VERTEX2F(width - 2, posY + height - 2);

    if (gridData == nullptr)
    {
        API_END();
        return;
    }
    const OverviewGridData& d = *gridData;
    const OverviewLayout& L = d.lay;
    const uint8_t cols = L.tracks <= OverviewGridData::kCols ? L.tracks : OverviewGridData::kCols;
    const uint8_t slots = L.slots <= OverviewGridData::kSlots ? L.slots : OverviewGridData::kSlots;
    const int16_t rp = L.rowPitch;
    const int16_t gridBottom = (int16_t)(posY + rp * slots);
    const strFont* numFont = &fonts[0];
    const strFont* headFont = &fonts[4];

    // pattern row of a slot, -1 outside the pattern; slot 0 is under the headers and stays blank
    auto rowOf = [&](uint8_t s) -> int {
        const int r = (int)d.cursorRow - (int)L.cursorSlot + (int)s;
        return (s == 0 || r < 0 || r >= (int)d.length) ? -1 : r;
    };
    auto slotY = [&](int s) -> int16_t { return (int16_t)(posY + s * rp); };

    // shaded beat rows
    if (d.length > 1)
    {
        const uint8_t lpb = d.linesPerBeat ? d.linesPerBeat : 4;
        API_COLOR(colors[11]);
        for (uint8_t s = 1; s < slots; s++)
        {
            const int r = rowOf(s);
            if (r >= 0 && r % lpb == 0)
            {
                rect(1, (int16_t)(slotY(s) + 1), 798, (int16_t)(slotY(s) + rp));
            }
        }
    }
    API_END();

    if (style & controlStyleBottomShadow)
    {
        API_SAVE_CONTEXT();
        API_SCISSOR_XY(1, 413);
        API_SCISSOR_SIZE(798, 10);
        API_CMD_GRADIENT(0, 413, colors[1], 0, 423, 0x0);
        API_RESTORE_CONTEXT();
    }

    // the selection rectangle and the cursor cell, in px
    const uint8_t inset = L.tier == kOverviewLarge ? 2 : 1; // frame: from the track's line
    const int16_t frameW = (int16_t)(L.pitch - 2 * inset - 1);
    // the fill under the text: 40 px around the 30 px of text as stock (in the middle of the 8-track view's frame,
    // the whole frame in the 16-track view); tracks narrower than 70 px: the whole frame, no thin gaps beside it
    int16_t fillX = (int16_t)(L.textX - 5), fillW = (int16_t)(kOverviewNoteChars * L.advance + 10);
    if (L.pitch < 70)
    {
        fillX = (int16_t)(inset + (L.tier == kOverviewLarge ? 1 : 0));
        fillW = (int16_t)(L.pitch - inset - fillX);
    }
    const bool hasSel = d.selCol0 >= 0 && d.selCol0 <= d.selCol1 && d.selCol1 < cols && d.selRow0 <= d.selRow1;
    int selSlot0 = 0, selSlot1 = -1; // slots of the selection that are in view
    if (hasSel)
    {
        selSlot0 = (int)d.selRow0 - (int)d.cursorRow + (int)L.cursorSlot;
        selSlot1 = (int)d.selRow1 - (int)d.cursorRow + (int)L.cursorSlot;
    }
    auto marked = [&](uint8_t s, uint8_t c) -> bool {
        if (hasSel && c >= d.selCol0 && c <= d.selCol1 && (int)s >= selSlot0 && (int)s <= selSlot1)
        {
            return true;
        }
        return s == L.cursorSlot && d.cursorCol == (int16_t)c;
    };

    // playhead band (cTracker playHead: the theme's gradient above and below the row, or the row filled)
    if (d.playRow >= 0)
    {
        const int s = (int)d.playRow - (int)d.cursorRow + (int)L.cursorSlot;
        if (s >= 1 && s < slots)
        {
            const int16_t y1 = slotY(s), y2 = (int16_t)(y1 + rp);
            if (style & controlStyleGradient)
            {
                API_SAVE_CONTEXT();
                API_SCISSOR_XY(1, y1 - 11);
                API_SCISSOR_SIZE(798, 11);
                API_CMD_GRADIENT(0, y1 - 11, colors[1], 0, y1, colors[13]);
                API_RESTORE_CONTEXT();
                API_SAVE_CONTEXT();
                API_SCISSOR_XY(1, y2);
                API_SCISSOR_SIZE(798, 11);
                API_CMD_GRADIENT(0, y2, colors[13], 0, y2 + 11, colors[1]);
                API_RESTORE_CONTEXT();
            }
            else
            {
                API_COLOR(colors[13]);
                API_LINE_WIDTH(16);
                API_BEGIN(RECTS);
                API_VERTEX2F(1, y1);
                API_VERTEX2F(799, y2);
                API_END();
            }
        }
    }

    // lines: the row-number columns and one per track (cTracker lines)
    API_COLOR(colors[15]);
    API_LINE_WIDTH(16);
    API_BEGIN(LINES);
    API_VERTEX2F(kLeft, posY);
    API_VERTEX2F(kLeft, gridBottom);
    API_VERTEX2F(kRight, posY);
    API_VERTEX2F(kRight, gridBottom);
    for (uint8_t c = 1; c <= cols; c++)
    {
        const int16_t x = (int16_t)(kLeft + c * L.pitch);
        if (x < kRight - 1)
        {
            API_VERTEX2F(x, posY);
            API_VERTEX2F(x, posY + height);
        }
    }
    API_END();

    // row numbers on both sides (0-based, as the grid's)
    API_SAVE_CONTEXT();
    API_COLOR(colors[16]);
    API_BITMAP_HANDLE(numFont->handle);
    API_BEGIN(BITMAPS);
    for (uint8_t s = 1; s < slots; s++)
    {
        const int r = rowOf(s);
        if (r < 0)
        {
            continue;
        }
        const int16_t y = (int16_t)(slotY(s) + rp / 2 - 1 - numFont->height / 2);
        rowNumber(numFont, 3, y, (uint16_t)r);
        rowNumber(numFont, 799 - 23, y, (uint16_t)r);
    }
    API_END();
    API_RESTORE_CONTEXT();

    // selection and cursor (cTracker selection: the fills under the text, then the frame)
    const uint32_t selColor = d.frameColor == 1 ? colors[17] : (d.frameColor == 2 ? colors[18] : colors[10]);
    API_COLOR(selColor);
    API_LINE_WIDTH(kRedFrameWidth);
    if (hasSel)
    {
        int s0 = selSlot0 < 1 ? 1 : selSlot0, s1 = selSlot1 >= slots ? slots - 1 : selSlot1;
        if (s0 <= s1)
        {
            const int16_t ya = slotY(s0), yb = (int16_t)(slotY(s1) + rp);
            API_BEGIN(RECTS);
            for (int16_t c = d.selCol0; c <= d.selCol1; c++)
            {
                const int16_t x = (int16_t)(kLeft + c * L.pitch + fillX);
                API_VERTEX2F(x, ya + 1);
                API_VERTEX2F(x + fillW - 1, yb - 1);
            }
            API_END();
            const int16_t xa = (int16_t)(kLeft + d.selCol0 * L.pitch + 1);
            const int16_t xb = (int16_t)(kLeft + d.selCol1 * L.pitch + L.pitch - 2);
            API_BEGIN(LINES);
            if (selSlot0 >= 1)
            {
                API_VERTEX2F(xa, ya);
                API_VERTEX2F(xb, ya);
            }
            if (selSlot1 < slots)
            {
                API_VERTEX2F(xb, yb - 1);
                API_VERTEX2F(xa, yb - 1);
            }
            API_VERTEX2F(xb, ya);
            API_VERTEX2F(xb, yb - 1);
            API_VERTEX2F(xa, yb - 1);
            API_VERTEX2F(xa, ya);
            API_END();
        }
    }
    if (d.cursorCol >= 0 && d.cursorCol < cols)
    {
        const int16_t x = (int16_t)(kLeft + d.cursorCol * L.pitch);
        const int16_t y1 = slotY(L.cursorSlot), y2 = (int16_t)(y1 + rp - 1);
        API_BEGIN(RECTS);
        API_VERTEX2F(x + fillX, y1 + 1);
        API_VERTEX2F(x + fillX + fillW - 1, y2 - 1);
        API_END();
        if (!hasSel)
        {
            API_BEGIN(LINE_STRIP);
            API_VERTEX2F(x + inset, y1);
            API_VERTEX2F(x + inset + frameW, y1);
            API_VERTEX2F(x + inset + frameW, y2);
            API_VERTEX2F(x + inset, y2);
            API_VERTEX2F(x + inset, y1);
            API_END();
        }
    }

    // cells: one atlas image each. Passes by image set (a VERTEX2II cell is 0..127), by screen half (x up to 511 in a VERTEX2II; the right part is drawn translated) and by colour.
    if (d.atlasValid && L.font < displayFontCount)
    {
        const strFont* f = &fonts[L.font];
        const CellGeom g = cellGeom(L, f);
        const uint32_t passColor[kPassColors] = {
            colors[6],                                         // empty: the dim note colour of the stock dashes
            colors[2],                                         // a note
            colors[16],                                        // note off / cut
            L.tier == kOverviewBlocks ? blend(colors[4], colors[8]) : colors[4], // other content only: the FX1 colour
            colors[12],                                        // a muted track
            colors[14],                                        // the cursor cell and the selection
        };
        const int16_t cellDy = (int16_t)(rp / 2 - 1 - g.h / 2);
        // what each cell shows, once for all passes
        static CellLook looks[OverviewGridData::kSlots][OverviewGridData::kCols];
        for (uint8_t s = 1; s < slots; s++)
        {
            const bool row = rowOf(s) >= 0;
            for (uint8_t c = 0; c < cols; c++)
            {
                if (row)
                {
                    looks[s][c] = lookOf(d.note[s][c], d.muted[c] != 0, marked(s, c), L.tier);
                }
                else
                {
                    looks[s][c].set = 0xFF;
                }
            }
        }
        API_SAVE_CONTEXT();
        API_BITMAP_HANDLE(0);
        API_BITMAP_LAYOUT(L4, g.stride, g.h);
        API_BITMAP_LAYOUT_H(0, 0);
        API_BITMAP_SIZE(NEAREST, BORDER, BORDER, g.w, g.h);
        API_BITMAP_SIZE_H(0, 0);
        API_BEGIN(BITMAPS);
        for (uint8_t set = 0; set < kSets; set++)
        {
            bool sourceSet = false;
            for (uint8_t half = 0; half < 2; half++)
            {
                bool translated = false;
                for (uint8_t pc = 0; pc < kPassColors; pc++)
                {
                    bool colorSet = false;
                    for (uint8_t c = 0; c < cols; c++)
                    {
                        const int16_t x = (int16_t)(kLeft + c * L.pitch + L.textX);
                        if ((x > 511 - kMaxCellW) != (half == 1))
                        {
                            continue;
                        }
                        for (uint8_t s = 1; s < slots; s++)
                        {
                            const CellLook& k = looks[s][c];
                            if (k.color != pc || k.set != set)
                            {
                                continue;
                            }
                            if (!sourceSet)
                            {
                                API_BITMAP_SOURCE(d.atlasAddr + (uint32_t)set * kNoteCells * g.bytes);
                                sourceSet = true;
                            }
                            if (half == 1 && !translated)
                            {
                                API_VERTEX_TRANSLATE_X((uint32_t)kSplitX * 16);
                                translated = true;
                            }
                            if (!colorSet)
                            {
                                API_COLOR(passColor[pc]);
                                colorSet = true;
                            }
                            const int16_t vx = (int16_t)(half ? x - kSplitX : x);
                            const int16_t vy = (int16_t)(slotY(s) + cellDy);
                            API_VERTEX2II(vx, vy, 0, k.image);
                        }
                    }
                }
                if (translated)
                {
                    API_VERTEX_TRANSLATE_X(0);
                }
            }
        }
        API_END();
        API_RESTORE_CONTEXT();
        if (d.atlasAddr == bufAddr(curBuf))
        {
            drawnLatest = true;
            drawnFrame = displayStats.frames;
        }
    }

    // headers (cTracker tracksNumbers): a tag per track, dark on muted tracks, the text in colour 0
    {
        const int16_t tagH = (int16_t)(L.tier == kOverviewLarge ? 27 : rp + 1);
        const bool centred = L.headMode == kOverviewHeadNumber;
        int16_t textX[OverviewGridData::kCols];
        uint8_t split[OverviewGridData::kCols]; // characters of the first line
        API_LINE_WIDTH(24);
        API_BEGIN(RECTS);
        uint32_t last = 0xFFFFFFFF;
        for (uint8_t c = 0; c < cols; c++)
        {
            const char* t = d.head[c];
            uint8_t n1 = 0;
            while (t[n1] && t[n1] != '\n')
            {
                n1++;
            }
            split[c] = n1;
            uint16_t w = getTextWidth(headFont, t, n1);
            if (t[n1] == '\n')
            {
                const uint16_t w2 = getTextWidth(headFont, t + n1 + 1, (uint16_t)strlen(t + n1 + 1));
                w = w2 > w ? w2 : w;
            }
            const int16_t x = (int16_t)(kLeft + c * L.pitch + 1);
            const int16_t tagW = centred ? (int16_t)(L.pitch - 4) : (int16_t)(w + 2);
            textX[c] = centred ? (int16_t)(x + (tagW - (int16_t)w + 1) / 2) : (int16_t)(x + 3);
            const uint32_t col = d.muted[c] ? colors[12] : colors[19];
            if (col != last)
            {
                API_COLOR(col);
                last = col;
            }
            if (t[0])
            {
                API_VERTEX2F(x, posY);
                API_VERTEX2F(x + tagW, posY + tagH);
            }
        }
        API_END();

        // the names in colour 0 as the stock headers; a number in front of / above a name halfway to the tag's colour
        API_SAVE_CONTEXT();
        API_BITMAP_HANDLE(headFont->handle);
        API_BEGIN(BITMAPS);
        const int16_t lineH = 11; // two lines: the 12 px font's capitals are 9 px
        const int16_t y1 = (int16_t)(posY + 12 * tagH / 27 - headFont->height / 2);
        const int16_t y2 = (int16_t)(posY + (tagH - 2 * lineH) / 2 + 1 + lineH / 2 - headFont->height / 2);
        for (uint8_t pass = 0; pass < 2; pass++)
        {
            uint32_t lastColor = 0xFFFFFFFF;
            for (uint8_t c = 0; c < cols; c++)
            {
                const char* t = d.head[c];
                const bool twoLines = t[split[c]] == '\n';
                uint8_t digits = 0; // the number in front of a name on the same line
                if (!twoLines)
                {
                    while (t[digits] >= '0' && t[digits] <= '9')
                    {
                        digits++;
                    }
                    if (t[digits] != ' ')
                    {
                        digits = 0;
                    }
                }
                const bool dimPart = twoLines || digits > 0;
                if (pass == 0 ? !dimPart : t[0] == 0)
                {
                    continue;
                }
                // a muted track: the stock dark tag; its text in the grey of the "unfocused" colour so the number
                // stays readable (the stock views print it in colour 0 on the dark tag)
                const uint32_t ink = d.muted[c] ? colors[18] : colors[0];
                const uint32_t col = pass == 0 ? blend(ink, d.muted[c] ? colors[12] : colors[19]) : ink;
                if (col != lastColor)
                {
                    API_COLOR(col);
                    lastColor = col;
                }
                if (pass == 0)
                {
                    glyphs(headFont, textX[c], twoLines ? y2 : y1, t, twoLines ? split[c] : digits);
                }
                else if (twoLines)
                {
                    glyphs(headFont, textX[c], (int16_t)(y2 + lineH), t + split[c] + 1);
                }
                else
                {
                    glyphs(headFont, (int16_t)(textX[c] + digits * kOverviewHeadAdvance), y1, t + digits);
                }
            }
        }
        API_END();
        API_RESTORE_CONTEXT();
    }
}

} // namespace stc
