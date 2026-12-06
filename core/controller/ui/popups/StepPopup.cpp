#include "StepPopup.h"

#include "app/Host.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

namespace
{
char padNameText[kPads][5];
char* padNamePtr[kPads];
char instrumentText[kMaxInstruments][kInstrumentNameLen + 7];
char* instrumentPtr[kMaxInstruments];
char fxText[kMaxFx][kFxNameLen + 5];
char* fxPtr[kMaxFx];

int16_t clamp16(int v, int lo, int hi)
{
    return (int16_t)(v < lo ? lo : (v > hi ? hi : v));
}
} // namespace

char** StepPopup::instrumentNames(uint16_t* count)
{
    const StcModel& m = hostModel();
    uint16_t n = m.instrumentCount();
    for (uint16_t i = 0; i < n; i++)
    {
        snprintf(instrumentText[i], sizeof(instrumentText[i]), "%u. %s", (unsigned)(i + 1), m.instruments[i].name);
        instrumentPtr[i] = instrumentText[i];
    }
    if (count)
    {
        *count = n;
    }
    return instrumentPtr;
}

int8_t StepPopup::padForNote(uint8_t note)
{
    const StcModel& m = hostModel();
    if (note > Note::MAX || !m.padMap.valid)
    {
        return -1;
    }
    int8_t pad = -1;
    for (uint8_t i = 0; i < kPads; i++)
    {
        if (m.padMap.notes[i] == note)
        {
            pad = (int8_t)i;
        }
    }
    return pad;
}

void StepPopup::init()
{
    // interfacePopups.cpp initPopupsDisplayControls: list, keyboard, title labels, background
    strControlProperties prop;
    listData.start = 0;
    listData.linesCount = 14;
    listData.length = 0;
    listData.data = instrumentPtr;
    listData.lineWidthMax = 800 / 4 - 30;
    listData.lineTextLenMax = 22;
    prop.x = (800 / 4) * (3) + 5;
    prop.y = 40;
    prop.w = 800 / 4;
    prop.h = 430;
    prop.data = &listData;
    prop.colors = display.getTheme().stepPopupListColor;
    list = display.createControl<cList>(&prop);

    padNames.length = 5;
    padNames.name = padNamePtr;
    for (uint8_t i = 0; i < kPads; i++)
    {
        padNameText[i][0] = 0;
        padNamePtr[i] = padNameText[i];
    }
    strControlProperties kb;
    kb.style = 0;
    kb.x = 13;
    kb.y = 130;
    kb.w = 780;
    kb.h = 260;
    kb.colors = nullptr;
    kb.value = -1;
    kb.data = &padNames;
    keyboard = display.createControl<cNotePopout>(&kb);

    strControlProperties lab;
    lab.style = (controlStyleCenterY | controlStyleBackground);
    lab.x = 30;
    lab.y = 0;
    lab.colors = display.getTheme().stepPopupTitleLabelColor;
    titleLabel = display.createControl<cLabel>(&lab);

    screenTitle[0] = 0;
    strControlProperties left;
    left.x = 9;
    left.y = 13;
    left.w = 270;
    left.colors = display.getTheme().topBarLabelColors;
    left.style = (controlStyleCenterY | controlStyleFont4 | controlStyleLimitTextWidth);
    left.text = screenTitle;
    leftLabel = display.createControl<cLabel>(&left);

    rightText[0] = 0;
    lab.x = 585;
    lab.w = 214;
    lab.h = 26;
    lab.text = rightText;
    lab.style = controlStyleCenterY;
    rightLabel = display.createControl<cLabel>(&lab);

    strControlProperties bg;
    bg.style = controlStyleBackground;
    bg.x = 0;
    bg.y = 0;
    bg.w = 795;
    bg.h = 25;
    bg.colors = display.getTheme().stepPopupBgLabelColor;
    bgLabel = display.createControl<cLabel>(&bg);

    // a title bar like ui/TitleBar's, under the list popups' title
    barData = strLabelData();
    barData.line.color = display.getTheme().topBarLabelColors[2];
    barData.line.x1 = 0;
    barData.line.x2 = 800;
    barData.line.y1 = 28;
    barData.line.y2 = 28;
    strControlProperties bar;
    bar.style = (controlStyleBackground | controlStyleSpecialFx);
    bar.colors = display.getTheme().topBarLabelColors;
    bar.x = 0;
    bar.y = 0;
    bar.w = 800;
    bar.h = 28;
    bar.value = 0;
    bar.data = &barData;
    barLabel = display.createControl<cLabel>(&bar);

    shown = kNone;
}

void StepPopup::setScreenTitle(const char* text)
{
    strncpy(screenTitle, text ? text : "", sizeof(screenTitle) - 1);
    screenTitle[sizeof(screenTitle) - 1] = 0;
}

void StepPopup::showNote(int8_t pad)
{
    const StcModel& m = hostModel();
    shown = kNote;

    for (uint8_t i = 0; i < kPads; i++)
    {
        uint8_t n = m.padMap.valid ? m.padMap.notes[i] : 0xFF;
        if (n <= Note::MAX)
        {
            formatNote(n, true, padNameText[i]);
        }
        else
        {
            padNameText[i][0] = 0;
        }
    }

    // showNotesPopup: full-width title row " Notes" and the current instrument on the right
    display.setControlPosition(bgLabel, 2, 0);
    display.setControlSize(bgLabel, 795, 26);
    display.setControlColors(bgLabel, display.getTheme().stepPopupTitleLabelColor);
    display.setControlStyle(bgLabel, controlStyleShow | controlStyleBackground);
    display.refreshControl(bgLabel);

    display.setControlText(titleLabel, " Notes");
    display.setControlPosition(titleLabel, 2, 0);
    display.setControlColors(titleLabel, display.getTheme().stepPopupTitleLabelColor);
    display.setControlSize(titleLabel, 583, 26);
    display.setControlValue(titleLabel, 0);
    display.setControlStyle(titleLabel,
                            controlStyleShow | controlStyleCenterY | controlStyleBackground | controlStyleFont4);
    display.refreshControl(titleLabel);

    uint16_t ci = m.project.currentInstrument;
    const InstrumentInfo* inst = m.instrument(ci);
    snprintf(rightText, sizeof(rightText), "%u.%s", (unsigned)(ci + 1), inst ? inst->name : "");
    display.setControlText(rightLabel, rightText);
    display.setControlColors(rightLabel, display.getTheme().stepPopupTitleLabelColor);
    display.setControlStyle(rightLabel, controlStyleShow | controlStyleCenterY);
    display.setControlPosition(rightLabel, 585, 0);
    display.refreshControl(rightLabel);

    selected = pad < 0 ? -1 : clamp16(pad, 0, kPads - 1);
    display.setControlValue(keyboard, selected);
    display.setControlShow(keyboard);
    display.refreshControl(keyboard);

    display.setControlHide(list);
    display.refreshControl(list);
    display.setControlHide(leftLabel);
    display.refreshControl(leftLabel);
    display.setControlHide(barLabel);
    display.refreshControl(barLabel);
}

void StepPopup::showListFrame(const char* title, uint16_t listHeight, uint8_t lines)
{
    // showInstrumentsPopup / showFxesPopup: background x 602, title x 601 w 200, list x 600 y 30
    display.setControlPosition(bgLabel, 600 + 2, 29);
    display.setControlSize(bgLabel, 200, 450);
    display.setControlColors(bgLabel, display.getTheme().stepPopupBgLabelColor);
    display.setControlStyle(bgLabel, controlStyleShow | controlStyleBackground);
    display.refreshControl(bgLabel);

    display.setControlText(titleLabel, title);
    display.setControlColors(titleLabel, display.getTheme().stepPopupTitleLabelColor);
    display.setControlPosition(titleLabel, 600 + 1, 0);
    display.setControlSize(titleLabel, 200, 26);
    display.setControlValue(titleLabel, 0);
    display.setControlStyle(titleLabel,
                            controlStyleShow | controlStyleCenterY | controlStyleBackground | controlStyleFont4);
    display.refreshControl(titleLabel);

    display.setControlHide(rightLabel);
    display.refreshControl(rightLabel);
    display.setControlHide(keyboard);
    display.refreshControl(keyboard);

    display.setControlText(leftLabel, screenTitle);
    display.setControlShow(leftLabel);
    display.refreshControl(leftLabel);
    display.setControlShow(barLabel);
    display.refreshControl(barLabel);

    listData.start = selected < 0 ? 0 : selected;
    listData.linesCount = lines;
    listData.lineWidthMax = 800 / 4 - 30;
    listData.lineTextLenMax = 21;

    display.setControlSize(list, -1, listHeight);
    display.setControlPosition(list, 600, 30);
    display.setControlData(list, &listData);
    display.setControlValue(list, selected);
    display.setControlShow(list);
    display.refreshControl(list);
}

void StepPopup::showInstrument(uint16_t index)
{
    uint16_t n = 0;
    listData.data = instrumentNames(&n);
    listData.length = n;
    shown = kInstrument;
    selected = n ? clamp16(index, 0, n - 1) : 0;
    showListFrame("  Instruments", 390, 14);
}

void StepPopup::showFx(uint8_t fxType)
{
    const StcModel& m = hostModel();
    uint8_t n = m.fxCount();
    for (uint8_t i = 0; i < n; i++)
    {
        m.formatFxLongName(m.fx[i].type, fxText[i], sizeof(fxText[i]));
        fxPtr[i] = fxText[i];
    }
    listData.data = fxPtr;
    listData.length = n;
    shown = kFx;
    int idx = m.fxIndexByType(fxType);
    selected = idx < 0 ? 0 : (int16_t)idx;
    showListFrame("  Fx", 420, 15);
}

void StepPopup::hide()
{
    if (shown == kNone)
    {
        return;
    }
    shown = kNone;
    display.setControlHide(list);
    display.refreshControl(list);
    display.setControlHide(keyboard);
    display.refreshControl(keyboard);
    display.setControlHide(bgLabel);
    display.refreshControl(bgLabel);
    display.setControlHide(titleLabel);
    display.refreshControl(titleLabel);
    display.setControlHide(rightLabel);
    display.refreshControl(rightLabel);
    display.setControlHide(leftLabel);
    display.refreshControl(leftLabel);
    display.setControlHide(barLabel);
    display.refreshControl(barLabel);
}

int16_t StepPopup::maxValue() const
{
    const StcModel& m = hostModel();
    switch (shown)
    {
        case kNote: return kPads - 1;
        case kInstrument: return m.instrumentCount() ? (int16_t)(m.instrumentCount() - 1) : 0;
        case kFx: return m.fxCount() ? (int16_t)(m.fxCount() - 1) : 0;
        default: return 0;
    }
}

void StepPopup::setValue(int16_t v)
{
    selected = clamp16(v, 0, maxValue());
    refreshValue();
}

void StepPopup::refreshValue()
{
    if (shown == kNote)
    {
        display.setControlValue(keyboard, selected);
        display.refreshControl(keyboard);
    }
    else if (shown != kNone)
    {
        display.setControlValue(list, selected);
        display.refreshControl(list);
    }
}

void StepPopup::jog(int16_t delta)
{
    if (shown == kNone)
    {
        return;
    }
    int16_t from = selected < 0 ? 0 : selected;
    setValue((int16_t)(from + delta));
}

void StepPopup::arrow(Dir dir)
{
    int16_t d = 0;
    if (shown == kNote)
    {
        d = dir == kUp ? -12 : (dir == kDown ? 12 : (dir == kLeft ? -1 : 1));
    }
    else
    {
        d = dir == kUp ? -1 : (dir == kDown ? 1 : (dir == kLeft ? -12 : 12));
    }
    jog(d);
}

void StepPopup::pickPad(uint8_t pad)
{
    if (shown == kNone || pad >= kPads)
    {
        return;
    }
    setValue(pad);
}

uint8_t StepPopup::note() const
{
    const StcModel& m = hostModel();
    if (selected < 0 || selected >= kPads || !m.padMap.valid)
    {
        return 0xFF;
    }
    return m.padMap.notes[selected];
}

uint16_t StepPopup::instrument() const
{
    return selected < 0 ? 0 : (uint16_t)selected;
}

uint8_t StepPopup::fxType() const
{
    const FxInfo* f = hostModel().fxAt((uint8_t)(selected < 0 ? 0 : selected));
    return f ? f->type : 0;
}

void StepPopup::lightPads(uint8_t level) const
{
    if (shown != kNone && selected >= 0 && selected < kPads)
    {
        padsBacklight.setBackLayer(1, level, (uint8_t)selected);
    }
}

} // namespace stc

#ifdef TRACKER_MINI
// Tracker Mini build of the shared note grid (libs/NewDisplay/notePopout.cpp): there it marks the 8 pads of the
// stock Mini's on-screen keyboard, counted with these two functions from the pad given as the control's value
// (the stock ones are in core/interface/core/interfacePopups.cpp, which the controller does not build). The
// controller's popup marks one pad, the selected one, as on the Original: all 8 marks land on that pad.
int padToNoteIdx(int pad)
{
    return pad * 8;
}

int noteToPadIdx(int noteIdx)
{
    int pad = noteIdx / 8;
    return pad < 0 ? 0 : (pad > 47 ? 47 : pad);
}
#endif
