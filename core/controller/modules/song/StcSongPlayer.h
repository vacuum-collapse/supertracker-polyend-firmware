#ifndef CONTROLLER_MODULES_SONG_STCSONGPLAYER_H_
#define CONTROLLER_MODULES_SONG_STCSONGPLAYER_H_

#include "model/StcModelConfig.h"

#include "display.h"

#include <stdint.h>

namespace stc
{

// The stock song player control (libs/NewDisplay/songPlayer.cpp: track x slot matrix at x 0..486, track names,
// playhead line, slot list at x 488..698) for a song of up to 1024 slots from the model.
//
// The matrix (stages 2 and 3: track names, blocks, playhead, cell cursor or selection frame) is drawn here (0.1.1): the cells as one
// scaled bitmap and a gap mask, so its display-list cost does not grow with the track count (drawWideCells); the
// stock cSongPlayer code (fillBlocks16, drawTrackNames) is kept for a page without tracks only. The list (stage 1)
// is drawn here with 16-bit numbers in the stock geometry and colours: per row the play / loop icon, the slot
// number (1-based, grey), the pattern number (index + 1) and the pattern name; a bracket left of the rows of the
// host's loop range; the stock scroll bar. The list scrolls without the stock animation.
class StcSongPlayer : public cSongPlayer
{
  public:
    static constexpr uint8_t kRows = 12;   // stock MAX_PATTERNS_VISIBLE / linesCount
    static constexpr uint8_t kTracks = 16; // stock kAllTracks: up to this many tracks the stock column width
    static constexpr uint8_t kNameLen = kPatternNameLen;
    static constexpr uint8_t kMaxCols = 95;   // narrow columns: at least 4 px block + 1 px gap in 476 px
    static constexpr uint8_t kMaxTexels = 96; // columns x texels per column, every layout
    static constexpr uint8_t kNamesPitch = 14; // narrower columns show track numbers instead of rotated names

    // cells of the matrix bitmap
    enum Cell : uint8_t
    {
        kCellEmpty = 0,
        kCellUsed,
        kCellMuted,
        kCellUnknown, // a track past the 32 the host describes in PatternEntry.usedMask
    };

    // Column geometry of the matrix (0.1.1: every track count; up to kTracks the stock 30 px pitch, more tracks
    // narrower columns so that all fit, past kMaxCols a window). The cells are a bitmap with `texels` texels per
    // column drawn with BITMAP_TRANSFORM_A = aRaw (8.8): pixel x of the matrix shows texel (x * aRaw) >> 8, so a
    // column is 256 * texels / aRaw pixels wide (not an integer: widths alternate by one pixel). colX() is the
    // first pixel of a column computed the same way; the last `gap` pixels before the next column are covered by
    // the gap mask.
    struct Layout
    {
        bool wide;       // the bitmap matrix (false only without tracks)
        uint8_t cols;    // columns drawn (all tracks, or a window of kMaxCols)
        uint8_t texels;  // texels per column in the cell bitmap
        uint8_t gap;     // pixels between columns
        uint16_t aRaw;   // BITMAP_TRANSFORM_A
        bool names;      // rotated track names (else numbers every few columns)
    };
    static void layoutFor(uint16_t tracks, Layout& l);
    static int16_t colX(const Layout& l, uint16_t col); // first pixel of a column from the matrix's left edge

    enum Icon : uint8_t
    {
        kIconNone = 0,
        kIconPlay,
        kIconLoop,
    };

    struct Row
    {
        uint16_t slot;          // absolute
        uint16_t patternNumber; // 0 = unknown pattern
        uint8_t icon;
        bool inLoop, loopFirst, loopLast;
        char name[kNameLen + 1];
    };

    // everything the control draws; `base` is what cSongPlayer reads (first member)
    struct Data
    {
        player_data_t base;
        localList_t list;
        uint8_t isEditMode;
        uint8_t songData[kRows];      // 1..rows: index + 1 into the masks below
        uint8_t normalMask[kRows];    // tracks 0..7 of the window
        uint8_t midiMask[kRows];      // tracks 8..15 of the window
        uint8_t normalMute[8];
        uint8_t midiMute[8];
        char normalNames[8][kTrackNameLen + 1];
        char midiNames[8][kTrackNameLen + 1];

        uint16_t total;   // slots in the song
        uint16_t top;     // first visible slot
        uint8_t rows;     // visible rows
        int16_t selectedRow; // -1 = the selection is not visible
        Row row[kRows];

        // the narrow matrix (lay.wide)
        Layout lay;
        uint16_t colStart;     // track of column 0
        uint16_t tracksTotal;
        int16_t cursorCol;     // the matrix cursor's column (-1 = not visible)
        // the frame drawn on the matrix: the selection rectangle (or the cursor cell), clipped to what is visible:
        // columns selCol0..selCol1 of the window, visible rows selRow0..selRow1; selRow0 < 0 = nothing to draw
        int16_t selCol0, selCol1, selRow0, selRow1;
        uint8_t cells[kRows][kMaxCols];
        uint8_t colMuted[kMaxCols];
        const char* colName[kMaxCols];
    };

    explicit StcSongPlayer(strControlProperties* properties = nullptr);

    virtual void update() override;
    virtual void update2() override;
    virtual void update3() override;
    virtual void setData(void* data) override;

    // initialises `d` (pointers between its members); call once before setControlData
    static void initData(Data& d);

  private:
    void fillBlocks16();
    void drawWideCells();
    void drawWideNames();
    uint16_t cellColor565(uint8_t cell) const;
    Data* songData = nullptr;
};

} // namespace stc

#endif /* CONTROLLER_MODULES_SONG_STCSONGPLAYER_H_ */
