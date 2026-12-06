#include "Overlays.h"

#include "app/Host.h"
#include "ui/InterfaceDefs.h"
#include "ui/TitleBar.h"

#include "display.h"

#include <string.h>

namespace stc
{

// Characters per popup line before the word wrap: the 450 px info / dialog popup and the 300 px progress popup in
// the popup font (measured on screenshots: about 7.5 px per character of ordinary text).
static constexpr uint8_t kPopupWrap = 56;
static constexpr uint8_t kProgressWrap = 36;

OverlayManager overlays;

//==================================================================================================================
// PopupText

void PopupText::init()
{
    // stock InterfacePopups::initPopupsDisplayControls (prop3)
    strControlProperties prop;
    prop.style = (controlStyleBackground | (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0));
    prop.x = 800 / 2 - 150;
    prop.y = 480 / 2 - 50;
    prop.w = 300;
    prop.h = 70;
    prop.data = nullptr;
    prop.colors = display.getTheme().popupTextColors;
    popup = display.createControl<cTextPopup>(&prop);
    count = 0;
}

void PopupText::refreshColors()
{
    display.setControlColors(popup, display.getTheme().popupTextColors);
}

void PopupText::setText(const char* title, const char* text, uint32_t color, uint8_t wrap)
{
    if (wrap == 0 || wrap > kLineLen)
    {
        wrap = kLineLen;
    }
    count = 0;
    if (title != nullptr && title[0] != 0)
    {
        strncpy(lines[0], title, kLineLen);
        lines[0][kLineLen] = 0;
        lineStyles[0] = controlStyleCenterX | controlStyleCenterY | controlStyleFont3; // 14 bold
        count = 1;
    }

    const char* p = text != nullptr ? text : "";
    while (count < kMaxLines)
    {
        const char* lf = strchr(p, '\n');
        size_t n = lf != nullptr ? (size_t)(lf - p) : strlen(p);
        size_t skip = n; // characters consumed by this line (without the LF)
        if (n > wrap)
        {
            // word wrap: the last space within the width; none: cut at the width
            size_t at = wrap;
            while (at > 0 && p[at] != ' ')
            {
                at--;
            }
            if (at == 0)
            {
                n = wrap;
                skip = wrap;
            }
            else
            {
                n = at;
                skip = at + 1;
                while (n > 0 && p[n - 1] == ' ')
                {
                    n--;
                }
            }
        }
        memcpy(lines[count], p, n);
        lines[count][n] = 0;
        lineStyles[count] = controlStyleCenterX | controlStyleCenterY;
        count++;
        if (skip < (lf != nullptr ? (size_t)(lf - p) : strlen(p)))
        {
            p += skip; // the rest of this line goes on the next one
            continue;
        }
        if (lf == nullptr)
        {
            break;
        }
        p = lf + 1;
    }
    // a text ending in LF has no empty last line
    uint8_t first = (title != nullptr && title[0] != 0) ? 1 : 0;
    if (count > first + 1 && lines[count - 1][0] == 0)
    {
        count--;
    }

    for (uint8_t i = 0; i <= kMaxLines; i++)
    {
        linePtrs[i] = i < count ? lines[i] : nullptr;
        if (i >= count)
        {
            lineStyles[i] = controlStyleCenterX | controlStyleCenterY;
        }
        lineColors[i] = color;
        stylePtrs[i] = &lineStyles[i];
        colorPtrs[i] = &lineColors[i];
    }
}

void PopupText::show(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t extraLines)
{
    data.textLinesCount = count + extraLines;
    data.multiLineText = linePtrs;
    data.multiLineStyle = stylePtrs;
    data.multiLineColors = colorPtrs;

    display.setControlData(popup, &data);
    display.setControlPosition(popup, x, y);
    display.setControlSize(popup, w, h);
    display.setControlStyle(popup,
                            controlStyleShow | controlStyleCenterY | controlStyleCenterX | controlStyleBackground |
                              (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0) |
                              controlStyleNoTransparency);
    display.setControlShow(popup);
    display.refreshControl(popup);
}

void PopupText::hide()
{
    display.setControlHide(popup);
    display.refreshControl(popup);
}

//==================================================================================================================
// OverlayManager

void OverlayManager::initControls()
{
    // creation order = drawing order from the top: toast above the dialog above the keyboard
    strControlProperties prop1;
    prop1.x = 190;
    prop1.y = 170;
    prop1.style = controlStyleValue_0_100 | controlStyleCenterX | controlStyleNoTransparency;
    prop1.h = 100;
    prop1.colors = display.getTheme().popupHorizontalBarColors;
    progressBar = display.createControl<cHorizontalBar>(&prop1);

    toastText.init();
    dialogText.init();
    bar.init();
    keyboard.initControls();
}

void OverlayManager::refreshColors()
{
    display.setControlColors(progressBar, display.getTheme().popupHorizontalBarColors);
    toastText.refreshColors();
    dialogText.refreshColors();
    keyboard.refreshColors();
}

uint8_t OverlayManager::update(bool session, uint32_t nowMs)
{
    StcModel& m = hostModel();
    uint8_t events = kNone;

    if (!session)
    {
        // the host's overlays never outlive the session; the device's own notice stays (a firmware update
        // countdown may run before the session's first full sync, 0.1.2: FileTransfer ends it)
        bool modal = isModal();
        if (modal || toastShown)
        {
            closeAll(true);
        }
        bool still = isModal();
        if (modal && !still)
        {
            events |= kModalClosed;
        }
        else if (still && !wasModal)
        {
            events |= kModalOpened;
        }
        wasModal = still;
        return events;
    }

    // the overlay bits belong to the Interface, not to the screen on show
    m.takeDirty(Dirty::TOAST | Dirty::DIALOG | Dirty::TEXT_INPUT);

    if (suspended)
    {
        return kNone;
    }

    // text input
    if (m.textInput.pending)
    {
        m.textInput.pending = false;
        if (m.textInput.active)
        {
            keyboard.open(m.textInput, titleBar);
            applyBar();
        }
    }

    // dialog (a device notice on show keeps it pending)
    if (m.dialog.pending && !noticeShown)
    {
        m.dialog.pending = false;
        if (m.dialog.active)
        {
            openDialog();
        }
        else if (dialogShown)
        {
            closeDialog();
        }
    }

    // toast: new request, or expired (the model clears `active`)
    bool visible = m.toastVisible(nowMs);
    if (localProgress)
    {
        // the device's own progress popup is on show: host toasts wait (pending stays set)
    }
    else if (m.toast.pending)
    {
        m.toast.pending = false;
        if (visible)
        {
            showToast(nowMs);
        }
        else if (toastShown)
        {
            hideToast();
        }
    }
    else if (toastShown && !visible)
    {
        hideToast();
    }

    bool modal = isModal();
    if (modal && !wasModal)
    {
        events |= kModalOpened;
    }
    else if (!modal && wasModal)
    {
        events |= kModalClosed;
    }
    wasModal = modal;
    return events;
}

//==================================================================================================================
// toast

void OverlayManager::showToast(uint32_t nowMs)
{
    (void)nowMs;
    const ToastState& t = hostModel().toast;
    toastKind = t.kind;

    if (t.kind == (uint8_t)ToastKind::PROGRESS)
    {
        // stock showProgressPopup / changePopupProgress: text in the upper third, the bar below it
        toastText.setText(nullptr, t.text, 0xFFFFFFFF, kProgressWrap);
        uint8_t n = toastText.lineCount();
        int16_t h = 70 + (n > 1 ? (n - 1) * 24 : 0);
        int16_t cy = 480 / 2 - 15;
        toastText.show(800 / 2, cy, 300, h, 1);

        display.setControlPosition(progressBar, 250, cy + h / 2 - 65);
        display.setControlSize(progressBar, 300, 70);
        display.setControlValue(progressBar, t.percent);
        display.setControlShow(progressBar);
        display.refreshControl(progressBar);
    }
    else
    {
        // stock showInfoPopup: 450 x 80 centred; ERROR in red
        uint32_t color = t.kind == (uint8_t)ToastKind::ERROR ? display.getTheme().red : 0xFFFFFFFF;
        toastText.setText(nullptr, t.text, color, kPopupWrap);
        uint8_t n = toastText.lineCount();
        int16_t h = n <= 2 ? 80 : (int16_t)(27 * (n + 1));
        toastText.show(800 / 2, 480 / 2, 450, h);

        display.setControlHide(progressBar);
        display.refreshControl(progressBar);
    }
    toastShown = true;
    display.synchronizeRefresh();
}

void OverlayManager::hideToast()
{
    toastText.hide();
    display.setControlValue(progressBar, 0);
    display.setControlHide(progressBar);
    display.refreshControl(progressBar);
    toastShown = false;
    display.synchronizeRefresh();
}

//==================================================================================================================
// dialog

void OverlayManager::openDialog()
{
    StcModel& m = hostModel();
    const DialogState& d = m.dialog;
    dialogId = d.id;

    // a question replaces the message on show (a later TOAST is drawn above the dialog again)
    if (toastShown)
    {
        hideToast();
        m.toast.active = false;
    }
    dialogButtonMask = 0;
    for (uint8_t i = 0; i < d.buttonCount; i++)
    {
        if (d.buttons[i].slot < SoftButtonBar::kSlots && d.buttons[i].label[0] != 0)
        {
            dialogButtonMask |= (uint8_t)(1u << d.buttons[i].slot);
        }
    }

    dialogText.setText(d.title, d.text, 0xFFFFFFFF, kPopupWrap);
    uint8_t n = dialogText.lineCount();
    int16_t h = n <= 2 ? 80 : (int16_t)(27 * (n + 1));
    dialogText.show(800 / 2, 480 / 2, 450, h);

    dialogShown = true;
    applyBar();
    display.synchronizeRefresh();
}

void OverlayManager::closeDialog()
{
    if (!dialogShown)
    {
        return;
    }
    dialogShown = false;
    dialogText.hide();
    applyBar();
    display.synchronizeRefresh();
}

void OverlayManager::pressDialogButton(uint8_t slot)
{
    if (slot >= SoftButtonBar::kSlots || !(dialogButtonMask & (1u << slot)))
    {
        return;
    }
    StcModel& m = hostModel();
    m.out.sendDialogReply(dialogId, slot);
    if (m.dialog.id == dialogId)
    {
        m.dialog.active = false;
    }
    closeDialog();
}

// the labels of the top modal overlay (dialog over keyboard), or none
void OverlayManager::applyBar()
{
    if (suspended)
    {
        return;
    }
    if (!dialogShown && !keyboard.isActive())
    {
        if (barShown)
        {
            bar.hide();
            barShown = false;
        }
        return;
    }

    bar.clear();
    if (dialogShown)
    {
        const DialogState& d = hostModel().dialog;
        for (uint8_t i = 0; i < d.buttonCount; i++)
        {
            uint8_t slot = d.buttons[i].slot;
            if (slot < SoftButtonBar::kSlots && (dialogButtonMask & (1u << slot)))
            {
                bar.setSlot(slot, d.buttons[i].label);
                bar.setState(slot, SoftButtonBar::kHighlighted);
            }
        }
    }
    else
    {
        for (uint8_t slot = 0; slot < SoftButtonBar::kSlots; slot++)
        {
            const char* label = keyboard.buttonLabel(slot);
            if (label != nullptr)
            {
                bar.setSlot(slot, label);
            }
        }
    }
    bar.show();
    barShown = true;
}

//==================================================================================================================
// inputs

void OverlayManager::buttonChange(uint8_t button, uint8_t state, bool shift)
{
    if (noticeShown)
    {
        if (state == buttonPress)
        {
            noticeCancel = true; // any key
        }
        return;
    }
    if (dialogShown)
    {
        if (state == buttonPress && button <= interfaceButton7)
        {
            pressDialogButton(button);
        }
        return; // everything else is blocked
    }

    if (keyboard.isActive())
    {
        uint8_t slot = keyboard.button(button, state, shift);
        if (slot != 0xFF)
        {
            StcModel& m = hostModel();
            m.out.sendTextResult(keyboard.id(), slot, keyboard.text());
            if (m.textInput.id == keyboard.id())
            {
                m.textInput.active = false;
            }
            keyboard.close(titleBar);
            applyBar();
            display.synchronizeRefresh();
        }
        else
        {
            display.synchronizeRefresh();
        }
    }
}

void OverlayManager::padChange(uint8_t pad, uint8_t state)
{
    if (noticeShown)
    {
        if (state == padPress)
        {
            noticeCancel = true; // any pad
        }
        return;
    }
    if (dialogShown)
    {
        return;
    }
    if (keyboard.isActive())
    {
        keyboard.pad(pad, state);
        display.synchronizeRefresh();
    }
}

void OverlayManager::potChange(int16_t value)
{
    // the jog does nothing in the dialog and the keyboard (stock, OG); it cancels a device notice
    if (noticeShown && value != 0)
    {
        noticeCancel = true;
    }
}

void OverlayManager::showLocalProgress(const char* text, uint8_t percent)
{
    // the stock progress popup (showToast PROGRESS) with the device's text
    toastText.setText(nullptr, text, 0xFFFFFFFF, kProgressWrap);
    uint8_t n = toastText.lineCount();
    int16_t h = 70 + (n > 1 ? (n - 1) * 24 : 0);
    int16_t cy = 480 / 2 - 15;
    toastText.show(800 / 2, cy, 300, h, 1);
    display.setControlPosition(progressBar, 250, cy + h / 2 - 65);
    display.setControlSize(progressBar, 300, 70);
    display.setControlValue(progressBar, percent > 100 ? 100 : percent);
    display.setControlShow(progressBar);
    display.refreshControl(progressBar);
    toastShown = true;
    localProgress = true;
    display.synchronizeRefresh();
}

void OverlayManager::hideLocalProgress()
{
    if (!localProgress)
    {
        return;
    }
    localProgress = false;
    hideToast();
    StcModel& m = hostModel();
    if (m.toast.active)
    {
        m.toast.pending = true; // a host toast that waited is shown on the next update
    }
}

void OverlayManager::showNotice(const char* title, const char* text)
{
    if (dialogShown)
    {
        // a host dialog under the notice: hidden now, shown again when the notice closes
        dialogShown = false;
        dialogText.hide();
        hostModel().dialog.pending = hostModel().dialog.active;
    }
    if (localProgress)
    {
        hideLocalProgress();
    }
    dialogText.setText(title, text, 0xFFFFFFFF, kPopupWrap);
    uint8_t n = dialogText.lineCount();
    int16_t h = n <= 2 ? 80 : (int16_t)(27 * (n + 1));
    dialogText.show(800 / 2, 480 / 2, 450, h);
    noticeShown = true;
    noticeCancel = false;
    applyBar();
    display.synchronizeRefresh();
}

void OverlayManager::hideNotice()
{
    if (!noticeShown)
    {
        return;
    }
    noticeShown = false;
    noticeCancel = false;
    dialogText.hide();
    StcModel& m = hostModel();
    if (m.dialog.active)
    {
        m.dialog.pending = true;
    }
    applyBar();
    display.synchronizeRefresh();
}

//==================================================================================================================
void OverlayManager::closeAll(bool keepNotice)
{
    StcModel& m = hostModel();
    if (keyboard.isActive())
    {
        keyboard.close(titleBar);
    }
    m.textInput.active = false;
    m.textInput.pending = false;
    if (dialogShown)
    {
        dialogShown = false;
        dialogText.hide();
    }
    m.dialog.active = false;
    m.dialog.pending = false;
    if (toastShown)
    {
        toastText.hide();
        display.setControlHide(progressBar);
        display.refreshControl(progressBar);
        toastShown = false;
    }
    m.toast.active = false;
    m.toast.pending = false;
    if (noticeShown && !keepNotice)
    {
        dialogText.hide();
        noticeShown = false;
        noticeCancel = false;
    }
    localProgress = false;
    suspended = false;
    applyBar();
    display.synchronizeRefresh();
}

void OverlayManager::suspend()
{
    if (suspended)
    {
        return;
    }
    keyboard.suspend();
    if (dialogShown || noticeShown)
    {
        display.setControlHide(dialogText.control());
    }
    if (toastShown)
    {
        display.setControlHide(toastText.control());
        display.setControlHide(progressBar);
    }
    if (barShown)
    {
        bar.hide();
        barShown = false;
    }
    suspended = true;
}

void OverlayManager::resume()
{
    if (!suspended)
    {
        return;
    }
    suspended = false;
    keyboard.resume();
    if (dialogShown || noticeShown)
    {
        display.setControlShow(dialogText.control());
        display.refreshControl(dialogText.control());
    }
    if (toastShown && localProgress)
    {
        display.setControlShow(toastText.control());
        display.refreshControl(toastText.control());
        display.setControlShow(progressBar);
        display.refreshControl(progressBar);
    }
    else if (toastShown)
    {
        showToast(hostModel().nowMs());
    }
    applyBar();
    display.synchronizeRefresh();
}

} // namespace stc
