# SuperTracker controller firmware 0.2.0

Firmware that makes a Polyend Tracker a USB controller for
[SuperTracker](https://github.com/vacuum-collapse/supertracker). Unofficial: not affiliated with, endorsed by or
supported by Polyend. Based on the Polyend Tracker Community Edition; same licence (PolyForm Noncommercial 1.0.0
with Polyend Additional Permissions, see `LICENSE`).

The Tracker makes no sound with this firmware and does nothing without SuperTracker. The stock or Community
Edition firmware can be flashed back at any time (README, "Going back").

| Device | File | Status |
|---|---|---|
| Original Polyend Tracker | `PolyendTracker_STC_0.2.0.ptf` | Used daily. The project import and the card files were tried on a real Original Tracker (see below). |
| Tracker+ | `TrackerPlus_STC_0.2.0.ptf` | **Tested in emulation only (0.1.8), untested on real hardware.** No project import, no card files. |
| Tracker Mini | `TrackerMini_STC_0.2.0.ptf` | Experimental. **Tested in emulation only (0.1.8), untested on real hardware.** No project import, no card files. |

* Protocol version 1.7. The project import and the card files need a SuperTracker version that has them; with an
  earlier one this firmware behaves as 0.1.8.
* Install as before: copy the file for your device to the `Firmware` folder on the SD card and flash it from the
  Tracker, or, on the Original Tracker, update over USB from SuperTracker.

## New in 0.2.0

**Project import (Original Tracker).** The Tracker reads a project that the stock firmware saved on its SD card
(a folder of `Projects`, or the working copy) and sends it to SuperTracker, which turns it into a new session:
song, patterns with their step effects, instruments with their samples, mixer levels, delay and reverb settings.
The card stays in the Tracker and is only read.

The conversion is not exact. SuperTracker's audio engine is not the Tracker's, so levels, filters, envelopes,
delay and reverb sound close, not the same; SuperTracker lists what it left out after every import. Projects of a
Tracker+ or Tracker Mini can be read from a card too, but their synth instruments are not imported.

What we read: project files of versions 12 to 17, pattern files of versions 4 to 6, `.pti` instrument files of
version 9. Instruments in the older `.mti` format are reported and left out.

**Card files (Original Tracker).** SuperTracker can list the folders of the Tracker's SD card and read files
from it, so the Sample Loader can load samples that are on the card. The card is only read.

## Tested

The project reader was tested on the computer (projects the tests write themselves, two real projects copied
from a card) and in an emulator of the Original Tracker with a card image: list, open, every item of a real
project compared byte for byte, errors, and the controller working while an import runs. The card files were
tested the same way (folder listings, a 3 MB file byte for byte). Both were then tried on a real Original Tracker with its own card: the card's projects listed, projects of up to
46 MB imported (about 0.5 MB per second, the samples byte for byte equal to the reference), card folders listed and
files copied, and a mix of card reads followed by an import repeated without a frame error. The Sample Loader's
Card view on the device's own screen was tested with a scripted device only.
