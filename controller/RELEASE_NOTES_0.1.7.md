# SuperTracker controller firmware 0.1.7

Firmware for the **Original Polyend Tracker** that makes it a USB controller for
[SuperTracker](https://github.com/vacuum-collapse/supertracker). Unofficial: not affiliated with, endorsed by or
supported by Polyend. Based on the Polyend Tracker Community Edition; same licence (PolyForm Noncommercial 1.0.0
with Polyend Additional Permissions, see `LICENSE`).

The Tracker makes no sound with this firmware and does nothing without SuperTracker. The stock or Community
Edition firmware can be flashed back at any time (README, "Going back").

* File: `PolyendTracker_STC_0.1.7.ptf`
* Needs SuperTracker 0.2.0 or later. Protocol version 1.6.
* Install: copy the file to the `Firmware` folder on the SD card and flash it from the Tracker (Config > Firmware >
  Firmware update on stock or Community Edition firmware; Shift + Config on an earlier controller firmware), or
  update over USB from SuperTracker when a controller firmware from 0.1.1 on is installed.

## New in 0.1.7

* The pattern overview is now the 16-track view with every track of the song: up to 32 tracks side by side, with
  row numbers, beat shading, track headers, cursor, selection and playhead as in the other views, and scrolling
  rows. Notes are shown as text in the largest of three fonts that fits; OFF and CUT are grey, a step without a
  note has a small bar, a chord is marked with "+", muted tracks are dimmed.
  It is reached from the 8-track view of one column: hold Pattern and press that column's key for 16 tracks, and
  once more for the overview (once more again: back to 8 tracks).
* The whole-pattern block map of 0.1.6 is replaced by this view.
* Protocol 1.6 (message `PATTERN_NOTES`). With an older SuperTracker the view cycle stays 8 and 16 tracks.

## Since 0.1.1 (summary)

* 0.1.6: first pattern overview (protocol 1.5).
* 0.1.5: 16-track pattern view.
* 0.1.4: Right past the last track asks SuperTracker for a new track (protocol 1.4).
* 0.1.3: song blocks in the Song screen's matrix: copy, paste, clear (protocol 1.3).
* 0.1.2: pads always write in edit mode, edit mode set by the host, cursor kept across screens.
* 0.1.1: firmware update over USB, Play from the cursor, chords, every track visible on the Song screen.

## Known limits

* Tested on one Original Tracker, the author's. Other hardware revisions are untested.
* The overview of 0.1.7 has been tested in emulation only at the time of writing, not yet on the hardware.
* Original Tracker only: no build for the Tracker+ or the Tracker Mini.
* The Tracker's audio, MIDI output, sequencer and sample playback are not part of this firmware.
* No warranty. Flashing is at your own risk.
