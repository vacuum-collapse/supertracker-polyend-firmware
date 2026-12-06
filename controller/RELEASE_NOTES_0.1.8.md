# SuperTracker controller firmware 0.1.8

Firmware that makes a Polyend Tracker a USB controller for
[SuperTracker](https://github.com/vacuum-collapse/supertracker). Unofficial: not affiliated with, endorsed by or
supported by Polyend. Based on the Polyend Tracker Community Edition; same licence (PolyForm Noncommercial 1.0.0
with Polyend Additional Permissions, see `LICENSE`).

The Tracker makes no sound with this firmware and does nothing without SuperTracker. The stock or Community
Edition firmware can be flashed back at any time (README, "Going back").

| Device | File | Status |
|---|---|---|
| Original Polyend Tracker | `PolyendTracker_STC_0.1.8.ptf` | Used daily by the author. |
| Tracker+ | `TrackerPlus_STC_0.1.8.ptf` | **Tested in emulation only, untested on real hardware.** |
| Tracker Mini | `TrackerMini_STC_0.1.8.ptf` | Experimental. **Tested in emulation only, untested on real hardware.** |

> **Tracker+ and Tracker Mini: these images have never run on a real device.** They may not boot or may misbehave.
> Before flashing, prepare the recovery: a known-good stock or Community Edition `.ptf` for your device as the only
> `.ptf` in the `Firmware` folder of the SD card. If the Tracker does not start, press the recessed reset /
> emergency boot loader pinhole button (bottom of the Tracker+, next to the USB-C port on the Mini) with that card
> inserted: the boot loader, which this firmware does not touch, flashes that file. Please report what happens,
> good or bad.

* Needs SuperTracker 0.2.0 or later. Protocol version 1.6 (unchanged).
* Install: copy the file for your device to the `Firmware` folder on the SD card and flash it from the Tracker
  (Config > Firmware > Firmware update on stock or Community Edition firmware; Shift + Config on an earlier
  controller firmware), or, on the Original Tracker, update over USB from SuperTracker when a controller firmware
  from 0.1.1 on is installed.

## New in 0.1.8

* Pattern views: the 16-track view is gone. Hold Pattern and press a column key for 8 tracks; the same again now
  goes straight to the overview with every track of the song; once more goes back to 8 tracks. Pattern alone is the
  normal 4-track view, as before. With a SuperTracker older than protocol 1.6 (no overview) the view stays at 8
  tracks.
* Builds for the **Tracker+** (`make controller DEVICE=plus`) and the **Tracker Mini** (`make controller
  DEVICE=mini`). Same screens (all three devices have an 800 x 480 display). The Tracker+ has the Original's keys,
  pads and jog wheel. The Mini has none of the module keys, pads or a jog wheel: Fn1 to Fn4 and Menu open the
  screens (with Shift: five more), the +10 / +1 / -1 / -10 keys are the jog wheel (table in the README).
* Each device takes only its own firmware files: the Device screen lists `PolyendTrac*.ptf`, `TrackerPlus*.ptf` or
  `TrackerMini*.ptf`, and a file for another device sent over USB is refused.
* The Tracker+ and Mini report `0.1.8-plus` / `0.1.8-mini` as their firmware version to SuperTracker, the Mini
  without the pads and LEDs capabilities. They keep the controller's settings in `/stcControllerConfig` on the SD
  card (they have no EEPROM).
* No precompiled synth library is linked into any controller image.

## For SuperTracker (Tracker+ and Mini)

SuperTracker 0.2.0 finds the Original Tracker by its USB ids and sends files named `PolyendTracker_STC_*.ptf`. The
Tracker+ (USB 16D0:1119) and the Mini (16D0:1118) are not found by themselves and their file names are not
accepted by it yet: set the serial port by hand in SuperTracker's Polyend settings, and flash these two devices
from the SD card (Device screen), until a SuperTracker version knows them.

## Known limits

* Tracker+ and Tracker Mini: emulation only, see above. Not exercised at all, even in emulation: the real display
  panel and backlight, real USB hosts (macOS, Windows, Linux drivers), the boot loader taking the image, the power
  button and the Mini's battery handling, long sessions.
* Tracker Mini: no way to play notes live (no pads); the Sample Editor and Sample Recorder screens have no key
  (SuperTracker can open them); a screen opened with Shift + Fn is reported to SuperTracker as opened with Shift;
  the Device screen still shows the pad brightness setting.
* Original Tracker: tested on one device, the author's. Other hardware revisions are untested.
* The Tracker's audio, MIDI output, sequencer and sample playback are not part of this firmware.
* No warranty. Flashing is at your own risk.
