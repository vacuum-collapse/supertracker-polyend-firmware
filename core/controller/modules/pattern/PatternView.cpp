// Pattern screen: the grid display struct, the title bar, the soft-button labels (gPatternEdit.cpp) and the pad
// LEDs (lightUpPadBoard).
#include "PatternModule.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "model/StcEdit.h"
#include "model/StcFormat.h"
#include "model/StcPatternView.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

static void copyLabelText(char* dst, size_t n, const char* src)
{
    strncpy(dst, src ? src : "", n - 1);
    dst[n - 1] = 0;
}

//==================================================================================================
// grid (fPatternEdit.cpp refreshPattern, "Vertical Original" arrangement: blank past the ends)
void PatternModule::buildGrid()
{
    StcModel& m = hostModel();
    strTrackerPattern& g = patternGrid;
    uint16_t total = trackTotal();
    uint16_t len = patternLength();

    g.patternLength = (int16_t)(len ? len : 1);
    g.selectedParam = (int8_t)column;
    g.stepDevider = m.project.linesPerBeat ? m.project.linesPerBeat : 4;
    g.actualStep = (int16_t)curRow;
    g.middleVisibleStep = (int16_t)curRow;
    g.actualTrack = (int8_t)(curTrack - gridBase);
    // the visible tracks inside the window's 16 (updateWindow() keeps them there; until the window has moved the
    // grid shows the tracks it has rather than reading past patternGrid.track[])
    int rel = (int)firstVisible - (int)gridBase;
    int relMax = (int)strTrackerPattern::kTrackCount - (int)visibleColumns();
    if (relMax < 0)
    {
        relMax = 0; // the overview (32 tracks): cTracker is hidden, its data only has to stay in bounds
    }
    g.firstVisibleTrack = (int8_t)(rel < 0 ? 0 : (rel > relMax ? relMax : rel));

    g.selectState = (int8_t)selectState;
    Rect r = selectionRect();
    g.selectStartTrack = (int8_t)((int)r.t0 - (int)gridBase);
    g.selectEndTrack = (int8_t)((int)r.t1 - (int)gridBase);
    g.selectStartStep = (int16_t)r.r0;
    g.selectEndStep = (int16_t)r.r1;
    g.selectColumn = 0;

    bool recording = (m.transport.flags & TransportFlags::RECORDING) != 0;
    g.selectColor = selectedPlace >= 0 ? 2 : ((editMode || recording) ? 0 : 1);

    bool showHead = playing() && m.window.valid && m.transport.patternId == m.window.patternId;
    g.showPlayhead = showHead;
    g.playheadPosition = showHead ? (int16_t)m.transport.row : 0;
    g.playheadStartTrack = 0;
    g.playheadEndTrack = 7;

    for (uint8_t i = 0; i < strTrackerPattern::kTrackCount; i++)
    {
        uint16_t abs = (uint16_t)(gridBase + i);
        bool exists = abs < total;
        g.inactive[i] = exists && (m.tracks[abs].flags & TrackFlags::MUTE) ? 1 : 0;
        g.tracksNames[i] = exists ? m.tracks[abs].name : "";
        if (exists && view.wide)
        {
            // 16 tracks (0.1.5): 46 px per track, the header shortened to 5 characters ("Track 13" -> "Trc13")
            shortTrackName(m.tracks[abs].name, wideNames[i], sizeof wideNames[i], kWideNameChars);
            g.tracksNames[i] = wideNames[i];
        }

        for (uint8_t j = 0; j < 15; j++)
        {
            strTrackerPattern::strTracks::strRow& row = g.track[i].row[j];
            memset(&row, 0, sizeof row);
            int seqRow = (int)curRow - 7 + j;
            if (!exists || seqRow < 0 || seqRow >= (int)len)
            {
                continue; // blank (no row number past the ends)
            }
            const Cell* c = m.cell(abs, (uint16_t)seqRow);
            if (!c)
            {
                row.note[0] = ' '; // not in the window (yet): blank, the row number stays
                continue;
            }
            bool hasNote = c->has(CellBits::NOTE);
            formatNoteCell(c->note, hasNote, c->has(CellBits::EXTRA), row.note);
            bool special = hasNote && (c->note == Note::OFF || c->note == Note::CUT);
            formatInstrument(c->instr, c->has(CellBits::INSTR) && !special, row.instr);
            if (micVol)
            {
                formatMicroCell(c->micro, c->has(CellBits::MICRO), row.fx[0]);
                formatVelocityCell(c->vel, c->has(CellBits::VEL), row.fx[1]);
            }
            else
            {
                m.formatFxCell(c->has(CellBits::FX1) ? c->fx1Type : 0, c->fx1Value, row.fx[0]);
                m.formatFxCell(c->has(CellBits::FX2) ? c->fx2Type : 0, c->fx2Value, row.fx[1]);
            }
        }
    }
}

void PatternModule::refreshGrid()
{
    if (view.overview)
    {
        if (!overviewShown)
        {
            showGridControl();
        }
        buildOverview();
        if (!StcOverviewGrid::prepare(overviewGrid))
        {
            // the atlas of the previous layout is not on screen yet: the next pass writes this one
            overviewAtlasWaits++;
            gridDirty = true;
            return;
        }
        display.refreshControl(overviewControl);
        return;
    }
    if (overviewShown)
    {
        showGridControl();
    }
    display.setControlValue(gridControl, view.gridValue());
    display.refreshControl(gridControl);
}

void PatternModule::showGridControl()
{
    overviewShown = view.overview;
    display.setControlHide(overviewShown ? gridControl : overviewControl);
    display.refreshControl(overviewShown ? gridControl : overviewControl);
    display.setControlShow(overviewShown ? overviewControl : gridControl);
}

void PatternModule::hideGridControls()
{
    display.setControlHide(gridControl);
    display.refreshControl(gridControl);
    display.setControlHide(overviewControl);
    display.refreshControl(overviewControl);
    overviewShown = false;
}

// The overview (0.1.7): every track (up to 32 from the leftmost visible one) in the look of the 16-track view, the
// rows around the cursor (which rides the playhead while playing out of edit mode), the note of each step from the
// model.
void PatternModule::buildOverview()
{
    StcModel& m = hostModel();
    OverviewGridData& d = overviewGrid;
    uint16_t total = trackTotal();
    uint16_t len = patternLength();
    d.lay = overviewLayout(total);
    const uint8_t cols = d.lay.tracks;
    d.firstTrack = firstVisible;
    d.length = len;
    d.cursorRow = (int16_t)curRow;
    d.linesPerBeat = m.project.linesPerBeat ? m.project.linesPerBeat : 4;

    int cc = (int)curTrack - (int)d.firstTrack;
    d.cursorCol = (int16_t)(selectState && cc >= 0 && cc < cols ? cc : -1);

    d.selCol0 = -1;
    d.selCol1 = d.selRow0 = d.selRow1 = 0;
    if (isMultiSelection())
    {
        Rect r = selectionRect();
        int c0 = (int)r.t0 - (int)d.firstTrack, c1 = (int)r.t1 - (int)d.firstTrack;
        if (c1 >= 0 && c0 < cols)
        {
            d.selCol0 = (int16_t)(c0 < 0 ? 0 : c0);
            d.selCol1 = (int16_t)(c1 >= cols ? cols - 1 : c1);
            d.selRow0 = (int16_t)r.r0;
            d.selRow1 = (int16_t)r.r1;
        }
    }

    d.playRow = -1;
    if (playing() && m.window.valid && m.transport.patternId == m.window.patternId)
    {
        d.playRow = (int16_t)m.transport.row;
    }
    bool recording = (m.transport.flags & TransportFlags::RECORDING) != 0;
    d.frameColor = selectedPlace >= 0 ? 2 : ((editMode || recording) ? 0 : 1);

    for (uint8_t c = 0; c < OverviewGridData::kCols; c++)
    {
        uint16_t abs = (uint16_t)(d.firstTrack + c);
        bool exists = c < cols && abs < total;
        d.muted[c] = exists && (m.tracks[abs].flags & TrackFlags::MUTE) ? 1 : 0;
        if (!exists)
        {
            d.head[c][0] = 0;
        }
        else
        {
            overviewHeader((uint16_t)(abs + 1), m.tracks[abs].name, d.head[c], sizeof d.head[c], d.lay.headChars,
                           d.lay.headMode);
        }
        for (uint8_t s = 0; s < OverviewGridData::kSlots; s++)
        {
            uint8_t v = (uint8_t)OverviewNote::NONE;
            int row = (int)curRow - (int)d.lay.cursorSlot + (int)s;
            if (exists && s < d.lay.slots && row >= 0 && row < (int)len)
            {
                int n = m.overviewNoteAt(abs, (uint16_t)row);
                if (n != kOverviewUnknown)
                {
                    v = (uint8_t)n;
                }
            }
            d.note[s][c] = v;
        }
    }
}

uint16_t PatternModule::muteBank() const
{
    if (!view.overview || curTrack < firstVisible)
    {
        return firstVisible;
    }
    // the overview: the 8 tracks of the cursor's group of 8 from the leftmost visible track
    return (uint16_t)(firstVisible + (curTrack - firstVisible) / 8 * 8);
}

//==================================================================================================
// screens
void PatternModule::showDefaultScreen()
{
    titleBar->show(true);
    refreshTitle(true);

    display.setControlHide(fillTypeList);
    display.setControlHide(fillParamList);
    display.setControlHide(fillWhereList);
    display.setControlHide(fillInstrFromList);
    display.setControlHide(fillInstrToList);
    display.setControlHide(fillFromBar);
    display.setControlHide(fillToBar);
    display.setControlHide(fillDensityBar);
    display.setControlHide(fillCancelBar);
    display.setControlHide(fillApplyBar);
    display.setControlHide(fillTitleLabel);
    display.setControlHide(fillBgLabel);

    if (shiftMode == 1)
    {
        showMuteLabels();
    }
    else if (shiftMode == 2)
    {
        showArmLabels();
    }
    else
    {
        showPageLabels();
    }
    activateLabelsBorder();

    display.setControlValue(bgLabel, 255);
    display.setControlShow(bgLabel);
    display.refreshControl(bgLabel);

    showGridControl();
    refreshGrid();
    display.synchronizeRefresh();
}

void PatternModule::hideMainScreen()
{
    titleBar->hide();
    hideGridControls();
    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlHide(label[i]);
        display.refreshControl(label[i]);
    }
    display.setControlHide(bgLabel);
    display.refreshControl(bgLabel);
    display.setControlHide(frameControl);
    display.refreshControl(frameControl);
}

// title: "Pattern N" or the pattern's name; right: "N. name" of the current instrument on Note / Instr, the FX
// name on the FX columns (showActualParamOnBar)
void PatternModule::refreshTitle(bool force)
{
    StcModel& m = hostModel();
    char t[48];
    const char* name = m.window.valid ? m.window.name : "";
    const PatternInfo* p = m.patternById(m.window.valid ? m.window.patternId : m.project.activePattern);
    if (name[0] == 0 && p)
    {
        name = p->name;
    }
    if (name[0])
    {
        copyLabelText(t, sizeof t, name);
    }
    else
    {
        int idx = m.patternIndexById(m.window.valid ? m.window.patternId : m.project.activePattern);
        snprintf(t, sizeof t, "Pattern %d", idx + 1);
    }
    if (force || strcmp(t, titleText) != 0)
    {
        copyLabelText(titleText, sizeof titleText, t);
        titleBar->setTitle(titleText);
    }

    char rt[48];
    if (column == kNote || column == kInstr)
    {
        uint16_t ci = m.project.currentInstrument;
        const InstrumentInfo* inst = m.instrument(ci);
        snprintf(rt, sizeof rt, "%u. %s", (unsigned)(ci + 1), inst ? inst->name : "");
    }
    else if (micVol)
    {
        copyLabelText(rt, sizeof rt, column == kFx1 ? "Micro-move" : "Volume");
    }
    else
    {
        uint8_t type = fxTypeAtCursor((uint8_t)(column - kFx1));
        if (type == 0 || !m.fxByType(type))
        {
            type = lastFxType;
        }
        m.formatFxLongName(type, rt, sizeof rt);
    }
    if (force || strcmp(rt, rightText) != 0)
    {
        copyLabelText(rightText, sizeof rightText, rt);
        titleBar->setRightLabel(rightText);
    }
}

//==================================================================================================
// soft-button labels
void PatternModule::setLabel(uint8_t i, const char* top, const char* bottom)
{
    copyLabelText(topText[i], sizeof topText[i], top);
    copyLabelText(bottomText[i], sizeof bottomText[i], bottom);
    display.setControlText(label[i], topText[i]);
    display.setControlText2(label[i], bottomText[i]);
}

void PatternModule::showPageLabels()
{
    switch (page)
    {
        case 0: showPage1Labels(); break;
        case 1: showPage2Labels(); break;
        default: showPage3Labels(); break;
    }
}

void PatternModule::showPage1Labels()
{
    const Theme& th = display.getTheme();
    StcModel& m = hostModel();
    setLabel(0, "Pattern", "");
    setLabel(1, "Length", "");
    setLabel(2, "Step jump", "");
    setLabel(3, "Fill", "");
    setLabel(4, "Preview", "");
    setLabel(5, "Undo", "");
    setLabel(6, "Redo", "");
    setLabel(7, "More", "");

    display.setControlColors(label[0], th.activeLabelsColors);
    display.setControlColors(label[1], th.activeLabelsColors);
    display.setControlColors(label[2], th.activeLabelsColors);
    display.setControlColors(label[4], th.activeLabelsColors);
    bool canUndo = editMode && (m.project.flags & ProjectFlags::CAN_UNDO);
    bool canRedo = editMode && (m.project.flags & ProjectFlags::CAN_REDO);
    display.setControlColors(label[3], editMode ? th.activeLabelsColors : th.inactiveLabelsColors);
    display.setControlColors(label[5], canUndo ? th.activeButtonLabelsColors : th.inactiveButtonLabelsColors);
    display.setControlColors(label[6], canRedo ? th.activeLabelsColors : th.inactiveLabelsColors);
    display.setControlColors(label[7], th.moreButtonColors);

    display.setControlData(label[0], &labelDataGreen);
    display.setControlData(label[1], &labelDataGreen);
    display.setControlData(label[2], &labelDataGreen);
    display.setControlData(label[3], &labelDataRed);
    display.setControlData(label[4], &labelDataGreen);
    display.setControlData(label[5], &labelDataRed);
    display.setControlData(label[6], &labelDataRed);
    display.setControlData(label[7], &labelDataMore);
    labelDataMore.dotIndicator.current = 0;

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], (i > 2 && i < 7) ? 0 : 1);
        display.setControlStyle(label[i],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow |
                                  (i == 7 ? controlStyleSpecialFx2
                                          : (th.patternEditorBottomButtonsLines ? controlStyleSpecialFx : 0)));
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
    }
    refreshParamLabels(true);
    for (uint8_t i = 0; i < 8; i++)
    {
        display.refreshControl(label[i]);
    }
    display.synchronizeRefresh();
}

void PatternModule::showPage2Labels()
{
    const Theme& th = display.getTheme();
    setLabel(0, "Render", "Selection");
    setLabel(1, "Invert", "");
    setLabel(2, "Duplicate", "Pattern");
    setLabel(3, "Expand", "Pattern");
    setLabel(4, "Shrink", "Pattern");
    setLabel(5, "Copy", "Pattern");
    setLabel(6, "Paste", "Pattern");
    setLabel(7, "More", "");

    for (uint8_t i = 0; i < 7; i++)
    {
        display.setControlColors(label[i], editMode ? th.activeButtonLabelsColors : th.inactiveButtonLabelsColors);
    }
    display.setControlColors(label[7], th.moreButtonColors);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], 1);
        display.setControlData(label[i], i == 7 ? &labelDataMore : &labelDataRed);
        display.setControlStyle(label[i],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow |
                                  (i == 7 ? controlStyleSpecialFx2
                                          : (th.patternEditorBottomButtonsLines ? controlStyleSpecialFx : 0)));
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
    }
    display.setControlValue(label[1], 0);
    labelDataMore.dotIndicator.current = 1;
    for (uint8_t i = 0; i < 8; i++)
    {
        display.refreshControl(label[i]);
    }
    display.synchronizeRefresh();
}

void PatternModule::showPage3Labels()
{
    const Theme& th = display.getTheme();
    setLabel(0, "Pattern", "Name");
    setLabel(1, "Track", "Name");
    // host features in the empty stock slots 2..5
    setLabel(2, "Add", "Track");
    setLabel(3, "New", "Pattern");
    setLabel(4, "Interpolate", "");
    setLabel(5, "Humanize", "");
    setLabel(6, "", "");
    setLabel(7, "More", "");

    display.setControlColors(label[0], th.activeButtonLabelsColors);
    display.setControlColors(label[1], th.activeButtonLabelsColors);
    display.setControlColors(label[2], th.activeButtonLabelsColors);
    display.setControlColors(label[3], th.activeButtonLabelsColors);
    display.setControlColors(label[4], editMode ? th.activeButtonLabelsColors : th.inactiveButtonLabelsColors);
    display.setControlColors(label[5], editMode ? th.activeButtonLabelsColors : th.inactiveButtonLabelsColors);
    display.setControlColors(label[6], th.activeButtonLabelsColors);
    display.setControlColors(label[7], th.moreButtonColors);
    for (uint8_t i = 0; i < 7; i++)
    {
        display.setControlData(label[i], &labelDataGreen);
    }
    display.setControlData(label[7], &labelDataMore);

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlValue(label[i], (i == 4 || i == 5 || i == 6) ? 0 : 1);
        display.setControlStyle(label[i],
                                controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow |
                                  (i == 7 ? controlStyleSpecialFx2
                                          : (i < 6 ? (th.patternEditorBottomButtonsLines ? controlStyleSpecialFx : 0)
                                                   : 0)));
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
    }
    labelDataMore.dotIndicator.current = 2;
    for (uint8_t i = 0; i < 8; i++)
    {
        display.refreshControl(label[i]);
    }
    display.synchronizeRefresh();
}

// the values of page 1 (showPattern / showLength / showStep) and the blinking queued pattern
void PatternModule::refreshParamLabels(bool force)
{
    if (page != 0 || shiftMode != 0 || fillOpen)
    {
        return;
    }
    StcModel& m = hostModel();
    const Theme& th = display.getTheme();
    char b[24];

    int idx = patternIndex();
    bool queued = m.transport.queuedPattern != 0xFFFF;
    if (queued)
    {
        idx = m.patternIndexById(m.transport.queuedPattern);
    }
    snprintf(b, sizeof b, "%d", idx + 1);
    if (force || strcmp(b, bottomText[0]) != 0 || queued || blinkState == 0)
    {
        copyLabelText(bottomText[0], sizeof bottomText[0], b);
        display.setControlText2(label[0], bottomText[0]);
        display.setControlColors(label[0], (queued && blinkState == 2) ? th.redBlinkLabelColors : th.activeLabelsColors);
        display.refreshControl(label[0]);
    }

    snprintf(b, sizeof b, "%u", (unsigned)shownLength());
    if (force || strcmp(b, bottomText[1]) != 0)
    {
        copyLabelText(bottomText[1], sizeof bottomText[1], b);
        display.setControlText2(label[1], bottomText[1]);
        display.refreshControl(label[1]);
    }

    snprintf(b, sizeof b, "%u", (unsigned)shownStep());
    if (force || strcmp(b, bottomText[2]) != 0)
    {
        copyLabelText(bottomText[2], sizeof bottomText[2], b);
        display.setControlText2(label[2], bottomText[2]);
        display.refreshControl(label[2]);
    }
}

// Shift held: track name / Mute or Unmute for the 8 tracks from the left edge of the visible bank
void PatternModule::showMuteLabels()
{
    const Theme& th = display.getTheme();
    StcModel& m = hostModel();
    lastMuteBank = muteBank();
    for (uint8_t i = 0; i < 8; i++)
    {
        uint16_t t = (uint16_t)(lastMuteBank + i);
        const uint32_t* colors = th.inactiveLabelsColors;
        if (t < trackTotal())
        {
            bool muted = (m.tracks[t].flags & TrackFlags::MUTE) != 0;
            char name[8];
            copyLabelText(name, sizeof name, m.tracks[t].name); // stock: 7 characters
            setLabel(i, name, muted ? "Unmute" : "Mute");
            colors = muted ? th.inactiveLabelsColors : th.activeLabelsColors;
        }
        else
        {
            setLabel(i, "", "");
        }
        display.setControlValue(label[i], 1);
        display.setControlStyle(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow);
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlColors(label[i], colors);
        display.refreshControl(label[i]);
    }
    display.setControlHide(frameControl);
    display.refreshControl(frameControl);
    display.synchronizeRefresh();
}

// Shift + Rec: "Live REC" / Armed or Unarmed per track
void PatternModule::showArmLabels()
{
    const Theme& th = display.getTheme();
    StcModel& m = hostModel();
    lastMuteBank = muteBank();
    for (uint8_t i = 0; i < 8; i++)
    {
        uint16_t t = (uint16_t)(lastMuteBank + i);
        const uint32_t* colors = th.inactiveLabelsColors;
        if (t < trackTotal())
        {
            bool armed = (m.tracks[t].flags & TrackFlags::ARMED) != 0;
            setLabel(i, "Live REC", armed ? "Armed" : "Unarmed");
            colors = armed ? th.activeLabelsColors : th.inactiveLabelsColors;
        }
        else
        {
            setLabel(i, "", "");
        }
        display.setControlValue(label[i], 1);
        display.setControlStyle(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow);
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3);
        display.setControlColors(label[i], colors);
        display.refreshControl(label[i]);
    }
    display.synchronizeRefresh();
}

void PatternModule::activateLabelsBorder()
{
    if (selectedPlace < 0 || selectedPlace > 7 || shiftMode != 0)
    {
        display.setControlHide(frameControl);
        display.refreshControl(frameControl);
        return;
    }
    display.setControlValue(frameControl, selectedPlace);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

void PatternModule::focusOnPattern()
{
    selectedPlace = -1;
    activateLabelsBorder();
    gridDirty = ledsDirty = true;
}

void PatternModule::unfocusPattern()
{
    gridDirty = ledsDirty = true;
}

//==================================================================================================
// compact view (setPatternViewMode / changePatternViewMode; the logic is model/StcPatternView, with the 16-track
// step of 0.1.5 and the overview of 0.1.6: Pattern held + the key of the one column shown, again)
void PatternModule::setViewMode(uint8_t param)
{
    if (param == 0)
    {
        if (view.patternReleased())
        {
            focusOnActual();
        }
        gridDirty = true;
        return;
    }
    bool firstHeld = view.selected[0] > 0 &&
                     ui->isButtonPressed((uint8_t)(interfaceButtonNote - 1 + view.selected[0]));
    view.overviewAllowed = hostModel().overviewSupported(); // 0.1.6: 16 -> overview needs protocol 1.5
    view.patternColumn(param, firstHeld);
    focusOnActual();
    gridDirty = true;
}

void PatternModule::changeViewMode(uint8_t param)
{
    uint8_t before = view.gridValue();
    view.column(param, previousColumn);
    if (view.gridValue() != before)
    {
        gridDirty = true;
    }
}

//==================================================================================================
// pad LEDs (lightUpPadBoard; host PAD_MAP back layer outside edit mode)
void PatternModule::lightUpPads()
{
    StcModel& m = hostModel();
    uint8_t front = deviceSettings.padsLightFront();
    uint8_t back = deviceSettings.padsLightBack();
    padsBacklight.clearGlobalPads(0, 1, 0);

    if (popup.visible())
    {
        popup.lightPads(back);
        return;
    }
    if (fillOpen)
    {
        return;
    }

    if (selectedPlace >= 0)
    {
        switch (selectedPlace)
        {
            case 0:
            {
                int cur = patternIndex();
                for (uint8_t pad = 0; pad < 48 && pad < m.patternCount(); pad++)
                {
                    if (pad == cur)
                    {
                        padsBacklight.setBackLayer(1, front, pad);
                    }
                    else if (m.patterns[pad].flags & PatternFlags::HAS_NOTES)
                    {
                        padsBacklight.setBackLayer(1, back, pad);
                    }
                }
                break;
            }
            case 1:
            {
                uint8_t pad = padForRange(shownLength(), 4, kMaxPatternLength);
                if (pad < 48)
                {
                    padsBacklight.setBackLayer(1, back, pad);
                }
                break;
            }
            case 2:
                if (shownStep() < 48)
                {
                    padsBacklight.setBackLayer(1, back, shownStep());
                }
                break;
            default: break;
        }
        return;
    }

    if (editMode)
    {
        const Cell* c = cursorCell();
        if (!c)
        {
            return;
        }
        switch (column)
        {
            case kNote:
                if (c->has(CellBits::NOTE) && c->note <= Note::MAX && m.padMap.valid)
                {
                    for (uint8_t pad = 0; pad < 48; pad++)
                    {
                        if (m.padMap.notes[pad] == c->note)
                        {
                            padsBacklight.setBackLayer(1, back, pad);
                        }
                    }
                }
                break;
            case kInstr:
                if (c->has(CellBits::INSTR) && c->instr < 48)
                {
                    padsBacklight.setBackLayer(1, back, (uint8_t)c->instr);
                }
                break;
            case kFx1:
            case kFx2:
            {
                uint8_t fc = (uint8_t)(column - kFx1);
                uint8_t pad = 0xFF;
                if (micVol)
                {
                    if (fc == 0 && c->has(CellBits::MICRO))
                    {
                        pad = padForRange(c->micro, 0, 95);
                    }
                    else if (fc == 1 && c->has(CellBits::VEL))
                    {
                        pad = padForRange(c->vel, 1, 127);
                    }
                }
                else
                {
                    uint8_t type = fxTypeAtCursor(fc);
                    if (type)
                    {
                        bool typeKey = ui->isButtonPressed(interfaceButtonColumnFx1) ||
                                       ui->isButtonPressed(interfaceButtonColumnFx2);
                        if (typeKey)
                        {
                            int i = m.fxIndexByType(type);
                            pad = i >= 0 ? (uint8_t)i : 0xFF;
                        }
                        else
                        {
                            pad = padForFxValue(m.fxByType(type), fc == 0 ? c->fx1Value : c->fx2Value);
                        }
                    }
                }
                if (pad < 48)
                {
                    padsBacklight.setBackLayer(1, back, pad);
                }
                break;
            }
            default: break;
        }
        return;
    }

    // edit off: the host's pad LED levels (PAD_MAP back layer, 0..31) scaled by the pads brightness
    if (m.padMap.valid)
    {
        for (uint8_t pad = 0; pad < 48; pad++)
        {
            uint8_t lv = m.padMap.leds[pad];
            if (lv)
            {
                uint16_t v = (uint16_t)(lv > 31 ? 31 : lv) * front / 31;
                padsBacklight.setBackLayer(1, (uint8_t)(v ? v : 1), pad);
            }
        }
    }
}

} // namespace stc
