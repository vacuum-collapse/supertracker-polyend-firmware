# Popups of the controller UI (note, instrument, FX, fill, dialog, toast, text keyboard): packages FW-C / FW-D. See ../../README.md.

## StepPopup (FW-C; stock InterfacePopups, STOCK_UI_REFERENCE B.13)

Note, instrument and FX step popups in `StepPopup.{h,cpp}`. One set of 7 display controls serves all three.
Values stay local; the popup never sends anything. The fill popup is part of the Pattern screen
(`modules/pattern/PatternFill.cpp`).

```cpp
#include "ui/popups/StepPopup.h"

StepPopup popup;                       // a member of the screen

// initDisplayControls(): FIRST, so the popup is drawn over the screen's own controls
popup.init();

// open (the Pattern screen does it after a held column key, 500 / 180 ms)
titleBar->hide();                      // the shared title bar would cover the popup's title row
popup.setScreenTitle("Intro");         // left title of the list popups' own title row
popup.showInstrument(model.project.currentInstrument);   // right column "  Instruments", "N. name"
popup.showFx(fxType);                  // right column "  Fx", "L - name" in FX_TABLE order
popup.showNote(StepPopup::padForNote(cell.note));         // full screen " Notes", the pad map's 48 notes

// input while popup.visible()
popup.jog(delta);                      // +-1 per detent
popup.arrow(StepPopup::kDown);         // note: Left/Right -+1, Up/Down -+12; lists: Up/Down -+1, Left/Right -+12
popup.pickPad(pad);                    // pad index = list index / pad
popup.lightPads(level);                // the pick on the pad back layer (clear the pads first)

// read the pick and close
popup.kind();                          // kNone, kNote, kInstrument, kFx
popup.value();                         // pad / list index (-1: note popup with nothing picked)
popup.note();                          // pad map note of the picked pad (0xFF none)
popup.instrument();                    // instrument index
popup.fxType();                        // wire FX type
popup.hide();
titleBar->show(true);

char** names = StepPopup::instrumentNames(&count);        // the "N. name" list (shared buffer)
```
