// Pattern screen: the stock Fill popup (gPatternEdit.cpp showFillPopup / refreshFill*, fPatternEdit.cpp
// changeFillData / changneFillDataByPad / setFillPlace, STOCK_UI_REFERENCE C.9). The values stay local until
// "Fill" sends FILL for the selection (PROTOCOL.md section 9 gives the units); the host does the fill.
#include "PatternModule.h"

#include "app/Host.h"
#include "model/StcEdit.h"
#include "model/StcFormat.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <stdio.h>
#include <string.h>

namespace stc
{

static const uint16_t framesPopupPlaces[8][4] = {
    { 0 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 1 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 2 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 3 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 4 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 5 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 6 + 1, 58, 800 / 8 - 3, 364 },
    { (800 / 8) * 7 + 1, 58, 800 / 8 - 3, 364 },
};
static const uint16_t* savedPlaces[8];

static const char* const fillTypeNames[3] = { "Constant", "From-To", "Random" };
static const char* const fillWhereNames[7] = { "Note", "No Note", "Fx", "No Fx", "Random", "Each", "Euclidean" };

// The Scale list: the host's SCALES names (PROTOCOL.md section 9: param = index into the host's scale list,
// entry 0 = "no scale"). Until the host sent a list: "No scale", "Scale 1" .. as many as the stock list (39).
static constexpr uint8_t kFallbackScales = 39;
static constexpr uint8_t kScaleSlots = kMaxScaleNames > kFallbackScales ? kMaxScaleNames : kFallbackScales;
static char scaleText[kScaleSlots][kScaleNameLen + 1];
static char* scalePtr[kScaleSlots];
static uint8_t scaleCount = kFallbackScales;

static void buildScaleNames()
{
    const StcModel& m = hostModel();
    scaleCount = m.scaleCount() ? m.scaleCount() : kFallbackScales;
    for (uint8_t i = 0; i < scaleCount; i++)
    {
        const char* name = m.scaleName(i);
        if (name && name[0])
        {
            snprintf(scaleText[i], sizeof scaleText[i], "%s", name);
        }
        else if (i == 0)
        {
            snprintf(scaleText[i], sizeof scaleText[i], "No scale");
        }
        else
        {
            snprintf(scaleText[i], sizeof scaleText[i], "Scale %u", (unsigned)i); // not received (yet)
        }
        scalePtr[i] = scaleText[i];
    }
}
static char fxShortText[kMaxFx][16];
static char* fxShortPtr[kMaxFx];

static constexpr uint8_t kWhereRandom = 4;
static constexpr uint8_t kWhereEach = 5;
static constexpr uint8_t kWhereEuclid = 6;

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

uint8_t PatternModule::fillIndex() const
{
    // FillColumn: NOTE, INSTR, FX1, FX2, MICRO, VEL
    if (micVol && column >= kFx1)
    {
        return (uint8_t)(4 + (column - kFx1));
    }
    return column;
}

void PatternModule::fillRange(int16_t* lo, int16_t* hi) const
{
    const StcModel& m = hostModel();
    switch (fillIndex())
    {
        case 0: *lo = 0, *hi = 127; break;
        case 1: *lo = 0, *hi = (int16_t)(m.instrumentCount() ? m.instrumentCount() - 1 : 0); break;
        case 4: *lo = 0, *hi = 95; break;
        case 5: *lo = 1, *hi = 127; break;
        default:
        {
            const FxInfo* f = m.fxAt(fillData[fillIndex()].param);
            *lo = f ? f->min : 0;
            *hi = f ? f->max : 0;
            break;
        }
    }
}

int PatternModule::fillBarValue(int16_t value) const
{
    int16_t lo, hi;
    fillRange(&lo, &hi);
    if (hi <= lo)
    {
        return 0;
    }
    return clampi(((value - lo) * 100) / (hi - lo), 0, 100);
}

void PatternModule::fillValueText(int16_t value, char* out, size_t n) const
{
    const StcModel& m = hostModel();
    switch (fillIndex())
    {
        case 0: formatNote((uint8_t)clampi(value, 0, 127), true, out); break;
        case 1: snprintf(out, n, "%d", value + 1); break;
        case 4:
        case 5: snprintf(out, n, "%d", value); break;
        default:
        {
            const FxInfo* f = m.fxAt(fillData[fillIndex()].param);
            formatFxValue(f, value, out, n);
            break;
        }
    }
}

// isFillPlaceValid
bool PatternModule::fillPlaceValid(int8_t place) const
{
    const FillData& d = fillData[fillIndex()];
    if (place < 0 || place > 5)
    {
        return false;
    }
    if ((column == kInstr || (micVol && column >= kFx1)) && place == 2)
    {
        return false;
    }
    if (d.where < kWhereRandom && place == 1)
    {
        return false;
    }
    if (d.type == 0 && place > 4)
    {
        return false;
    }
    return true;
}

void PatternModule::openFill()
{
    StcModel& m = hostModel();
    if (!fillInit)
    {
        fillInit = true;
        for (uint8_t i = 0; i < 6; i++)
        {
            FillData& d = fillData[i];
            d.where = 0;
            d.type = 0;
            d.param = 0;
            for (uint8_t k = 0; k < 7; k++)
            {
                d.density[k] = 1;
            }
            d.density[kWhereRandom] = 50;
            d.density[kWhereEach] = 2;
            d.density[kWhereEuclid] = 4;
        }
        fillData[0].from = fillData[0].to = kDefaultNote;
        fillData[1].from = fillData[1].to = (int16_t)m.project.currentInstrument;
        for (uint8_t i = 2; i < 4; i++)
        {
            int idx = m.fxIndexByType(lastFxType);
            fillData[i].param = (uint8_t)(idx < 0 ? 0 : idx);
            const FxInfo* f = m.fxAt(fillData[i].param);
            fillData[i].from = f ? f->def : 0;
            fillData[i].to = f ? f->max : 0;
        }
        fillData[4].from = 0;
        fillData[4].to = 50;
        fillData[5].from = 100;
        fillData[5].to = 127;
    }
    buildScaleNames();
    if (fillData[0].param >= scaleCount)
    {
        fillData[0].param = 0; // the host's list got shorter
    }
    for (uint8_t i = 0; i < m.fxCount(); i++)
    {
        snprintf(fxShortText[i], sizeof fxShortText[i], "%c %s", m.fx[i].letter, m.fx[i].name);
        fxShortPtr[i] = fxShortText[i];
    }

    for (uint8_t i = 0; i < 4; i++)
    {
        stepButtonState[i] = 0;
    }
    selectedPlace = -1;
    fillOpen = true;
    for (uint8_t i = 0; i < 8; i++)
    {
        savedPlaces[i] = frameData.places[i];
        frameData.places[i] = &framesPopupPlaces[i][0];
    }
    patternGrid.popupMode |= 1;
    showFill();
}

void PatternModule::scalesChanged()
{
    buildScaleNames();
    if (fillData[0].param >= scaleCount)
    {
        fillData[0].param = 0;
    }
    if (fillIndex() == 0)
    {
        showFill();
        display.synchronizeRefresh();
    }
}

void PatternModule::closeFill(bool apply)
{
    StcModel& m = hostModel();
    if (apply)
    {
        const FillData& d = fillData[fillIndex()];
        Rect r = selectionRect();
        FillArgs a;
        a.patternId = m.window.patternId;
        a.track0 = r.t0;
        a.row0 = r.r0;
        a.track1 = r.t1;
        a.row1 = r.r1;
        a.column = (FillColumn)fillIndex();
        a.where = (FillWhere)d.where;
        a.density = d.where >= kWhereRandom ? d.density[d.where] : 0;
        if (fillIndex() == 0)
        {
            a.param = d.param;
        }
        else if (fillIndex() == 2 || fillIndex() == 3)
        {
            const FxInfo* f = m.fxAt(d.param);
            a.param = f ? f->type : 0;
        }
        else
        {
            a.param = 0;
        }
        a.type = (FillType)d.type;
        a.from = d.from;
        a.to = d.type == 0 ? d.from : d.to;
        m.out.sendFill(a);
    }
    fillOpen = false;
    for (uint8_t i = 0; i < 8; i++)
    {
        frameData.places[i] = savedPlaces[i];
    }
    patternGrid.popupMode &= (uint8_t)~1;
    selectedPlace = -1;
    showDefaultScreen();
    focusOnPattern();
    gridDirty = ledsDirty = true;
}

void PatternModule::showFill()
{
    StcModel& m = hostModel();
    const Theme& th = display.getTheme();
    uint8_t fi = fillIndex();
    FillData& d = fillData[fi];
    if (d.type == 0 && fillPlace > 4)
    {
        fillPlace = 4;
    }
    if (!fillPlaceValid(fillPlace))
    {
        fillPlace = 0;
    }

    // Where? list (place 0)
    fillWhereData.linesCount = 7;
    fillWhereData.start = d.where;
    fillWhereData.length = 7;
    fillWhereData.data = (char**)fillWhereNames;
    fillWhereData.lineWidthMax = 800 / 8 - 30;
    fillWhereData.lineTextLenMax = 11;
    display.setControlPosition(fillWhereList, (800 / 8) * (0) + 1, -1);
    display.setControlData(fillWhereList, &fillWhereData);
    display.setControlShow(fillWhereList);

    // Fill Type list (place 3)
    fillTypeData.linesCount = 3;
    fillTypeData.start = d.type;
    fillTypeData.length = 3;
    fillTypeData.data = (char**)fillTypeNames;
    fillTypeData.lineWidthMax = 800 / 8 - 30;
    fillTypeData.lineTextLenMax = 11;
    display.setControlPosition(fillTypeList, (800 / 8) * (3) + 1, -1);
    display.setControlData(fillTypeList, &fillTypeData);
    display.setControlValue(fillTypeList, d.type);

    // density bar (place 1), from / to bars (places 4 / 5)
    display.setControlPosition(fillDensityBar, (800 / 8) * (1) + 1, -1);
    display.setControlPosition(fillFromBar, (800 / 8) * (4) + 1, -1);
    display.setControlPosition(fillToBar, (800 / 8) * (5) + 1, -1);

    // param list (place 2): scales / FX types, empty for the others
    display.setControlPosition(fillParamList, (800 / 8) * (2) + 1, -1);
    if (fi == 0)
    {
        fillParamData.linesCount = 13;
        fillParamData.start = d.param;
        fillParamData.length = scaleCount;
        fillParamData.data = scalePtr;
        fillParamData.lineWidthMax = 800 / 8 - 30;
        fillParamData.lineTextLenMax = 15;
        display.setControlData(fillParamList, &fillParamData);
        display.setControlValue(fillParamList, d.param);
    }
    else if (fi == 2 || fi == 3)
    {
        fillParamData.linesCount = 13;
        fillParamData.start = d.param;
        fillParamData.length = m.fxCount();
        fillParamData.data = fxShortPtr;
        fillParamData.lineWidthMax = 800 / 8 - 30;
        fillParamData.lineTextLenMax = 15;
        display.setControlData(fillParamList, &fillParamData);
        display.setControlValue(fillParamList, d.param);
    }
    else
    {
        display.setControlData(fillParamList, &fillEmptyData);
        display.setControlValue(fillParamList, -1);
    }

    for (uint8_t i = 0; i < 8; i++)
    {
        display.setControlStyle(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont3 | controlStyleShow);
        display.setControlStyle2(label[i], controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlColors(label[i], th.activeLabelsColors);
        display.setControlData(label[i], &labelDataGreen);
        display.setControlValue(label[i], 0);
        setLabel(i, "", "");
    }
    setLabel(0, "Where?", "");
    setLabel(3, "Fill Type", "");
    setLabel(6, "Cancel", "");
    setLabel(7, "Fill", "");
    display.setControlValue(label[1], 1);

    display.setControlShow(fillFromBar);
    display.setControlShow(fillToBar);
    display.setControlShow(fillDensityBar);
    display.setControlShow(fillCancelBar);
    display.setControlShow(fillApplyBar);
    display.setControlShow(fillParamList);
    display.setControlShow(fillTypeList);
    display.setControlHide(fillInstrFromList);
    display.setControlHide(fillInstrToList);

    static const char* const titles[6] = { " Fill Notes",  " Fill Instruments", " Fill Fx 1",
                                           " Fill Fx 2",   " Fill Micro-move",  " Fill Volume" };
    display.setControlText(fillTitleLabel, titles[fi]);

    if (fi == 0)
    {
        setLabel(2, "Scale", "");
    }
    else if (fi == 2 || fi == 3)
    {
        setLabel(2, "Fx Type", "");
    }
    else
    {
        display.setControlHide(label[2]);
    }
    if (fi == 1)
    {
        uint16_t n = 0;
        char** names = StepPopup::instrumentNames(&n);
        fillInstrFromData.linesCount = 13;
        fillInstrFromData.start = d.from;
        fillInstrFromData.length = n;
        fillInstrFromData.data = names;
        fillInstrFromData.lineWidthMax = 800 / 8 - 30;
        fillInstrFromData.lineTextLenMax = 15;
        fillInstrToData = fillInstrFromData;
        fillInstrToData.start = d.to;
        display.setControlPosition(fillInstrFromList, (800 / 8) * (4) + 1, -1);
        display.setControlData(fillInstrFromList, &fillInstrFromData);
        display.setControlPosition(fillInstrToList, (800 / 8) * (5) + 1, -1);
        display.setControlData(fillInstrToList, &fillInstrToData);
        display.setControlShow(fillInstrFromList);
        display.setControlHide(fillFromBar);
    }

    display.setControlValue(bgLabel, 255);
    display.setControlShow(fillBgLabel);
    display.refreshControl(fillBgLabel);
    display.setControlShow(fillTitleLabel);
    display.refreshControl(fillTitleLabel);
    display.refreshControl(fillWhereList);
    display.refreshControl(fillParamList);
    display.refreshControl(fillTypeList);
    display.refreshControl(fillCancelBar);
    display.refreshControl(fillApplyBar);
    display.refreshControl(bgLabel);

    // the grid is hidden under the popup (stock showFillPopup); the overview too (0.1.6)
    hideGridControls();

    refreshFillType();
    refreshFillParam();
    refreshFillDensity();
    for (uint8_t i = 0; i < 8; i++)
    {
        display.refreshControl(label[i]);
    }
    activateFillBorder();
    padsBacklight.clearGlobalPads(0, 1, 0);
    display.synchronizeRefresh();
}

void PatternModule::refreshFillWhere()
{
    display.setControlValue(fillWhereList, fillData[fillIndex()].where);
    display.refreshControl(fillWhereList);
    refreshFillDensity();
}

void PatternModule::refreshFillDensity()
{
    const FillData& d = fillData[fillIndex()];
    const char* top = nullptr;
    int bar = -1;
    uint8_t v = d.density[d.where];
    switch (d.where)
    {
        case kWhereRandom:
            top = "Density";
            snprintf(fillDensityText, sizeof fillDensityText, "%u %%", (unsigned)v);
            bar = v;
            break;
        case kWhereEach:
            top = "Step";
            snprintf(fillDensityText, sizeof fillDensityText, "%u", (unsigned)v);
            bar = v * 100 / 128;
            break;
        case kWhereEuclid:
            top = "Events";
            snprintf(fillDensityText, sizeof fillDensityText, "%u", (unsigned)v);
            bar = v * 100 / 128;
            break;
        default: break;
    }
    setLabel(1, top ? top : "", top ? fillDensityText : "");
    display.refreshControl(label[1]);
    display.setControlValue(fillDensityBar, bar);
    display.refreshControl(fillDensityBar);
}

void PatternModule::refreshFillParam()
{
    StcModel& m = hostModel();
    uint8_t fi = fillIndex();
    const FillData& d = fillData[fi];
    if (fi == 0)
    {
        display.setControlValue(fillParamList, d.param);
        display.setControlShow(fillParamList);
        display.refreshControl(fillParamList);
    }
    else if (fi == 2 || fi == 3)
    {
        display.setControlValue(fillParamList, d.param);
        display.setControlShow(fillParamList);
        display.refreshControl(fillParamList);
        const FxInfo* f = m.fxAt(d.param);
        fillFxTypeText[0] = f ? (char)f->letter : '-';
        fillFxTypeText[1] = 0;
        setLabel(2, "Fx Type", fillFxTypeText);
        display.setControlValue(label[2], 1);
        display.refreshControl(label[2]);
        refreshFillFrom();
        refreshFillTo();
    }
}

void PatternModule::refreshFillType()
{
    uint8_t fi = fillIndex();
    const FillData& d = fillData[fi];
    display.setControlValue(fillTypeList, d.type);
    display.refreshControl(fillTypeList);
    refreshFillFrom();
    refreshFillTo();
}

void PatternModule::refreshFillFrom()
{
    uint8_t fi = fillIndex();
    FillData& d = fillData[fi];
    int16_t lo, hi;
    fillRange(&lo, &hi);
    d.from = (int16_t)clampi(d.from, lo, hi);
    fillValueText(d.from, fillText1, sizeof fillText1);

    const char* top = "From";
    if (d.type == 0)
    {
        static const char* const names[6] = { "Note", "Instrument", "Fx Value", "Fx Value", "Micro-move", "Volume" };
        top = names[fi];
    }
    setLabel(4, top, fillText1);
    display.setControlValue(label[4], 1);
    display.refreshControl(label[4]);

    if (fi == 1)
    {
        display.setControlHide(fillFromBar);
        display.setControlShow(fillInstrFromList);
        display.setControlValue(fillInstrFromList, d.from);
        display.refreshControl(fillInstrFromList);
    }
    else
    {
        display.setControlValue(fillFromBar, fillBarValue(d.from));
    }
    display.refreshControl(fillFromBar);
}

void PatternModule::refreshFillTo()
{
    uint8_t fi = fillIndex();
    FillData& d = fillData[fi];
    if (d.type == 0)
    {
        setLabel(5, "", "");
        display.refreshControl(label[5]);
        display.setControlValue(fillToBar, -1);
        display.refreshControl(fillToBar);
        display.setControlHide(fillInstrToList);
        display.refreshControl(fillInstrToList);
        return;
    }
    int16_t lo, hi;
    fillRange(&lo, &hi);
    d.to = (int16_t)clampi(d.to, lo, hi);
    fillValueText(d.to, fillText2, sizeof fillText2);
    setLabel(5, "To", fillText2);
    display.setControlValue(label[5], 1);
    display.refreshControl(label[5]);
    if (fi == 1)
    {
        display.setControlHide(fillToBar);
        display.refreshControl(fillToBar);
        display.setControlShow(fillInstrToList);
        display.setControlData(fillInstrToList, &fillInstrToData);
        display.setControlValue(fillInstrToList, d.to);
        display.refreshControl(fillInstrToList);
    }
    else
    {
        display.setControlShow(fillToBar);
        display.setControlValue(fillToBar, fillBarValue(d.to));
        display.refreshControl(fillToBar);
    }
}

void PatternModule::activateFillBorder()
{
    if (fillPlace < 0 || fillPlace > 7)
    {
        display.setControlHide(frameControl);
        display.refreshControl(frameControl);
        return;
    }
    display.setControlValue(frameControl, fillPlace);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

// changeFillData: place 0 where, 1 density, 2 param, 3 type, 4 from, 5 to
void PatternModule::fillChange(int16_t value, bool roll)
{
    StcModel& m = hostModel();
    uint8_t fi = fillIndex();
    FillData& d = fillData[fi];
    int lo = 0, hi = 0, v = 0;
    switch (fillPlace)
    {
        case 0: v = d.where, lo = 0, hi = 6; break;
        case 1:
            if (d.where < kWhereRandom)
            {
                return;
            }
            v = d.density[d.where], lo = 1, hi = d.where == kWhereRandom ? 100 : 128;
            break;
        case 2:
            if (fi == 1 || fi >= 4)
            {
                return;
            }
            value = (int16_t)clampi(value, -5, 5);
            v = d.param, lo = 0, hi = fi == 0 ? scaleCount - 1 : (m.fxCount() ? m.fxCount() - 1 : 0);
            break;
        case 3: v = d.type, lo = 0, hi = 2; break;
        case 4:
        case 5:
        {
            if (fillPlace == 5 && d.type == 0)
            {
                return;
            }
            if (fi == 1)
            {
                value = (int16_t)clampi(value, -5, 5);
            }
            int16_t a, b;
            fillRange(&a, &b);
            lo = a, hi = b;
            v = fillPlace == 4 ? d.from : d.to;
            break;
        }
        default: return;
    }
    int nv = v + value;
    if (nv < lo)
    {
        nv = lo;
    }
    else if (nv > hi)
    {
        nv = roll ? lo : hi;
    }
    switch (fillPlace)
    {
        case 0:
            d.where = (uint8_t)nv;
            refreshFillWhere();
            break;
        case 1:
            d.density[d.where] = (uint8_t)nv;
            refreshFillDensity();
            break;
        case 2:
            d.param = (uint8_t)nv;
            if (fi >= 2)
            {
                const FxInfo* f = m.fxAt(d.param);
                if (f)
                {
                    d.from = f->def;
                    d.to = f->max;
                }
            }
            refreshFillParam();
            break;
        case 3:
            d.type = (uint8_t)nv;
            refreshFillType();
            break;
        case 4:
            d.from = (int16_t)nv;
            refreshFillFrom();
            break;
        case 5:
            d.to = (int16_t)nv;
            refreshFillTo();
            break;
        default: break;
    }
    display.synchronizeRefresh();
}

void PatternModule::fillArrow(bool up)
{
    bool isList = fillPlace == 0 || fillPlace == 2 || fillPlace == 3 ||
                  (column == kInstr && (fillPlace == 4 || fillPlace == 5));
    fillChange((int16_t)(isList ? (up ? -1 : 1) : (up ? 1 : -1)), false);
}

void PatternModule::fillPad(uint8_t pad)
{
    StcModel& m = hostModel();
    uint8_t fi = fillIndex();
    FillData& d = fillData[fi];
    int16_t lo, hi;
    fillRange(&lo, &hi);
    switch (fillPlace)
    {
        case 0:
            if (pad < 7)
            {
                d.where = pad;
            }
            refreshFillWhere();
            break;
        case 2:
            if (fi == 0 && pad < scaleCount)
            {
                d.param = pad;
            }
            else if ((fi == 2 || fi == 3) && pad < m.fxCount())
            {
                d.param = pad;
            }
            refreshFillParam();
            break;
        case 3:
            if (pad < 3)
            {
                d.type = pad;
            }
            refreshFillType();
            break;
        case 4:
        case 5:
        {
            int16_t v;
            if (fi == 0)
            {
                uint8_t n = m.padMap.valid ? m.padMap.notes[pad] : 0xFF;
                if (n > Note::MAX)
                {
                    return;
                }
                v = n;
            }
            else if (fi == 1)
            {
                v = pad;
            }
            else
            {
                v = (int16_t)rangeForPad(pad, lo, hi);
            }
            if (fillPlace == 4)
            {
                d.from = v;
                refreshFillFrom();
            }
            else if (d.type != 0)
            {
                d.to = v;
                refreshFillTo();
            }
            break;
        }
        default: break;
    }
    display.synchronizeRefresh();
}

void PatternModule::fillMovePlace(int8_t dir)
{
    int8_t p = fillPlace;
    for (uint8_t i = 0; i < 6; i++)
    {
        p = (int8_t)(p + dir);
        if (p < 0 || p > 5)
        {
            return;
        }
        if (fillPlaceValid(p))
        {
            fillPlace = p;
            activateFillBorder();
            display.synchronizeRefresh();
            return;
        }
    }
}

// a soft button in the fill popup: select the place; pressed again, step its list
void PatternModule::fillButton(uint8_t place)
{
    if (place == 6)
    {
        closeFill(false);
        return;
    }
    if (place == 7)
    {
        closeFill(true);
        return;
    }
    if (place == fillPlace && (place < 4 || column == kInstr || column == kNote))
    {
        fillChange(1, true);
    }
    if (fillPlaceValid((int8_t)place))
    {
        fillPlace = (int8_t)place;
    }
    activateFillBorder();
    display.synchronizeRefresh();
}

} // namespace stc
