# SuperTracker controller firmware for the Polyend Tracker

This is an unofficial fork of the [Polyend Tracker Community Edition](https://github.com/polyend/tracker-ce)
(Tracker CE) firmware. It adds one more firmware build: with it the Tracker
is a USB controller for the [SuperTracker](https://github.com/vacuum-collapse/supertracker) DAW. The song,
the sound and the plug-ins are in SuperTracker; the Tracker shows them on its screen and edits them with its keys,
pads and jog wheel.

| Device | Status |
|---|---|
| **Original Polyend Tracker** | Used daily by the author. |
| **Tracker+** | Builds; **tested in emulation only, untested on real hardware**. |
| **Tracker Mini** | Builds, experimental; **tested in emulation only, untested on real hardware**. The Mini has no module keys, pads or jog wheel: its function, menu and value keys stand in for them ([key table](#tracker-mini-keys)). |

> **Tracker+ and Tracker Mini: untested on real hardware.** These two images have only ever run in emulators.
> On a real device they may not boot, the screen may stay dark, keys or USB may not work, or they may misbehave
> in other ways. Flash them only if you are ready to recover the device with the boot loader:
> put a known-good stock or Community Edition `.ptf` for **your** device in the `Firmware` folder of the microSD
> card (best as the only `.ptf` there), insert the card, power the Tracker on and press the recessed
> reset / emergency boot loader pinhole button (on the bottom of the Tracker+, next to the USB-C port on the
> Tracker Mini). The boot loader is separate from this firmware and flashes that file; Tracker CE describes it in
> [Flashing on Hardware & Emergency Recovery](#4-flashing-on-hardware--emergency-recovery) below. Prepare that card
> **before** you flash. Reports of what happens on real devices, good or bad, are very welcome (an issue on this
> repository).

**This project is not affiliated with, endorsed by or supported by Polyend.** "Polyend" and "Polyend Tracker" are
names of Polyend Sp. z o.o. and are used here only to say which hardware and which source code this is. Do not ask
Polyend for support with this firmware.

**The controller firmware makes no sound.** It contains no audio engine, sequencer or sample playback: without
SuperTracker the Tracker only shows a waiting screen. To use the Tracker on its own again, flash the stock or
Community Edition firmware back (see [Going back](#going-back-to-the-stock-or-community-edition-firmware)).

## What it does

* Pattern screen: the open song's patterns in the Tracker's own pattern editor. The cursor, selection, step
  entry from the pads, the step popups and fill are handled on the device, so editing does not wait for the
  computer; every edit is sent to SuperTracker.
* Pattern views with 4 and 8 tracks as on the stock firmware, and an overview with every track of the song (up to
  32 side by side, notes as text): hold Pattern and press a column key for 8 tracks, the same again for the
  overview, once more for 8 tracks; Pattern alone goes back to 4.
* Song screen: the song's slots and pattern matrix, tempo, play from a slot, add, delete and change slots, copy,
  paste and clear song blocks.
* Host-defined pages: the Instrument, Sample, File, Master, Config and Plug-in screens are described by
  SuperTracker (value bars, option lists, lists, a waveform with markers, text) and drawn by the firmware in the
  Tracker's usual layouts.
* Plug-in and instrument parameters on the eight screen buttons and the jog wheel.
* A sample browser on the Sample Loader screen: SuperTracker's library as lists, with preview.
* Transport from the Tracker: play, stop, record, tempo. The song timer is shown in the title bar.
* Firmware update over USB from SuperTracker (from 0.1.1 on; the first installation is from the SD card).

The details are in [`core/controller/README.md`](core/controller/README.md).

## Requirements

* An **Original Polyend Tracker**, or, untested on real hardware, a **Tracker+** or a **Tracker Mini** (see the
  table and the warning above). Each device has its own image; an image for another device is not offered by the
  firmware list and is refused when sent over USB.
* **SuperTracker 0.2.0 or later**: <https://github.com/vacuum-collapse/supertracker>. For the Tracker+ and the Mini
  the SuperTracker version must know these devices (their USB ids and file names); until it does, give it the
  serial port by hand in its Polyend settings and flash from the SD card.
* A USB cable between the Tracker and the computer, and a microSD card in the Tracker (for firmware files).

## Installing

First time, from the SD card (the same way Tracker CE documents it, see
[Flashing on Hardware & Emergency Recovery](#4-flashing-on-hardware--emergency-recovery) below):

1. Download the image for your device from this repository's Releases page: `PolyendTracker_STC_<version>.ptf`
   (Original Tracker), `TrackerPlus_STC_<version>.ptf` (Tracker+) or `TrackerMini_STC_<version>.ptf` (Tracker Mini).
2. Copy it to the `Firmware` folder on the Tracker's microSD card.
3. On the Tracker open **Config > Firmware > Firmware update**, select the file and confirm.

After the restart the Tracker shows "Waiting for SuperTracker...". Connect it with USB and start SuperTracker.

Later versions can be sent over USB from SuperTracker; the Tracker stores the file on its SD card and flashes it.
They can also be flashed from the card on the firmware's own Device screen (Shift + Config; on the Tracker Mini
Shift + Menu, or the first screen key on the waiting screen).

On the Tracker+ and the Mini the controller keeps its two settings (display and pad brightness) in the file
`/stcControllerConfig` on the SD card; the stock firmware's own settings file is not touched.

### Tracker Mini keys

| Mini key | Is | With Shift |
|---|---|---|
| Fn1 | Pattern (hold it with a column key for the pattern views) | Song |
| Fn2 | Instrument | Sample Loader |
| Fn3 | Sample Playback | File |
| Fn4 | Master | Plug-ins |
| Menu | Config | Device screen |
| +10, +1, -1, -10 | the jog wheel | |

The other keys (screen keys, Note / Instr / FX1 / FX2, Play, Rec, Copy, Insert, Delete, Shift, arrows) are those of
the Original. The key in the middle of the arrows is not used. There are no pads: notes are entered with the value
keys in edit mode or in the note popup (hold Note).

## Going back to the stock or Community Edition firmware

1. Copy a stock or Community Edition `.ptf` file for your device to the `Firmware` folder on the SD card
   (`PolyendTracker_...`, `TrackerPlus_...` or `TrackerMini_...`).
2. On the Tracker press **Shift + Config** (Tracker Mini: **Shift + Menu**) to open the Device screen, select the
   file in the firmware list and flash it.

If the firmware does not start, use the emergency recovery that Tracker CE describes below
([Flashing on Hardware & Emergency Recovery](#4-flashing-on-hardware--emergency-recovery)): a known-good `.ptf` for
your device as the only file in `Firmware`, then the recessed reset button (on the bottom of the Original Tracker
and the Tracker+, next to the USB-C port on the Tracker Mini).

## Building

The toolchain is the one Tracker CE uses (GNU Arm Embedded Toolchain 10.3-2021.10, see
[Building Firmware](#building-firmware) below), plus `make` and `python3`.

```sh
make controller NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-               # Original Tracker
# -> build/PolyendTracker_STC_<version>.ptf
make controller DEVICE=plus NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-   # Tracker+
# -> build/TrackerPlus_STC_<version>.ptf
make controller DEVICE=mini NPROC=8 TOOLCHAIN=<path>/arm-none-eabi-   # Tracker Mini
# -> build/TrackerMini_STC_<version>.ptf
```

`TOOLCHAIN` is the prefix of the compiler programs. A `~` in it is not expanded: write `$HOME/...` or a full path.
Without `TOOLCHAIN`, `./agt/10.3/bin/arm-none-eabi-` is used when it exists, else `arm-none-eabi-` on the `PATH`.
The version is `CONTROLLER_VER_*` in `version.mk`; the build id shown on the Device screen is the Git commit.
The other targets (`make original`, `make plus`, `make mini`) build Tracker CE as before.

## Tests

```sh
controller/tests/native/run.sh
```

builds and runs the tests of the link and model code on the computer (clang++ with C++20, also with
AddressSanitizer and UBSan), checks the generated protocol header and replays the golden frames in
`controller/protocol/golden-frames.json`. With an ARM compiler (`TOOLCHAIN=<path>/arm-none-eabi-`) it also
compiles the library for the Tracker's processor. No hardware is needed. Tests that need an emulator are not part
of this repository.

## Protocol

The Tracker and SuperTracker talk over the Tracker's USB serial port. The wire format (messages, fields, enums) is
in [`controller/protocol/protocol.json`](controller/protocol/protocol.json), a copy of the file in the SuperTracker
repository; `core/controller/link/StcProtocolGen.h` is generated from it by `controller/tools/gen_protocol.py`.
This firmware speaks **protocol version 1.6**. The Tracker+ and Mini builds report their firmware version with a
suffix (`0.1.8-plus`, `0.1.8-mini`) in `HELLO_ACK`, so SuperTracker can tell the devices apart.

## What was changed, and by whom

The controller firmware is the work of the author of this fork (GitHub: vacuum-collapse), added on top of Tracker CE
commit `9b9a13b`. [`controller/CHANGES.md`](controller/CHANGES.md) lists the added directories and every
Tracker CE file that was modified. Everything else is Polyend's Tracker CE, unchanged.

## Licence and warranty

* The licence is the same as Tracker CE's: the **PolyForm Noncommercial License 1.0.0 with Polyend Additional
  Permissions**, see [`LICENSE`](LICENSE), with the third-party notices in [`NOTICE.md`](NOTICE.md). Both files are
  unchanged. The fork's additions and changes are copyright (c) 2026 the author of this fork and are offered under
  that same licence.
* Noncommercial only: this firmware, its source and anything made from them may not be sold or built into a
  commercial product. Making and selling music with it is allowed, as the licence says.
* Required Notice: Copyright (c) 2020-2026 Polyend Sp. z o.o. and Polyend Tracker Community Edition Contributors
  (https://github.com/polyend/tracker-ce)
* **No warranty.** The firmware is provided as is. Flashing it is at your own risk: neither the author of this fork
  nor Polyend is liable for data loss, malfunction or damage, and custom firmware is not covered by Polyend's
  warranty or support. Polyend's own notice on this is in the section below.

---

# Upstream: Polyend Tracker Community Edition

What follows is Polyend's README of Tracker CE, unmodified. It describes the Community Edition firmware, not the
controller firmware above.

---

# Polyend Tracker Community Edition (CE)

Welcome to the **Polyend Tracker Community Edition** repository!

Built directly from the original Polyend firmware source code, Tracker CE opens up the Polyend Tracker platform to musicians, sound designers, and developers around the world. Whether you are here to flash the latest Community Edition firmware, want to build your own idea on the Tracker, design custom themes and fonts, write Sample Editor plugins, or build new synthesizer engines, we are excited to have you here.

This unified codebase powers all three hardware instruments in the Tracker family:
* **Original Polyend Tracker** (`NXP Kinetis MK66FX1M0`, Cortex-M4F @ 180 MHz)
* **Polyend Tracker+ & Tracker Mini** (`NXP i.MX RT1051/RT1064`, Cortex-M7 @ 600 MHz)

### What's New:
See [`CHANGELOG.md`](CHANGELOG.md) for the full list of new features and improvements.


## Notice: Official Support, Warranty & Hardware Disclaimer

> **A Quick Note Before Flashing or Modifying Firmware**
>
> Thanks to the Tracker's isolated bootloader and hardware emergency recovery button (see [Flashing on Hardware & Emergency Recovery](#4-flashing-on-hardware--emergency-recovery)), experimenting with Community Edition builds is very safe. Even if a custom build fails to boot, you can easily re-flash a stable `.ptf` image from your microSD card. That said, we still need to include the standard legal disclaimer just in case:
>
> * **Provided "AS IS" Without Support Obligation**: While the foundation of this repository was originally developed and released by **Polyend**, the **Polyend Tracker Community Edition (CE)** firmware, source code, and any community-developed modifications or plugins are provided **"AS IS"**, without warranty of any kind, express or implied. **Polyend has no obligation to provide official technical support, maintenance, bug fixes, or customer service** for Community Edition firmware or custom builds.
> * **Use at Your Own Risk**: Flashing, modifying, or running custom firmware is done at your own discretion and risk. Polyend is not liable for any data loss, project corruption, malfunction, or hardware damage (including "bricking" a device or issues caused by code modifications) arising from the use of this software.
> * **Out-of-Warranty Repairs Available**: In the unlikely event that something ever goes wrong with your hardware while using custom firmware, it is **not covered under standard warranty**. However, **Polyend is always happy to help get your instrument back up and running through its official out-of-warranty repair service** (standard service, parts, and shipping fees apply. See [How to Contact Polyend Customer Support](https://backstage.polyend.com/t/how-to-contact-the-polyend-customer-support/15510)).

---

## Repository Structure

```text
.
├── Makefile                # Unified top-level build & version management
├── version.mk              # Centralized version & build number configuration
├── CHANGELOG.md            # Release history & feature highlights
├── CONTRIBUTING.md         # Contribution rules & hardware testing workflow
├── LICENSE                 # PolyForm Noncommercial 1.0.0 (+ Music Use & MIT for .ptfx SDK)
├── NOTICE.md               # Third-party open-source attributions
├── core/                   # Shared Tracker application, audio engine, UI & open synth engines
├── platforms/
│   ├── mk66/               # Original Tracker (Kinetis MK66) HAL, drivers & linker scripts
│   └── imx/                # Tracker+ & Tracker Mini (i.MX RT1051) HAL, drivers & linker scripts
├── synth/
│   ├── include/PolySynth/  # PolySynth public headers & Open Synth SDK (synth/include/PolySynth/sdk/)
│   └── lib/                # Precompiled libPolySynth.a & libPolyDSP.a + LICENSE-PROPRIETARY.txt
├── util/                   # Shared C++ utility headers & third-party header libraries (ETL, magic_enum)
├── editor-fx-sdk/          # .ptfx Sample Editor plugin SDK, builder & effects/ sources
└── docs/                   # User guides, SDK tutorials & architecture documentation
```

---

## Guiding Principles of the Community Edition Firmware

This repository prioritizes workflow continuity: our aim is to respect existing muscle memory, introduce features, optimizations and improvements that fit the original vision of the device, while fixing bugs along the way.

If you have ideas for major workflow adjustments or structural changes, please open a [GitHub Discussion](https://github.com/polyend/tracker-ce/discussions) or a topic on the [Polyend Backstage Forum](https://backstage.polyend.com/) first, so we can align on direction together with the community.

For radical experiments or reimagined interfaces, we actively encourage community forks!

---

## Contributing

We welcome community contributions! ❤️

From bug fixes and workflow improvements to new open-source synth engines and `.ptfx` Sample Editor plugins. Please read [`CONTRIBUTING.md`](CONTRIBUTING.md) for our project philosophy, pull request rules, hardware testing workflow, and technical checklist before opening a Pull Request.

---

## Building Firmware

### 1. Prerequisites
* **[GNU Arm Embedded Toolchain `10.3-2021.10`](https://developer.arm.com/downloads/-/gnu-rm)**:
  * Direct official downloads from Arm:
    * **Linux (`x86_64`)**: [`gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2`](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-x86_64-linux.tar.bz2)
    * **Linux (`aarch64` / ARM64)**: [`gcc-arm-none-eabi-10.3-2021.10-aarch64-linux.tar.bz2`](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-aarch64-linux.tar.bz2)
    * **macOS (`x86_64` / Apple Silicon via Rosetta)**: [`gcc-arm-none-eabi-10.3-2021.10-mac.tar.bz2`](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-mac.tar.bz2)
    * **Windows (ZIP)**: [`gcc-arm-none-eabi-10.3-2021.10-win32.zip`](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10.3-2021.10/gcc-arm-none-eabi-10.3-2021.10-win32.zip)
  * Ensure `arm-none-eabi-gcc` is on your `PATH`, extract the toolchain into `./agt/10.3/`, or pass `TOOLCHAIN=/path/to/arm-none-eabi-` to `make`.
* `make` (for building firmware) and `python3` (used by `make ptfx` to package `.ptfx` Sample Editor plugins and by the `make bump-*` version helpers; standard library only).

### 2. Build Commands
From the repository root:

```bash
# Build all three devices (Original Tracker, Tracker+, Tracker Mini)
make all

# Or build a single target:
make original   # -> build/PolyendTracker_CE_1.0.0.ptf
make plus       # -> build/TrackerPlus_CE_1.0.0.ptf
make mini       # -> build/TrackerMini_CE_1.0.0.ptf

# Build reference .ptfx Sample Editor effects into editor-fx-sdk/build/Effects/:
make ptfx

# Clean all build directories:
make clean
```

### 3. Version Management (`version.mk`)
All firmware version numbers are defined in [`version.mk`](version.mk). The **Build** identifier displayed on the hardware under **Config > Firmware > Build** is automatically populated from the short Git commit hash (`git rev-parse --short=7 HEAD`):

```bash
# Show current version, Git build hash & output filenames
make version

# Increment patch version (e.g. 1.0.0 -> 1.0.1)
make bump-patch TARGET=all        # or TARGET=original | TARGET=plus | TARGET=mini

# Increment minor version (e.g. 1.0.x -> 1.1.0)
make bump-minor TARGET=all        # or TARGET=original | TARGET=plus | TARGET=mini
```

### 4. Flashing on Hardware & Emergency Recovery

1. Copy the generated `.ptf` file from `build/` (`PolyendTracker_*.ptf`, `TrackerPlus_*.ptf`, or `TrackerMini_*.ptf`) to the `/Firmware/` folder on your Tracker's microSD card.
   * *Note*: Keep `.ptf` filenames at **31 characters or fewer** so the Original Tracker's 32-byte `/Firmware/_fwinfo` bootloader buffer remains null-terminated.
2. On the device, open **Config > Firmware > Firmware update**, select the `.ptf` file, and confirm.

> **Bootloader Resilience & Emergency Firmware Recovery**:
> * The Polyend Tracker bootloader is isolated from the application firmware:
>   * On the **Original Tracker (`MK66`)**, the bootloader runs on a separate dedicated microcontroller (`kBootloaderTrig`).
>   * On **Tracker+ and Tracker Mini (`IMX`)**, the bootloader resides in a protected region at the bottom of QSPI Flash (`0x60000000`–`0x6002FFFF`), while `.ptf` application builds are linked starting at `0x60030000` (do not modify the flash `ORIGIN` address in the linker scripts).
> * **Emergency Recovery**: If a custom firmware build ever hangs or fails to boot into the UI, you can always recover your device:
>   1. Place a known-good, stable `.ptf` firmware file for your device inside the `/Firmware/` folder on your microSD card (ideally as the only `.ptf` file in `/Firmware/`).
>   2. Insert the microSD card into your Tracker and power it on.
>   3. Use a paperclip or SIM-eject pin to press the **recessed hardware Reset / Emergency Bootloader pinhole button** (located on the bottom of the Original Tracker / Tracker+, or next to the USB-C port on Tracker Mini). The hardware bootloader will automatically pick up the `.ptf` file from `/Firmware/` and flash it.

---

## Documentation & Developer Guides

Full user and developer documentation is available in [`docs/`](docs/Home.md) and on the repository **Wiki**:

* **User Guides**:
  * [Custom Themes & Fonts](docs/custom_themes_and_fonts.md) + [Live Web Editor](https://polyend.github.io/tracker-theme-editor/) ([`polyend/tracker-theme-editor`](https://github.com/polyend/tracker-theme-editor))
  * [Wavetable Envelopes, LFOs & Step FX](docs/wavetable_envelopes.md)
  * [SD Card Image Viewer](docs/image_viewer.md)
* **Developer & Architecture Guides**:
  * [Firmware Architecture, Hardware Limits & Developer Gotchas](docs/developer_guide.md)
  * [Custom Synth Engine SDK](docs/custom_synth_sdk.md)
  * [Modular Sample Editor Effects & `.ptfx` Developer SDK](docs/modular_effects_system.md)

---

## Polyend Tracker Open-Source Ecosystem

This repository is part of a growing open-source ecosystem around the Polyend Tracker family:

* **[`polyend/tracker-theme-editor`](https://github.com/polyend/tracker-theme-editor)** ([Live Web App](https://polyend.github.io/tracker-theme-editor/)): Browser-based visual **Theme & Font Editor** with a hardware screen simulator.
* **[`polyend/tracker-lib`](https://github.com/polyend/tracker-lib)**: Open-source library and tools for reading, writing, and inspecting Polyend Tracker project (`.mt`), pattern (`.mtp`), and instrument (`.pti`) files.
* **[Polyend Backstage Forum](https://backstage.polyend.com/)**: Community forum for sharing custom themes, fonts, `.ptfx` plugins, synth engines, and discussing workflows.
* **[The Tracker Overflow (Discord)](https://discord.com/invite/uEPTnwckJV)**: Unofficial Polyend Tracker Discord where users and developers can join, chat, and find like-minded people.

---

## License

* **Firmware Source Code, Headers, Open Synth SDK (`synth/include/`), and Documentation (`docs/`)**: Licensed under the **PolyForm Noncommercial License 1.0.0 with Polyend Additional Permissions** (see [`LICENSE`](LICENSE)).
  * **Musicians & Creators**: Using the firmware for commercial music production, albums, paid live performances/gigs, sample packs, and monetized streaming/YouTube content is **expressly permitted**.
  * **No Selling of Firmware or Competing Products**: Selling the firmware or derivative software, or embedding any part of the codebase into competing commercial hardware or software products, is prohibited.
    
* **`.ptfx` Sample Editor FX SDK (`editor-fx-sdk/`)**: Licensed under the **MIT License** (see Part 3 of [`LICENSE`](LICENSE)). Developers may freely build, distribute, and sell `.ptfx` plugins.
  
* **Precompiled Synth & DSP Libraries (`synth/lib/libPolySynth.a`, `synth/lib/libPolyDSP.a`)**: Provided under the [Polyend Precompiled Synthesizer & DSP Library License](synth/lib/LICENSE-PROPRIETARY.txt) for building firmware targeting authentic Polyend hardware.
  
* **Third-Party Components**: See [`NOTICE.md`](NOTICE.md).
