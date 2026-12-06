# Polyend Tracker as a controller for SuperTracker

This firmware makes a Polyend Tracker the controller for [SuperTracker](https://github.com/vacuum-collapse/supertracker),
a tracker DAW for Mac and Linux. The song, the sound and your plug-ins are on the computer. You write and mix
on the Tracker, with its screen, pads, jog wheel and keys.

![The Tracker showing every track of a song at once](docs/stc/tracker-all-tracks.jpg)

▶ **[Watch it play a song (2 min)](https://youtu.be/9Vr-TFZn0m0)**  ·  ⬇ **[Download the firmware](https://github.com/vacuum-collapse/supertracker-polyend-firmware/releases/latest)**

## What you get

| | |
|---|---|
| ![Pattern editor](docs/stc/pattern.png)<br>The pattern editor, with the keys you know and step entry from the pads. Edits are instant on the device. | ![All tracks](docs/stc/all-tracks.png)<br>A new overview shows up to 32 tracks side by side. Hold Pattern and press a column key. |
| ![Sample browser](docs/stc/browser-samples.png)<br>Your whole sample library, with preview, on the Sample Loader screen. | ![Plug-in browser](docs/stc/browser-plugins.png)<br>Load VST3, Audio Unit and CLAP instruments and effects from the Tracker. |
| ![NKS presets](docs/stc/browser-nks.png)<br>Browse NKS presets by product and load them on a track. | ![Plug-in parameters](docs/stc/plugin-parameters.png)<br>Plug-in parameters are on the screen keys and the jog wheel. |
| ![Track chain](docs/stc/track-chain.png)<br>A track's chain of instrument and effects, one page each. | ![Mixer](docs/stc/mixer.png)<br>The mixer has live meters. There are Song, Master and Config screens too. |

You can also play, stop, record and set the tempo from the Tracker, use the song arranger on the Song screen,
and send firmware updates over USB from SuperTracker.

## Which Tracker

| Device | Status |
|---|---|
| **Original Polyend Tracker** | The one we use every day. |
| **Tracker+** | Tested in an emulator only, **never on real hardware**. |
| **Tracker Mini** | Experimental. Tested in an emulator only, **never on real hardware**. It has no pads or jog wheel, so other keys stand in for them ([key table](#tracker-mini-keys)). |

If you try the Tracker+ or Mini build, first put a stock firmware file for your device on the SD card so you can
go back ([recovery](#going-back-to-the-stock-or-community-edition-firmware)). Then please open an issue and tell
us how it went on the real device, good or bad.

## Install

1. Download the file for your device from [Releases](https://github.com/vacuum-collapse/supertracker-polyend-firmware/releases/latest):
   `PolyendTracker_STC_…ptf` (Original), `TrackerPlus_STC_…ptf` or `TrackerMini_STC_…ptf`.
2. Copy it to the `Firmware` folder on the Tracker's microSD card.
3. On the Tracker: **Config > Firmware > Firmware update**, pick the file, confirm.
4. The Tracker restarts and shows "Waiting for SuperTracker...". Connect it with USB, start
   [SuperTracker](https://github.com/vacuum-collapse/supertracker) (0.2.1 or later) and tick
   **Use a Polyend Tracker as controller** in its Settings.

Later updates can be sent over USB from SuperTracker. Keep a stock firmware file on the card. Going back takes a
minute ([how](#going-back-to-the-stock-or-community-edition-firmware)).

## Good to know

- **The Tracker makes no sound with this firmware.** It is only a controller, and without SuperTracker it shows a
  waiting screen. To use the Tracker on its own again, flash the stock firmware back.
- This firmware is unofficial. It is not affiliated with, endorsed by or supported by Polyend, so please do not
  ask Polyend for support with it. It is a fork of Polyend's [Tracker Community Edition](https://github.com/polyend/tracker-ce)
  and is under the same noncommercial licence ([details](#licence-and-warranty)).
- There is no warranty. You flash custom firmware at your own risk.

---

# Details

Everything below is reference: keys, recovery, building, the protocol and the licence.

Every screen and key is described in [`core/controller/README.md`](core/controller/README.md). On the Tracker+ and
the Mini the controller keeps its two settings (display and pad brightness) in the file `/stcControllerConfig` on
the SD card. It does not touch the stock firmware's own settings file. Each device has its own image. The firmware
list does not offer an image for another device, and one sent over USB is refused. Later versions can also be
flashed from the card on the firmware's own Device screen (Shift + Config; on the Tracker Mini Shift + Menu, or
the first screen key on the waiting screen).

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
the Original. The key in the middle of the arrows is not used. There are no pads, so you enter notes with the value
keys in edit mode or in the note popup (hold Note).

## Going back to the stock or Community Edition firmware

1. Copy a stock or Community Edition `.ptf` file for your device to the `Firmware` folder on the SD card
   (`PolyendTracker_...`, `TrackerPlus_...` or `TrackerMini_...`).
2. On the Tracker press **Shift + Config** (Tracker Mini: **Shift + Menu**) to open the Device screen, select the
   file in the firmware list and flash it.

If the firmware does not start, use the emergency recovery that Tracker CE describes below
([Flashing on Hardware & Emergency Recovery](#4-flashing-on-hardware--emergency-recovery)). Put a known-good `.ptf`
for your device in `Firmware` as the only file, then use the recessed reset button (on the bottom of the Original
Tracker and the Tracker+, next to the USB-C port on the Tracker Mini).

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

`TOOLCHAIN` is the prefix of the compiler programs. A `~` in it is not expanded, so write `$HOME/...` or a full path.
Without `TOOLCHAIN`, `./agt/10.3/bin/arm-none-eabi-` is used when it exists, else `arm-none-eabi-` on the `PATH`.
The version is `CONTROLLER_VER_*` in `version.mk`. The build id shown on the Device screen is the Git commit.
The other targets (`make original`, `make plus`, `make mini`) build Tracker CE as before.

## Tests

```sh
controller/tests/native/run.sh
```

This builds and runs the tests of the link and model code on the computer (clang++ with C++20, also with
AddressSanitizer and UBSan), checks the generated protocol header and replays the golden frames in
`controller/protocol/golden-frames.json`. With an ARM compiler (`TOOLCHAIN=<path>/arm-none-eabi-`) it also
compiles the library for the Tracker's processor. No hardware is needed. Tests that need an emulator are not part
of this repository.

## Protocol

The Tracker and SuperTracker talk over the Tracker's USB serial port. The wire format (messages, fields, enums) is
in [`controller/protocol/protocol.json`](controller/protocol/protocol.json), a copy of the file in the SuperTracker
repository. `core/controller/link/StcProtocolGen.h` is generated from it by `controller/tools/gen_protocol.py`.
This firmware speaks **protocol version 1.6**. The Tracker+ and Mini builds report their firmware version with a
suffix (`0.1.8-plus`, `0.1.8-mini`) in `HELLO_ACK`, so SuperTracker can tell the devices apart.

## What was changed, and by whom

The controller firmware is our work (GitHub: vacuum-collapse), added on top of Tracker CE
commit `9b9a13b`. [`controller/CHANGES.md`](controller/CHANGES.md) lists the added directories and every
Tracker CE file that was modified. Everything else is Polyend's Tracker CE, unchanged.

## Licence and warranty

Photo of the Tracker at the top: "Polyend Tracker Standalone Audio Workstation" by Polyend, [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0), from [Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Polyend_Tracker_Standalone_Audio_Workstation.jpg); modified (cropped, screen replaced with this firmware's screen) and shared under the same licence.

* The licence is the same as Tracker CE's: the **PolyForm Noncommercial License 1.0.0 with Polyend Additional
  Permissions**, see [`LICENSE`](LICENSE), with the third-party notices in [`NOTICE.md`](NOTICE.md). Both files are
  unchanged. The fork's additions and changes are copyright (c) 2026 vacuum-collapse and are offered under
  that same licence.
* Noncommercial only: this firmware, its source and anything made from them may not be sold or built into a
  commercial product. Making and selling music with it is allowed, as the licence says.
* Required Notice: Copyright (c) 2020-2026 Polyend Sp. z o.o. and Polyend Tracker Community Edition Contributors
  (https://github.com/polyend/tracker-ce)
* **No warranty.** The firmware is provided as is. Flashing it is at your own risk: neither vacuum-collapse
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
