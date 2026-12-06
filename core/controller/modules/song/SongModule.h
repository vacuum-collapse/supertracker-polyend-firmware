#ifndef CONTROLLER_MODULES_SONG_SONGMODULE_H_
#define CONTROLLER_MODULES_SONG_SONGMODULE_H_

#include "StcSongPlayer.h"

#include "ui/FocusFrame.h"
#include "ui/ModuleBase.h"
#include "ui/SoftButtonBar.h"

#include <stdint.h>

namespace stc
{

// Song screen (package FW-D): the stock Song editor (core/interface/songEditor, STOCK_UI_REFERENCE Part D) on the
// host's song (model.song, PATTERNS, TRACKS, PROJECT, TRANSPORT). Every edit is a SONG_OP / TRANSPORT_OP /
// PATTERN_OP / COMMAND; the screen redraws from what the host sends back.
//
// Places (stock): 0 = track x slot matrix (edit mode only: a cell cursor, Shift + arrows extend a rectangular
// selection; Copy / Shift + Copy / Delete = SONG_RANGE_OP COPY / PASTE / CLEAR, protocol 1.3), 1 = slot list, 2 = tempo. Soft buttons: Play Pattern, Play Song, Undo, Add Slot (Shift: Add
// Empty Slot), Delete Slot, Pattern -/+ (double arrow over 5-6, Shift = 10), Tempo (focus, then tap tempo).
// Rec = edit mode (local). Song key on this screen = momentary tempo focus (reported with reportScreenAgain).
class SongModule : public ModuleBase
{
  public:
    virtual void initDisplayControls() override;
    virtual void start(uint32_t options) override;
    virtual void stop() override;
    virtual void update() override;
    virtual void onSessionChanged(bool active) override;
    virtual void overlayClosed() override;

    // input handlers (static stock-style functions forward here)
    void softButton(uint8_t button, uint8_t state);
    void jog(int16_t value);
    void arrow(uint8_t button);
    void playKey();
    void recKey();
    void deleteKey();
    void insertKey();
    void copyKey();
    void shiftKey(uint8_t state);
    void songKey(uint8_t state);

    enum Place : uint8_t
    {
        kPlaceMatrix = 0,
        kPlaceList = 1,
        kPlaceTempo = 2,
    };

  private:
    // actions
    void playPatternAction(); // soft button 0 / Shift + Play
    void playSongAction();    // soft button 1 / Play
    void moveSelection(int32_t delta, bool clampStep);
    void setSelection(int32_t slot);
    void changePattern(int16_t delta);
    void changeTempo(int32_t tenths);
    void tapTempo();
    void tapTempoUpdate();
    void tapTempoEnd();
    void setPlace(uint8_t place);
    void moveMatrix(int16_t dTrack);
    void matrixArrow(uint8_t button, bool shift);
    void clearMatrixSelection();
    // the matrix rectangle: the selection, else the cursor cell (slots s0..s1, tracks t0..t1, inclusive)
    void matrixRect(uint16_t& s0, uint16_t& t0, uint16_t& s1, uint16_t& t1) const;

    // drawing
    void refreshAll();
    void refreshList();
    void refreshLabels();
    void refreshTempo();
    void refreshFocus();
    void fillPlayerData();
    void ensureVisible();
    bool followingPlayhead() const;
    int32_t playingSlot(uint8_t& icon) const;

    uint16_t songLength() const;

    StcSongPlayer::Data playerData;
    hControl songPlayer = -1;
    hControl tempoBar = -1;
    SoftButtonBar bar;
    FocusFrame frame;

    uint8_t place = kPlaceList;
    uint8_t lastPlace = kPlaceList;
    bool editMode = false;
    uint16_t selected = 0;
    uint16_t top = 0;
    uint16_t trackStart = 0; // first track of the matrix window
    uint16_t windowCols = StcSongPlayer::kTracks; // columns the matrix shows (fillPlayerData)
    char trackLabel[40] = { 0 };                   // the title's right label (refreshTrackLabel)
    void refreshTrackLabel();
    uint16_t cursorTrack = 0;
    // matrix selection (stock song_selection_t): the anchor corner; the other corner is the cursor (selected,
    // cursorTrack). Started by Shift + an arrow, ended by an arrow without Shift and by leaving the matrix.
    bool matrixSel = false;
    uint16_t anchorSlot = 0;
    uint16_t anchorTrack = 0;

    // SONG_OP SELECT, coalesced (at most every 50 ms, the last one always sent)
    bool selectPending = false;
    uint32_t lastSelectMs = 0;
    uint32_t localMoveMs = 0;
    bool localMoved = false;
    bool adoptHostSelection = false;
    bool hostSelectionDeferred = false; // a SONG selection held back by a local move, taken after the guard
    int32_t lastFollowSlot = -1;

    // tap tempo (stock tapTempo_*): local count for the "TAP n/4" label, the host computes the tempo
    uint8_t tapCount = 0;
    bool tapActive = false;
    uint32_t tapStartMs = 0;

    // Song key (stock functSwitchModeSong)
    bool pressedSongButton = false;
    bool exitOnButtonRelease = false;

    uint8_t playLabelState = 0xFF;
    bool listDirty = false;
    uint32_t lastPlayerRefreshMs = 0;

    char tempoText[16];
    char tapText[12];
};

extern SongModule songModule;

} // namespace stc

#endif /* CONTROLLER_MODULES_SONG_SONGMODULE_H_ */
