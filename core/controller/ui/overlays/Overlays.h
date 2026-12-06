#ifndef CONTROLLER_UI_OVERLAYS_OVERLAYS_H_
#define CONTROLLER_UI_OVERLAYS_OVERLAYS_H_

#include "TextKeyboard.h"
#include "ui/SoftButtonBar.h"

#include "display.h"

#include <stdint.h>

namespace stc
{

class TitleBar;

// A stock cTextPopup with its own line buffers: up to kMaxLines lines split at LF, each centred, optional bold
// first line (dialog title) and one colour for all lines.
class PopupText
{
  public:
    static constexpr uint8_t kMaxLines = 7;
    static constexpr uint8_t kLineLen = 64;

    void init();
    // text: lines separated by LF; title (may be nullptr / empty): bold first line. Lines longer than wrap
    // characters (at most kLineLen) are broken at the last space before it (or cut there when there is none).
    void setText(const char* title, const char* text, uint32_t color = 0xFFFFFFFF, uint8_t wrap = kLineLen);
    uint8_t lineCount() const { return count; }
    // shows the popup centred at (x, y) with the given minimum size; extraLines: empty lines added at the end
    void show(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t extraLines = 0);
    void hide();
    void refreshColors();
    hControl control() const { return popup; }

  private:
    hControl popup = -1;
    uint8_t count = 0;
    char lines[kMaxLines][kLineLen + 1];
    char* linePtrs[kMaxLines + 1];
    uint32_t lineStyles[kMaxLines + 1];
    uint32_t lineColors[kMaxLines + 1];
    uint32_t* stylePtrs[kMaxLines + 1];
    uint32_t* colorPtrs[kMaxLines + 1];
    strTextPopupData data;
};

// Everything the host can put above any screen (PROTOCOL.md section 4): TOAST, DIALOG / DIALOG_CLOSE and
// TEXT_INPUT, drawn with stock controls created once at boot (before the title bar, so they are drawn above
// every module). The Interface drives it (ui/Interface.cpp):
//
//   bootTasks():  overlays.initControls();                    // before titleBar.initControls()
//   update():     events = overlays.update(sessionActive, now)  // model requests -> show / hide
//   inputs:       while overlays.isModal(), buttonChange / padChange / potChange go here, not to the module
//
// Toast: INFO / ERROR text (stock info popup, ERROR in red), PROGRESS with the stock progress bar, until
// durationMs passed (the model expires it) or replaced; takes no inputs.
// Dialog: the stock question popup (text centred, title bold) and the host's buttons on their soft-button slots
// (highlighted, e.g. 6 "Cancel", 7 "Yes"); the other labels are blank. A button with a label sends DIALOG_REPLY
// and closes; every other input is swallowed. PROGRESS dialogs have no buttons; the host closes them.
// Text input: TextKeyboard (the stock keyboard screen, B.12).
// Session loss (update(false, ...)) closes everything without a reply.
class OverlayManager
{
  public:
    enum Event : uint8_t
    {
        kNone = 0,
        kModalOpened = 1, // a dialog or the keyboard opened while none was shown
        kModalClosed = 2, // the last modal overlay closed
    };

    void initControls();
    void refreshColors();

    uint8_t update(bool session, uint32_t nowMs); // returns Event bits
    bool isModal() const { return dialogShown || keyboard.isActive() || noticeShown; }

    // Device-side messages (firmware update over the link, app/FileTransfer):
    // a toast-style progress popup that takes no inputs (host toasts wait while it shows) ...
    void showLocalProgress(const char* text, uint8_t percent);
    void hideLocalProgress();
    bool isLocalProgressShown() const { return localProgress; }
    // ... and a modal notice in the dialog's place without buttons: any key, pad or jog turn sets the cancel flag
    // (taken with takeNoticeCancel()); a host dialog arriving meanwhile waits until it closes
    void showNotice(const char* title, const char* text);
    void hideNotice();
    bool isNoticeShown() const { return noticeShown; }
    bool takeNoticeCancel()
    {
        bool c = noticeCancel;
        noticeCancel = false;
        return c;
    }
    bool isDialogShown() const { return dialogShown; }
    bool isKeyboardShown() const { return keyboard.isActive(); }
    bool isToastShown() const { return toastShown; }

    // only while isModal(); state as InterfaceDefs (press / hold / release); hold of the repeat keys arrives as
    // press (the Interface does the stock auto-repeat)
    void buttonChange(uint8_t button, uint8_t state, bool shift);
    void padChange(uint8_t pad, uint8_t state);
    void potChange(int16_t value);

    void closeAll(bool keepNotice = false); // hides everything, no replies (session lost); keepNotice: not the
                                            // device's own notice (showNotice)
    void suspend();  // power-off sequence: hide, keep the state
    void resume();   // after a cancelled power-off: show again what is active

    void setTitleBar(TitleBar* bar) { titleBar = bar; }

  private:
    void showToast(uint32_t nowMs);
    void hideToast();
    void openDialog();
    void closeDialog();
    void applyBar();
    void pressDialogButton(uint8_t slot);

    TitleBar* titleBar = nullptr;

    // toast
    PopupText toastText;
    hControl progressBar = -1;
    bool toastShown = false;
    uint8_t toastKind = 0;

    // dialog
    PopupText dialogText;
    bool dialogShown = false;
    uint16_t dialogId = 0;
    uint8_t dialogButtonMask = 0;

    // shared by the dialog and the keyboard
    SoftButtonBar bar;
    bool barShown = false;

    TextKeyboard keyboard;
    bool suspended = false;
    bool wasModal = false;
    bool localProgress = false;
    bool noticeShown = false;
    bool noticeCancel = false;
};

extern OverlayManager overlays;

} // namespace stc

#endif /* CONTROLLER_UI_OVERLAYS_OVERLAYS_H_ */
