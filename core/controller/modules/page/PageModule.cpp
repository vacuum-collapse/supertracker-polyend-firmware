#include "PageModule.h"

#include "app/DeviceSettings.h"
#include "app/Host.h"
#include "ui/common/PadNotes.h"
#include "ui/common/TransportKeys.h"
#include "ui/Interface.h"
#include "ui/TitleBar.h"

#include "display.h"
#include "mtPadsBacklight.h"

#include <string.h>

// Page screen: life cycle, model changes and input. Input rules: PROTOCOL.md section 7 "Slots" and section 9
// ("Soft buttons on a page", OVER_SLOTS lists, KEYS_RAW, Shift and Delete on pages); the host framework's
// expectations: docs/polyend/PAGES.md section 2. Up / Down follow what is drawn (README "Page screen"; PROTOCOL.md
// section 7 as of firmware 0.1.1): lists and OPTIONS list columns Up = previous / up, bars and values Up = +1.

namespace stc
{

PageModule pageModule;
PageStats pageStats;

namespace
{
constexpr uint8_t kWrap = 0x80; // PARAM_TURN.mods bit 7: wrap around (a focused OPTIONS button pressed again)
constexpr uint32_t kEnsureIntervalMs = 250;
// held picker key -> popup (the Pattern screen's delays: stock 500 ms for the note popup, 180 ms for the lists)
constexpr uint32_t kNotePickerDelayMs = 500;
constexpr uint32_t kListPickerDelayMs = 180;

void functSoftButton(uint8_t button, uint8_t state) { pageModule.softButton(button, state); }
void functJog(int16_t value) { pageModule.jog(value); }
void functKey(uint8_t button, uint8_t state) { pageModule.key(button, state); }
void functPads(uint8_t pad, uint8_t state, int16_t velocity)
{
    (void)velocity;
    pageModule.pad(pad, state);
}

// the keys a page handles (module keys are the Interface's: it opens their screens or sends SCREEN again)
const uint8_t kPageKeys[] = {
    interfaceButtonPlay,  interfaceButtonCopy,   interfaceButtonInsert,    interfaceButtonUp,
    interfaceButtonDelete, interfaceButtonRec,   interfaceButtonShift,     interfaceButtonLeft,
    interfaceButtonDown,  interfaceButtonRight,  interfaceButtonNote,      interfaceButtonInstr,
    interfaceButtonColumnFx1, interfaceButtonColumnFx2,
};
} // namespace

//=======================================================================
// life cycle

void PageModule::start(uint32_t options)
{
    screen = ModuleOptions::screen(options);
    ++pageStats.starts;

    gesture = 0;
    heldButtons = 0;
    pressSent = 0;
    shownPage = false;
    shownPageId = 0xFFFF;
    memset(&plan, 0, sizeof(plan));
    drawnFocus = drawnFocusList = 0xFF;
    drawnMulti = 0;
    metersPending = false;
    pickerArmed = StepPopup::kNone;
    edgeKeyArmed = 3;
    focusSentPage = 0xFFFF; // (re)entered: the focus of a cached page is reported again
    focusSeenPage = 0xFFFF;
    focusForce = false;
    resetForPage();

    titleBar->setCentreText("");
    titleBar->show();

    for (uint8_t i = 0; i < kSlots; i++)
    {
        ip->setButtonObj(interfaceButton0 + i, functSoftButton);
    }
    for (uint8_t k : kPageKeys)
    {
        ip->setButtonObj(k, functKey);
    }
    ip->setPotObj(interfacePot0, functJog, false); // no Shift acceleration on pages (PROTOCOL.md section 7)
    PadNotes::install(nullptr);                     // LEDs from PAD_MAP; the page wraps the pad handler
    ip->setPadsGlobal(functPads);

    // bits set while another screen was shown are stale: everything is drawn from the model now
    hostModel().takeDirty(Dirty::PAGE | Dirty::SLOTS | Dirty::OPTIONS | Dirty::LISTS | Dirty::WAVE | Dirty::MARKERS |
                          Dirty::PAGE_TEXT | Dirty::TITLE | Dirty::METERS | Dirty::SLOT_METERS);
    drawAll();
    display.synchronizeRefresh();
}

void PageModule::stop()
{
    // release what the host saw pressed, so a held Preview stops when the screen changes
    StcModel& m = hostModel();
    if (pageReady())
    {
        for (uint8_t s = 0; s < kSlots; s++)
        {
            if (pressSent & (1u << s))
            {
                m.out.sendSlotPress(m.page.pageId, s, KeyState::RELEASE, mods());
            }
        }
    }
    pressSent = 0;
    heldButtons = 0;
    pickerArmed = StepPopup::kNone;
    if (popup.visible())
    {
        popup.hide(); // no SELECT: the screen is left (the controls go with it)
    }
    PadNotes::releaseAll();
}

void PageModule::reselect(uint32_t options)
{
    // The Interface reports SCREEN with the "again" flag (PageModule registers no module key); the host answers
    // with the next sub-page.
    (void)options;
}

void PageModule::onSessionChanged(bool active)
{
    (void)active; // page screens are left by the Interface when the session ends
}

bool PageModule::pageReady() const
{
    const StcModel& m = hostModel();
    return m.page.valid && m.page.screen == (uint8_t)screen;
}

void PageModule::resetForPage()
{
    for (uint8_t i = 0; i < kSlots; i++)
    {
        optTop[i] = 0;
    }
    for (uint8_t i = 0; i < kLists; i++)
    {
        listTop[i] = 0;
    }
    gesture = 0;
}

void PageModule::update()
{
    StcModel& m = hostModel();
    // the slot / list masks first: takeDirty(SLOTS | LISTS) would clear them
    const uint32_t pending = m.peekDirty();
    uint8_t slots = (pending & Dirty::SLOTS) ? m.takeDirtySlots() : 0;
    uint8_t listBits = (pending & Dirty::LISTS) ? m.takeDirtyLists() : 0;
    uint32_t d = m.takeDirty(Dirty::PAGE | Dirty::OPTIONS | Dirty::WAVE | Dirty::MARKERS | Dirty::PAGE_TEXT |
                             Dirty::TITLE | Dirty::METERS | Dirty::SLOT_METERS) |
                 (pending & (Dirty::SLOTS | Dirty::LISTS));
    uint32_t now = hostNowMs();

    bool ready = pageReady();
    if (ready)
    {
        reportFocus(); // the focus the last pass left (input, a new PAGE), at most one FOCUS per change
    }

    // pickers: open after the hold delay; close (without SELECT) when the page lost the flag
    if (popup.visible())
    {
        uint8_t need = popup.kind() == StepPopup::kNote ? PageFlags::NOTE_PICKER : PageFlags::INSTRUMENT_PICKER;
        if (!ready || !(m.page.flags & need))
        {
            closePicker();
        }
    }
    else if (pickerArmed != StepPopup::kNone)
    {
        uint32_t delay = pickerArmed == StepPopup::kNote ? kNotePickerDelayMs : kListPickerDelayMs;
        if ((uint32_t)(now - pickerPressMs) > delay)
        {
            StepPopup::Kind k = pickerArmed;
            pickerArmed = StepPopup::kNone;
            openPicker(k);
        }
    }
    if (!popup.visible())
    {
        PadNotes::update();
    }
    if (popup.visible() && popup.kind() == StepPopup::kNote)
    {
        // the full-screen note popup covers the page: model changes are drawn when it closes (drawAll)
        publishStats();
        return;
    }

    if (!ready)
    {
        if (shownPage || (d & (Dirty::PAGE | Dirty::TITLE)))
        {
            drawAll(); // the empty frame with the screen's name
            display.synchronizeRefresh();
        }
        return;
    }

    bool redraw = false;
    if (!shownPage || m.page.pageId != shownPageId)
    {
        drawAll(); // a new page: everything (and the per-page positions) from the model
        display.synchronizeRefresh();
        publishStats();
        return;
    }

    // the structure may have changed (PAGE, a LIST_INFO moving a list): re-place the controls only if it did
    if (d & (Dirty::PAGE | Dirty::LISTS | Dirty::SLOTS))
    {
        Plan next;
        computePlan(next);
        if (memcmp(&next, &plan, sizeof(plan)) != 0)
        {
            plan = next;
            drawAll();
            display.synchronizeRefresh();
            publishStats();
            return;
        }
    }

    if (d & Dirty::TITLE)
    {
        drawTitle();
        redraw = true;
    }
    if (d & (Dirty::PAGE | Dirty::OPTIONS))
    {
        slots = 0xFF;
    }
    for (uint8_t s = 0; s < kSlots; s++)
    {
        if (slots & (1u << s))
        {
            drawSlot(s);
            redraw = true;
        }
    }
    if (slots)
    {
        bar.refresh();
    }
    for (uint8_t l = 0; l < kLists; l++)
    {
        if (listBits & (1u << l))
        {
            drawList(l);
            redraw = true;
        }
    }
    if (d & (Dirty::PAGE_TEXT | Dirty::PAGE))
    {
        drawText();
        redraw = true;
    }
    if (d & (Dirty::WAVE | Dirty::PAGE))
    {
        drawWave();
        redraw = true;
    }
    if (d & (Dirty::MARKERS | Dirty::WAVE | Dirty::PAGE))
    {
        drawMarkers();
        redraw = true;
    }

    // focus (moved by the user here, or by the model after a slot / list change)
    uint8_t multi = heldParamMask();
    if (multi && !(multi & (multi - 1)))
    {
        multi = 0; // one held button is the focus itself
    }
    if (m.page.focus != drawnFocus || m.page.focusList != drawnFocusList || multi != drawnMulti || (d & Dirty::PAGE))
    {
        drawFrame();
        drawMarkers(); // the edited point is highlighted
        redraw = true;
    }

    // meters: at most 20 redraws per second
    if (d & (Dirty::METERS | Dirty::SLOT_METERS))
    {
        metersPending = true;
    }
    if (metersPending && (uint32_t)(now - lastMeterMs) >= 50)
    {
        lastMeterMs = now;
        metersPending = false;
        drawMeters();
        redraw = true;
    }

    // list windows: keep asking for what the visible rows need (the model re-asks after 500 ms)
    if ((uint32_t)(now - lastEnsureMs) >= kEnsureIntervalMs)
    {
        lastEnsureMs = now;
        for (uint8_t l = 0; l < kLists; l++)
        {
            syncListWindow(l);
        }
    }

    if (m.page.flags & PageFlags::HAS_WAVE)
    {
        m.requestWaveIfNeeded();
    }

    if (redraw)
    {
        display.synchronizeRefresh();
    }
    publishStats();
}

void PageModule::reportFocus()
{
    StcModel& m = hostModel();
    const PageState& p = m.page;
    uint8_t list = p.focusList < kLists ? p.focusList : 0xFF;
    uint8_t slot = (list == 0xFF && p.focus < kSlots) ? p.focus : 0xFF;
    if (!focusForce && p.pageId == focusSentPage && slot == focusSentSlot && list == focusSentList)
    {
        return;
    }
    if (p.pageId != focusSentPage)
    {
        // a new page (or the screen entered): one FOCUS once the focus is decided, not one per message of the burst
        uint32_t now = hostNowMs();
        if (p.pageId != focusSeenPage)
        {
            focusSeenPage = p.pageId;
            focusSeenMs = now;
            return;
        }
        if ((uint32_t)(now - focusSeenMs) < kFocusSettleMs)
        {
            return;
        }
    }
    if (m.out.sendFocus(p.pageId, slot, list))
    {
        focusSentPage = p.pageId;
        focusSentSlot = slot;
        focusSentList = list;
        focusForce = false;
        ++pageStats.focusSent;
    }
}

void PageModule::publishStats()
{
    const PageState& p = hostModel().page;
    pageStats.focus = p.focus;
    pageStats.focusList = p.focusList;
    pageStats.multi = drawnMulti;
    pageStats.gesture = gesture;
    pageStats.popupKind = popup.kind();
    pageStats.popupValue = (uint32_t)popup.value();
    uint8_t c = 0xFF;
    if (p.focusList < kLists)
    {
        c = plan.ctlOfList[p.focusList];
    }
    else if (p.focus < kSlots)
    {
        uint8_t l = hostModel().focusedList();
        c = l < kLists ? plan.ctlOfList[l] : plan.ctlOfSlot[p.focus];
    }
    pageStats.focusRow = c < kListCtls ? rows[c].selected : -1;
    for (uint8_t l = 0; l < kLists; l++)
    {
        pageStats.listTop[l] = listTop[l];
        pageStats.listSelected[l] = p.lists[l].selected;
        pageStats.listWinStart[l] = p.lists[l].winStart;
    }
}

//=======================================================================
// input

uint8_t PageModule::mods() const
{
    uint8_t m = 0;
    if (ui->isButtonPressed(interfaceButtonShift)) m |= Mods::SHIFT;
    if (ui->isButtonPressed(interfaceButtonRec)) m |= Mods::REC;
    if (ui->isButtonPressed(interfaceButtonPattern)) m |= Mods::PATTERN;
    if (ui->isButtonPressed(interfaceButtonNote)) m |= Mods::NOTE;
    if (ui->isButtonPressed(interfaceButtonInstr)) m |= Mods::INSTR;
    if (ui->isButtonPressed(interfaceButtonColumnFx1)) m |= Mods::FX1;
    if (ui->isButtonPressed(interfaceButtonColumnFx2)) m |= Mods::FX2;
    return m;
}

uint8_t PageModule::coveringSlot(uint8_t button) const
{
    const PageState& p = hostModel().page;
    uint8_t at = button;
    while (at > 0 && (p.slots[at].flags & SlotFlags::CONTINUED))
    {
        at--;
    }
    return at;
}

bool PageModule::isParamKind(uint8_t slot) const
{
    const SlotState& s = hostModel().page.slots[slot];
    SlotKind k = (SlotKind)s.kind;
    return k == SlotKind::BAR || k == SlotKind::VALUE || k == SlotKind::OPTIONS || k == SlotKind::METER_BAR;
}

bool PageModule::isMultiKind(uint8_t slot) const
{
    SlotKind k = (SlotKind)hostModel().page.slots[slot].kind;
    return k == SlotKind::BAR || k == SlotKind::VALUE || k == SlotKind::METER_BAR;
}

bool PageModule::focusDrawnAsList() const
{
    const PageState& p = hostModel().page;
    if (p.focusList != 0xFF || p.focus >= kSlots)
    {
        return false;
    }
    // the plan says what the slot is drawn as: an OPTIONS / LIST slot without a list column (no control left)
    // shows its value in the label and follows the value rule
    return plan.use[p.focus] == kUseOptions || plan.use[p.focus] == kUseList;
}

uint8_t PageModule::heldParamMask() const
{
    if (!pageReady())
    {
        return 0;
    }
    const StcModel& m = hostModel();
    uint8_t mask = 0;
    for (uint8_t b = 0; b < kSlots; b++)
    {
        if (!(heldButtons & (1u << b)))
        {
            continue;
        }
        uint8_t s = coveringSlot(b);
        if (isMultiKind(s) && m.slotFocusable(s))
        {
            mask |= (uint8_t)(1u << s);
        }
    }
    return mask;
}

void PageModule::focusChanged()
{
    gesture = 0; // a new gesture for the next turn
}

void PageModule::softButton(uint8_t button, uint8_t state)
{
    if (button >= kSlots)
    {
        return;
    }
    if (popup.visible() && state != buttonRelease)
    {
        return; // the picker takes the inputs (a release still ends a press the host saw)
    }
    if (state == buttonPress)
    {
        heldButtons |= (uint8_t)(1u << button);
    }
    else if (state == buttonRelease)
    {
        heldButtons &= (uint8_t)~(1u << button);
    }

    StcModel& m = hostModel();
    if (!pageReady())
    {
        return;
    }
    PageState& p = m.page;
    uint8_t at = coveringSlot(button);
    const SlotState& s = p.slots[at];
    SlotKind kind = (SlotKind)s.kind;
    uint8_t md = mods();
    uint8_t bit = (uint8_t)(1u << at);

    // ACTION and METER_BAR: SLOT_PRESS press, hold, release
    if (kind == SlotKind::ACTION || kind == SlotKind::METER_BAR)
    {
        if (state == buttonPress)
        {
            if (s.flags & SlotFlags::INACTIVE)
            {
                return;
            }
            if (kind == SlotKind::METER_BAR && m.slotFocusable(at))
            {
                m.setFocus(at);
                focusChanged();
            }
            if (m.out.sendSlotPress(p.pageId, at, KeyState::PRESS, md))
            {
                pressSent |= bit;
            }
        }
        else if (state == buttonHold)
        {
            if (pressSent & bit)
            {
                m.out.sendSlotPress(p.pageId, at, KeyState::HOLD, md);
            }
        }
        else if (pressSent & bit)
        {
            pressSent &= (uint8_t)~bit;
            m.out.sendSlotPress(p.pageId, at, KeyState::RELEASE, md);
        }
        return;
    }

    if (state != buttonPress)
    {
        return; // focusing kinds act on the press only
    }
    if (!m.slotFocusable(at))
    {
        return; // EMPTY, INACTIVE, NO_FOCUS
    }

    bool focused = p.focusList == 0xFF && p.focus == at;
    if (!focused)
    {
        m.setFocus(at);
        focusChanged();
        return;
    }

    // a new press: a new gesture (multi-select keeps the turn's own gesture logic)
    gesture = 0;
    if ((s.flags & SlotFlags::ARROWS) && s.span >= 2)
    {
        // the stock double arrow: left button previous, right button next (no wrap)
        int16_t delta = (button == at) ? -1 : 1;
        m.out.sendParamTurn(p.pageId, bit, delta, md, m.out.newGesture());
        return;
    }
    if (kind == SlotKind::OPTIONS)
    {
        m.out.sendParamTurn(p.pageId, bit, 1, (uint8_t)(md | kWrap), m.out.newGesture());
    }
}

void PageModule::turn(int16_t delta)
{
    StcModel& m = hostModel();
    if (!pageReady() || delta == 0)
    {
        return;
    }
    PageState& p = m.page;
    uint8_t md = mods();

    uint8_t held = heldParamMask();
    uint8_t list = held ? 0xFF : m.focusedList();
    if (list != 0xFF)
    {
        const ListState& l = p.lists[list];
        if (l.total == 0)
        {
            return;
        }
        int64_t idx = (int64_t)l.selected + delta;
        if (idx < 0) idx = 0;
        if (idx > (int64_t)l.total - 1) idx = (int64_t)l.total - 1;
        if ((uint32_t)idx != l.selected)
        {
            m.listSelectLocal(list, (uint32_t)idx, md);
        }
        return;
    }

    uint8_t mask = held;
    if (mask == 0)
    {
        if (p.focus >= kSlots || !m.slotFocusable(p.focus))
        {
            return;
        }
        mask = (uint8_t)(1u << p.focus);
    }
    if (gesture == 0)
    {
        gesture = m.out.newGesture();
    }
    m.out.sendParamTurn(p.pageId, mask, delta, md, gesture);
}

void PageModule::jog(int16_t delta)
{
    if (popup.visible())
    {
        popup.jog(delta);
        publishStats();
        return;
    }
    turn(delta);
}

void PageModule::sendKey(uint8_t button, uint8_t state)
{
    StcModel& m = hostModel();
    if (!pageReady())
    {
        return;
    }
    KeyState ks = state == buttonPress ? KeyState::PRESS : (state == buttonHold ? KeyState::HOLD : KeyState::RELEASE);
    m.out.sendKey(m.page.pageId, (Key)button, ks, mods());
}

void PageModule::key(uint8_t button, uint8_t state)
{
    StcModel& m = hostModel();
    const bool ready = pageReady();
    const PageState& p = m.page;

    if (state == buttonRelease && (button == interfaceButtonLeft || button == interfaceButtonRight))
    {
        edgeKeyArmed |= button == interfaceButtonLeft ? 1 : 2; // also when a picker took the press
    }
    if (popup.visible())
    {
        // the picker takes the arrows; Play, Shift and the picker keys keep working, the rest waits
        StepPopup::Dir dir;
        switch (button)
        {
            case interfaceButtonUp: dir = StepPopup::kUp; break;
            case interfaceButtonDown: dir = StepPopup::kDown; break;
            case interfaceButtonLeft: dir = StepPopup::kLeft; break;
            case interfaceButtonRight: dir = StepPopup::kRight; break;
            case interfaceButtonPlay:
            case interfaceButtonShift:
            case interfaceButtonInstr:
            case interfaceButtonNote: dir = (StepPopup::Dir)0xFF; break;
            default: return;
        }
        if (dir != (StepPopup::Dir)0xFF)
        {
            if (state == buttonPress)
            {
                popup.arrow(dir);
                if (popup.kind() == StepPopup::kInstrument)
                {
                    padsBacklight.clearGlobalPads(1, 1, 1);
                    popup.lightPads(deviceSettings.padsLightBack());
                }
                publishStats();
            }
            return;
        }
    }

    switch (button)
    {
        case interfaceButtonPlay:
            if (state == buttonPress)
            {
                TransportKeys::onPlay(ui->isShiftPressed());
            }
            return;

        case interfaceButtonShift:
            if (state != buttonHold)
            {
                sendKey(button, state); // KEY SHIFT press / release on every page (section 9)
            }
            return;

        case interfaceButtonUp:
        case interfaceButtonDown:
            if (state != buttonPress)
            {
                return;
            }
            if (ready && !heldParamMask() && m.focusedList() != 0xFF)
            {
                turn(button == interfaceButtonUp ? -1 : 1); // a list: Up moves the selection up (index - 1)
            }
            else if (ready && (heldParamMask() || m.slotFocusable(p.focus)))
            {
                // Up/Down follow what is drawn (stock changeParamValue inverts arrows on lists): a focused OPTIONS
                // (or LIST) slot drawn as a list column moves its highlight up with Up (PARAM_TURN -1 = previous
                // option) and down with Down (+1 = next option); bars and values: Up = +1, Down = -1. Held
                // buttons are bars / values only (OPTIONS cannot be multi-selected).
                int16_t up = (!heldParamMask() && focusDrawnAsList()) ? -1 : 1;
                turn(button == interfaceButtonUp ? up : (int16_t)-up);
            }
            else
            {
                sendKey(button, buttonPress); // nothing to turn: the host may use the key
                sendKey(button, buttonRelease);
            }
            return;

        case interfaceButtonLeft:
        case interfaceButtonRight:
            if (ready && (p.flags & PageFlags::KEYS_RAW))
            {
                sendKey(button, state); // the mixers change the bank (section 9)
                return;
            }
        {
            uint8_t bit = button == interfaceButtonLeft ? 1 : 2;
            if (state == buttonRelease)
            {
                edgeKeyArmed |= bit; // the next press is a real one (held arrows repeat the press only)
                return;
            }
            if (ready && state == buttonPress)
            {
                if (m.moveFocus(button == interfaceButtonLeft ? -1 : 1))
                {
                    focusChanged();
                }
                else if (edgeKeyArmed & bit)
                {
                    // at the edge of the focus order (or nothing focusable): the host may act on it (it knows
                    // the pane from FOCUS); once per real press, not for the auto-repeat
                    edgeKeyArmed &= (uint8_t)~bit;
                    sendKey(button, buttonPress);
                    sendKey(button, buttonRelease);
                }
            }
            return;
        }

        case interfaceButtonDelete:
        {
            if (!ready)
            {
                return;
            }
            // a focused (or held) parameter: PARAM_RESET; a list or nothing focusable: KEY DELETE
            uint8_t mask = heldParamMask();
            if (mask == 0 && m.focusedList() == 0xFF && p.focus < kSlots && m.slotFocusable(p.focus) &&
                isParamKind(p.focus))
            {
                mask = (uint8_t)(1u << p.focus);
            }
            if (mask)
            {
                if (state == buttonPress)
                {
                    m.out.sendParamReset(p.pageId, mask);
                }
                return;
            }
            sendKey(button, state);
            return;
        }

        case interfaceButtonInstr:
            if ((ready && (p.flags & PageFlags::INSTRUMENT_PICKER)) || popup.kind() == StepPopup::kInstrument)
            {
                pickerKey(StepPopup::kInstrument, state); // hold = instrument popup, release = INSTRUMENT_OP SELECT
                return;
            }
            sendKey(button, state);
            return;

        case interfaceButtonNote:
            if ((ready && (p.flags & PageFlags::NOTE_PICKER)) || popup.kind() == StepPopup::kNote)
            {
                pickerKey(StepPopup::kNote, state); // hold = note popup (pads audition), nothing sent
                return;
            }
            sendKey(button, state);
            return;

        default:
            sendKey(button, state); // Copy, Insert, Rec, FX1, FX2: KEY press / hold / release
            return;
    }
}

void PageModule::pad(uint8_t padIndex, uint8_t state)
{
    StcModel& m = hostModel();
    if (state == padHold)
    {
        return;
    }
    if (popup.visible())
    {
        pickerPad(padIndex, state);
        return;
    }
    if (pageReady() && (m.page.flags & PageFlags::PADS_RAW))
    {
        m.out.sendPad(m.page.pageId, padIndex, state == padPress ? KeyState::PRESS : KeyState::RELEASE, mods());
        return;
    }
    PadNotes::onPad(padIndex, state, 0);
}

//=======================================================================
// pickers

void PageModule::pickerKey(StepPopup::Kind kind, uint8_t state)
{
    if (state == buttonPress)
    {
        if (!popup.visible())
        {
            pickerArmed = kind;
            pickerPressMs = hostNowMs();
        }
        return;
    }
    if (state != buttonRelease)
    {
        return;
    }
    if (pickerArmed == kind)
    {
        pickerArmed = StepPopup::kNone; // released before the popup opened: nothing
    }
    if (popup.kind() != kind)
    {
        return;
    }
    if (kind == StepPopup::kInstrument)
    {
        StcModel& m = hostModel();
        uint16_t pick = popup.instrument();
        if (pick < m.instrumentCount())
        {
            m.out.sendInstrumentOp(InstrumentOp::SELECT, pick, 0); // PROTOCOL.md section 7
        }
    }
    closePicker();
}

void PageModule::openPicker(StepPopup::Kind kind)
{
    StcModel& m = hostModel();
    PadNotes::releaseAll();
    titleBar->hide(); // the popup draws its own title row (popups/README.md)
    if (kind == StepPopup::kNote)
    {
        // full screen, as the stock note popup: the page underneath is hidden and redrawn when it closes
        hideWorkArea();
        frame.hide();
        bar.hide();
        popup.showNote(-1);
    }
    else
    {
        popup.setScreenTitle(titleBar->getTitle());
        popup.showInstrument(m.project.currentInstrument);
    }
    padsBacklight.clearGlobalPads(1, 1, 1);
    popup.lightPads(deviceSettings.padsLightBack());
    display.synchronizeRefresh();
    publishStats();
}

void PageModule::closePicker()
{
    if (!popup.visible())
    {
        return;
    }
    StepPopup::Kind kind = popup.kind();
    PadNotes::releaseAll();
    popup.hide();
    focusForce = true; // the frame is back: the host hears the focus again
    titleBar->show(true);
    if (kind == StepPopup::kNote)
    {
        drawAll(); // the page as the model has it now
    }
    else
    {
        drawTitle();
    }
    padsBacklight.clearGlobalPads(1, 1, 1);
    PadNotes::invalidate(); // the back layer from PAD_MAP again on the next update()
    display.synchronizeRefresh();
    publishStats();
}

void PageModule::pickerPad(uint8_t pad, uint8_t state)
{
    if (state == padPress)
    {
        popup.pickPad(pad);
        if (popup.kind() == StepPopup::kNote)
        {
            PadNotes::onPad(pad, state, 0); // audition through the pad map
        }
        padsBacklight.clearGlobalPads(1, 1, 1);
        popup.lightPads(deviceSettings.padsLightBack());
        padsBacklight.setFrontLayer(1, deviceSettings.padsLightFront(), pad);
        publishStats();
    }
    else if (state == padRelease)
    {
        padsBacklight.setFrontLayer(0, 0, pad);
        PadNotes::onPad(pad, state, 0); // NOTE off if the press sent one
    }
}

} // namespace stc
