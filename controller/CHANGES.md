# Changes relative to Polyend Tracker Community Edition

This repository is a modified copy of the Polyend Tracker Community Edition (Tracker CE) firmware,
https://github.com/polyend/tracker-ce, taken at commit

    9b9a13b56fef94710e5c1d4bf1a321681080a6c8

It is not an official Polyend release. The changes below were made in November and December 2026 by the maintainer of
this fork (GitHub: vacuum-collapse) to add the SuperTracker controller firmware for the Original Polyend Tracker and,
from controller firmware 0.1.8, for the Tracker+ and the Tracker Mini.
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
| `controller/tools/` | `gen_protocol.py` (generates `core/controller/link/StcProtocolGen.h`), `check_ram_boundary.py` (link-time check), `tpdump.cpp` (the project reader of controller firmware 0.2.0 run on a project folder of the computer) |
| `controller/CHANGES.md`, `controller/RELEASE_NOTES_0.1.7.md`, `controller/RELEASE_NOTES_0.1.8.md`, `controller/RELEASE_NOTES_0.2.0.md` | this notice, release notes |
| `platforms/mk66/source/HostSerialImpl.{h,cpp}` | the USB serial port to the host |
| `platforms/mk66/source/ControllerStoreImpl.{h,cpp}` | controller settings in the EEPROM (from byte 512; the stock bytes are not written) |
| `platforms/mk66/3rdparty/teensy_core/mk66fx1m0_controller.ld` | linker script of the controller build: a modified copy of `mk66fx1m0.ld` in the same directory (Teensy core, PJRC, MIT-style licence, header kept) |
| `platforms/imx/source/HostSerialImpl.{h,cpp}` | Tracker+ / Mini: the USB serial port to the host |
| `platforms/imx/source/ControllerStoreImpl.{h,cpp}` | Tracker+ / Mini: controller settings in the file `/stcControllerConfig` on the SD card (Tracker CE's `/trackerConfig` is not written) |
| `platforms/imx/usb/controller_com.{h,c}` | Tracker+ / Mini: the USB CDC function as a byte port; built instead of `virtual_com.c` in the same directory, from which its class request handling is taken (NXP, BSD-3-Clause, header kept) |

## Modified Tracker CE files

All code changes are inside `#ifdef CONTROLLER_FW` (set only by `make controller`) unless noted, so the Tracker CE
builds (`make original`, `make plus`, `make mini`) compile the same code as before. The added files of
`platforms/mk66/source`, `platforms/imx/source` and `platforms/imx/usb` are empty without `CONTROLLER_FW`.

| File | Change |
|---|---|
| `README.md` | a section about this fork placed above Polyend's README; Polyend's text is unchanged below it |
| `.gitignore` | the controller build directory |
| `Makefile` | target `controller` with `DEVICE=original` (default), `plus`, `mini`; `clean` and `version` know it |
| `version.mk` | `CONTROLLER_EDITION`, `CONTROLLER_VER_*`, `CONTROLLER_VERSION_DEFINES` |
| `core/makefile` | `FLAVOUR=CONTROLLER` (every platform and product): own build directory, source list, include path, `-DCONTROLLER_FW` |
| `platforms/mk66/makefile` | `FLAVOUR=CONTROLLER`: own build directory and linker script, `-DCONTROLLER_FW`, the RAM boundary check after linking |
| `core/include/Platform.h` | class `HostSerial` (declaration, all builds); `getHostSerial()`, `getControllerStore()` |
| `core/libs/NewDisplay/display.h`, `display.cpp` | display statistics (`displayStats`), `hideModulesControls()`, `fontBlock()`; line endings changed from CRLF to LF |
| `core/libs/NewDisplay/songPlayerControl.h` | drawing helpers `protected` instead of `private` (all builds; used by the controller's `StcSongPlayer`); line endings changed from CRLF to LF |
| `platforms/mk66/source/PlatformImpl.h`, `PlatformImpl.cpp` | the host serial port and the controller settings store |
| `platforms/mk66/source/EncoderImpl.cpp` | the jog wheel is polled every 10 ms |
| `platforms/mk66/3rdparty/teensy_core/usb_serial.h` | `Serial`'s write functions drop their data (controller firmware 0.2.0): the USB serial port carries the host link's frames only, so debug text of the SD layer and of drivers cannot land in them |
| `platforms/mk66/source/hardware.cpp` | no audio start-up: the output amplifier stays disabled, no I2S/DMA, codec not initialised |
| `platforms/imx/makefile` | `FLAVOUR=CONTROLLER`: own build directory, `-DCONTROLLER_FW`, `usb/virtual_com.c` left out, a map file, the libraries of `synth/lib` not linked |
| `platforms/imx/source/PlatformImpl.h`, `PlatformImpl.cpp` | the host serial port and the controller settings store |
| `platforms/imx/source/PlatformTrackerIMX.cpp` | USB functions of the controller (serial on; audio and storage off); no debug console on the USB serial port |
| `platforms/imx/source/hardware.cpp` | no audio start-up: no I2S (SAI) / DMA, codec not initialised, the output amplifier stays disabled |
| `platforms/imx/source/EncoderImpl.h` | the jog wheel is polled every 10 ms |

Controller firmware 0.2.0 (project import) changes no Tracker CE file: it adds files in `core/controller/` and
`controller/`. `core/controller/model/StcTrackerFormat.cpp` includes Tracker CE's
`core/AudioEngine/ConstantValues/ampLogarythmicValues.h` (the volume tables) and repeats three small rate tables
of `tempoSyncRateValues.h` and `libs/Audio/effect_shortDelay.cpp`; its effect table takes the effect numbers,
letters and names from `core/source/mtSequencer.h` and `core/interface/core/interfaceDefs.h`.

`core/libs/NewDisplay/tracker.cpp` and `trackerControl.h`, which controller firmware 0.1.5 to 0.1.7 modified for a
16-track pattern view, are Tracker CE's files again from 0.1.8 on.

The precompiled libraries in `synth/lib/` are not modified and not linked into the controller firmware, on any
device.
