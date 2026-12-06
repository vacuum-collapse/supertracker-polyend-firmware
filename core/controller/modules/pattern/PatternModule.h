#ifndef CONTROLLER_MODULES_PATTERN_PATTERNMODULE_H_
#define CONTROLLER_MODULES_PATTERN_PATTERNMODULE_H_

#include "PatternDebug.h"
#include "StcOverviewGrid.h"

#include "model/StcModel.h"
#include "model/StcPatternView.h"
#include "ui/ModuleBase.h"
#include "ui/popups/StepPopup.h"

#include "commonControls.h"
#include "list.h"
#include "trackerControl.h"

#include <stddef.h>
#include <stdint.h>

namespace stc
{

// The Pattern screen (package FW-C): the stock pattern editor (core/interface/patternEditor, STOCK_UI_REFERENCE
// Part C) on the host's pattern window. Layout from gPatternEdit.cpp, grid = the stock cTracker; every edit goes
// to the host (local optimistic STEP_WRITE for single cells, RANGE_OP / PATTERN_OP / TRACK_OP / FILL otherwise).
//
// Files: PatternModule.cpp (life cycle, input routing, update), PatternEdit.cpp (navigation, edits, transport,
// actions), PatternView.cpp (grid, title bar, soft-button labels, pad LEDs), PatternFill.cpp (the Fill popup).
// State a test can read: patternGrid (the cTracker display struct) and patternDebug (PatternDebug.h).
class PatternModule : public ModuleBase
{
  public:
    virtual void initDisplayControls() override;
    virtual void start(uint32_t options) override;
    virtual void stop() override;
    virtual void update() override;

    // input (called by the static handlers in PatternModule.cpp)
    void onSoftButton(uint8_t button, uint8_t state);
    void onEncoder(int16_t value);
    void onArrow(uint8_t button);
    void onRightRelease(); // re-arms TRACK_OP NEXT_AT_END (0.1.4)
    void onColumnKey(uint8_t column, uint8_t state);
    void onPatternKey(uint8_t state);
    void onShift(uint8_t state);
    void onRec(uint8_t state);
    void onPlay();
    void onInsert();
    void onDelete();
    void onCopy();
    void onPad(uint8_t pad, uint8_t state);

    enum EditColumn : uint8_t
    {
        kNote = 0,
        kInstr = 1,
        kFx1 = 2,
        kFx2 = 3,
    };

  private:
    struct Rect
    {
        uint16_t t0, t1, r0, r1; // inclusive, absolute tracks
    };

    // ---- PatternModule.cpp ----
    void readModel();
    void applyCursorSet();
    void applyEditModeSet();          // EDIT_MODE_SET (protocol 1.2, firmware 0.1.2)
    void setEditMode(bool on);        // what the Rec key does (also for EDIT_MODE_SET)
    bool liveTakeRunning(uint32_t now); // a live take started here (Rec + Play) still runs
    void followPlayhead();
    void updateWindow();
    void updateOverviewRequest(); // VIEW_OVERVIEW for the tracks the overview shows (0.1.6)
    void reportCursor();
    void updatePopupTimers();
    void publishDebug();

    // ---- PatternEdit.cpp: navigation ----
    void previousStep();
    void nextStep();
    void previousTrack();
    void nextTrack();
    void reportNextAtEnd(bool edge, bool shift); // Right on the last track: TRACK_OP NEXT_AT_END (0.1.4)
    void focusOnActual();
    void moveCursorByStep(int extra = 0);
    void moveCursorByStepParallel();
    void touchCursor(); // a local move: CURSOR, grid, LEDs, title
    bool isMultiSelection() const { return selectState == 2; }
    bool isMultiSelectionOnOneLine() const;
    Rect selectionRect() const; // the selection, or the cursor cell
    uint8_t columnBits(uint8_t col) const;
    uint8_t heldElementBits(bool* held);
    uint16_t trackTotal() const;
    uint16_t patternLength() const;

    // ---- PatternEdit.cpp: values ----
    uint8_t gesture(uint32_t key);
    void changeValue(int16_t value);
    void changeSingle(int16_t value);
    void changeRange(int16_t value);
    CellWrite cursorWrite(uint8_t setBits, uint8_t clearBits = 0) const;
    const Cell* cursorCell() const;
    uint8_t fxTypeAtCursor(uint8_t fxColumn) const;
    void editPad(uint8_t pad, uint8_t state);
    void auditionPad(uint8_t pad, uint8_t state);
    void releasePadNote(uint8_t pad);
    void sendRange(RangeOp op, const Rect& r, uint8_t columns, int16_t arg1, int16_t arg2, uint8_t g);
    bool writeSelection(const CellWrite& proto);
    void pumpSelectionWrite();
    void closePopup(bool commit);
    void openPopup(uint8_t col);

    // ---- PatternEdit.cpp: pattern parameters (held soft buttons 0..2, Pattern key) ----
    void changePattern(int16_t delta);
    void neighbourPattern(int8_t dir);
    void changeLength(int16_t delta);
    void setLength(int16_t length);
    void changeStep(int16_t delta);
    void setStep(int16_t step);
    void placePad(uint8_t pad);
    uint16_t shownLength() const;
    uint8_t shownStep() const;
    int patternIndex() const;

    // ---- PatternEdit.cpp: actions ----
    void pageAction(uint8_t button);
    void undoRedo(bool undo);
    bool playing() const;
    void stopHere();
    void updateStop(uint32_t now);
    static constexpr uint32_t kStopPendingMs = 1000; // a STOP the host has not confirmed after this: playing again
    static constexpr uint32_t kStopGuardMs = 500;    // CURSOR_SET to another row ignored this long after a stop
    static constexpr uint32_t kLiveTakeStartMs = 2000; // LIVE_RECORD / PUNCH_IN sent: the host shows PLAYING|RECORDING
                                                       // within this, else the take did not start

    // ---- PatternView.cpp ----
    void buildGrid();
    void refreshGrid();          // the grid of the view on show: cTracker, or the overview (0.1.6)
    void buildOverview();
    void showGridControl();      // shows the control of the view (cTracker or the overview), hides the other
    void hideGridControls();
    uint16_t muteBank() const;   // first track of the 8 the Shift mute / arm labels cover
    void showDefaultScreen();
    void refreshTitle(bool force);
    void showPageLabels();
    void showPage1Labels();
    void showPage2Labels();
    void showPage3Labels();
    void refreshParamLabels(bool force);
    void showMuteLabels();
    void showArmLabels();
    void setLabel(uint8_t i, const char* top, const char* bottom);
    void activateLabelsBorder();
    void focusOnPattern();
    void unfocusPattern();
    void lightUpPads();
    void setViewMode(uint8_t param);
    void changeViewMode(uint8_t param);
    uint8_t visibleColumns() const { return view.tracks(); } // 4, 8, 16 (0.1.5) or 32 (overview, 0.1.6)
    void hideMainScreen();

    // ---- PatternFill.cpp ----
    void openFill();
    void closeFill(bool apply);
    void showFill();
    void fillButton(uint8_t place);
    void fillChange(int16_t value, bool roll);
    void fillPad(uint8_t pad);
    void fillMovePlace(int8_t dir);
    bool fillPlaceValid(int8_t place) const;
    void refreshFillWhere();
    void refreshFillDensity();
    void refreshFillParam();
    void refreshFillType();
    void refreshFillFrom();
    void refreshFillTo();
    void fillValueText(int16_t value, char* out, size_t n) const;
    void fillRange(int16_t* lo, int16_t* hi) const;
    int fillBarValue(int16_t value) const;
    void activateFillBorder();
    uint8_t fillIndex() const;
    void fillArrow(bool up);
    void scalesChanged();

    // ---- controls ----
    StepPopup popup;
    hControl gridControl = -1;
    hControl overviewControl = -1; // StcOverviewGrid (0.1.6)
    hControl frameControl = -1;
    hControl label[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl bgLabel = -1;
    // fill popup (gPatternEdit.cpp initDisplayControls)
    hControl fillTypeList = -1;  // param1PopupListControl, place 3
    hControl fillParamList = -1; // param2PopupListControl, place 2
    hControl fillWhereList = -1; // param3PopupListControl, place 0
    hControl fillInstrFromList = -1;
    hControl fillInstrToList = -1;
    hControl fillFromBar = -1;    // val1PopupBar, place 4
    hControl fillToBar = -1;      // val2PopupBar, place 5
    hControl fillDensityBar = -1; // val3PopupBar, place 1
    hControl fillCancelBar = -1;
    hControl fillApplyBar = -1;
    hControl fillTitleLabel = -1;
    hControl fillBgLabel = -1;

    strFrameData frameData;
    strLabelData labelDataRed;
    strLabelData labelDataGreen;
    strLabelData labelDataMore;
    strList fillWhereData, fillTypeData, fillParamData, fillInstrFromData, fillInstrToData, fillEmptyData;

    // label texts (cLabel keeps the pointers)
    char topText[8][24];
    char bottomText[8][24];
    char titleText[48];
    char wideNames[strTrackerPattern::kTrackCount][kWideNameChars + 1]; // track headers of the 16-track view
    char rightText[48];
    char fillText1[16], fillText2[16], fillDensityText[16], fillFxTypeText[4];

    // ---- state ----
    uint16_t curTrack = 0;
    uint16_t curRow = 0;
    uint8_t column = kNote;
    uint16_t firstVisible = 0;
    uint16_t gridBase = 0; // absolute track of patternGrid.track[0] = the window asked for
    bool windowAsked = false;

    bool selecting = false; // stock isSelectingNow
    uint8_t selectState = 1;
    bool selectColumn = false;
    uint16_t selStartTrack = 0, selEndTrack = 0, selStartRow = 0, selEndRow = 0;

    // pause on the stop row (0.1.1): Play while playing sent STOP and put the cursor on the playhead's row
    // chord entry on one step (0.1.1): pads of the chord still held, the step and the gesture of its first note
    uint64_t stepChordHeld = 0;
    uint16_t stepChordTrack = 0, stepChordRow = 0;
    uint8_t stepChordGesture = 0;

    bool stopPending = false; // STOP sent, the host's TRANSPORT still says playing: playing() is false already
    uint32_t stopMs = 0;      // when the local stop was sent (or the stopped TRANSPORT arrived)
    uint16_t stopRow = 0;     // the row the cursor was put on
    bool stopGuard = false;   // CURSOR_SET to another row within kStopGuardMs of stopMs is ignored

    bool editMode = false;
    // a live take started on the device (LIVE_RECORD / PUNCH_IN sent, 0.1.2): runs while TRANSPORT says
    // PLAYING|RECORDING; EDIT_MODE_SET is ignored meanwhile
    bool liveTake = false;
    bool liveTakeSeen = false; // the host's TRANSPORT showed the take
    uint32_t liveTakeMs = 0;
    bool cursorFromHost = false; // the next CURSOR reports a cursor the host set (no CURSOR_SET guard)
    bool nextAtEndArmed = true;  // Right released since the last TRACK_OP NEXT_AT_END (0.1.4: once per real press)
    bool micVol = false;
    bool toggledMicVolOnPress = false;
    PatternView view; // stock patternViewMode / selectedParams / viewChanged, the 16-track view (0.1.5), overview (0.1.6)
    bool overviewShown = false;    // the overview control is the one shown (else cTracker)
    bool overviewAsked = false;    // a VIEW_OVERVIEW with tracks is in force
    uint16_t overviewAskStart = 0;
    uint8_t overviewAskCount = 0;
    uint8_t overviewAtlasWaits = 0; // StcOverviewGrid::prepare() refused (the previous atlas not drawn yet)
    uint16_t lastMuteBank = 0xFFFF;
    int8_t selectedPlace = -1;
    uint8_t page = 0;
    uint8_t shiftMode = 0; // 0 normal labels, 1 mute labels, 2 arm labels

    uint8_t stepButtonState[4] = { 0, 0, 0, 0 };
    uint32_t stepButtonTime[4] = { 0, 0, 0, 0 };
    bool dontShowPopups = false;
    bool wasNotesEditBefore = false;
    uint8_t previousColumn = kNote;
    uint8_t popupColumn = kNote;

    uint8_t jogGesture = 0;
    uint32_t jogKey = 0;
    uint32_t jogMs = 0;
    uint8_t lastFxType = 0;
    uint16_t copyHeight = 1;
    bool undoScrolled = false;

    int16_t pendingLength = -1;
    int16_t pendingStep = -1;
    uint32_t pendingMs = 0;

    uint8_t padNote[48];
    uint16_t padInstr[48];
    uint8_t padsHeld = 0;
    uint8_t chordIndex = 0;
    bool chordActive = false;

    // a write into a selection larger than one STEP_WRITE: sent in chunks as the link has room (one gesture)
    struct SelectionWrite
    {
        bool active;
        CellWrite proto;
        Rect rect;
        uint16_t patternId;
        uint16_t t, r; // next cell
        uint8_t gesture;
    } selWrite = {};

    bool gridDirty = true;
    bool labelsDirty = true;
    bool ledsDirty = true;
    bool titleDirty = true;
    bool cursorDirty = false;
    uint32_t lastGridMs = 0;
    uint32_t blinkMs = 0;
    uint8_t blinkState = 0;
    uint16_t lastWindowPattern = 0xFFFF;
    uint16_t lastWindowLength = 0;
    uint8_t lastTransportFlags = 0;
    uint16_t lastTransportRow = 0xFFFF;
    uint16_t lastTransportPattern = 0xFFFF;
    uint16_t lastQueued = 0xFFFF;
    uint16_t lastProjectFlags = 0;

    // fill popup data (stock cPatternEditor::fillData: one set per column, two more for the MicVol view)
    struct FillData
    {
        uint8_t where;
        uint8_t type;
        uint8_t param; // notes: scale index (0 = none); FX: FX table index
        int16_t from, to;
        uint8_t density[7];
    };
    FillData fillData[6];
    bool fillOpen = false;
    bool fillInit = false;
    int8_t fillPlace = 0;
};

extern PatternModule patternModule;
extern OverviewGridData overviewGrid; // what the overview control draws (0.1.6)

} // namespace stc

#endif /* CONTROLLER_MODULES_PATTERN_PATTERNMODULE_H_ */
