# Changes relative to Polyend Tracker Community Edition

This repository is a modified copy of the Polyend Tracker Community Edition (Tracker CE) firmware,
https://github.com/polyend/tracker-ce, taken at commit

    9b9a13b56fef94710e5c1d4bf1a321681080a6c8

It is not an official Polyend release. The changes below were made in November and December 2026 by the author of
this fork (GitHub: vacuum-collapse) to add the SuperTracker controller firmware for the Original Polyend Tracker.
They are offered under the same licence as Tracker CE (`LICENSE`: PolyForm Noncommercial License 1.0.0 with
Polyend Additional Permissions). `LICENSE`, `NOTICE.md`, `CONTRIBUTING.md` and `synth/lib/LICENSE-PROPRIETARY.txt`
are unchanged. Everything not listed here is Tracker CE as published by Polyend.

`git diff 9b9a13b -- . ` shows the exact changes.

## Added (not in Tracker CE)

| Path | Contents |
|---|---|
| `core/controller/` | the controller firmware: application, host link, model, screens, widgets |
| `controller/protocol/` | `protocol.json` (wire format), `golden-frames.json` (test frames), `check_sync.py`; the two JSON files are copies of the fork author's files in the SuperTracker repository |
| `controller/tests/native/` | tests of the link and model code that run on the computer |
| `controller/tools/` | `gen_protocol.py` (generates `core/controller/link/StcProtocolGen.h`), `check_ram_boundary.py` (link-time check) |
| `controller/CHANGES.md`, `controller/RELEASE_NOTES_0.1.7.md` | this notice, release notes |
| `platforms/mk66/source/HostSerialImpl.{h,cpp}` | the USB serial port to the host |
| `platforms/mk66/source/ControllerStoreImpl.{h,cpp}` | controller settings in the EEPROM (from byte 512; the stock bytes are not written) |
| `platforms/mk66/3rdparty/teensy_core/mk66fx1m0_controller.ld` | linker script of the controller build: a modified copy of `mk66fx1m0.ld` in the same directory (Teensy core, PJRC, MIT-style licence, header kept) |

## Modified Tracker CE files

All code changes are inside `#ifdef CONTROLLER_FW` (set only by `make controller`) unless noted, so the Tracker CE
builds (`make original`, `make plus`, `make mini`) compile the same code as before.

| File | Change |
|---|---|
| `README.md` | a section about this fork placed above Polyend's README; Polyend's text is unchanged below it |
| `.gitignore` | the controller build directory |
| `Makefile` | target `controller`; `clean` and `version` know it |
| `version.mk` | `CONTROLLER_EDITION`, `CONTROLLER_VER_*`, `CONTROLLER_VERSION_DEFINES` |
| `core/makefile` | `FLAVOUR=CONTROLLER`: own build directory, source list, include path, `-DCONTROLLER_FW` |
| `platforms/mk66/makefile` | `FLAVOUR=CONTROLLER`: own build directory and linker script, `-DCONTROLLER_FW`, the RAM boundary check after linking |
| `core/include/Platform.h` | class `HostSerial` (declaration, all builds); `getHostSerial()`, `getControllerStore()` |
| `core/libs/NewDisplay/display.h`, `display.cpp` | display statistics (`displayStats`), `hideModulesControls()`, `fontBlock()`; line endings changed from CRLF to LF |
| `core/libs/NewDisplay/tracker.cpp`, `trackerControl.h` | the 16-track view of the pattern grid (`wide`) |
| `core/libs/NewDisplay/songPlayerControl.h` | drawing helpers `protected` instead of `private` (all builds; used by the controller's `StcSongPlayer`); line endings changed from CRLF to LF |
| `platforms/mk66/source/PlatformImpl.h`, `PlatformImpl.cpp` | the host serial port and the controller settings store |
| `platforms/mk66/source/EncoderImpl.cpp` | the jog wheel is polled every 10 ms |
| `platforms/mk66/source/hardware.cpp` | no audio start-up: the output amplifier stays disabled, no I2S/DMA, codec not initialised |

The precompiled libraries in `synth/lib/` are not modified and not linked into the controller firmware.
