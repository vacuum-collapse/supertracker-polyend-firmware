#ifndef CONTROLLER_MODULES_PAGE_PAGEMODULE_H_
#define CONTROLLER_MODULES_PAGE_PAGEMODULE_H_

#include "PageListControl.h"
#include "PageRows.h"

#include "ui/FocusFrame.h"
#include "ui/ModuleBase.h"
#include "ui/SoftButtonBar.h"
#include "ui/popups/StepPopup.h"

#include "barControl.h"
#include "commonControls.h"
#include "pointsControl.h"
#include "sliceControl.h"
#include "spectrumControl.h"

#include <stdint.h>

namespace stc
{

// Counters for the emulator tests (stcmem peeks 'stc::pageStats'): how often the module re-laid out its controls
// and redrew parts. A page update that changes only texts / values must not raise `relayouts`.
struct PageStats
{
    uint32_t starts;       // start() calls
    uint32_t relayouts;    // control geometry / visibility changed (new layout, kinds, spans, list placement)
    uint32_t slotDraws;    // slot redraws (label + bar / options)
    uint32_t listDraws;    // host list redraws
    uint32_t meterDraws;   // meter redraw passes (at most 20 per second)
    uint32_t waveDraws;    // waveform redraws
    uint32_t markerDraws;  // marker redraws
    uint32_t textDraws;    // page text / name row redraws
    uint32_t frameDraws;   // focus frame redraws
    // the device-side state after the last update() (for the tests)
    uint32_t focus;        // model page.focus
    uint32_t focusList;    // model page.focusList
    uint32_t multi;        // slots marked by held buttons (multi-select frames)
    uint32_t gesture;      // current PARAM_TURN gesture (0 = a new one on the next turn)
    uint32_t listTop[4];   // first visible row of each list
    uint32_t listSelected[4];
    uint32_t listWinStart[4];
    uint32_t popupKind;    // StepPopup::Kind of the picker on show (0 = none)
    uint32_t popupValue;   // its pick (pad / instrument index)
    int32_t focusRow;      // highlighted row of the focused list column, counted from the top on screen (-1: none)
    uint32_t focusSent;    // FOCUS messages sent
};
extern PageStats pageStats;

// Host-described page screens (package FW-E): one instance serves INSTRUMENT, SAMPLE_PLAYBACK, SAMPLE_EDITOR,
// SAMPLE_LOADER, SAMPLE_RECORDER, FILE, MASTER, CONFIG and PLUGIN (the Perform key). The host describes the page
// (PROTOCOL.md section 7, binding rules in section 9; docs/polyend/PAGES.md); this module draws it at the stock
// geometry and reports what the user does. It never changes a slot's text or bar by itself.
//
// Files: PageModule.cpp (life cycle, dirty handling, input), PageLayout.cpp (which control shows what, geometry,
// drawing), PageListControl.* (the list column), PageRows.* (label row / meter row: several stock labels or bars
// in one control).
//
// Controls: a fixed set is created in initDisplayControls() for every layout and re-placed / shown / hidden when
// the page structure changes (no control is ever created or destroyed while the screen is on show):
//   the step popup (pickers), frame, text box (centred PAGE_TEXT, or the MENU / FILE box), the header row (mixer
//   names, list titles, MENU value editor: one control), playhead / grain cursors, slice points, points,
//   spectrum, the soft-button bar, the meter row (8 level meters: one control), 8 value bars, 8 list columns:
//   41 controls (core/controller/README.md, "Control budget").
class PageModule : public ModuleBase
{
  public:
    virtual void initDisplayControls() override;
    virtual void start(uint32_t options) override;
    virtual void stop() override;
    virtual void update() override;
    virtual void reselect(uint32_t options) override;
    virtual void onSessionChanged(bool active) override;

    ScreenId getScreen() const { return screen; }

    // input (static handlers in PageModule.cpp forward here)
    void softButton(uint8_t button, uint8_t state);
    void jog(int16_t delta);
    void key(uint8_t button, uint8_t state);
    void pad(uint8_t pad, uint8_t state);

    static constexpr uint8_t kSlots = 8;
    static constexpr uint8_t kLists = 4;
    static constexpr uint8_t kListCtls = 8;
    static constexpr uint8_t kHeaders = 8;
    static constexpr uint8_t kNameLen = 15;

  private:
    // ---- what the work area shows (PageLayout.cpp) ----
    enum Use : uint8_t
    {
        kUseNone,
        kUseBar,         // value bar over the slot's columns
        kUseStrip,       // mixer strip: volume bar + level meter (METER_BAR, or any bar on MIXER)
        kUseOptions,     // OPTIONS: list column of the slot's options
        kUseList,        // LIST slot: its list (or an empty list column until LIST_INFO)
        kUseValueEditor, // MENU: VALUE spanning columns = the stock config value editor
        kUseLabel,       // drawn on the label only (VALUE, ACTION, EMPTY ...)
    };
    enum CtlKind : uint8_t
    {
        kCtlUnused,
        kCtlOptions, // ref = slot
        kCtlList,    // ref = list
        kCtlBlank,   // background only (LIST slot without LIST_INFO, value editor panel)
    };
    struct Plan
    {
        uint8_t layout; // Layout, 0 = no page
        uint8_t use[kSlots];
        uint8_t span[kSlots];      // columns the slot covers (1.., 0 for CONTINUED)
        uint8_t ctlKind[kListCtls];
        uint8_t ctlRef[kListCtls];
        uint8_t ctlCol[kListCtls];
        uint8_t ctlSpan[kListCtls];
        uint8_t ctlOfSlot[kSlots]; // list control of an OPTIONS / LIST slot, 0xFF
        uint8_t ctlOfList[kLists]; // list control of a host list, 0xFF
        uint8_t waveCol, waveSpan; // waveform columns (span 0 = none)
        uint8_t textCol, textSpan; // text box (MENU / FILE)
        uint8_t covered;           // columns with a bar / list / editor
        bool titles;               // lists have a title row (BROWSER, FILE)
        bool names;                // mixer name row
        bool centredText;          // PAGE_TEXT centred over the work area (BARS, MIXER, WAVE, BROWSER)
    };

    void computePlan(Plan& plan) const;
    void applyPlan();
    void hideWorkArea();
    void drawAll();
    void drawTitle();
    void drawSlot(uint8_t slot);
    void drawOptions(uint8_t slot);
    void drawList(uint8_t list);
    void drawText();
    void drawMeters();
    void drawWave();
    void drawMarkers();
    void drawFrame();
    void setHeader(uint8_t i, int16_t x, int16_t y, int16_t w, int16_t h, uint32_t style, const uint32_t* colors,
                   const char* text, bool shown);
    void refreshHeaders();
    void refreshMeters();
    void syncListWindow(uint8_t list);
    uint32_t keepVisible(uint32_t top, uint32_t sel, uint32_t total, uint8_t lines) const;
    void slotPlace(uint8_t slot, uint16_t place[4]) const;
    uint8_t listLines() const { return plan.titles ? 13 : 14; }

    // ---- input helpers (PageModule.cpp) ----
    bool pageReady() const;
    uint8_t mods() const;
    uint8_t coveringSlot(uint8_t button) const;
    bool isParamKind(uint8_t slot) const;          // BAR / VALUE / OPTIONS / METER_BAR (PARAM_RESET targets)
    bool isMultiKind(uint8_t slot) const;          // BAR / VALUE / METER_BAR (held together = slotMask)
    uint8_t heldParamMask() const;
    bool focusDrawnAsList() const;                 // the focused slot is drawn as a list column (OPTIONS / LIST)
    void turn(int16_t delta);
    void sendKey(uint8_t button, uint8_t state);
    void focusChanged();
    void resetForPage();
    void publishStats();

    // ---- pickers (PageFlags INSTRUMENT_PICKER / NOTE_PICKER, PROTOCOL.md section 7) ----
    void pickerKey(StepPopup::Kind kind, uint8_t state);
    void openPicker(StepPopup::Kind kind);
    void closePicker();
    void pickerPad(uint8_t pad, uint8_t state);

    ScreenId screen = ScreenId::instrument;
    bool shownPage = false;     // the work area shows a page (else the empty frame)
    uint16_t shownPageId = 0xFFFF;
    Plan plan;

    // device-side state
    uint8_t gesture = 0;        // current PARAM_TURN gesture, 0 = take a new one on the next turn
    uint8_t heldButtons = 0;    // soft buttons held (bit per button)
    uint8_t pressSent = 0;      // SLOT_PRESS press sent for these slots (release follows)
    uint8_t drawnFocus = 0xFF, drawnFocusList = 0xFF, drawnMulti = 0;
    uint32_t optTop[kSlots];
    uint32_t listTop[kLists];
    uint32_t lastMeterMs = 0;
    bool metersPending = false;
    uint32_t lastEnsureMs = 0;

    StepPopup::Kind pickerArmed = StepPopup::kNone; // picker key held, popup not open yet

    // FOCUS (protocol 1.1): what the host was last told; reportFocus() sends when it differs
    uint16_t focusSentPage = 0xFFFF;
    uint8_t focusSentSlot = 0xFF, focusSentList = 0xFF;
    uint8_t edgeKeyArmed = 3; // bit 0 Left, bit 1 Right: released since the last edge KEY
    bool focusForce = false; // send once more even without a change (a picker closed)
    uint16_t focusSeenPage = 0xFFFF; // a new pageId: its focus is reported kFocusSettleMs after it was first seen
    uint32_t focusSeenMs = 0;        // (the LIST_INFOs right behind a PAGE may still move it to an ACTIVE list)
    static constexpr uint32_t kFocusSettleMs = 40;
    void reportFocus();
    uint32_t pickerPressMs = 0;

    // controls
    StepPopup popup;
    FocusFrame frame;
    SoftButtonBar bar;
    hControl textBox = -1;
    hControl headerRow = -1;
    hControl meterRow = -1;
    hControl bars[kSlots] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl lists[kListCtls] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    hControl spectrumCtl = -1, pointsCtl = -1, slicesCtl = -1, playheadCtl = -1, grainCtl = -1;

    // control data
    PageListRows rows[kListCtls];
    PageLabelRowData headerData;
    PageMeterRowData meterData;
    strTrackerSpectrum spectrum;
    strTrackerPoints points;
    strSlicePoints slices;
    char names[kSlots][kNameLen + 1];
    char numberText[8];
};

extern PageModule pageModule;

} // namespace stc

#endif /* CONTROLLER_MODULES_PAGE_PAGEMODULE_H_ */
