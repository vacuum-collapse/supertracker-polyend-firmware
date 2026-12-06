// Page screen: which control shows what (the plan), the stock geometry and the drawing. Geometry from the stock
// g-files: gInstrEdit.cpp (bars, option lists, frame places), gMasterParams.cpp (mixer strips: name row y 32,
// volume bar + level meter y 64), gSamplePlay.cpp (waveform x 0..600, y 116, 218 high; points, slices, cursors),
// gSampleImport.cpp / gProjEdit.cpp (lists with a title row: title y 32, list y 61, 13 rows), gConfigEdit.cpp
// (lists y 29, 14 rows; value editor label; description text box).
#include "PageModule.h"

#include "app/Host.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "progressCursorControl.h"
#include "textBoxControl.h"

#include <math.h>
#include <string.h>

namespace stc
{

namespace
{
constexpr int16_t kCol = 800 / 8;
constexpr int16_t kWaveY = 75 + ((300 - (65535 / 300)) / 2); // 116, stock MAX_16BIT / 300 = 218 high
constexpr int16_t kWaveH = 65535 / 300;
constexpr uint32_t kWaveFull = 1u << 24;
const char kLoading[] = "Loading...";

uint32_t barStyle(bool bipolar)
{
    return (bipolar ? controlStyleValueLeftRight_100_100 : controlStyleValue_0_100) | controlStyleBackground |
           (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
           (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
}

uint32_t listStyle()
{
    return controlStyleBackground | (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
}

void hide(hControl c)
{
    display.setControlHide(c);
    display.refreshControl(c);
}

void showAt(hControl c, int16_t x, int16_t y, int16_t w, int16_t h)
{
    display.setControlPosition(c, x, y);
    display.setControlSize(c, w, h);
    display.setControlShow(c);
    display.refreshControl(c);
}

// The longest prefix of src that fits `width` px in font `fontIndex` (stock fonts: 0 = 14 regular, 1 = 17
// regular, 2 = 14 bold, 3 = 17 bold), copied into dst.
void fitText(char* dst, size_t n, const char* src, uint8_t fontIndex, uint16_t width)
{
    size_t len = strlen(src);
    if (len >= n)
    {
        len = n - 1;
    }
    uint16_t fit = getMaxTextLengthThatFitSpecificWidth(&fonts[fontIndex], src, width);
    if (fit < len)
    {
        len = fit;
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

// a slot's top line names the point it edits (Start, End, Loop Start, Loop End; "Start Point" on the recorder)
uint8_t pointOfLabel(const char* top)
{
    if (strncmp(top, "Loop Start", 10) == 0) return selectLoop1;
    if (strncmp(top, "Loop End", 8) == 0) return selectLoop2;
    if (strncmp(top, "Start", 5) == 0) return selectStart;
    if (strncmp(top, "End", 3) == 0) return selectEnd;
    return 0;
}

// the largest run of columns whose bit is clear in `used`; returns its first column and length in col / span
void largestFreeRun(uint8_t used, uint8_t& col, uint8_t& span)
{
    col = 0;
    span = 0;
    uint8_t c = 0;
    while (c < 8)
    {
        if (used & (1u << c))
        {
            c++;
            continue;
        }
        uint8_t s = c;
        while (c < 8 && !(used & (1u << c)))
        {
            c++;
        }
        if (c - s > span)
        {
            col = s;
            span = (uint8_t)(c - s);
        }
    }
}

uint8_t spanBits(uint8_t col, uint8_t span)
{
    uint16_t bits = (uint16_t)(((1u << span) - 1) << col);
    return (uint8_t)(bits & 0xFF);
}
} // namespace

//=======================================================================
// controls

void PageModule::initDisplayControls()
{
    // created foreground first: the display draws in reverse creation order

    // pickers (INSTRUMENT_PICKER / NOTE_PICKER): first, so the popup is drawn over the page
    popup.init();

    frame.init(FocusFrame::kColumns);

    // one text box: PAGE_TEXT centred over the work area (BARS, MIXER, WAVE, BROWSER) or the MENU / FILE box
    strControlProperties prop;
    prop.style = controlStyleCenterX | controlStyleFont2;
    prop.colors = display.getTheme().configItemEditorTextLabelColors;
    prop.value = 3;
    prop.x = 395;
    prop.y = 200;
    prop.w = 760;
    prop.h = 200;
    prop.text = "";
    textBox = display.createControl<cTextBox>(&prop);

    // the header row: mixer names, list titles, the MENU value editor (one control for up to 8 labels)
    headerData.clear();
    strControlProperties hp;
    hp.colors = display.getTheme().topBarLabelColors;
    hp.style = controlStyleCenterY | controlStyleCenterX | controlStyleFont4;
    hp.x = 0;
    hp.y = 32;
    hp.w = 800;
    hp.h = 26;
    hp.text = "";
    hp.data = &headerData;
    headerRow = display.createControl<PageLabelRow>(&hp);

    strControlProperties wp;
    wp.style = 0;
    wp.x = 0;
    wp.y = kWaveY;
    wp.w = 600;
    wp.h = kWaveH;
    playheadCtl = display.createControl<cProgressCursor>(&wp);
    wp.colors = display.getTheme().granularProgressColors;
    grainCtl = display.createControl<cProgressCursor>(&wp);
    wp.colors = nullptr;
    memset(&points, 0, sizeof(points));
    points.startPoint = points.endPoint = points.loopPoint1 = points.loopPoint2 = -1;
    wp.data = &points;
    pointsCtl = display.createControl<cPoints>(&wp);
    slices.sliceCount = 0;
    slices.selected = 0xFF;
    wp.data = &slices;
    slicesCtl = display.createControl<cSlicePoints>(&wp);
    spectrum.init(600, strTrackerSpectrum::PointsLimit::k300);
    wp.data = &spectrum;
    spectrumCtl = display.createControl<cSpectrum>(&wp);

    bar.init();

    // the level meters of the mixer strips (one control for up to 8 bars)
    meterData.clear();
    for (uint8_t i = 0; i < kSlots; i++)
    {
        meterData.entry[i].bar.changingColor = 1;
        meterData.entry[i].bar.value = display.getTheme().green;
        meterData.entry[i].value = 0;
        meterData.entry[i].colors = display.getTheme().activeBarColors;
    }
    strControlProperties mp;
    mp.data = &meterData;
    mp.colors = display.getTheme().activeBarColors;
    mp.value = 0;
    mp.x = 0;
    mp.y = 64;
    mp.w = 800;
    mp.h = 359;
    mp.style = barStyle(false);
    meterRow = display.createControl<PageMeterRow>(&mp);

    for (uint8_t i = 0; i < kSlots; i++)
    {
        strControlProperties bp;
        bp.colors = display.getTheme().activeBarColors;
        bp.value = 0;
        bp.x = kCol * i + 1;
        bp.y = 29;
        bp.w = kCol - 3;
        bp.h = 394;
        bp.style = barStyle(false);
        bars[i] = display.createControl<cBar>(&bp);
    }

    for (uint8_t i = 0; i < kListCtls; i++)
    {
        memset(&rows[i], 0, sizeof(rows[i]));
        rows[i].selected = -1;
        strControlProperties lp;
        lp.style = listStyle();
        lp.x = kCol * i + 1;
        lp.y = 29;
        lp.w = kCol - 3;
        lp.h = 394;
        lp.data = &rows[i];
        lists[i] = display.createControl<PageListControl>(&lp);
    }
}

//=======================================================================
// the plan

void PageModule::computePlan(Plan& p) const
{
    memset(&p, 0, sizeof(p));
    for (uint8_t i = 0; i < kSlots; i++)
    {
        p.ctlOfSlot[i] = 0xFF;
    }
    for (uint8_t i = 0; i < kLists; i++)
    {
        p.ctlOfList[i] = 0xFF;
    }
    if (!pageReady())
    {
        return;
    }
    const StcModel& m = hostModel();
    const PageState& pg = m.page;
    p.layout = pg.layout ? pg.layout : (uint8_t)Layout::BARS;
    const Layout layout = (Layout)p.layout;
    p.titles = layout == Layout::BROWSER || layout == Layout::FILE;
    p.names = layout == Layout::MIXER;
    p.centredText = layout == Layout::BARS || layout == Layout::MIXER || layout == Layout::WAVE ||
                    layout == Layout::BROWSER;

    // slot spans (a CONTINUED slot belongs to the slot before it)
    for (uint8_t s = 0; s < kSlots; s++)
    {
        const SlotState& st = pg.slots[s];
        if ((st.flags & SlotFlags::CONTINUED) && s > 0)
        {
            continue;
        }
        uint8_t span = st.span ? st.span : 1;
        if (s + span > kSlots)
        {
            span = (uint8_t)(kSlots - s);
        }
        p.span[s] = span;
        p.use[s] = kUseLabel;
    }

    uint8_t nCtl = 0;
    // host lists: OVER_SLOTS over their columns, others in their LIST slot
    for (uint8_t l = 0; l < kLists && nCtl < kListCtls; l++)
    {
        const ListState& ls = pg.lists[l];
        if (!ls.valid || ls.slotStart >= kSlots)
        {
            continue;
        }
        uint8_t col = ls.slotStart;
        uint8_t span;
        if (ls.flags & ListFlags::OVER_SLOTS)
        {
            span = ls.slotSpan ? ls.slotSpan : 1;
        }
        else
        {
            if (pg.slots[col].kind != (uint8_t)SlotKind::LIST || p.span[col] == 0)
            {
                continue; // no LIST slot for it (yet): not drawn
            }
            span = p.span[col];
            p.use[col] = kUseList;
            p.ctlOfSlot[col] = nCtl;
        }
        if (col + span > kSlots)
        {
            span = (uint8_t)(kSlots - col);
        }
        uint8_t bits = spanBits(col, span);
        if (p.covered & bits)
        {
            continue;
        }
        p.covered |= bits;
        p.ctlKind[nCtl] = kCtlList;
        p.ctlRef[nCtl] = l;
        p.ctlCol[nCtl] = col;
        p.ctlSpan[nCtl] = span;
        p.ctlOfList[l] = nCtl;
        nCtl++;
    }

    for (uint8_t s = 0; s < kSlots; s++)
    {
        if (p.span[s] == 0)
        {
            continue;
        }
        const SlotState& st = pg.slots[s];
        uint8_t bits = spanBits(s, p.span[s]);
        SlotKind kind = (SlotKind)st.kind;
        if (p.covered & bits)
        {
            continue; // under an OVER_SLOTS list: only its label
        }
        if ((kind == SlotKind::OPTIONS || kind == SlotKind::LIST) && nCtl < kListCtls)
        {
            p.use[s] = kind == SlotKind::OPTIONS ? kUseOptions : kUseList;
            p.ctlKind[nCtl] = kind == SlotKind::OPTIONS ? kCtlOptions : kCtlBlank;
            p.ctlRef[nCtl] = s;
            p.ctlCol[nCtl] = s;
            p.ctlSpan[nCtl] = p.span[s];
            p.ctlOfSlot[s] = nCtl;
            nCtl++;
            p.covered |= bits;
        }
        else if (kind == SlotKind::BAR || kind == SlotKind::METER_BAR)
        {
            p.use[s] = (kind == SlotKind::METER_BAR || layout == Layout::MIXER) ? kUseStrip : kUseBar;
            p.covered |= bits;
        }
        else if (kind == SlotKind::VALUE && layout == Layout::MENU && p.span[s] >= 2 && nCtl < kListCtls)
        {
            // the stock config value editor over the right-hand list's columns (section 9)
            p.use[s] = kUseValueEditor;
            p.ctlKind[nCtl] = kCtlBlank;
            p.ctlRef[nCtl] = s;
            p.ctlCol[nCtl] = s;
            p.ctlSpan[nCtl] = p.span[s];
            p.ctlOfSlot[s] = nCtl;
            nCtl++;
            p.covered |= bits;
        }
    }

    if (layout == Layout::WAVE)
    {
        largestFreeRun(p.covered, p.waveCol, p.waveSpan);
    }
    if (layout == Layout::MENU || layout == Layout::FILE)
    {
        largestFreeRun(p.covered, p.textCol, p.textSpan);
    }
}

void PageModule::hideWorkArea()
{
    hide(textBox);
    headerData.clear();
    hide(headerRow);
    meterData.clear();
    hide(meterRow);
    hide(playheadCtl);
    hide(grainCtl);
    hide(pointsCtl);
    hide(slicesCtl);
    hide(spectrumCtl);
    for (uint8_t i = 0; i < kSlots; i++)
    {
        hide(bars[i]);
    }
    for (uint8_t i = 0; i < kListCtls; i++)
    {
        hide(lists[i]);
    }
}

void PageModule::applyPlan()
{
    ++pageStats.relayouts;
    hideWorkArea();
    if (plan.layout == 0)
    {
        return;
    }
    const PageState& pg = hostModel().page;

    // list columns
    uint8_t header = 0;
    for (uint8_t i = 0; i < kListCtls; i++)
    {
        if (plan.ctlKind[i] == kCtlUnused)
        {
            continue;
        }
        int16_t x = kCol * plan.ctlCol[i] + 1;
        int16_t w = kCol * plan.ctlSpan[i] - 3;
        bool titled = plan.titles && plan.ctlKind[i] == kCtlList;
        rows[i].lines = titled ? 13 : 14;
        rows[i].rows = 0;
        rows[i].selected = -1;
        display.setControlColors(lists[i], display.getTheme().activeListColors);
        showAt(lists[i], x, titled ? 61 : 29, w, titled ? 362 : 394);
        if (titled && header < kHeaders)
        {
            setHeader(header++, kCol * plan.ctlCol[i] + (kCol / 2) * plan.ctlSpan[i], 32, kCol * plan.ctlSpan[i] - 4,
                      26, controlStyleBackground | controlStyleCenterY | controlStyleCenterX | controlStyleFont4,
                      display.getTheme().topBarLabelColors, pg.lists[plan.ctlRef[i]].title, true);
        }
    }

    for (uint8_t s = 0; s < kSlots; s++)
    {
        uint8_t span = plan.span[s];
        switch (plan.use[s])
        {
            case kUseBar:
                display.setControlStyle(bars[s], barStyle(pg.slots[s].flags & SlotFlags::BIPOLAR));
                showAt(bars[s], kCol * s + 1, 29, kCol * span - 3, 394);
                break;
            case kUseStrip:
            {
                int16_t y = plan.names ? 64 : 29;
                int16_t h = plan.names ? 359 : 394;
                int16_t half = (kCol * span) / 2;
                display.setControlStyle(bars[s], barStyle(pg.slots[s].flags & SlotFlags::BIPOLAR));
                if (pg.slots[s].kind == (uint8_t)SlotKind::METER_BAR)
                {
                    showAt(bars[s], kCol * s + 2, y, half - 3, h);
                    PageMeterRowData::Entry& me = meterData.entry[s];
                    me.x = (int16_t)(kCol * s + 2 + half);
                    me.y = y;
                    me.w = (int16_t)(half - 3);
                    me.h = h;
                    me.style = barStyle(false);
                    me.shown = true;
                }
                else
                {
                    showAt(bars[s], kCol * s + 1, y, kCol * span - 3, h);
                }
                if (plan.names && s < kHeaders)
                {
                    names[s][0] = 0;
                    setHeader(s, kCol * s + (kCol / 2) * span, 32, kCol * span - 4, 26,
                              controlStyleBackground | controlStyleCenterY | controlStyleCenterX | controlStyleFont4,
                              display.getTheme().topBarLabelColors, names[s], false); // drawText() shows it
                }
                break;
            }
            case kUseValueEditor:
                if (header + 1 < kHeaders)
                {
                    // name (top) and value (bottom) in the value editor's columns, as the stock configLabel
                    setHeader(header++, kCol * s + 15, 45, kCol * span - 30, 30, controlStyleFont3,
                              display.getTheme().configItemEditorTextLabelColors, pg.slots[s].top, true);
                    setHeader(header++, kCol * s + 15, 80, kCol * span - 30, 30, controlStyleFont4,
                              display.getTheme().configItemEditorTextLabelColors, pg.slots[s].bottom, true);
                }
                break;
            default: break;
        }
    }

    if (plan.waveSpan > 0)
    {
        int16_t x = kCol * plan.waveCol;
        int16_t w = kCol * plan.waveSpan;
        if (w > 600)
        {
            w = 600;
        }
        display.setControlPosition(spectrumCtl, x, kWaveY);
        display.setControlSize(spectrumCtl, w, kWaveH);
        hControl wave[] = { playheadCtl, grainCtl, pointsCtl, slicesCtl };
        for (hControl c : wave)
        {
            display.setControlPosition(c, x, kWaveY);
            display.setControlSize(c, w, kWaveH);
        }
    }

    refreshHeaders();
    refreshMeters();

    // soft-button bar spans (a CONTINUED slot is covered by the slot before it)
    for (uint8_t s = 0; s < kSlots; s++)
    {
        bar.setSpan(s, plan.span[s] ? plan.span[s] : 1);
        bar.setVisible(s, true);
    }
}

//=======================================================================
// drawing

void PageModule::drawAll()
{
    if (!pageReady())
    {
        memset(&plan, 0, sizeof(plan));
        ++pageStats.relayouts;
        hideWorkArea();
        frame.hide();
        bar.clear();
        bar.show();
        titleBar->setTitle(screenName(screen));
        titleBar->setRightLabel("");
        shownPage = false;
        shownPageId = 0xFFFF;
        return;
    }

    StcModel& m = hostModel();
    if (m.page.pageId != shownPageId)
    {
        resetForPage();
        shownPageId = m.page.pageId;
    }
    shownPage = true;
    computePlan(plan);
    applyPlan();
    drawTitle();
    bar.clear();
    for (uint8_t s = 0; s < kSlots; s++)
    {
        bar.setSpan(s, plan.span[s] ? plan.span[s] : 1);
        drawSlot(s);
    }
    bar.show();
    for (uint8_t l = 0; l < kLists; l++)
    {
        drawList(l);
    }
    drawText();
    drawWave();
    drawMeters();
    drawFrame();
    drawMarkers();
    if (m.page.flags & PageFlags::HAS_WAVE)
    {
        m.requestWaveIfNeeded();
    }
}

void PageModule::drawTitle()
{
    const PageState& p = hostModel().page;
    titleBar->setTitle(p.title[0] ? p.title : screenName(screen));
    titleBar->setRightLabel(p.rightTitle);
}

void PageModule::drawSlot(uint8_t s)
{
    ++pageStats.slotDraws;
    const StcModel& m = hostModel();
    const SlotState& st = m.page.slots[s];
    if (plan.span[s] == 0)
    {
        bar.setSlot(s, "", "");
        return;
    }

    // label: two lines, clipped to the label width; OPTIONS / LIST columns show the name only (the list shows
    // the selection), as the stock list labels
    uint16_t width = (uint16_t)(kCol * plan.span[s] - 10);
    char top[SoftButtonBar::kTextSize];
    char bottom[SoftButtonBar::kTextSize];
    fitText(top, sizeof(top), st.top, 2, width);
    bool nameOnly = plan.use[s] == kUseOptions || plan.use[s] == kUseList || plan.use[s] == kUseValueEditor;
    if (nameOnly)
    {
        bottom[0] = 0;
    }
    else
    {
        fitText(bottom, sizeof(bottom), st.bottom, 1, width);
    }
    bar.setSlot(s, top, bottom);
    SoftButtonBar::SlotState state = SoftButtonBar::kActive;
    if (st.flags & SlotFlags::INACTIVE)
    {
        state = SoftButtonBar::kInactive;
    }
    else if (st.flags & SlotFlags::ACCENT)
    {
        state = SoftButtonBar::kAccent;
    }
    bar.setState(s, state);
    bar.setArrows(s, (st.flags & SlotFlags::ARROWS) != 0);
    if ((st.flags & SlotFlags::DOTS) && m.page.pageCount > 1)
    {
        bar.setDots(s, m.page.pageCount, m.page.pageIndex);
    }
    else
    {
        bar.setDots(s, 0, 0);
    }

    switch (plan.use[s])
    {
        case kUseBar:
        case kUseStrip:
        {
            int value;
            if (st.flags & SlotFlags::BIPOLAR)
            {
                value = ((int)st.norm - 32768) * 100 / 32768;
                if (value > 100) value = 100;
            }
            else
            {
                value = (int)(((uint32_t)st.norm * 100u + 32767u) / 65535u);
            }
            display.setControlValue(bars[s], value);
            display.setControlColors(bars[s], (st.flags & SlotFlags::INACTIVE) ? display.getTheme().inactiveBarColors
                                                                              : display.getTheme().activeBarColors);
            display.refreshControl(bars[s]);
            break;
        }
        case kUseOptions: drawOptions(s); break;
        case kUseValueEditor:
        {
            // the header row holds pointers into the slot: a refresh redraws the new texts
            display.refreshControl(headerRow);
            break;
        }
        default: break;
    }
}

uint32_t PageModule::keepVisible(uint32_t top, uint32_t sel, uint32_t total, uint8_t lines) const
{
    if (total <= lines || lines < 3)
    {
        return 0;
    }
    // stock cList: the selection stays off the first and last row while the list can scroll
    if (sel < top + 1)
    {
        top = sel > 0 ? sel - 1 : 0;
    }
    else if (sel > top + lines - 2)
    {
        top = sel - (lines - 2);
    }
    if (top > total - lines)
    {
        top = total - lines;
    }
    return top;
}

void PageModule::drawOptions(uint8_t s)
{
    uint8_t c = plan.ctlOfSlot[s];
    if (c >= kListCtls)
    {
        return;
    }
    const StcModel& m = hostModel();
    const SlotState& st = m.page.slots[s];
    PageListRows& r = rows[c];
    uint8_t count = st.optCount;
    uint32_t sel = st.optSelected < count ? st.optSelected : 0;
    optTop[s] = keepVisible(optTop[s], sel, count, r.lines);
    r.total = count;
    r.top = optTop[s];
    r.numbered = false;
    r.rows = 0;
    r.selected = -1;
    for (uint8_t i = 0; i < r.lines && optTop[s] + i < count; i++)
    {
        r.text[i] = m.slotOption(s, (uint8_t)(optTop[s] + i));
        r.right[i] = nullptr;
        r.flags[i] = 0;
        r.rows++;
    }
    if (st.optSelected < count)
    {
        r.selected = (int8_t)(st.optSelected - optTop[s]);
    }
    display.setControlColors(lists[c], (st.flags & SlotFlags::INACTIVE) ? display.getTheme().inactiveListColors
                                                                        : display.getTheme().activeListColors);
    display.refreshControl(lists[c]);
}

void PageModule::drawList(uint8_t l)
{
    uint8_t c = plan.ctlOfList[l];
    if (c >= kListCtls)
    {
        return;
    }
    ++pageStats.listDraws;
    StcModel& m = hostModel();
    const ListState& ls = m.page.lists[l];
    PageListRows& r = rows[c];
    uint32_t total = ls.total;
    uint32_t sel = ls.selected < total ? ls.selected : 0;
    listTop[l] = keepVisible(listTop[l], sel, total, r.lines);
    r.total = total;
    r.top = listTop[l];
    r.numbered = (ls.flags & ListFlags::NUMBERED) != 0;
    r.rows = 0;
    r.selected = -1;
    for (uint8_t i = 0; i < r.lines && (uint64_t)listTop[l] + i < total; i++)
    {
        const ListItemState* it = m.listItem(l, listTop[l] + i);
        if (it != nullptr)
        {
            r.text[i] = it->text;
            r.right[i] = it->right;
            r.flags[i] = it->flags;
        }
        else
        {
            r.text[i] = kLoading;
            r.right[i] = nullptr;
            r.flags[i] = PageListRows::kRowLoading;
        }
        r.rows++;
    }
    if (total > 0 && ls.selected < total)
    {
        r.selected = (int8_t)(ls.selected - listTop[l]);
    }
    display.refreshControl(lists[c]);
    // the title row may have changed
    if (plan.titles)
    {
        display.refreshControl(headerRow);
    }
    syncListWindow(l);
}

void PageModule::syncListWindow(uint8_t l)
{
    uint8_t c = plan.ctlOfList[l];
    if (c >= kListCtls)
    {
        return;
    }
    StcModel& m = hostModel();
    const ListState& ls = m.page.lists[l];
    if (!ls.valid || ls.total == 0)
    {
        return;
    }
    // the visible rows plus 8 rows on each side (the window moves before the selection reaches unloaded rows)
    uint32_t first = listTop[l] > 8 ? listTop[l] - 8 : 0;
    m.listEnsure(l, first, (uint8_t)(rows[c].lines + 16));
}

void PageModule::drawText()
{
    ++pageStats.textDraws;
    const PageState& p = hostModel().page;

    // PAGE_TEXT centred in the work area (BARS, MIXER, WAVE, BROWSER: "not available" pages)
    if (plan.centredText && p.text[0] != 0)
    {
        uint8_t lines = 1;
        for (const char* c = p.text; *c; c++)
        {
            if (*c == '\n') lines++;
        }
        int16_t step = fonts[1].height + 3;
        int16_t y = 226 - (lines * step) / 2;
        if (y < 40) y = 40;
        display.setControlStyle(textBox, controlStyleCenterX | controlStyleFont2);
        display.setControlText(textBox, p.text);
        showAt(textBox, 395, y, 760, 380 - (y - 40));
    }
    else if (plan.textSpan > 0 && p.text[0] != 0)
    {
        // MENU description / FILE text box (the same control: the layouts never need both)
        bool menu = plan.layout == (uint8_t)Layout::MENU;
        display.setControlStyle(textBox, menu ? controlStyleFont1 : controlStyleFont2);
        display.setControlText(textBox, p.text);
        showAt(textBox, kCol * plan.textCol + 10, menu ? 36 : 40, kCol * plan.textSpan - 20, 375);
    }
    else
    {
        hide(textBox);
    }

    // MIXER name row: PAGE_TEXT.text2, one name per strip, LF separated (section 9)
    if (plan.names)
    {
        const char* c = p.text2;
        for (uint8_t s = 0; s < kSlots; s++)
        {
            const char* e = strchr(c, '\n');
            size_t len = e ? (size_t)(e - c) : strlen(c);
            if (plan.use[s] == kUseStrip)
            {
                char full[64];
                size_t n = len < sizeof(full) - 1 ? len : sizeof(full) - 1;
                memcpy(full, c, n);
                full[n] = 0;
                fitText(names[s], sizeof(names[s]), full, 3, (uint16_t)(kCol * plan.span[s] - 10));
                headerData.entry[s].shown = names[s][0] != 0;
            }
            c = e ? e + 1 : c + len;
        }
        refreshHeaders();
    }
}

void PageModule::drawMeters()
{
    const StcModel& m = hostModel();
    bool any = false;
    for (uint8_t s = 0; s < kSlots; s++)
    {
        if (plan.use[s] != kUseStrip || m.page.slots[s].kind != (uint8_t)SlotKind::METER_BAR)
        {
            continue;
        }
        any = true;
        uint8_t peak = m.slotMeterLevel(s);
        // linear peak 0..255 -> -60..0 dB -> 0..100 (stock level bars are in dB)
        int value = 0;
        if (peak > 0)
        {
            float db = 20.0f * log10f((float)peak / 255.0f);
            value = (int)((db + 60.0f) * 100.0f / 60.0f + 0.5f);
            if (value < 0) value = 0;
            if (value > 100) value = 100;
        }
        // stock showLevelBar colours: green, towards red above 60, red from 95
        const Theme& t = display.getTheme();
        uint32_t colour = t.green;
        if (value >= 95)
        {
            colour = t.red;
        }
        else if (value > 80)
        {
            uint32_t g = (uint32_t)(((t.green >> 8) & 0xFF) * (95 - value) / 15);
            colour = (t.red & 0xFF0000) | (g << 8);
        }
        else if (value > 60)
        {
            uint32_t r = (uint32_t)(((t.red >> 16) & 0xFF) * (value - 60) / 20);
            colour = (r << 16) | (t.green & 0xFF00);
        }
        meterData.entry[s].bar.value = (int)colour;
        meterData.entry[s].value = value;
    }
    if (any)
    {
        ++pageStats.meterDraws;
        display.refreshControl(meterRow);
    }
}

void PageModule::drawWave()
{
    if (plan.waveSpan == 0)
    {
        return;
    }
    ++pageStats.waveDraws;
    const WaveState& w = hostModel().page.wave;
    if (!w.hasView || w.points == 0)
    {
        hide(spectrumCtl);
        return;
    }
    int16_t width = kCol * plan.waveSpan;
    if (width > 600)
    {
        width = 600;
    }
    uint16_t pts = w.points < kWavePoints ? w.points : kWavePoints;
    // the host sends exactly the view (600 points fill the stock width); other counts are resampled
    for (int16_t x = 0; x < 600; x++)
    {
        int8_t lo = 0, hi = 0;
        if (x < width)
        {
            uint32_t i = (uint32_t)x * pts / (uint32_t)width;
            if ((w.got[i >> 3] >> (i & 7)) & 1)
            {
                lo = w.minv[i];
                hi = w.maxv[i];
            }
        }
        // i8 -> the stock pixel scale (sample / 300: +-109 for the 218 px wave)
        spectrum.upperData[x] = (int8_t)((int)hi * (kWaveH / 2) / 127);
        spectrum.lowerData[x] = (int8_t)((int)lo * (kWaveH / 2) / 127);
    }
    spectrum.spectrumType = 0;
    spectrum.pointsLimit = strTrackerSpectrum::PointsLimit::k300; // stock: every second column
    spectrum.width = (uint32_t)width;
    display.setControlData(spectrumCtl, &spectrum);
    display.setControlShow(spectrumCtl);
    display.refreshControl(spectrumCtl);
}

void PageModule::drawMarkers()
{
    if (plan.waveSpan == 0)
    {
        return;
    }
    ++pageStats.markerDraws;
    const StcModel& m = hostModel();
    const PageState& p = m.page;
    const WaveState& w = p.wave;
    uint32_t start = w.hasView ? w.start : 0;
    uint32_t end = w.hasView ? w.end : kWaveFull;
    int16_t width = kCol * plan.waveSpan;
    if (width > 600)
    {
        width = 600;
    }
    auto px = [&](uint32_t pos) -> int16_t {
        if (end <= start || pos < start || pos > end)
        {
            return -1;
        }
        int32_t x = (int32_t)(((uint64_t)(pos - start) * (uint32_t)(width - 1)) / (end - start));
        return (int16_t)x;
    };

    points.startPoint = points.endPoint = points.loopPoint1 = points.loopPoint2 = -1;
    points.pointsType = 0;
    points.selected = 0;
    points.zerocrossed = 0;
    bool anyPoint = false, loops = false;
    int16_t playhead = -1, grain = -1;
    slices.sliceCount = 0;
    slices.selected = 0xFF;
    for (uint8_t i = 0; i < p.markerCount; i++)
    {
        const MarkerState& mk = p.markers[i];
        int16_t x = px(mk.pos);
        switch ((MarkerKind)mk.kind)
        {
            case MarkerKind::START:
            case MarkerKind::SEL_START:
                points.startPoint = x;
                anyPoint = true;
                break;
            case MarkerKind::END:
            case MarkerKind::SEL_END:
                points.endPoint = x;
                anyPoint = true;
                break;
            case MarkerKind::LOOP_START:
                points.loopPoint1 = x;
                loops = anyPoint = true;
                break;
            case MarkerKind::LOOP_END:
                points.loopPoint2 = x;
                loops = anyPoint = true;
                break;
            case MarkerKind::PLAYHEAD: playhead = x; break;
            case MarkerKind::GRAIN: grain = x; break;
            case MarkerKind::SLICE:
            case MarkerKind::SLICE_SELECTED:
                if (slices.sliceCount < MAX_SLICE_NUMBER)
                {
                    if (mk.kind == (uint8_t)MarkerKind::SLICE_SELECTED)
                    {
                        slices.selected = slices.sliceCount;
                    }
                    slices.isSliceZerocrossed[slices.sliceCount] = false;
                    slices.slice[slices.sliceCount++] = x;
                }
                break;
            default: break;
        }
    }
    points.pointsType = loops ? 1 : 0;

    // the point(s) being edited are drawn selected, as stock (by the focused / held slots' names)
    uint8_t mask = heldParamMask();
    if (mask == 0 && p.focusList == 0xFF && p.focus < kSlots)
    {
        mask = (uint8_t)(1u << p.focus);
    }
    for (uint8_t s = 0; s < kSlots; s++)
    {
        if (mask & (1u << s))
        {
            points.selected |= pointOfLabel(p.slots[s].top);
        }
    }

    if (anyPoint)
    {
        display.setControlData(pointsCtl, &points);
        display.setControlShow(pointsCtl);
        display.refreshControl(pointsCtl);
    }
    else
    {
        hide(pointsCtl);
    }
    if (slices.sliceCount)
    {
        display.setControlData(slicesCtl, &slices);
        display.setControlShow(slicesCtl);
        display.refreshControl(slicesCtl);
    }
    else
    {
        hide(slicesCtl);
    }
    if (playhead > 0)
    {
        display.setControlValue(playheadCtl, playhead);
        display.setControlShow(playheadCtl);
        display.refreshControl(playheadCtl);
    }
    else
    {
        hide(playheadCtl);
    }
    if (grain > 0)
    {
        display.setControlValue(grainCtl, grain);
        display.setControlShow(grainCtl);
        display.refreshControl(grainCtl);
    }
    else
    {
        hide(grainCtl);
    }
}

void PageModule::setHeader(uint8_t i, int16_t x, int16_t y, int16_t w, int16_t h, uint32_t style,
                           const uint32_t* colors, const char* text, bool shown)
{
    if (i >= PageLabelRowData::kMax)
    {
        return;
    }
    PageLabelRowData::Entry& e = headerData.entry[i];
    e.x = x;
    e.y = y;
    e.w = w;
    e.h = h;
    e.style = style;
    e.colors = colors;
    e.text = text;
    e.shown = shown;
}

void PageModule::refreshHeaders()
{
    if (headerData.shownCount())
    {
        display.setControlShow(headerRow);
    }
    else
    {
        display.setControlHide(headerRow);
    }
    display.refreshControl(headerRow);
}

void PageModule::refreshMeters()
{
    if (meterData.shownCount())
    {
        display.setControlShow(meterRow);
    }
    else
    {
        display.setControlHide(meterRow);
    }
    display.refreshControl(meterRow);
}

void PageModule::slotPlace(uint8_t s, uint16_t place[4]) const
{
    uint8_t span = plan.span[s] ? plan.span[s] : 1;
    bool column = plan.use[s] == kUseBar || plan.use[s] == kUseStrip || plan.use[s] == kUseOptions ||
                  plan.use[s] == kUseList || plan.use[s] == kUseValueEditor;
    place[0] = (uint16_t)(kCol * s + 1);
    place[2] = (uint16_t)(kCol * span - 3);
    if (column)
    {
        // the stock frame over a column (gInstrEdit.cpp framesPlaces)
        place[1] = 31;
        place[3] = 391;
    }
    else
    {
        // a slot drawn on its label only: the frame on the label (gSamplePlay.cpp framesPlaces 0..5)
        place[1] = 424;
        place[3] = 55;
        place[2] = (uint16_t)(kCol * span - 2);
    }
}

void PageModule::drawFrame()
{
    ++pageStats.frameDraws;
    StcModel& m = hostModel();
    const PageState& p = m.page;

    uint16_t place[4];
    for (uint8_t s = 0; s < kSlots; s++)
    {
        slotPlace(s, place);
        frame.setPlace(s, place[0], place[1], place[2], place[3]);
    }

    uint8_t multi = heldParamMask();
    if (multi && !(multi & (multi - 1)))
    {
        multi = 0;
    }

    if (!pageReady())
    {
        frame.hide();
    }
    else if (p.focusList < kLists && plan.ctlOfList[p.focusList] < kListCtls)
    {
        uint8_t c = plan.ctlOfList[p.focusList];
        uint8_t col = plan.ctlCol[c];
        frame.setPlace(col, (uint16_t)(kCol * col + 1), 31, (uint16_t)(kCol * plan.ctlSpan[c] - 3), 391);
        frame.setMultiSelection(0);
        frame.setFocus(col);
        frame.show();
    }
    else if (p.focusList == 0xFF && p.focus < kSlots)
    {
        frame.setMultiSelection(multi);
        frame.setFocus(p.focus);
        frame.show();
    }
    else
    {
        frame.hide();
    }

    drawnFocus = p.focus;
    drawnFocusList = p.focusList;
    drawnMulti = multi;
}

} // namespace stc
