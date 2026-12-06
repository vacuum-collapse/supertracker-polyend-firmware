// Pattern screen: life cycle, input routing and the per-pass update. See PatternModule.h.
#include "PatternModule.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "model/StcEdit.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <string.h>

namespace stc
{

PatternModule patternModule;
PatternDebug patternDebug;
strTrackerPattern patternGrid;
OverviewGridData overviewGrid;

// stock delays before a held column key opens its popup (patternEditor.h kStepNotePopupShowDelay / ...ShowDelay)
static constexpr uint32_t kNotePopupDelayMs = 500;
static constexpr uint32_t kPopupDelayMs = 180;

static const uint16_t framesPlaces[8][4] = {
    { 0 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 1 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 2 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 3 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 4 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 5 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 6 + 1, 423, 800 / 8 - 1, 55 },
    { (800 / 8) * 7 + 1, 423, 800 / 8 - 1, 55 },
};

//==================================================================================================
// handlers (stock style: static functions reaching the module through its global)
static void functSoftButton(uint8_t button, uint8_t state)
{
    patternModule.onSoftButton(button, state);
}
static void functEncoder(int16_t value)
{
    patternModule.onEncoder(value);
}
static void functArrow(uint8_t button)
{
    patternModule.onArrow(button);
}
static void functRight(uint8_t state)
{
    // every state (0.1.4): the release re-arms NEXT_AT_END; a press (and the Interface's auto-repeat, which arrives
    // as a press) is the arrow as before
    if (state == buttonRelease)
    {
        patternModule.onRightRelease();
    }
    else if (state == buttonPress)
    {
        patternModule.onArrow(interfaceButtonRight);
    }
}
static void functNote(uint8_t state)
{
    patternModule.onColumnKey(PatternModule::kNote, state);
}
static void functInstr(uint8_t state)
{
    patternModule.onColumnKey(PatternModule::kInstr, state);
}
static void functFx1(uint8_t state)
{
    patternModule.onColumnKey(PatternModule::kFx1, state);
}
static void functFx2(uint8_t state)
{
    patternModule.onColumnKey(PatternModule::kFx2, state);
}
static void functPattern(uint8_t state)
{
    patternModule.onPatternKey(state);
}
static void functShift(uint8_t state)
{
    patternModule.onShift(state);
}
static void functRec(uint8_t state)
{
    patternModule.onRec(state);
}
static void functPlay()
{
    patternModule.onPlay();
}
static void functInsert()
{
    patternModule.onInsert();
}
static void functDelete()
{
    patternModule.onDelete();
}
static void functCopy()
{
    patternModule.onCopy();
}
static void functPads(uint8_t pad, uint8_t state, int16_t velo)
{
    (void)velo;
    patternModule.onPad(pad, state);
}

//==================================================================================================
void PatternModule::initDisplayControls()
{
    // created first = drawn on top: the step popups cover the grid
    popup.init();

    strControlProperties prop;
    frameData.placesCount = 8;
    frameData.startPlace = 0;
    for (uint8_t i = 0; i < 8; i++)
    {
        frameData.places[i] = &framesPlaces[i][0];
    }
    prop.x = 0;
    prop.y = 0;
    prop.w = 0;
    prop.h = 0;
    prop.style = 0;
    prop.value = 0;
    prop.data = &frameData;
    frameControl = display.createControl<cFrame>(&prop);

    for (uint8_t i = 0; i < 8; i++)
    {
        topText[i][0] = 0;
        bottomText[i][0] = 0;
        strControlProperties prop2;
        prop2.text = topText[i];
        prop2.colors = display.getTheme().activeLabelsColors;
        prop2.style = (controlStyleCenterX | controlStyleFont3 | controlStyleCenterY);
        prop2.x = (800 / 8) * i + (800 / 16);
        prop2.w = 800 / 8 - 6;
        prop2.y = 424;
        prop2.h = 55;
        label[i] = display.createControl<cLabel>(&prop2);
        display.setControlText2(label[i], bottomText[i]);
    }

    strControlProperties prop3;
    prop3.text = nullptr;
    prop3.colors = nullptr;
    prop3.value = 255;
    prop3.style = controlStyleNoTransparency | controlStyleShow;
    prop3.x = 0;
    prop3.w = 800;
    prop3.y = 425;
    prop3.h = 54;
    bgLabel = display.createControl<cBgLabel>(&prop3);

    // ---- fill popup ----
    labelDataRed = strLabelData();
    labelDataRed.line.color = display.getTheme().red;
    labelDataRed.line.x1 = -40;
    labelDataRed.line.y1 = 50;
    labelDataRed.line.x2 = 40;
    labelDataRed.line.y2 = 50;
    labelDataGreen = strLabelData();
    labelDataGreen.line.color = display.getTheme().green;
    labelDataGreen.line.x1 = -40;
    labelDataGreen.line.y1 = 50;
    labelDataGreen.line.x2 = 40;
    labelDataGreen.line.y2 = 50;
    labelDataMore = strLabelData();
    labelDataMore.dotIndicator.count = 3;
    labelDataMore.dotIndicator.current = 0;

    fillEmptyData.start = 0;
    fillEmptyData.length = 0;
    fillEmptyData.linesCount = 13;
    fillEmptyData.data = nullptr;
    fillWhereData = fillTypeData = fillParamData = fillInstrFromData = fillInstrToData = fillEmptyData;

    strControlProperties lp;
    lp.x = (800 / 8) * (1) + 1;
    lp.y = 58;
    lp.w = 800 / 8 - 3;
    lp.h = 140 + 8 * 28;
    lp.colors = nullptr;
    lp.style = controlStyleBackground | (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    lp.data = &fillTypeData;
    fillTypeList = display.createControl<cList>(&lp);
    lp.x = (800 / 8) * (4) + 1;
    lp.data = &fillParamData;
    fillParamList = display.createControl<cList>(&lp);
    lp.x = (800 / 8) * (0) + 1;
    lp.data = &fillWhereData;
    fillWhereList = display.createControl<cList>(&lp);
    lp.x = (800 / 8) * (4) + 1;
    lp.data = &fillInstrFromData;
    fillInstrFromList = display.createControl<cList>(&lp);
    lp.x = (800 / 8) * (5) + 1;
    lp.data = &fillInstrToData;
    fillInstrToList = display.createControl<cList>(&lp);

    lp.data = nullptr;
    lp.x = (800 / 8) * (2) + 1;
    lp.style = controlStyleValue_0_100 | controlStyleBackground |
               (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
               (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
    fillFromBar = display.createControl<cBar>(&lp);
    lp.x = (800 / 8) * (3) + 1;
    fillToBar = display.createControl<cBar>(&lp);
    lp.x = (800 / 8) * (1) + 1;
    fillDensityBar = display.createControl<cBar>(&lp);
    lp.x = (800 / 8) * (6) + 1;
    lp.value = -1;
    fillCancelBar = display.createControl<cBar>(&lp);
    lp.x = (800 / 8) * (7) + 1;
    fillApplyBar = display.createControl<cBar>(&lp);

    lp.value = 0;
    lp.style = (controlStyleCenterY | controlStyleFont4 | controlStyleBackground);
    lp.colors = display.getTheme().topBarLabelColors;
    lp.x = 0;
    lp.y = 28;
    lp.w = 799;
    lp.h = 27;
    fillTitleLabel = display.createControl<cLabel>(&lp);

    lp.style = (controlStyleBackground | controlStyleCenterX | controlStyleNoTransparency);
    lp.colors = display.getTheme().patternFillBgLabelColors;
    lp.x = 400;
    lp.y = 28 + 4;
    lp.w = 800;
    lp.h = 193 + 7 * 28;
    fillBgLabel = display.createControl<cLabel>(&lp);

    // ---- the grid (created last = drawn below everything) ----
    // pattern info setting "Additional info" (stock default): the title bar is shown, the grid starts at y 28
    strControlProperties gp;
    gp.style = controlStyleFont4 | (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0) |
               (display.getTheme().patternEditorPlayheadShadow > 0 ? controlStyleGradient : 0);
    gp.x = 0;
    gp.y = 28;
    gp.w = 800;
    gp.h = 395;
    gp.colors = display.getTheme().patternTrackerColors;
    gp.data = &patternGrid;
    gp.value = view.gridValue();
    // the overview (0.1.7) in the same place and with the same style; one of the two is shown (showGridControl)
    strControlProperties op;
    op.x = 0;
    op.y = 28;
    op.w = 800;
    op.h = 395;
    op.style = gp.style;
    op.colors = display.getTheme().patternTrackerColors;
    op.data = &overviewGrid;
    overviewControl = display.createControl<StcOverviewGrid>(&op);
    gridControl = display.createControl<cTracker>(&gp);
}

void PatternModule::start(uint32_t options)
{
    (void)options;
    StcModel& m = hostModel();

    patternGrid.init();
    patternGrid.showTrackNames = true;
    patternGrid.showPlayhead = false;
    patternGrid.playheadStartTrack = 0;
    patternGrid.playheadEndTrack = 7;

    // transient state
    selectedPlace = -1;
    shiftMode = 0;
    fillOpen = false;
    dontShowPopups = false;
    for (uint8_t i = 0; i < 4; i++)
    {
        stepButtonState[i] = 0;
    }
    for (uint8_t i = 0; i < 48; i++)
    {
        padNote[i] = 0xFF;
        padInstr[i] = 0xFFFF;
    }
    padsHeld = 0;
    stepChordHeld = 0;
    chordActive = false;
    jogGesture = 0;
    pendingLength = -1;
    pendingStep = -1;
    undoScrolled = false;
    stopPending = false;
    stopGuard = false;
    if (lastFxType == 0 || !m.fxByType(lastFxType))
    {
        const FxInfo* f = m.fxAt(0);
        lastFxType = f ? f->type : 0;
    }

    // the window the host serves now (HostLinkGlue asks for tracks 0..15 at session start)
    gridBase = m.window.valid ? m.window.trackStart : 0;
    windowAsked = true;
    if (curTrack >= trackTotal())
    {
        curTrack = trackTotal() ? (uint16_t)(trackTotal() - 1) : 0;
    }
    if (patternLength() && curRow >= patternLength())
    {
        curRow = (uint16_t)(patternLength() - 1);
    }
    selectState = 1;
    selecting = false;
    selectColumn = false;
    // the overview (0.1.7) needs a host with protocol 1.6; a view kept from a session with one falls back to 16
    view.overviewAllowed = m.overviewSupported();
    if (view.overview && !view.overviewAllowed)
    {
        view.overview = false;
        view.wide = true;
    }
    overviewShown = false;
    overviewAsked = false;
    lastMuteBank = 0xFFFF;
    StcOverviewGrid::invalidate();
    focusOnActual();
    updateWindow(); // the visible tracks inside the window before the first grid (16 tracks need all of it)
    updateOverviewRequest();

    // bits set while another screen was shown are stale: redraw from the model
    m.takeDirty(Dirty::PROJECT | Dirty::TRACKS | Dirty::INSTRUMENTS | Dirty::PATTERNS | Dirty::FX | Dirty::PADMAP |
                Dirty::PATTERN_WINDOW | Dirty::PATTERN_ROWS | Dirty::CURSOR_SET);
    // 0.1.2: a CURSOR_SET or EDIT_MODE_SET that came while another screen was shown is applied now, before the
    // first CURSOR (0.1.1 dropped the CURSOR_SET and reported its old cursor first)
    lastWindowPattern = m.window.patternId;
    lastWindowLength = m.window.length;
    nextAtEndArmed = true;
    lastProjectFlags = m.project.flags;

    // input
    for (uint8_t i = interfaceButton0; i <= interfaceButton7; i++)
    {
        ip->setButtonObj(i, functSoftButton);
    }
    ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    ip->setButtonObj(interfaceButtonCopy, buttonPress, functCopy);
    ip->setButtonObj(interfaceButtonInsert, buttonPress, functInsert);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functDelete);
    ip->setButtonObj(interfaceButtonRec, functRec);
    ip->setButtonObj(interfaceButtonShift, functShift);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonRight, functRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functArrow);
    ip->setButtonObj(interfaceButtonNote, functNote);
    ip->setButtonObj(interfaceButtonInstr, functInstr);
    ip->setButtonObj(interfaceButtonColumnFx1, functFx1);
    ip->setButtonObj(interfaceButtonColumnFx2, functFx2);
    ip->setButtonObj(interfaceButtonPattern, functPattern); // the Pattern key is a modifier here
    ip->setPotObj(interfacePot0, functEncoder);
    ip->setPadsGlobal(functPads);

    // draw
    popup.hide();
    gridDirty = labelsDirty = ledsDirty = titleDirty = true;
    buildGrid();
    showDefaultScreen();
    refreshGrid();
    lightUpPads();
    applyCursorSet();
    applyEditModeSet();
    cursorDirty = true;
    cursorFromHost = true; // the screen shown again is not a local move
    reportCursor();
    publishDebug();
    display.synchronizeRefresh();
}

void PatternModule::stop()
{
    StcModel& m = hostModel();
    for (uint8_t pad = 0; pad < 48; pad++)
    {
        releasePadNote(pad);
    }
    if (popup.visible())
    {
        popup.hide();
    }
    fillOpen = false;
    titleBar->show(true);
    padsBacklight.clearGlobalPads(1, 1, 1);
    if (overviewAsked)
    {
        m.viewOverview(0xFFFF, 0, 0); // the overview closes with the screen: the host stops sending PATTERN_NOTES
        overviewAsked = false;
    }
    overviewShown = false;
}

//==================================================================================================
// input routing
void PatternModule::onSoftButton(uint8_t button, uint8_t state)
{
    if (popup.visible())
    {
        return; // stock setPopupFunct clears the soft buttons
    }
    if (fillOpen)
    {
        if (state == buttonPress)
        {
            fillButton(button);
        }
        return;
    }

    StcModel& m = hostModel();
    if (shiftMode != 0)
    {
        if (state != buttonPress)
        {
            return;
        }
        uint16_t t = (uint16_t)(muteBank() + button);
        if (t >= trackTotal())
        {
            return;
        }
        m.out.sendTrackOp(shiftMode == 1 ? TrackOp::MUTE_TOGGLE : TrackOp::ARM_TOGGLE, t, 0);
        return;
    }

    if (button == interfaceButton7)
    {
        if (state != buttonPress)
        {
            return;
        }
        // functNextActionButtonPage: not while another soft button is held
        for (uint8_t b = interfaceButton0; b < interfaceButton7; b++)
        {
            if (ui->isButtonPressed(b))
            {
                return;
            }
        }
        page = (uint8_t)((page + 1) % 3);
        selectedPlace = -1;
        showPageLabels();
        focusOnPattern();
        return;
    }

    if (page == 0 && button <= interfaceButton2)
    {
        // held parameter places (functChangePattern / Length / EditStep)
        if (state == buttonPress)
        {
            selectedPlace = (int8_t)button;
            pendingLength = -1;
            pendingStep = -1;
            unfocusPattern();
            activateLabelsBorder();
            ledsDirty = true;
        }
        else if (state == buttonRelease && selectedPlace == (int8_t)button)
        {
            focusOnPattern();
        }
        return;
    }

    if (page == 0 && (button == interfaceButton5 || button == interfaceButton6))
    {
        // Undo / Redo: tap = one step on release; held + jog / Left-Right scrolls the history
        bool can = editMode && (m.project.flags & (button == interfaceButton5 ? ProjectFlags::CAN_UNDO
                                                                                : ProjectFlags::CAN_REDO));
        if (state == buttonPress)
        {
            if (!editMode)
            {
                return;
            }
            selectedPlace = (int8_t)button;
            undoScrolled = false;
            unfocusPattern();
            activateLabelsBorder();
        }
        else if (state == buttonRelease && selectedPlace == (int8_t)button)
        {
            focusOnPattern();
            if (!undoScrolled && can)
            {
                undoRedo(button == interfaceButton5);
            }
        }
        return;
    }

    if (state == buttonPress)
    {
        pageAction(button);
    }
}

void PatternModule::onEncoder(int16_t value)
{
    if (popup.visible())
    {
        popup.jog(value);
        ledsDirty = true;
        return;
    }
    if (fillOpen)
    {
        if (column == kNote && (fillPlace == 4 || fillPlace == 5))
        {
            value = value == 10 ? 12 : (value == -10 ? -12 : value);
        }
        fillChange(value, false);
        return;
    }

    if (selectedPlace >= 0)
    {
        switch (selectedPlace)
        {
            case 0: changePattern(value); break;
            case 1: changeLength(value); break;
            case 2: changeStep(value); break;
            case 5:
            case 6:
                undoScrolled = true;
                for (int16_t i = 0; i < (value < 0 ? -value : value) && i < 16; i++)
                {
                    undoRedo(value < 0);
                }
                break;
            default: break;
        }
        ledsDirty = true;
        return;
    }

    if (ui->isButtonPressed(interfaceButtonPattern))
    {
        changePattern(value);
        return;
    }

    if (!editMode)
    {
        // navigation: only while stopped, +-10 at most
        if (playing())
        {
            return;
        }
        if (selecting)
        {
            selecting = false;
            selectColumn = false;
            selectState = 1;
        }
        int v = value < -10 ? -10 : (value > 10 ? 10 : value);
        int r = (int)curRow + v;
        int len = patternLength();
        if (r < 0)
        {
            r = 0;
        }
        if (len > 0 && r > len - 1)
        {
            r = len - 1;
        }
        curRow = (uint16_t)r;
        focusOnActual();
        touchCursor();
        return;
    }

    // a value: not on a column the compact view hides
    if (!view.shows(column))
    {
        return;
    }
    changeValue(value);
}

void PatternModule::onArrow(uint8_t button)
{
    if (popup.visible())
    {
        StepPopup::Dir d = button == interfaceButtonUp     ? StepPopup::kUp
                           : button == interfaceButtonDown ? StepPopup::kDown
                           : button == interfaceButtonLeft ? StepPopup::kLeft
                                                           : StepPopup::kRight;
        popup.arrow(d);
        ledsDirty = true;
        return;
    }
    if (fillOpen)
    {
        if (button == interfaceButtonLeft || button == interfaceButtonRight)
        {
            fillMovePlace(button == interfaceButtonLeft ? -1 : 1);
        }
        else
        {
            fillArrow(button == interfaceButtonUp);
        }
        return;
    }

    bool lr = button == interfaceButtonLeft || button == interfaceButtonRight;
    int8_t dir = (button == interfaceButtonLeft || button == interfaceButtonDown) ? -1 : 1;
    if (button == interfaceButtonDown)
    {
        dir = -1;
    }
    else if (button == interfaceButtonUp)
    {
        dir = 1;
    }

    if (selectedPlace >= 0)
    {
        switch (selectedPlace)
        {
            case 0:
                if (lr)
                {
                    neighbourPattern(dir);
                }
                else
                {
                    changePattern(dir);
                }
                break;
            case 1:
                if (lr)
                {
                    setLength((int16_t)stepPatternLength(shownLength(), dir));
                }
                else
                {
                    changeLength(dir);
                }
                break;
            case 2:
                if (lr)
                {
                    setStep((int16_t)stepEditStep(shownStep(), dir));
                }
                else
                {
                    changeStep(dir);
                }
                break;
            case 5:
            case 6:
                if (lr)
                {
                    undoScrolled = true;
                    undoRedo(dir < 0);
                }
                break;
            default: break;
        }
        ledsDirty = true;
        return;
    }

    if (ui->isButtonPressed(interfaceButtonPattern))
    {
        if (lr)
        {
            neighbourPattern(dir);
        }
        else
        {
            changePattern(dir);
        }
        return;
    }

    switch (button)
    {
        case interfaceButtonUp: previousStep(); break;
        case interfaceButtonDown: nextStep(); break;
        case interfaceButtonLeft: previousTrack(); break;
        case interfaceButtonRight: nextTrack(); break;
        default: break;
    }
}

void PatternModule::onColumnKey(uint8_t col, uint8_t state)
{
    if (state == buttonPress)
    {
        if (popup.visible())
        {
            // another column key while a popup shows (stock setPopupFunct clears the others)
            return;
        }
        toggledMicVolOnPress = false;
        if (col == kNote && column == kNote && !fillOpen && view.mode == 0 &&
            !ui->isButtonPressed(interfaceButtonPattern) && !ui->isShiftPressed() &&
            !ui->isButtonPressed(interfaceButtonDelete) && !ui->isButtonPressed(interfaceButtonCopy))
        {
            // CE: Note tapped while the Note column is active toggles the micro-timing / velocity view
            micVol = !micVol;
            toggledMicVolOnPress = true;
            gridDirty = true;
        }

        // setStepButtonState: arm the popup timer
        bool canArm = !ui->isShiftPressed() && !ui->isButtonPressed(interfaceButtonPattern) && !dontShowPopups &&
                      !stepButtonState[0] && !stepButtonState[1] && !stepButtonState[2] && !stepButtonState[3];
        if (canArm)
        {
            stepButtonState[col] = 1;
            stepButtonTime[col] = hostNowMs();
        }

        if (col == kInstr && column == kNote)
        {
            wasNotesEditBefore = true;
        }
        else if (col != kInstr)
        {
            wasNotesEditBefore = false;
        }
        previousColumn = column;
        column = col;
        gridDirty = ledsDirty = titleDirty = true;
        cursorDirty = true;

        if (ui->isButtonPressed(interfaceButtonPattern))
        {
            setViewMode((uint8_t)(col + 1)); // Pattern + column key: compact 8-track view; again: 16 tracks
        }
        else
        {
            changeViewMode((uint8_t)(col + 1));
        }

        if (fillOpen)
        {
            showFill();
            return;
        }
        if (col == kInstr)
        {
            // stock stopManualNotes
            for (uint8_t pad = 0; pad < 48; pad++)
            {
                releasePadNote(pad);
            }
        }
        focusOnPattern();
    }
    else if (state == buttonRelease)
    {
        toggledMicVolOnPress = false;
        stepButtonState[col] = 0;
        if (popup.visible() && popupColumn == col)
        {
            // functInstrument: back to the Note column after picking an instrument
            if (col == kInstr && wasNotesEditBefore && !fillOpen && (view.mode == 0 || view.mode == 3))
            {
                wasNotesEditBefore = false;
                column = kNote;
            }
            closePopup(true);
        }
        dontShowPopups = false;
        titleDirty = ledsDirty = true;
    }
}

void PatternModule::onPatternKey(uint8_t state)
{
    if (state == buttonPress)
    {
        ui->reportScreenAgain(ui->isShiftPressed());
        if (fillOpen)
        {
            return;
        }
        if (popup.visible())
        {
            closePopup(true);
        }
    }
    else if (state == buttonRelease)
    {
        setViewMode(0);
    }
}

void PatternModule::onShift(uint8_t state)
{
    if (fillOpen)
    {
        return;
    }
    if (state == buttonPress)
    {
        if (popup.visible())
        {
            closePopup(false); // Shift hides the popup without writing
        }
        else if (selectedPlace < 0)
        {
            shiftMode = 1;
            showMuteLabels();
        }
    }
    else if (state == buttonRelease)
    {
        if (shiftMode != 0)
        {
            shiftMode = 0;
            showPageLabels();
            focusOnPattern();
        }
    }
}

void PatternModule::onRec(uint8_t state)
{
    if (state != buttonPress || fillOpen || popup.visible())
    {
        return;
    }
    StcModel& m = hostModel();
    if (ui->isShiftPressed())
    {
        shiftMode = 2;
        showArmLabels();
        return;
    }
    if (m.transport.flags & TransportFlags::RECORDING)
    {
        // stock recEnable(false): recording stops, edit mode off. The protocol has no "stop recording"
        // message: punch out is left to the host (edit mode is local).
        setEditMode(false);
    }
    else
    {
        setEditMode(!editMode);
    }
}

void PatternModule::setEditMode(bool on)
{
    if (playing())
    {
        selectState = 1;
        selectColumn = false;
        selecting = false;
    }
    editMode = on;
    showPageLabels();
    focusOnPattern();
    cursorDirty = true;
    gridDirty = ledsDirty = true;
}

void PatternModule::applyEditModeSet()
{
    StcModel& m = hostModel();
    m.takeDirty(Dirty::EDIT_MODE_SET); // the request itself is editModeSet.pending
    if (!m.editModeSet.pending || fillOpen || popup.visible())
    {
        return; // as the Rec key: not while a popup is open (the request waits for it to close)
    }
    m.editModeSet.pending = false;
    if (liveTakeRunning(hostNowMs()))
    {
        return; // a live take started here (Rec + Play): edit mode stays off until it ends
    }
    bool on = m.editModeSet.on != 0;
    if (on == editMode)
    {
        return; // already so: nothing changes, no CURSOR
    }
    setEditMode(on);
    cursorFromHost = true; // the CURSOR with the new flags is the host's doing, not a local move
}

bool PatternModule::liveTakeRunning(uint32_t now)
{
    if (!liveTake)
    {
        return false;
    }
    const uint8_t take = TransportFlags::PLAYING | TransportFlags::RECORDING;
    if ((hostModel().transport.flags & take) == take)
    {
        liveTakeSeen = true;
        return true;
    }
    if (liveTakeSeen || (uint32_t)(now - liveTakeMs) > kLiveTakeStartMs)
    {
        liveTake = liveTakeSeen = false; // the take ended (or never started)
        return false;
    }
    return true; // sent, the host's TRANSPORT not there yet
}

void PatternModule::onPad(uint8_t pad, uint8_t state)
{
    if (pad >= 48)
    {
        return;
    }
    if (popup.visible())
    {
        StcModel& m = hostModel();
        if (state == buttonPress)
        {
            popup.pickPad(pad);
            padsBacklight.setFrontLayer(1, deviceSettings.padsLightBack(), pad);
            if (popup.kind() == StepPopup::kNote)
            {
                uint8_t n = m.padMap.valid ? m.padMap.notes[pad] : 0xFF;
                if (n <= Note::MAX)
                {
                    m.out.sendNote(1, pad, n, 100, 0xFFFF, 0xFFFF);
                    padNote[pad] = n;
                    padInstr[pad] = 0xFFFF;
                }
            }
            else if (popup.kind() == StepPopup::kInstrument)
            {
                const Cell* c = cursorCell();
                uint8_t n = (c && c->has(CellBits::NOTE) && c->note <= Note::MAX) ? c->note : kDefaultNote;
                m.out.sendNote(1, pad, n, 100, 0xFFFF, pad);
                padNote[pad] = n;
                padInstr[pad] = pad;
            }
            ledsDirty = true;
        }
        else if (state == buttonRelease)
        {
            padsBacklight.setFrontLayer(0, 0, pad);
            releasePadNote(pad);
        }
        return;
    }

    if (selectedPlace >= 0)
    {
        if (state == buttonPress)
        {
            placePad(pad);
        }
        return;
    }

    if (state == buttonPress)
    {
        padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), pad);
    }
    else if (state == buttonRelease)
    {
        padsBacklight.setFrontLayer(0, 0, pad);
    }
    else
    {
        return;
    }

    // 0.1.2: with edit mode on the pads write whatever TRANSPORT says; with edit mode off they only play (with the
    // host's note recording armed, TransportFlags::RECORDING, the host records those NOTEs)
    if (!editMode)
    {
        auditionPad(pad, state);
        return;
    }
    if (fillOpen)
    {
        if (state == buttonPress)
        {
            fillPad(pad);
        }
        return;
    }
    if (!view.shows(column))
    {
        return;
    }
    editPad(pad, state);
}

//==================================================================================================
// update
void PatternModule::update()
{
    StcModel& m = hostModel();
    uint32_t now = hostNowMs();

    readModel();
    pumpSelectionWrite();
    updateStop(now);
    applyCursorSet();
    liveTakeRunning(now); // follows the take's TRANSPORT while this screen shows
    applyEditModeSet();
    followPlayhead();
    if (view.overview && !m.overviewSupported())
    {
        // the host went back to a protocol before 1.5 (a resync): the 16-track view instead
        view.overview = false;
        view.wide = true;
        focusOnActual();
        gridDirty = true;
    }
    updateWindow();
    updateOverviewRequest();
    updatePopupTimers();
    if (shiftMode != 0 && view.overview && muteBank() != lastMuteBank)
    {
        // the overview's Shift labels cover the 8 tracks around the cursor: they follow it
        if (shiftMode == 1)
        {
            showMuteLabels();
        }
        else
        {
            showArmLabels();
        }
    }

    // queued pattern: the Pattern label blinks red every 200 ms (gPatternEdit showPattern)
    if (now - blinkMs >= 200)
    {
        blinkMs = now;
        if (m.transport.queuedPattern != 0xFFFF)
        {
            blinkState = blinkState == 1 ? 2 : 1;
            labelsDirty = true;
        }
        else if (blinkState != 0)
        {
            blinkState = 0;
            labelsDirty = true;
        }
    }
    if (pendingMs && now - pendingMs > 1000)
    {
        pendingLength = -1;
        pendingStep = -1;
        pendingMs = 0;
        labelsDirty = true;
    }

    if (titleDirty)
    {
        refreshTitle(false);
        titleDirty = false;
    }
    if (labelsDirty)
    {
        labelsDirty = false;
        refreshParamLabels(false);
    }
    if (gridDirty && now - lastGridMs >= 20 && !fillOpen && popup.kind() != StepPopup::kNote)
    {
        lastGridMs = now;
        gridDirty = false;
        buildGrid();
        refreshGrid();
    }
    if (ledsDirty)
    {
        ledsDirty = false;
        lightUpPads();
    }
    reportCursor();
    publishDebug();
}

void PatternModule::readModel()
{
    StcModel& m = hostModel();
    uint32_t d = m.takeDirty(Dirty::PROJECT | Dirty::TRACKS | Dirty::INSTRUMENTS | Dirty::PATTERNS | Dirty::FX |
                             Dirty::PADMAP | Dirty::PATTERN_WINDOW | Dirty::OVERVIEW);
    if ((d & Dirty::OVERVIEW) && view.overview)
    {
        gridDirty = true; // PATTERN_NOTES arrived
    }
    if (m.takeDirty(Dirty::SCALES) && fillOpen)
    {
        scalesChanged(); // the fill popup's Scale list shows the new names
    }
    uint16_t r0, r1;
    if (m.takeDirtyRows(r0, r1))
    {
        // rows on screen: curRow - 7 .. curRow + 7 (the overview: up to 9 rows each way)
        const int span = view.overview ? kOverviewMaxSlots / 2 : 7;
        if ((int)r1 >= (int)curRow - span && (int)r0 <= (int)curRow + span)
        {
            gridDirty = true;
        }
        ledsDirty = titleDirty = true;
    }
    if (d & (Dirty::TRACKS | Dirty::FX))
    {
        gridDirty = true;
        if (shiftMode == 1)
        {
            showMuteLabels();
        }
        else if (shiftMode == 2)
        {
            showArmLabels();
        }
    }
    if (d & (Dirty::PROJECT | Dirty::PATTERNS))
    {
        labelsDirty = titleDirty = true;
        if (pendingLength >= 0 && shownLength() == (uint16_t)pendingLength)
        {
            pendingLength = -1;
        }
        if (pendingStep >= 0 && m.project.editStep == (uint8_t)pendingStep)
        {
            pendingStep = -1;
        }
        if (m.project.flags != lastProjectFlags)
        {
            lastProjectFlags = m.project.flags;
            if (page == 0 && shiftMode == 0 && !fillOpen)
            {
                showPageLabels();
            }
        }
        if (curTrack >= trackTotal() && trackTotal())
        {
            curTrack = (uint16_t)(trackTotal() - 1);
            focusOnActual();
        }
    }
    if (d & (Dirty::INSTRUMENTS))
    {
        titleDirty = true;
    }
    if (d & Dirty::PADMAP)
    {
        ledsDirty = true;
    }
    if (d & Dirty::PATTERN_WINDOW)
    {
        gridDirty = labelsDirty = titleDirty = ledsDirty = true;
        // refreshPattern: a new pattern or length ends the selection, the cursor stays inside
        if (m.window.patternId != lastWindowPattern || m.window.length != lastWindowLength)
        {
            lastWindowPattern = m.window.patternId;
            lastWindowLength = m.window.length;
            if (selectState == 2)
            {
                selecting = false;
                selectColumn = false;
                selectState = 1;
                cursorDirty = true;
            }
            if (m.window.length && curRow >= m.window.length)
            {
                curRow = 0;
                cursorDirty = true;
            }
        }
    }

    // transport: compared, not taken (the song timer overlay may consume Dirty::TRANSPORT)
    const TransportState& t = m.transport;
    if (t.flags != lastTransportFlags || t.row != lastTransportRow || t.patternId != lastTransportPattern ||
        t.queuedPattern != lastQueued)
    {
        if ((t.flags & TransportFlags::PLAYING) != (lastTransportFlags & TransportFlags::PLAYING))
        {
            ledsDirty = true;
        }
        lastTransportFlags = t.flags;
        lastTransportRow = t.row;
        lastTransportPattern = t.patternId;
        if (t.queuedPattern != lastQueued)
        {
            lastQueued = t.queuedPattern;
            labelsDirty = true;
        }
        gridDirty = true;
    }
}

void PatternModule::applyCursorSet()
{
    StcModel& m = hostModel();
    if (!m.cursorSet.pending)
    {
        return;
    }
    // the model already drops CURSOR_SET within 300 ms of a local move
    m.cursorSet.pending = false;
    m.takeDirty(Dirty::CURSOR_SET);
    const CursorSetRequest& c = m.cursorSet;
    if (c.patternId != 0xFFFF && m.window.valid && c.patternId != m.window.patternId)
    {
        return;
    }
    if (stopGuard && c.row != stopRow)
    {
        return; // right after a local stop: the host's cursor (often row 0) must not pull the paused cursor away
    }
    if (c.track < trackTotal())
    {
        curTrack = c.track;
    }
    if (patternLength() == 0 || c.row < patternLength())
    {
        curRow = c.row;
    }
    if (c.column <= kFx2 && c.column != column)
    {
        column = c.column;
        titleDirty = true;
    }
    selecting = false;
    selectColumn = false;
    selectState = 1;
    focusOnActual();
    gridDirty = ledsDirty = titleDirty = true;
}

void PatternModule::updateStop(uint32_t now)
{
    // a local stop: playing() is false until the host's TRANSPORT agrees (or after kStopPendingMs); the CURSOR_SET
    // guard runs kStopGuardMs from the stop, and again from the stopped TRANSPORT if that came later
    if (stopPending)
    {
        if (!(hostModel().transport.flags & TransportFlags::PLAYING))
        {
            stopPending = false;
            stopMs = now;
        }
        else if ((uint32_t)(now - stopMs) > kStopPendingMs)
        {
            stopPending = false; // the host kept playing: follow it again
            stopGuard = false;
        }
    }
    if (stopGuard && !stopPending && (uint32_t)(now - stopMs) > kStopGuardMs)
    {
        stopGuard = false;
    }
}

void PatternModule::followPlayhead()
{
    // refreshPattern, green mode: the cursor follows the playhead while this pattern plays
    if (editMode || !playing())
    {
        return;
    }
    const TransportState& t = hostModel().transport;
    if (t.patternId != hostModel().window.patternId)
    {
        return;
    }
    if (t.row != curRow && (patternLength() == 0 || t.row < patternLength()))
    {
        curRow = t.row;
        selectState = selectState == 2 ? 2 : 1;
        gridDirty = ledsDirty = titleDirty = true;
    }
}

void PatternModule::updateWindow()
{
    StcModel& m = hostModel();
    // the overview (0.1.6) shows more tracks than the window holds: the window follows the cursor's track there, so
    // the edits at the cursor (which need its cells) work as in the other views
    uint16_t want = view.overview ? windowStartFor(curTrack, 1, trackTotal(), gridBase, kWindowTracks)
                                  : windowStartFor(firstVisible, visibleColumns(), trackTotal(), gridBase, kWindowTracks);
    if (want != gridBase)
    {
        gridBase = want;
        if (m.viewPattern(0xFFFF, gridBase, (uint8_t)kWindowTracks))
        {
            windowAsked = true;
        }
        gridDirty = true;
    }
}

void PatternModule::updateOverviewRequest()
{
    StcModel& m = hostModel();
    uint16_t total = trackTotal();
    if (view.overview && total > 0)
    {
        uint16_t start = firstVisible < total ? firstVisible : 0;
        uint16_t left = (uint16_t)(total - start);
        uint8_t count = (uint8_t)(left < kOverviewMaxTracks ? left : kOverviewMaxTracks);
        if (!overviewAsked || start != overviewAskStart || count != overviewAskCount)
        {
            if (m.viewOverview(0xFFFF, start, count))
            {
                overviewAsked = true;
                overviewAskStart = start;
                overviewAskCount = count;
            }
        }
    }
    else if (overviewAsked)
    {
        if (m.viewOverview(0xFFFF, 0, 0))
        {
            overviewAsked = false;
            overviewAskCount = 0;
        }
    }
}

void PatternModule::updatePopupTimers()
{
    if (popup.visible() || fillOpen)
    {
        return;
    }
    uint32_t now = hostNowMs();
    for (uint8_t i = 0; i < 4; i++)
    {
        if (stepButtonState[i] == 1 && now - stepButtonTime[i] > (i == 0 ? kNotePopupDelayMs : kPopupDelayMs))
        {
            stepButtonState[i] = 2; // shown once per press
            openPopup(i);
            return;
        }
    }
}

void PatternModule::reportCursor()
{
    if (!cursorDirty)
    {
        return;
    }
    cursorDirty = false;
    StcModel& m = hostModel();
    CursorState c;
    c.patternId = m.window.patternId;
    c.track = curTrack;
    c.row = curRow;
    c.column = column;
    c.flags = editMode ? 1 : 0;
    if (isMultiSelection())
    {
        Rect r = selectionRect();
        c.selTrack0 = r.t0;
        c.selRow0 = r.r0;
        c.selTrack1 = r.t1;
        c.selRow1 = r.r1;
    }
    else
    {
        c.selTrack0 = 0xFFFF;
        c.selRow0 = c.selTrack1 = c.selRow1 = 0;
    }
    m.out.cursorChanged(c, !cursorFromHost);
    cursorFromHost = false;
}

void PatternModule::publishDebug()
{
    PatternDebug& d = patternDebug;
    d.magic = 0x4E525450; // 'PTRN'
    d.curTrack = curTrack;
    d.curRow = curRow;
    d.firstVisible = firstVisible;
    d.gridBase = gridBase;
    Rect r = selectionRect();
    d.selT0 = r.t0;
    d.selR0 = r.r0;
    d.selT1 = r.t1;
    d.selR1 = r.r1;
    d.column = column;
    d.editMode = editMode;
    d.micVol = micVol;
    d.viewMode = view.mode;
    d.wideView = view.wide;
    d.overview = view.overview;
    d.overviewTier = overviewGrid.lay.tier;
    d.overviewSlots = overviewGrid.lay.slots;
    d.overviewTracks = overviewGrid.lay.tracks;
    d.overviewPitch = overviewGrid.lay.pitch;
    d.overviewCursorSlot = overviewGrid.lay.cursorSlot;
    d.overviewRowPitch = overviewGrid.lay.rowPitch;
    d.overviewAskStart = overviewAskStart;
    d.overviewAskCount = overviewAsked ? overviewAskCount : 0;
    d.overviewAtlasWaits = overviewAtlasWaits;
    d.selectState = selectState;
    d.page = page;
    d.selectedPlace = selectedPlace;
    d.popup = popup.kind();
    d.popupValue = popup.value();
    d.fillOpen = fillOpen;
    d.fillPlace = fillPlace;
    d.shiftMode = shiftMode;
    d.lastFxType = lastFxType;
    d.pendingLength = pendingLength < 0 ? 0xFFFF : (uint16_t)pendingLength;
}

} // namespace stc
