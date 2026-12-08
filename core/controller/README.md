# SuperTracker controller firmware

A build flavour of the Community Edition firmware that turns a Polyend Tracker into a USB controller for
SuperTracker: the Original Tracker (MK66), and from 0.1.8 the Tracker+ and the Tracker Mini (i.MX RT; section
"Devices"). Link protocol: `controller/protocol/protocol.json` (the wire format, a copy of the
one in the SuperTracker repository, where `docs/polyend/PROTOCOL.md` and `docs/polyend/PLAN.md` describe it).
`PAGES.md` and `STOCK_UI_REFERENCE` named below and in source comments are notes in that repository's
`docs/polyend/` too: the pages the host sends, and a description of the Community Edition interface written from
this repository's own source (`core/interface/`, `core/libs/NewDisplay/`).

```
make controller NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-               # -> build/PolyendTracker_STC_0.2.0.ptf
make controller DEVICE=plus NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-   # -> build/TrackerPlus_STC_0.2.0.ptf
make controller DEVICE=mini NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-   # -> build/TrackerMini_STC_0.2.0.ptf
controller/tests/native/run.sh                            # native tests of the link and model code
```

`make controller` builds `core/` with `FLAVOUR=CONTROLLER` into `core/build-MK66-ORIGINAL-CONTROLLER/` and
`platforms/mk66` into `platforms/mk66/build-controller/`, with `-DCONTROLLER_FW` and the `CONTROLLER_VER_*` numbers
from `version.mk`; `DEVICE=plus` / `DEVICE=mini` build `core/build-IMX-<PLUS|MINI>-CONTROLLER/` and
`platforms/imx/build-<PLUS|MINI>-controller/`. `make original`, `make plus` and `make mini` build Tracker CE as
before (the controller's changes to shared files are inside `#ifdef CONTROLLER_FW`).
The version numbers reach the objects as `-D` flags, which make does not track: `make controller` keeps them in
`core/build-MK66-ORIGINAL-CONTROLLER/controller-version.stamp` and touches `app/Version.h` when they changed, so every
object that shows the version is rebuilt (0.1.1 and earlier needed a clean build after a version bump). The build id
(`BUILD_TAG`, the commit) is compiled into `PlatformImpl.o`, which is rebuilt every time: commit before the release
build, so the image reports the commit that contains its code.

The core library of this flavour compiles only `core/controller/`, the display stack (`libs/NewDisplay`,
`libs/FT812`, `libs/fonts`, `libs/images`, `libs/ElapsedMillis`) and `source/Themes.cpp`,
`source/mtPadsBacklight.cpp`, `source/util_string.cpp` (list in `core/makefile`, `CONTROLLER_SHARED_SRCS`). No audio
engine, sequencer, synths, sample editor effects, file manager, exporter or stock interface modules.

## Devices

| | Original Tracker | Tracker+ | Tracker Mini |
|---|---|---|---|
| `make controller` | (default) | `DEVICE=plus` | `DEVICE=mini` |
| Image | `PolyendTracker_STC_<v>.ptf` | `TrackerPlus_STC_<v>.ptf` | `TrackerMini_STC_<v>.ptf` |
| Processor, platform layer | MK66FX1M0 (Cortex-M4), `platforms/mk66` (Teensy core) | i.MX RT1051 (Cortex-M7), `platforms/imx` (NXP SDK) | as Tracker+, `-DTRACKER_MINI` |
| Image address | flash from 0 (own boot-loader processor) | QSPI flash from 0x60030000 | QSPI flash from 0x60020000 |
| RAM for the firmware | 256 KB in two blocks (the model in the upper one, `mk66fx1m0_controller.ld`) | 352 KB data RAM in one block (stock linker script) | as Tracker+ |
| Display | 800 x 480, FT81x over SPI | the same (`kConfig800_480`) | the same (smaller panel, same resolution) |
| Buttons | 33 (ids 0..32) | the same | 8 screen keys, Note / Instr / FX1 / FX2, Play, Rec, Copy, Insert, Delete, Shift, arrows + middle key, Menu, Fn1..Fn4, +10 / +1 / -1 / -10 |
| Pads and pad LEDs | 48 | 48 | none |
| Jog wheel | quadrature encoder | quadrature encoder (ENC1) | none: the value keys |
| USB | Teensy composite device, CDC serial always there (16D0:0E9F) | NXP composite device; the controller turns the CDC function on and USB audio off (16D0:1119) | the same (16D0:1118) |
| Controller settings | EEPROM from byte 512 | file `/stcControllerConfig` on the SD card | the same |
| Firmware files | `/Firmware/PolyendTrac*.ptf` | `/Firmware/TrackerPlus*.ptf` | `/Firmware/TrackerMini*.ptf` |
| HELLO_ACK | `fwVersion` "0.2.0", caps PADS LEDS JOG DISPLAY PROJECT_IMPORT CARD_FILES [SD] | "0.2.0-plus", caps PADS LEDS JOG DISPLAY [SD] | "0.2.0-mini", caps JOG DISPLAY [SD] |
| Project import, card files (0.2.0) | reads stock projects, and lists and reads any file, from the card for the host | no | no |
| Battery | none | none | fuel gauge; empty battery powers the Mini down as in stock |
| Audio | not started; no synth libraries | not started; the precompiled `synth/lib` libraries are not linked | the same |

`model/StcDevice.h` holds what the controller code needs to know of this (`kDevice`, `kDeviceName`,
`kDeviceVersionSuffix`, `kFirmwarePrefix`, `kDeviceHasPads`). The screens are the same on all three: the panel is
800 x 480 everywhere.

**Tracker Mini keys** (`model/StcMiniKeys`, used by `app/InputRouting.cpp`; native tests `test_minikeys.cpp`): the
Mini's own keys become the Original's inputs before they reach the Interface.

| Mini key | Is | With Shift |
|---|---|---|
| Fn1 | Pattern (also as the held key of the pattern views: Fn1 + Note) | Song |
| Fn2 | Instrument (the Original's Params key) | Sample Loader |
| Fn3 | Sample Playback | File |
| Fn4 | Master | Plug-ins (the Original's Perform key) |
| Menu | Config | Device screen (the Original's Shift + Config) |
| +10, +1, -1, -10 | the jog wheel by that many steps, on press and on hold | the same (Shift goes to the jog acceleration) |
| middle key, Game | not used | |

A screen opened with a Shift combination gets `SCREEN.flags` SHIFT, as Shift + a module key does on the Original.
Notes are entered with the value keys on the note column in edit mode, or in the note popup (hold Note; arrows and
value keys move in the grid). Sample Editor and Sample Recorder have no key on the Mini; the host can open them
(SCREEN_SET). Pad-only gestures (playing notes on the pads, pad shortcuts in popups and the text keyboard) are not
available; the text keyboard works with the arrows and the screen keys.

**What was tested.** The Original Tracker is the device we use daily. The Tracker+ and Mini builds were run in
emulators of those devices only (boot, display, keys, jog / value keys, pads and pad LEDs on the Tracker+, USB
enumeration and a session with a scripted host, firmware file transfer to the SD card and the hand-over to the boot
loader up to the reset). They were never run on real hardware. The emulators and their test scripts are not part of
this repository.

## Directories

| Directory | Contents | Owner |
|---|---|---|
| `app/` | `TrackerImpl` (init + main loop), input callbacks, device settings, system actions, `HostLinkGlue` | FW-A |
| `ui/` | `Interface`, `ModuleBase`, `InputProcessor`, `SoftButtonBar`, `TitleBar`, `FocusFrame`, ids | FW-A |
| `ui/popups/` | note / instrument / FX / fill popups | FW-C |
| `ui/overlays/` | host overlays above every screen: toast / progress, dialog, text keyboard; the song timer | FW-D |
| `ui/common/` | shared screen helpers: `PadNotes`, `TransportKeys` (section "Shared helpers") | FW-D |
| `modules/standby/` | Standby and Device screens | FW-A |
| `modules/pattern/` | Pattern screen (stock pattern editor on the host's window; `PatternModule.h`) | FW-C |
| `modules/song/` | Song screen (`SongModule`, `StcSongPlayer` control) | FW-D |
| `modules/page/` | Page screen for the 9 host-described screens (`PageModule.h`), with the step popup as picker | FW-E |
| `link/`, `model/` | protocol link and caches (`model/README.md`) | FW-B |

Everything is in `namespace stc`. Include paths: `core/controller` (so `#include "ui/Interface.h"`,
`"app/HostLinkGlue.h"`) and `core/controller/app` first, then the stock ones (`display.h`, `Platform.h`, ...).

## Start-up and main loop

Teensy reset -> `usb_init()` -> static constructors -> `setup()` (platforms/mk66 `TrackerMain.cpp`) ->
`initHardware()` (stock bring-up; under `CONTROLLER_FW` no I2S/DMA and no codec init, audio output enable held low,
radio reset sequence kept, jog polled every 10 ms) -> `startDisplay()` (logo) -> `TrackerImpl::init()`.

Tracker+ / Mini: `main()` (platforms/imx `PlatformTrackerIMX.cpp`): board, clocks, `usb->setClassState()` (serial
on, audio in / out and storage off), `usb->init()` (no debug console: its USB port is the host link) ->
`initHardware()` (stock bring-up; under `CONTROLLER_FW` `audioHardware.init()` is left out: no SAI / DMA, codec not
initialised, output amplifier kept disabled; Tracker+: jog polled every 10 ms) -> `startDisplay()` ->
`platform.init()` -> `TrackerImpl::init()`; the loop calls `usb->update()` (the USB stack's task and
`usb/controller_com.c`), `updateHardware()`, `platform.update()`, `TrackerImpl::update()`.

`TrackerImpl::update()` (`app/ControllerApp.cpp`), every pass of `loop()`:

1. `hostLinkGlue.poll()` - serial -> link -> model, `model.tick()`
2. USB-MIDI and DIN MIDI input read and dropped (the stock firmware does this in the audio interrupt, which this
   build does not have; the USB-MIDI OUT endpoint must not stall)
3. `controllerUi.setSessionActive(hostLinkGlue.sessionActive())`, `hostLinkGlue.applyRequests(controllerUi)`
   (SCREEN_SET), `controllerUi.update()` (operating mode, module)
4. `deviceSettings.update()`, `padsBacklight.update()`, `display.update()`
5. `hostLinkGlue.flush()` - what the screen queued goes out in the same pass

No heap allocation in the loop. Display controls are allocated by `display.createControl` when a module starts
(stock behaviour) and freed when it stops; the Device screen's firmware list uses the stock `createFilesList`,
which allocates the names when the list is (re)scanned.

## Platform access (core/include/Platform.h, `#ifdef CONTROLLER_FW`)

- `HostSerial* Platform::getHostSerial()`: the USB CDC serial port. Every call returns at once:
  `available()`, `read(buf, max)`, `writeAvailable()` (upper bound), `write(buf, len)` (returns what it took; 0
  when the host does not read), `flush()` (send the partial packet now), `configured()`, `connected()` (DTR),
  `serialNumber()` (the USB iSerialNumber as a number; 0 in the emulator, and 0 on the Tracker+ and Mini, whose
  device descriptor has no serial number string). MK66: the Teensy `Serial` port (`HostSerialImpl`). i.MX RT:
  `platforms/imx/usb/controller_com.c`, which takes the place of `virtual_com.c` (the debug console's port): a 4 KB
  receive ring (the OUT endpoint is re-armed only while a whole packet fits: USB flow control), an 8 KB send ring
  sent in transfers of up to 2 KB with a zero-length packet after a full one; `write()` takes nothing while the
  host has not raised DTR.
  **Nothing else may write to that port.** On the MK66 the stock code prints debug text through the Teensy
  `Serial` object, which is the same CDC port: for example the SD layer prints "2 file open: <path>" whenever a
  file is opened while two are open already (`3rdparty/SD/SdFile.cpp`). Such a line lands between or inside
  frames and the host sees a malformed frame. The controller build therefore makes `Serial`'s write functions drop
  their data (`3rdparty/teensy_core/usb_serial.h`, `#ifdef CONTROLLER_FW`); the host link writes with
  `usb_serial_write()` directly. (Found on the device with 0.2.0 before its release: an import of a project with
  stereo samples right after card file reads has three files open at once. Firmware up to 0.1.8 never has more than
  one.) On the i.MX RT the debug console is not on the host link's port.
- `ConfigManager* Platform::getControllerStore()`: EEPROM from byte 512 on (address 0 = byte 512, 3584 bytes).
  Bytes 0..511 belong to the stock firmware: byte 0 is the power/start state, handled by the platform as in stock;
  10..258 the stock config. The controller never writes them. `DeviceSettings` keeps a 16-byte block at 512
  (magic `STC1`, display and pads brightness). Tracker+ / Mini: the file `/stcControllerConfig` on the SD card (no EEPROM
  there; Tracker CE's own `/trackerConfig` is not touched); without a card the defaults apply and nothing is saved.

## Module API (`ui/ModuleBase.h`, `ui/Interface.h`)

A screen is a `ModuleBase` subclass with one global instance, registered for one or more `ScreenId`s in
`app/ControllerApp.cpp` (`registerModules()`):

```cpp
controllerUi.registerModule(ScreenId::song, &songModule);
```

The `Interface` drives it:

| Call | When | Do |
|---|---|---|
| `initDisplayControls()` | the screen opens | create the controls (`display.createControl<...>`, widget `init()`) |
| `start(options)` | right after | register handlers on `ip`, show the title bar, draw. `ModuleOptions::screen(options)` = the `ScreenId`; flags `kShift`, `kSession` |
| `update()` | every main-loop pass while on screen | timers, model changes, redraws |
| `reselect(options)` | the module key of this screen pressed again and the module has no handler for it | `options` has `kAgain` (+ `kShift`) = protocol `SCREEN.flags` |
| `onSessionChanged(active)` | session change while this screen stays (only Device does) | |
| `stop()` | the screen closes | save state; handlers are cleared and the controls destroyed afterwards |
| `overlayClosed()` | a modal overlay (host dialog, text keyboard) that took the inputs closed | repaint pad LEDs the module sets itself (`PadNotes` repaints by itself) |

Handlers are registered in `start()` in the stock style, as static functions reaching the module through its global:

```cpp
static void functSoftButton(uint8_t button) { songModule.softButton(button); }
static void functPlay(uint8_t state) { ... }                 // every state of the key
static void functEncoder(int16_t value) { ... }

ip->setButtonObj(interfaceButton0, buttonPress, functSoftButton); // only on press, gets the button id
ip->setButtonObj(interfaceButtonPlay, functPlay);                  // press, hold, release
ip->setPotObj(interfacePot0, functEncoder, false);                 // false: no Shift acceleration (pages)
ip->setPadsGlobal(functPads);                                      // (pad, state, velocity)
ip->setPowerButtonObj(functPower);                                 // optional: take the power button
```

Ids and states are in `ui/InterfaceDefs.h` (the stock values = protocol `Key`). Note the column keys: key 20 is
pattern column FX1 (`interfaceButtonColumnFx1`), key 21 FX2; the stock enum names `Fx1`/`Fx2` are crossed.

Global key handling in `Interface::buttonChange()`, before the module's handlers:

- Shift is tracked (`ui->isShiftPressed()`, `ui->isButtonPressed(id)`) and given to the jog acceleration.
- A module key whose screen is not on show opens it on press (`screenForKey()`: Pattern, Song, Params ->
  Instrument, Sample keys, File, Master, Config, Perform -> Plug-ins; Shift + Config -> Device). Its hold and
  release are not delivered to the new screen.
- The key of the screen on show goes to the module's handler if it registered one (Pattern as a modifier, Song for
  tempo); otherwise the module gets `reselect()`.
- Holding Insert, Up, Delete, Left, Down or Right repeats press (stock auto-repeat).
- Power: Shift + power = screenshot to SD (stock); else press starts the stock shutdown progress, release cancels;
  after 1.5 s `systemPowerOff()` (BYE, then `Platform::setPowerMode(false)`).
- While a modal overlay (host dialog or text keyboard) is shown, every key, pad and jog event goes to the overlay
  (`overlays.buttonChange/padChange/potChange`) and none to the module or the module-key switching; the power
  button keeps working. When it opens, the keys and pads the module saw pressed get a release; keys and pads
  pressed during the overlay are swallowed until released; when it closes the module gets `overlayClosed()` and,
  if Shift is still held, a Shift press. Toasts take no inputs.

Operating modes: `boot` -> `standby` (no session: Standby screen) -> `running` (session; Pattern opens on session
start) and `powerOff`. Session end returns to Standby (the Device screen stays). `moduleKeysWithoutSession` is
false: without a session only Standby and Device (Shift + Config, or soft button 1 on Standby) are reachable.

## Widgets (`ui/`)

Texts given to the widgets are copied (the stock `cLabel` only keeps the pointer).

**SoftButtonBar** - the 8 labels + background strip at the stock geometry (y 424, h 55, x = 100*i + 50, w 94;
top line font 14 bold, bottom line font 17 regular).

```cpp
bar.init();                                   // initDisplayControls()
bar.clear();
bar.setSlot(0, "Volume", "80");               // top / bottom (bottom optional)
bar.setState(7, SoftButtonBar::kAccent);      // kActive, kInactive (grey), kAccent (red), kHighlighted (Yes/Cancel)
bar.setSpan(2, 4);                            // slot 2 covers 2..5 (no separator lines inside)
bar.setDots(7, 3, 0);                         // page dots: page 1 of 3
bar.setArrows(0, true);                       // double arrows (for span 2: left = previous, right = next)
bar.setVisible(3, false);
bar.show();                                   // first time; later bar.refresh() redraws changed slots only
```

**TitleBar** - one shared instance (`titleBar` in modules): `setTitle()` (x 9, 270 px), `setRightLabel()`
(right-aligned at x 790), `show()`, `hide()`, getters `getTitle()` / `getCentreText()` / `getRightLabel()`. The
centre (x 280) is the stock song timer, written by the Interface on every screen (`ui/overlays/SongTimer`):
modules do not set it (a `setCentreText("")` in `start()` is harmless, the timer is redrawn in the same pass).
While the text keyboard is open the title shows the host's title (`setOverride()` / `clearOverride()`):
`setTitle()` / `setRightLabel()` then only store the module's texts and they come back when it closes.

**FocusFrame** - the stock red frame over a column:

```cpp
frame.init(FocusFrame::kColumns);             // kColumns: y 31..422 above the labels; kLabels: the label row
frame.setSpan(2, 4);                          // the place of slot 2 is 4 columns wide
frame.setFocus(2); frame.show();
frame.setMultiSelection(0b00000110);          // several frames (held buttons); 0 = only the focused one
```

Display rules worth knowing (`libs/NewDisplay/display.cpp`):

- At most 65 controls exist at once (`controlsCount`; the limit stays: each control owns an 8 KB slot of the
  display's RAM_G from address 150000, next to the fonts and bitmaps). Created at boot and alive for the whole
  run: the overlays (15: toast text + progress bar, dialog text, 8 labels + strip, keyboard name field, keyboard,
  cover) and the title bar (4). **Control budget**: a screen, with every popup it can open, may create at most
  42 (65 - 19 - a margin of 4). Measured (emulator test `test_cross.py`): Pattern 31 (grid, the overview, labels,
  7 step-popup controls, the fill popup), Song 12, Page 41 (7 for the picker popup, frame, one text box, the header
  row, 5 waveform controls, the bar, the meter row, 8 value bars, 8 list columns), Standby 13. `createControl()`
  returns -1 when the table is full; the controller build counts that (`displayStats.createFailures`).
- A row of eight similar labels or bars costs one control when it is one `PageLabelRow` / `PageMeterRow`
  (`modules/page/PageRows.h`): the stock `cLabel` / `cBar` `update()` runs once per entry.
- The whole frame's display list is at most 8 KB (`step3()`): controls are appended from the highest handle down,
  so the global ones (overlays, title bar) come last and are the ones dropped when a screen draws too much.
  Measured with every overlay over Pattern, Song, the Sample Loader and the Track Mixer (emulator test `test_cross.py`:
  largest frame well below 8172 bytes, nothing dropped). The controller build records each composed frame in
  `displayStats` (libs/NewDisplay/display.h: controls that exist, bytes appended / wanted, controls left out,
  `createControl()` failures); the emulator tests read it.
- Controls are drawn in reverse creation order: create the foreground first, backgrounds (lists with background,
  the strip) later. Popups that cover a screen are created first.
- A control is drawn only after its first `display.refreshControl()`. Call `display.synchronizeRefresh()` after a
  batch so the frame swaps once.
- Do not `display.destroyControl()` single controls of a module: it shifts the handles of all later controls. The
  Interface destroys everything a module created when it stops.

## Overlays (`ui/overlays/`)

`OverlayManager overlays` (Overlays.h) draws what the host asks for above every screen, with stock controls created
once at boot before the title bar (so they are drawn on top). The Interface runs `overlays.update(session, now)`
after the module's `update()` every pass; modules do nothing for it. It consumes `Dirty::TOAST`, `Dirty::DIALOG`
and `Dirty::TEXT_INPUT` and the requests' `pending` flags (screens must not use them).

| Request | Shown as | Inputs |
|---|---|---|
| `TOAST` INFO / ERROR | stock info popup (cTextPopup, 450 x 80 at the centre, grows with lines; LF = new line); ERROR text red. Hidden after `durationMs` (0 = until replaced or HIDE) | none taken |
| `TOAST` PROGRESS | stock progress popup ("Saving project" style: text, cHorizontalBar with `percent`); a new TOAST PROGRESS updates text and bar | none taken |
| `DIALOG` CONFIRM / INFO | stock question popup: title (bold) + text lines centred, the host's buttons on their soft-button slots with the highlighted background (e.g. 6 "Cancel", 7 "Yes"), other labels blank. A button sends `DIALOG_REPLY {id, slot}` and closes. Opening it hides a toast on show | all taken; only the button slots do something |
| `DIALOG` PROGRESS | text, no buttons; the host closes it (`DIALOG_CLOSE`) | all taken, nothing happens |
| `TEXT_INPUT` | the stock keyboard screen (B.12): cEdit name field, cKeyboard, an opaque cover of the work area; the title in the title bar; slot 0 "Enter" + the host's buttons. Pads type (42 keys, stock layout), arrows move the highlight (Up from the top row = the name field, where Left / Right move the cursor), Insert / Enter type the highlighted key, Delete = backspace, Caps key, `maxLen`; the initial text starts selected (the first key replaces it). Pad LEDs as stock (F, J, Caps in the back layer, last key in the front layer). A host button sends `TEXT_RESULT {id, slot, text}` and closes | all taken |

A dialog over the keyboard is drawn above it and takes the inputs until it closes. Session loss closes everything
without replies (`closeAll()`); the power-off sequence hides them and a cancelled power-off shows them again.

**Song timer** (`SongTimer`, Interface-driven): the stock text `"%3im:%02is %2s P%i.%03i"` in the title bar centre:
elapsed time from `TRANSPORT.seconds10`, the glyph pair `\x18\x19` stopped / `\x1C\x1D` pattern / `\x1A\x1B` song,
`P<pattern number>.<row>` with the number = index + 1 in PATTERNS: the playing pattern and playhead row while
playing, else `PROJECT.activePattern` and the row of the last CURSOR the screens reported for it
(`model.out.lastCursor()`, 0 if none). Redrawn only when the text changes (checked every 50 ms). Empty without a
session.

## Shared helpers (`ui/common/`)

For screens that need the stock default behaviour; one call each:

```cpp
#include "ui/common/PadNotes.h"
#include "ui/common/TransportKeys.h"

void MyModule::start(uint32_t) {
    stc::PadNotes::install(ip);        // pads audition notes (handler + LEDs)
    stc::TransportKeys::install(ip);   // Play / Shift + Play
}
void MyModule::update() { stc::PadNotes::update(); }  // repaints the back layer when PAD_MAP changes
void MyModule::stop()   { stc::PadNotes::releaseAll(); }  // optional: NOTE off for pads still held
```

Users: Song (pads), the Page screen (`PadNotes::install(nullptr)` + its own pad handler that calls
`PadNotes::onPad()` unless the page has `PADS_RAW` or a picker is open; `TransportKeys::onPlay()` from its Play
key). The Pattern screen keeps its own pad and Play handling (edit mode, chords, the popups' auditions).

- `PadNotes`: press = `NOTE` on with `PAD_MAP.notes[pad]` (pads mapped to 0xFF send nothing), velocity 100,
  track 0xFFFF (cursor track), instrument 0xFFFF (current); release = `NOTE` off with the note sent at the press.
  The pressed pad lights its front layer; the back layer shows `PAD_MAP.leds` (0..31, scaled by the Device
  screen's pad brightness). `PadNotes::onPad(pad, state, velo)` is the handler itself, for a module that wraps
  it; `PadNotes::invalidate()` makes the next `update()` repaint (the Interface calls it after an overlay).
- `TransportKeys`: Play = `TRANSPORT_OP PLAY_PATTERN` -1 (from the host's cursor row; 0.1.0 sent row 0), Shift +
  Play = `PLAY_SONG` -1 (selected slot); while playing, Play (with or without Shift) = `STOP` (stock instrument /
  sample screens). `TransportKeys::onPlay(shift)`
  for a module that handles Play itself. Pattern and Song have their own Play handling.

## Pattern screen: Play (0.1.1)

| Keys | Stopped | Playing |
|---|---|---|
| Play | `PLAY_PATTERN` from the cursor row (arg = row) | `STOP`; the cursor goes to the playhead's row (shown pattern only, in and out of edit mode) and `CURSOR` reports it: pause / resume |
| Shift + Play | `PLAY_PATTERN` 0 (from the start); with a multi-cell selection `PLAY_SELECTION` r0..r1 | `STOP` as above |
| Rec held + Play | `LIVE_RECORD` 0 | `PUNCH_IN` 0 |

**Edit mode and pads (0.1.2).** With edit mode on, pads write the step (note, instrument, FX type / value, velocity /
micro-timing view, chords, selections) whatever `TRANSPORT` says; `TransportFlags.RECORDING` (the host's note recording
armed) only matters with edit mode off: pads then send `NOTE` only and the host records them (0.1.1 fell back to
`NOTE` only whenever `RECORDING` was set). `EDIT_MODE_SET` (protocol 1.2) is `model.editModeSet` (pending + dirty bit);
the screen applies it when shown, or when shown next (it stays pending across screens and while a popup or the fill
popup is open): `setEditMode()`, exactly what Rec does, with one `CURSOR` (flags bit 0) and nothing when already in that
state. It is dropped while a live take started here runs (`LIVE_RECORD` / `PUNCH_IN` sent, until the host's
`TRANSPORT` has shown PLAYING|RECORDING and stopped showing it, or 2 s without it).

**Back on Pattern (0.1.2).** A `CURSOR_SET` (and an `EDIT_MODE_SET`) that came while another screen showed is applied in
`start()` before the first `CURSOR`, so that `CURSOR` already carries the host's cursor. The model's 300 ms guard
against `CURSOR_SET` follows real local moves only (`out.cursorChanged(c, localMove)`: not the screen shown again, not
an edit-mode change from the host, not a flags-only change at the same place).

**Right past the last track (0.1.4, protocol 1.4).** `nextTrack()` still stops at the last track; there, without
Shift, in both of its branches (edit mode or stopped, and playing with edit mode off: wherever Right moves the
cursor) it calls `reportNextAtEnd()`, which sends `TRACK_OP NEXT_AT_END` with the cursor track
(`StcOut::sendNextAtEnd`). Once per real press: Right is registered for every state (`functRight`), the release
re-arms `nextAtEndArmed` (also set in `start()`), the Interface's auto-repeat arrives as presses and sends nothing
more. `sendNextAtEnd` first sends a `CURSOR` still waiting in the coalescer, then the op, and invites one
`CURSOR_SET` onto `track + 1` for `kNextAtEndInviteMs` (1 s): `StcModel::onCursorSet` lets it through the 300 ms
local-move guard (`StcOut::takeCursorSetInvite`, one-shot). The host adds a lane only when the last track is used
(PROTOCOL.md section 9); its `TRACKS` arrives before that `CURSOR_SET`, so `applyCursorSet()` finds the new track.
Shift + Right at the edge is unchanged (selection extend, nothing sent).

After a local stop the screen counts as stopped at once (`playing()` false until the host's stopped `TRANSPORT`,
at most 1 s), so a late playhead `TRANSPORT` does not move the cursor, and for 500 ms (from the stop, again from
the stopped `TRANSPORT`) a `CURSOR_SET` to another row than the stop row is ignored (on top of the model's 300 ms
guard after a local move). 0.1.0: Play = row 0, Shift + Play = cursor row.

## Pattern screen: views (0.1.8)

The stock views stay: 4 tracks with Note / Instr / FX1 / FX2, and
Pattern held + column key(s) = 8 tracks with the 1 or 2 chosen columns (releasing Pattern keeps it, tapping Pattern
alone goes back to 4 tracks). One more step: Pattern held + the key of the column the 8-track view shows alone, again
(e.g. Pattern + Note twice, with or without releasing Pattern in between) = the **overview** (next section); the
same again = 8 tracks. A column key alone in a one-column view shows that column (as stock does on 8 tracks);
Pattern + another column or a second held column = the stock 8-track view; Pattern alone = 4 tracks. The stock logic
did nothing on that repeated key, so every stock step is reached as before. The view is module state, kept across
screens like the others. Logic and maths in `model/StcPatternView` (`PatternView`: stock setPatternViewMode /
changePatternViewMode + the overview flag, `firstVisibleFor` = stock focusOnActual, `shortTrackName`; native tests
`test_view.cpp`).

Firmware 0.1.5 to 0.1.7 had a 16-track view of one column between the 8-track view and the overview, drawn by a
`CONTROLLER_FW` branch of `cTracker` (libs/NewDisplay/tracker.cpp). 0.1.8 removed it: the overview shows the same
and more, and `tracker.cpp` / `trackerControl.h` are Tracker CE's files again. `patternDebug.wideView` (offset 36)
stays in the debug block and is always 0.

## Pattern screen: overview (0.1.7, protocol 1.6)

The second step of the one-column cycle: 8 tracks -> Pattern + the shown column's key -> **overview** -> the same
again -> 8 tracks (Pattern alone: 4 tracks; Pattern + another column: the stock 8-track view of it). The overview
shows every track of the song side by side with the grid's parts, colours and scrolling, the notes as text. (0.1.6
drew the whole pattern on one screen as blocks without text, from protocol 1.5's `PATTERN_HITS`; that view is gone.)
With a host before protocol 1.6 (`model.overviewSupported()` false: HELLO minor < 6) there is no overview: the
repeated key leaves the 8-track view as it is, and an overview kept from another session falls back to 8 tracks.
`PatternView.overview` (module state like the other views: kept across screens), `patternDebug.overview` (offset 37)
and the fields after it.

**What it shows** (`modules/pattern/StcOverviewGrid`, geometry `overviewLayout()` in `model/StcPatternView`, native
tests `test_view.cpp`): up to 32 tracks from the leftmost visible one (stock focusOnActual with 32, so Left / Right
past the edge scroll by one track) between the stock 27 px row-number columns: pitch = 746 / tracks, at most the
8-track view's 93 px. The control draws what cTracker draws, with its colours (`patternTrackerColors`) and the grid
control's style bits: background, shaded beat rows (11), the track lines (15), row numbers left and right (16, font
0), the playhead's shadow band or fill (13), the cursor cell's fill and frame and the selection fills and frame (10 /
17 / 18), the header tags (19, muted 12), the bottom shadow. Rows scroll under the cursor row, which stays in the
middle slot; slot 0 lies under the headers and is left blank; rows outside the pattern are blank ("Vertical
Original").

| Tracks | Pitch | Cell text | Rows | Headers |
|---|---|---|---|---|
| 1 .. 12 | 93 .. 62 px | font 1 (Light 17, the grid's; 10 px per character) | 15 slots of 26 px (the stock grid's) | `3 Hats`: number (dimmer) and name on one line |
| 13 .. 18 | 57 .. 41 px | the same | the same | the number above the name (5 or more characters, `shortTrackName`) |
| 19 .. 24 | 39 .. 31 px | font 0 (Light 14; 8 px) | 17 slots of 23 px | the number, in a tag as wide as the track |
| 25 .. 32 | 29 .. 23 px | font 4 (Regular 12; 7 px) | 19 slots of 20 px | the same |

Text is used whenever the three characters of a note fit the track with 2 px to spare; that holds down to 23 px, so
every track count the overview can show has text. Narrower tracks would get the block tier (`kOverviewBlocks`: a
rounded block per step with a note, grey for OFF / CUT, the small bar for other content, 2 px free to the track lines
and 3 px above and below), which the layout cannot reach with 32 tracks at most (a `static_assert` in
`StcPatternView.cpp` says so); it is there for a wider `kOverviewMaxTracks`.

Cells: the note (`formatNote`: "C4", "C#4", "C-1"), `C4+` for a step with more note columns, in the note colour (2);
an empty step: dashes in the dim note colour (6) as stock ("---"; the small tier draws "--" under the note's two
characters so the tracks stay apart, and moves a '#' and the octave behind it 1 px closer each); OFF / CUT in grey
(16); a step with an instrument / effect / extra column but no note: a small rounded bar in the FX1 colour (4);
everything on a muted track in colour 12; the cursor cell and the selection in colour 14 on their fill. The text is
centred in the track as in the stock one-column views (8 px from the line at 46 px).
A track whose name is its default ("Track 13") shows only the number.

**Drawing.** One control (`StcOverviewGrid`, created next to cTracker; `showGridControl()` shows one of the two; the
Fill popup and the Note popup hide both). Every cell is one bitmap drawn with one `VERTEX2II`: `prepare()` composes
an atlas for the layout's font (`cDisplay::fontBlock()`: the font decompressed from flash into the shared font
buffer; three characters per cell, L4 as the fonts): the 128 notes, the 128 notes with '+', and the special cells
(dashes, OFF, CUT, bar, block), 262 cells of at most 330 bytes, written to RAM_G with `writeDataRAMG` (outside the
display-list building) into one of two buffers at 700000 / 790000 (between the control slots, which end at 682480, and
the Song screen's bitmaps at 1000000). It is written when the tier changes (or after `invalidate()` at a screen
start), never into the buffer the frame on screen may still use (`prepare()` waits until a frame drawn from the last
write was composed: `displayStats.frames`; `patternDebug.overviewAtlasWaits` counts the waits). The cells are drawn in
passes by cell set (a `VERTEX2II` cell is 0..127: three `BITMAP_SOURCE`s), screen half (`VERTEX2II` reaches x 511: the
right part with `VERTEX_TRANSLATE_X` 300 px) and colour, so the display list is 4 bytes per cell whatever the content:
32 tracks x 18 rows = 2.3 KB; the whole frame with the overview is about 5.1 KB of the 8 KB (measured in
the emulator test `test_overview_0_1_7`: nothing dropped, also while playing and under a toast). The Pattern screen
has the same control count as in 0.1.6 (see "Control budget": 31 of 42).

**Data** (protocol 1.6, PROTOCOL.md section 5 "Overview"): the 16-track cell window is not widened. While the
overview shows, `updateOverviewRequest()` keeps one `VIEW_OVERVIEW` (follow the active pattern, the shown tracks, at
most 32) in force; scrolling to other tracks sends a new one, closing the overview or leaving the screen sends
`VIEW_OVERVIEW` 0. The host answers a 1.6 device with `PATTERN_NOTES` (the whole pattern in 32-row chunks, one
`OverviewNote` byte per track and row: the note, 128 + note with more note columns, OTHER, CUT, OFF, NONE; a 256-row
pattern of 32 tracks is 8 KB) and re-sends the chunks that change. The model keeps them in `model.overview`
(`OverviewNotes`, 8.2 KB; `overviewNoteAt()`): a set per pattern, length and track range; notes for other tracks than
asked for are dropped (`counters.staleNotes`). Where the complete 16-track window holds a step of the same pattern,
`overviewNoteAt()` takes the window's cell, so an edit on the device shows at once. A `PATTERN_HITS` (what a host
sends a 1.5 device) is read and not kept.

**Editing** is that of the 8-track view of the column the overview came from (`PatternView::shows()` is unchanged):
the cell window follows the cursor's track in the overview (`updateWindow()` with the cursor as the one visible
track), so pads, jog, popups, Fill, Delete and Copy work on the cursor step / selection as in the other views. The
overview always shows the note column; opened from Instr / FX1 / FX2 it edits that column unseen. Mutes: Shift shows
the mute (Shift + Rec: arm) labels of the cursor's group of 8 tracks counted from the leftmost visible one
(`muteBank()`; the labels follow the cursor while Shift is held); the other views keep "8 from the leftmost visible".
Play / Stop, the title bar and the soft-button pages are unchanged.

## Song screen (`modules/song/`)

The stock Song editor (STOCK_UI_REFERENCE Part D) on the host's song: matrix x 0..500 (`StcSongPlayer`, derived
from the stock cSongPlayer: its matrix code fed with the 12 visible rows, the list drawn with 16-bit numbers:
icon, slot number, pattern number, name; loop range bracket; up to 1024 slots), tempo bar, the stock labels. Edits
are `SONG_OP` (SELECT coalesced to 20/s; INSERT_COPY / INSERT_NEW / REMOVE / PATTERN_DELTA), `TRANSPORT_OP`
(PLAY_PATTERN after PATTERN_OP SELECT, PLAY_SONG, STOP, BPM_DELTA10, SET_BPM100, TAP_TEMPO) and `COMMAND "undo"`.
Rec = local edit mode (gates Undo / Add / Delete / Pattern -/+ and the matrix, as stock). The matrix is view and
navigation only: copying / pasting / clearing track data between slots has no message in this protocol version.

**Matrix width (0.1.1).** Every track is shown at once: up to 16 tracks at the stock 30 px column pitch, more
tracks in narrower columns that fill the 476 px matrix (17 tracks 27.7 px, 24 tracks 19.7 px, 48 tracks 9.8 px,
down to 5 px = a 4 px block and a 1 px gap at 95 tracks). Columns of at least 14 px show the rotated track names
(shortened when too long: spaces and lower-case vowels after the first letter dropped, "Track 13" -> "Trck13", then cut at the top of the header); narrower ones show the numbers of every few tracks, and while the matrix cursor is
on, the title's right label shows its track ("17. Lead"). Past 95 tracks the matrix is a window of 95 columns that
follows the cursor, with the range in the right label ("6-100/100 100.Track 100" / "Tracks 1-95 of 100"). The
cells are drawn as one RGB565 bitmap (one texel line per song row, 4 / 2 / 1 texels per column for up to 24 / 48 /
95 columns) scaled with BITMAP_TRANSFORM_A and repeated 23 px high per row, and the gaps as an L1 mask in the
background colour (`StcSongPlayer::drawWideCells`): its display-list cost does not depend on the track count. The
bitmaps are in RAM_G from 1000000 (two 2304-byte cell buffers written alternately with CMD_MEMWRITE when the
content changes, two 60-byte gap masks), above the control slots (150000 .. 682480). `PatternEntry.usedMask`
covers the first 32 tracks only: cells of tracks 33 and later are drawn in a dimmer "unknown" grey.

## Page screen (`modules/page/`)

One module for the nine host-described screens (PROTOCOL.md section 7 and 9, PAGES.md).

**Arrows and jog follow what is drawn** (the stock rule, `changeParamValue()` inverting the arrows on lists;
0.1.1, 0.1.0 had `OPTIONS` inverted): anything drawn as a vertical list moves its highlight up with Up and down
with Down: a focused browse list (OVER_SLOTS or `LIST` slot: index -1 / +1, `LIST_SELECT`) and a focused `OPTIONS`
slot drawn as its list column (`PARAM_TURN` -1 = previous option for Up, +1 = next option for Down). A focused
`BAR`, `VALUE` or `METER_BAR`, and held (multi-selected) bars / values: Up = +1, Down = -1. The jog sends its
detents unchanged (clockwise = +1 = the next entry, one row down a list, or an increase). A focused `OPTIONS`
button pressed again: +1 with the wrap bit; with `ARROWS` and span 2: left button -1, right button +1. Left /
Right walk the focus (or `KEY` with `KEYS_RAW`); at the edge of the focus order (Left on the leftmost target,
Right on the rightmost, or nothing focusable) they are sent as `KEY` LEFT / RIGHT press + release (0.1.1), once
per real press (the auto-repeat of a held arrow sends nothing more), so the host can act on it (it knows the pane
from FOCUS). The host cannot tell an arrow from a jog turn: the direction is
the firmware's job.

**FOCUS** (protocol 1.1, d2h id 91: `pageId`, `slot` (0xFF while a list or nothing has the frame), `list` (0..3,
0xFF while a slot or nothing has it)): the Page screen tells the host where the frame is, so focus-dependent
actions (Preview in the Sample Loader) act on it. Sent from `update()` (`reportFocus()`), at most once per pass and
only when (pageId, slot, list) differs from what was sent last: after a PAGE with a new id once the model placed
the focus (focusSlot, an ACTIVE list or the default), on Left / Right, a soft button that moves the focus, entering
or leaving an OVER_SLOTS list, and when the screen is entered (the host sends its page again); once more when a
picker closes. A new page id is reported 40 ms after its PAGE (the LIST_INFOs behind it may still move the focus). A
PAGE with the same id that keeps the focus sends nothing. The device reports protocol 1.2 in HELLO_ACK (0.1.2) and
accepts any host minor (only the major must match: hosts speaking 1.0 .. 1.2 are tested). A fixed set of controls is
created once per screen visit and re-placed when the page structure changes (`PageModule.h`). Pickers: on a page
with `PageFlags.INSTRUMENT_PICKER`, Instr held 180 ms opens the `StepPopup` instrument list (jog, arrows, pads
pick; the release sends `INSTRUMENT_OP SELECT` of the pick); with `NOTE_PICKER`, Note held 500 ms shows the
full-screen note popup (pads audition through `PadNotes`, nothing is sent on release; the page underneath is
hidden and redrawn when it closes). While a picker shows, soft buttons and the other keys wait (a release still
ends a `SLOT_PRESS` the host saw); the title bar is hidden as the popup README says.

## Notes and scales

Notes print in the host's numbering: MIDI 60 = "C4" (`limits.middleCOctave`; one constant in
`model/StcFormat.cpp`), everywhere: grid, popups, fill popup. `SCALES` fills `model.scales` (`scaleCount()`,
`scaleName(i)`, `Dirty::SCALES`, at most `limits.maxScales` names of `limits.scaleName` characters); the Pattern
screen's fill popup lists them ("No scale" / "Scale n" for entries the host has not sent, the stock 39 "Scale n"
before the first `SCALES`).

## How to add a screen

1. Create `modules/<name>/<Name>Module.{h,cpp}`: a `ModuleBase` subclass and a global instance
   (`extern <Name>Module <name>Module;`). `modules/song` is a compact example. Count its controls against the
   control budget (Display rules above).
2. `initDisplayControls()`: create the work-area controls first, then `bar.init()` (and `frame.init()` before the
   lists it frames).
3. `start(options)`: `titleBar->setTitle(...)`, `titleBar->show()`, fill and `show()` the bar, register handlers,
   draw, `display.synchronizeRefresh()`.
4. Register it in `registerModules()` in `app/ControllerApp.cpp` for its `ScreenId` (new screens need a new
   `ScreenId`, matching `protocol.json` `Screen`).
5. Sources are found by `find ./controller/` in `core/makefile`: no makefile change.
6. Add tests (see Tests below).

## Firmware update over USB (`model/StcFileReceiver`, `app/FileTransfer`)

From firmware 0.1.1 (protocol 1.1, messages 112-116, PROTOCOL.md section 9 "Firmware update over the link") the
host can send a firmware file and start the update without the card leaving the Tracker. **The first update to a
firmware with this feature (0.1.0 -> 0.1.1) still has to be flashed from the card** (Device screen, Shift +
Config): 0.1.0 does not know these messages.

- `FileReceiver` (portable, native tests in `controller/tests/native/test_file.cpp`): FILE_BEGIN checks no
  transfer running (BUSY), a card (NO_CARD), kind and name (BAD_NAME: at most 31 characters, the device's prefix
  `PolyendTrac` / `TrackerPlus` / `TrackerMini` ... `.ptf`, no path separators: an image for another Tracker is
  refused), size 1 .. `fileMaxSize` (TOO_LARGE); deletes a leftover temporary file, creates
  `/Firmware` if missing and `/Firmware/_stcup.tmp`: READY. FILE_DATA: in order only (SEQUENCE), at most
  `fileChunk` bytes, not past the announced size (TOO_LARGE), written to the card at once (WRITE): PROGRESS +
  `received`. FILE_END: all bytes there (else CRC), then the file is read back 8 KB per main-loop pass: size,
  CRC-32 (zlib; `crc32Update()`), first byte `:` and the last non-empty line `:00000001FF` (NOT_FIRMWARE); the
  file of the final name is replaced by the temporary file (WRITE): STORED. Every error deletes the temporary
  file. FILE_ABORT and a session end or restart drop the transfer and delete the temporary file (no reply); a
  temporary file found at boot is deleted. Free space is not checked in advance (FileSystem has no query): a
  full card ends in WRITE. Nothing is written outside `/Firmware/_stcup.tmp` and `/Firmware/<name>`.
- `FileTransfer` (`app/`): `SdFileStore` (Platform::getFileSystem()), the "Receiving firmware n%" progress popup
  (the toast's controls; it takes no inputs, the screens keep working; host toasts wait), the Device screen's list
  rescan after STORED, and for FILE_END FLASH the notice "Updating firmware / <name> / Starting in n s / Press any
  key to cancel" (`OverlayManager::showNotice`, modal: any key, pad or jog turn cancels -> FILE_STATUS CANCELLED,
  the file stays). After 5 s: FILE_STATUS FLASHING, then `systemRunBootloader(name)` (BYE FIRMWARE_UPDATE,
  `/Firmware/_fwinfo`, the boot-loader trigger), the path of the Device screen's "Flash". The boot loader is only
  started for a file whose size and CRC matched and whose name passed, with a card present; a session end during
  the countdown cancels it. 0.1.2: the countdown starts as soon as the link is up (`linkActive()`), also before the
  session's first full sync (the notice stays over Standby; 0.1.1 kept the request pending until the sync), and a
  flash request never outlives its transfer: FILE_ABORT drops it (CANCELLED), a session end or a new HELLO drops it and
  ends a running countdown (`FileReceiver::takeSessionLost()`), FILE_ABORT during the countdown cancels it.
- Throughput: the SD writes happen in the main loop as the chunks arrive (one `writeFile` of up to 1 KB each).
  While a write takes long the link does not read the CDC port; the USB receive buffers fill and the endpoint
  NAKs, so the host's writes wait (nothing is lost: USB flow control). The host's window (8 chunks = 8 KB) only
  bounds how much is in flight. Measured in the emulator only.

## Project import (`model/StcProjectReader`, `model/StcTrackerFormat`, `model/StcJson`, `app/ProjectImport`)

From firmware 0.2.0 (protocol 1.7, messages 120-126, cap `PROJECT_IMPORT`) the Original Tracker reads a project
that the stock firmware saved on its SD card and sends it to SuperTracker, which makes a new session of it. The
wire format and the description are in `PROJECT_IMPORT.md` (SuperTracker repository, `docs/polyend/`). Everything
that depends on how the stock firmware stores a value stays here: the host gets plain units (Hz, seconds, dB,
semitones, 0..1), step data and WAV audio. Nothing is written to the card. The Tracker+ and Mini builds do not set
the cap, ignore the messages and do not link the reader (`kDeviceHasProjectImport`, `model/StcDevice.h`).

| Message | Does |
|---|---|
| `TP_LIST_REQ` -> `TP_LIST` | the folders in `/Projects`, sorted by name without regard to case, 24 per message; flags `WORKSPACE` (`/Workspace/project.mt` exists), `NO_CARD` |
| `TP_OPEN` -> `TP_STATUS` | opens `/Projects/<name>`, or the working copy `/Workspace` for an empty name; `OPEN`, or `ERROR` with `NO_CARD`, `NOT_FOUND`, `UNREADABLE` (detail = the item kind), `BUSY` (a firmware transfer runs) |
| `TP_READ` -> `TP_DATA` | one slice (at most 1024 bytes) of `INFO`, `PATTERN` n, `INSTRUMENT` n or `SAMPLE` n at any offset |
| `TP_CLOSE` -> `TP_STATUS CLOSED` | also done by a new `TP_OPEN`; a session start or end closes without a reply |

**Parts.**

- `StcTrackerFormat`: where the values are in `project.mt`, `pattern_NN.mtp` and the `.pti` instrument files (byte
  offsets of the stock structures as the ARM compiler lays them out), the file versions we read, and the
  conversions. `app/ProjectImport.cpp` checks every offset and enum number against `mtStructs.h`, `mtSequencer.h`
  and `fileManagerDefs.h` with `static_assert`, so a change of a stock structure fails the build.
- `StcJson`: a JSON writer that keeps only a window of its output. A JSON item is generated again for every
  slice; the same input gives the same bytes, so no RAM holds the text (`INFO` is about 12 KB).
- `StcProjectReader`: the list, the opening and the items, on a `ProjectCard` (one file open at a time, read only,
  one folder listing at a time). Its tables are `ProjectReaderState`, 2640 bytes.
- `app/ProjectImport`: `SdProjectCard` (`Platform::getFileSystem()`: `openFile` / `seekFile` / `readFile`,
  `nesDir_*` for folders), the state in the upper RAM block (`.stc_upper`), `reader.poll()` every main-loop pass.
  A read goes on from where the file stands when it can. A stereo sample is read at two places in turn (its
  left and its right half); seeking back and forth walks the file's cluster chain from the start each time, so on
  a jump of more than 64 KB backwards the card opens the file a second time and each half has its own stream
  (a 4 MB stereo sample took 28 s of emulated time before that and 9.7 s with it).

**Files we read.** Project file versions 12 to 17 (17 is this source tree's; up to 15 a project has 8 tracks,
16 and 17 add MIDI track names and synth parts); pattern file versions 4 to 6 with 8, 12 or 16
tracks (6 has a velocity and a micro-move column per step, which are counted and left out); instrument files
(`.pti`) of version 9 with the audio behind the 392-byte header: 16 bit, 44100 Hz, mono, or stereo as all left
samples followed by all right samples (a Tracker+ / Mini file). A saved project names its instrument files
`<n> <name>.pti`, the working copy `instrument_NN.pti`; instruments of the older `.mti` format and of other
versions are listed as `kind: "unsupported"` with the reason. A pattern file of another version makes the open
fail with `UNREADABLE`.

**Opening** takes one file per main-loop pass, so the screens and the link keep running: the project file, one
pass over `patterns/`, every pattern file (its length, its track count, which instruments and effect types its
steps use), the song (a pattern it names without a file is listed too: the stock firmware plays it as an empty
pattern), then the 48 instrument slots (the file header: play mode, name, where the audio is and how long).
`TP_STATUS OPEN` follows. A project with 28 patterns and 33 instruments opens in about 80 passes. `TP_READ`s that
arrive meanwhile wait (at most 8); once open, up to 4 are answered per pass, each when a whole `TP_DATA` frame fits
the send buffer.

**Items.** `PATTERN`: every pattern is given with the project's track count (the most tracks any pattern file
has); the stock note number is the MIDI number already (note 60 plays a sample at its own pitch and goes out as
MIDI note 60; the stock firmware prints it as C5, SuperTracker as C-4). Effect values are sent as the Tracker
shows them (tempo doubled, panning -50..50, tune -24..24, slice from 1). `SAMPLE`: a 44-byte WAV header and the
audio from the `.pti` file, a stereo file's two halves alternated. `INFO` and `INSTRUMENT`: JSON.

**Values.** Volumes are indexes into the stock tables (`AudioEngine/ConstantValues/ampLogarythmicValues.h`, which
`StcTrackerFormat.cpp` includes): instrument volume and the Volume effect through `ampLogValues` (50 = 0 dB, 100 =
+24 dB), track, dry mix and return levels through `mixAmpLogValues` (86 = 0 dB), sends through
`sendsAmpLogValues`. Cutoff 0..1 is the stock filter's lookup, 20 Hz x 2^(i / 50) with i = cutoff x 477 cut to a
whole number (up to 14.9 kHz). Envelope times are milliseconds in the file. LFO speeds and the delay's sync rate
are indexes into the stock rate tables, which hold lengths in steps (a step is 15 / BPM seconds, so 4 rows per
beat). Start, loop, end and slice points are 16-bit fractions of the sample.

**Step effects** (`INFO.fx`, the table in `StcTrackerFormat.cpp`; `id` is the stock effect number). `persist`
says what the stock sequencer does with an effect, as read in `source/mtSequencer.cpp` and
`AudioEngine/mtAudioSequencer.cpp`, `mtAudioNoteOnHandle.cpp`:

- Effects of the sample engine (volume, panning, tune, micro-tune, glide, position, slice, reverse, the filters,
  the sends, overdrive, bit depth, the LFO rates): `"note"`. A step with a note calls `noteOn()`, which runs
  `seqFx()` for both effect columns; each first ends the effect last set in its column, then applies the step's
  own, also when that is none. A step without a note that has an effect changes the note that sounds, for that
  column only. So an effect holds until the next note on the track, or until the same column gets another effect
  or Off before that. While it holds, its value is used instead of the instrument's own setting.
- Roll keeps repeating until the next note or another effect in its column: `"note"`.
- Micro-move, chance, the random effects, gate length, the MIDI effects, break and Off: `"step"`.
- Tempo is one value for the whole player and is dropped when the next pattern starts
  (`switchRamPatternsNow()` -> `cancelFxes()`): `"track"`, reset `"pattern"`. Swing is only reset at stop:
  `"track"`, reset `"never"`.

Effect types the table does not know but the project's patterns use are added with `unit: "raw"`. Slide up / down,
the two envelope effects and granular length exist in Tracker CE only and are sent as `raw` too.

**RAM (Original Tracker).** The reader adds 2648 bytes to the upper block (the state) and 376 to the lower one
(the card with the path of the open file, and the reader object): 87336 bytes stay between the end of `.bss` and
the top of the stack for the heap and the stack (89984 in 0.1.8), 9592 are free in the lower block. Slices are built in `StcOut`'s send scratch
(`tpDataBuffer()`), not in a buffer of their own. The largest stack frames are the list page (24 names and a long
file name, about 1.1 KB) and a stereo sample slice (two half slices, about 1 KB).

**Tests.** Native: `test_json.cpp`, `test_tracker_format.cpp` (the tables entry by entry against the stock
header, the conversions, the step encoder, the layouts with the sizes of real files, the effect table),
`test_project.cpp` (projects written into a temporary folder as the stock firmware stores them, read through the
real link and model: list paging, the opening, every item in slices and at odd offsets, errors, a 16-track project
with synth notes, the working copy). `controller/tools/tpdump.cpp` (`make -C controller/tests/native tpdump`)
runs the same reader on a project folder of the computer and prints `INFO`, the first `INSTRUMENT` and the sizes
of every item; we checked it against two real projects (tempo, pattern lengths, song order, instrument names,
sample sizes).

Emulator (the Original Tracker's, with a FAT32 card image; the test is not part of this repository): the 0.2.0
image with a scripted host. The list, a project the test writes and a real project of 28 patterns and 33
instruments (saved by a Tracker Mini: stereo samples), opened from `/Projects` and as `/Workspace`: `INFO`, every
`INSTRUMENT`, every `PATTERN` and three `SAMPLE`s (196 KB stereo, 368 KB mono, 4 MB stereo) read with four reads
in flight and compared byte for byte with what `tpdump --out` wrote on the computer; repeated and out-of-order
slices; `TP_CLOSE`, `NOT_FOUND`, `NOT_OPEN`, a ninth read in flight; a key press, the screen and PING / PONG while
reads run. Measured there in emulated time: the real project opens in 0.33 s; `INFO` 70 ms; 33 instruments 0.33 s;
28 patterns (188 KB) 0.75 s; samples about 400 KB/s. The emulated card answers at once and the emulated USB has no
host pacing, so a real card and a real host will be slower. On a real Original Tracker a 46 MB project came across in 86 s (about 0.5 MB per second).

## Card files (`model/StcCardFiles`, `app/ProjectImport`)

From firmware 0.2.0 (protocol 1.7, messages 127-130, cap `CARD_FILES`) the host can list the folders of the
Tracker's SD card and read any file from it, so samples on the card can be loaded in SuperTracker (`CARD_FILES.md`
in the SuperTracker repository, `docs/polyend/`). This part knows nothing of the stock firmware's files. Nothing is
written to the card. Original Tracker only, with the same switch as the project import
(`kDeviceHasProjectImport`); the Tracker+ and Mini builds do not set the cap, ignore the messages and do not link
the code.

| Message | Does |
|---|---|
| `CARD_DIR_REQ {req, start, path}` -> `CARD_DIR` | one page (at most 24 entries) of the folder: folders first, then files, each group sorted by name without regard to case; `total`, and per entry `flags` (DIR), `size`, `name` |
| `CARD_READ {req, offset, path}` -> `CARD_DATA` | one slice (at most 1024 bytes) of the file at any offset, with the file size as `total` |

`status` in both answers: `OK`, `NO_CARD`, `NOT_FOUND`, `WRONG_KIND` (a file where a folder was asked, or the
reverse), `READ_ERROR`, `BAD_OFFSET` (at or past the end of a file that is not empty), `BUSY`.

- **Paths** are absolute, `/` separated, at most 200 printable ASCII characters, without `.` or `..` parts, an empty
  part or a `/` at the end (`/` alone is the root); anything else is `NOT_FOUND`.
- **Listed** are all files and folders except names that start with `.`, names with a character outside
  printable ASCII and names longer than 60 characters.
- **A folder is never held in RAM.** A page is found by one pass over the folder that keeps the 24 smallest
  entries after the last one sent, when the host asks on where the last message ended (the place is kept per
  folder, by a CRC of its path); any other `start` takes as many passes as pages lie before it, and may return
  fewer than 24 entries (the host asks on from there). A folder with thousands of entries costs time, not memory.
- **Reading** keeps the file of the last `CARD_READ` open (a listing in between does not close it), so a file read
  in order is opened once. The card object is an `SdProjectCard` of its own, next to the project reader's: an
  open project keeps its file.
- **Requests** wait in a queue of eight and are answered from `poll()` in the order asked, up to four per pass,
  each when a whole answer fits the send buffer; a ninth is dropped. One path is kept for the queue: a request
  for another path while requests wait is answered `BUSY` at once. Everything is answered `BUSY` while a firmware
  file transfer runs, a project is being opened or project reads wait. A session start or end forgets the open
  file and the queue.

**RAM (Original Tracker).** 544 bytes in the upper block (`CardFilesState`: the queue, its path, the open file's
path, the list place) and 376 in the lower one (the second card object and the handler). With the project import:
86792 bytes stay between the end of `.bss` and the top of the stack (89984 in 0.1.8), 9216 are free in the lower
block. A list page is built on the stack (24 entries of 66 bytes and a long file name: about 1.9 KB).

**With the project import.** Both features, a firmware transfer and the ordinary controller messages may be mixed
in any order: every answer is built and queued in one go from the main loop, so frames never interleave. A slice
is written straight into `StcOut`'s send scratch (`tpDataBuffer()` / `cardDataBuffer()`) and sent by the next
call; `StcOut` counts a message sent in between (`scratchConflicts()`, always 0; the native tests abort on it).
The native test `tp_card_firmware_and_controller_traffic_mixed` sends a random mix of all of it through a port
that takes few bytes at a time and checks that the device's stream is frames only, in sequence, each slice with
the bytes of its place.

**Tests.** Native: `test_card.cpp` (order, pages, the filters, long names, a missing folder, a file as a folder
and the reverse, reads in order with four in flight, repeated and out of order, `BAD_OFFSET`, a read error, no
card, the queue, `BUSY`, a new session). Emulator (not part of this repository): a card image with nested folders,
a folder of 70 entries, names with spaces, a 3 MB WAV and small files; the listings and every byte compared; a key
press, the screen and PING / PONG during the 3 MB read; card reads and an open project in turn. Measured there: the
3 MB file in 7.8 s of emulated time (395 KB/s; the emulated card and USB do not wait, a real card and host will be
slower), 70 entries listed in 30 ms. On a real Original Tracker a 1.3 MB file was copied in 2.5 s. Not tested: folders with thousands of entries.

## Host link (`app/Host.h`, `app/HostLinkGlue.{h,cpp}`)

`HostLinkGlue` owns the link objects (`StcLink`, `StcModel`, `StcModelBridge`: plain statics in internal RAM,
about 95 KB of .bss) and drives them from the main loop (above). Screens use three accessors, declared in
`app/Host.h`:

```cpp
#include "app/Host.h"
stc::StcModel& hostModel();   // caches, dirty bits, senders (model.out.send*) - model/README.md
stc::StcLink&  hostLink();    // session state, host name/version, counters
uint32_t       hostNowMs();   // the link's millisecond clock
```

Session rules as implemented:

- **Standby until synced.** `hostLinkGlue.sessionActive()` = link session active AND `model.synced()` (every message
  of the initial burst FX_TABLE, PROJECT, TRACKS, INSTRUMENTS, PATTERNS, SONG, PAD_MAP, TRANSPORT arrived at least
  once, in any order; TRANSPORT / METERS are accepted at any time, also before FX_TABLE). Then the Interface opens
  the Pattern screen. A new HELLO (resync) during a session gives one pass without a session: Standby, then
  Pattern again with a new SCREEN + VIEW_PATTERN.
- **Session end** (BYE, 3 s without a frame, new HELLO, version mismatch) -> Standby; the Device screen stays open.
- **Standby status line** (`statusText()`): "Waiting for SuperTracker... (USB not connected)" / "... (port closed)"
  / "Waiting for SuperTracker..." / "Connected to <hostName> <hostVersion>" (link up, burst not complete) /
  "Protocol version mismatch: host M.m, device 1.0".
- **SCREEN is sent from one place**: the Interface calls `hostLinkGlue.screenEntered(screen, flags)` (through
  `setScreenListener`) when it opens a protocol screen (all except Standby and Device) during a session, when the
  key of the screen on show is pressed again and the module has no handler for it (flags bit 0, bit 1 = Shift),
  and after a cancelled power-off. A module that handles its own key calls `ui->reportScreenAgain(shift)`
  instead. Modules never call `model.enterScreen()`.
- **VIEW_PATTERN**: the first SCREEN of a session is followed by `viewPattern(0xFFFF, 0, 16)` (follow the active
  pattern, tracks 0..15). The Pattern screen calls `model.viewPattern()` only to show other tracks / a pattern.
- **SCREEN_SET** from the host is handled centrally (`applyRequests()`): the device switches to that screen (and
  answers with SCREEN); a request for the screen on show is answered with SCREEN again; Standby / Device requests
  are ignored, and nothing happens while the user is on the Device screen.
- **BYE**: `systemPowerOff()` and `systemRunBootloader()` call `notifyBye(reason)`: BYE POWER_OFF / FIRMWARE_UPDATE,
  then the link and the USB are polled until the frame is out (at most 200 ms) before the stock path continues.
- **Caps** in HELLO_ACK: PADS | LEDS | JOG | DISPLAY (the Mini: JOG | DISPLAY), plus SD while a card is inserted
  (`StcLink::setCaps()` every poll). Serial number from the USB descriptor, firmware version
  `CONTROLLER_LINK_VERSION_STRING` (`app/Version.h`: the version, on the Tracker+ and Mini followed by `-plus` /
  `-mini`, so the host can tell the devices apart without a protocol change: it reads the leading `x.y.z`), build
  id from the platform.
- `ScreenId`, the key ids, button states and BYE reasons are `static_assert`ed against the generated protocol enums
  (HostLinkGlue.cpp).

### What a screen may assume

- While a session screen (anything but Standby / Device) is shown, a session is active and the model is synced:
  `project`, `tracks`, `instruments`, `patterns`, `fx`, `song`, `padMap`, `transport` are valid. The window
  (`model.window`) may still be loading (`valid` / `complete`). If the session ends, the Interface stops the screen
  first (`stop()`), so a screen never runs with a stale model.
- Dirty bits (`model.takeDirty(...)`, `takeDirtyRows`, `takeDirtySlots`, `takeDirtyLists`) belong to the screen on
  show; `Dirty::SESSION` and `Dirty::SCREEN_SET` are taken by HostLinkGlue. A screen's `start()` should redraw from
  the model and clear the bits it uses (`takeDirty(Dirty::ALL & ~...)` or read them once), since bits set while
  another screen was shown are still set.
- Edits go through the model (`model.writeSteps`, `model.out.send*`); `hostLinkGlue.flush()` at the end of the pass
  sends them. `link.send` refuses when the TX ring (4 KB) is full: check the return value for bulk sends.

## Tests

**Native tests** (`controller/tests/native/`, no hardware): `controller/tests/native/run.sh` builds and runs the
tests of `link/` and `model/` with clang++ (also under AddressSanitizer + UBSan), checks that the generated
protocol header is up to date, decodes and re-encodes the golden frames in `controller/protocol/golden-frames.json`
(written by SuperTracker's own codec) and, when an ARM compiler is found, compiles every library file for the MK66
and prints the object sizes. `test_minikeys.cpp` covers the Tracker Mini's key table and the per-device firmware
file names. See `core/controller/model/README.md`.

**Emulator tests.** The screens were also tested in an emulator of the Original Tracker (boot, session, every
screen, overlays, the display list and control budget, firmware transfer), and the Tracker+ and Mini builds in
emulators of those devices (section "Devices"). The emulators and the test scripts that drive them are not part of
this repository: tests that need an emulator are not part of this repository. Where this text or a source comment names an "emulator test", a
`test_*.py` script, `stcmem` or `stchost`, it refers to those scripts; the numbers quoted from them were measured
there. The debug mirrors they read (`displayStats`, `pageStats`, `PatternDebug.h`) are in the firmware and cost a
few bytes of RAM.
