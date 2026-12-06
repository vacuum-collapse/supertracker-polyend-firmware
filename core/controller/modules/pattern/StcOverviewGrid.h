#ifndef CONTROLLER_MODULES_PATTERN_STCOVERVIEWGRID_H_
#define CONTROLLER_MODULES_PATTERN_STCOVERVIEWGRID_H_

#include "model/StcPatternView.h"

#include "displayControls.h"

#include <stdint.h>

namespace stc
{

// What the overview control draws (the Pattern screen fills it, PatternView.cpp buildOverview()). Columns are
// relative to the first visible track; row slot s holds pattern row cursorRow - lay.cursorSlot + s.
struct OverviewGridData
{
    static constexpr uint8_t kCols = kOverviewMaxTracks;
    static constexpr uint8_t kSlots = kOverviewMaxSlots;

    OverviewLayout lay;
    uint16_t firstTrack; // absolute track of column 0
    uint16_t length;     // rows of the pattern (slots of rows outside it stay blank)
    int16_t cursorRow;   // the pattern row in the cursor slot
    int16_t cursorCol;   // the cursor's column; -1 = not in view
    int16_t selCol0, selCol1; // the selection rectangle's columns clipped to the view; selCol0 < 0 = none
    int16_t selRow0, selRow1; // and its pattern rows
    int16_t playRow;     // the playhead's pattern row; -1 = none
    uint8_t linesPerBeat; // rows of a beat: every linesPerBeat-th row is shaded
    uint8_t frameColor;  // stock selectColor: 0 red (edit), 1 green, 2 white
    uint8_t muted[kCols];
    char head[kCols][kOverviewHeadText + 1]; // header text (model/StcPatternView overviewHeader)
    uint8_t note[kSlots][kCols];             // OverviewNote byte of the step in that slot (NONE: empty / unknown)

    // the glyph atlas in RAM_G, set by StcOverviewGrid::prepare()
    bool atlasValid;
    uint32_t atlasAddr;
};

// The Pattern screen's overview (firmware 0.1.7): the 16-track view with every track of the song (up to 32) side by
// side. Same parts as the stock grid (libs/NewDisplay/tracker.cpp) in the same colours (patternTrackerColors): the
// row-number columns, shaded beat rows, track lines, header tags (muted tracks dark), the playhead band, the cursor
// cell's fill and frame, the selection, the bottom shadow; rows scroll under the cursor row in the middle.
//
// Cells: the note of each step as text in the largest of three fonts whose three characters fit the track
// (model/StcPatternView overviewLayout: 17 px up to 18 tracks, 14 px up to 24, 12 px up to 32), dashes for an empty
// step, OFF / CUT in grey, a small bar for a step with an instrument / effect but no note, '+' behind a note with
// more note columns; muted tracks dimmed. Narrower tracks than text fits would get a rounded block per step.
//
// One bitmap per cell: prepare() composes an atlas of the 128 note names, the same with '+' and the few other cell
// images from the font's glyphs (decompressed from flash once per layout) and writes it to RAM_G; update() then
// draws every cell with a single VERTEX2II, so the display list is 4 bytes per cell whatever the text (32 tracks x
// 18 rows: 2.3 KB) and does not grow with the content.
class StcOverviewGrid : public cDisplayControl
{
  public:
    explicit StcOverviewGrid(strControlProperties* properties = nullptr);
    virtual ~StcOverviewGrid() {}
    virtual void update() override;
    virtual void setStyle(uint32_t style) override { this->style = style; }
    virtual void setText(const char* text) override { this->text = text; }
    virtual void setValue(int value) override { this->value = value; }
    virtual void setColors(const uint32_t* colors) override { this->colors = colors; }
    virtual void setData(void* data) override { gridData = (OverviewGridData*)data; }

    // Makes the atlas of d.lay available in RAM_G (sets d.atlasAddr / atlasValid). Call outside the display-list
    // building (the module's update), before refreshing the control. Returns false when a new atlas cannot be
    // written yet: the buffer it would go to may still be on screen (the previous one was not drawn yet); call again
    // on a later pass. True when written or nothing changed.
    static bool prepare(OverviewGridData& d);
    // Forget what was written (a screen start: RAM_G may have been reused).
    static void invalidate();

  private:
    OverviewGridData* gridData = nullptr;
};

} // namespace stc

#endif /* CONTROLLER_MODULES_PATTERN_STCOVERVIEWGRID_H_ */
