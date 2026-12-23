<!-- SPDX-License-Identifier: MIT -->
# MacPi SE

**An accelerator card, and a lot more. With a Raspberry Pi Zero 2 W running [Aurora68](https://github.com/farsonic/Aurora68)** 

> ## ⚠️ Untested prototype
> **This card has never been assembled, and its firmware has never run on real hardware.** Everything here has been checked
> only with KiCad, Quartus and simulation. There may be mistakes that damage the card, the Pi or the Macintosh. The files are
> published for review, not as a recommendation to order the board.

![Top of the MacPi SE board](../hardware/macpi-se/docs/board-top.png)

## What it is meant to do

- **Run the SE as a 68040-class Mac,** with up to 128 MB of memory
- **Add a colour second screen and sound** over HDMI
- **Start from disk images** on the SD card
- **Add WiFi, Bluetooth, and USB keyboards and mice**
- **Keep using the SE's own** screen, keyboard, mouse, floppy and SCSI, with its 68000 left in place

All of this is Aurora68's work, which already runs on real SEs with a PiStorm. MacPi SE is a card for the SE's slot instead, and
hasn't been tried yet.

**Fits:** the Macintosh SE only. The SE/30 has a different slot.
**Also needed:** a Raspberry Pi Zero 2 W, a microSD card, and your own Macintosh IIci ROM and System software. Nothing of Apple's is included.

## Start here

| I want to... | Go to |
|---|---|
| See the schematic | [Schematic (PDF)](../hardware/macpi-se/docs/schematic.pdf) |
| Look at the board | [Gerber and drill files](../hardware/macpi-se/gerbers), [the back of the board](../hardware/macpi-se/docs/board-bottom.png) |
| Get the CPLD firmware | [Compiled firmware 00105D01](../hardware/macpi-se/firmware/README.md) |
| Know which pins the CPLD uses | [CPLD pins](../hardware/macpi-se/docs/cpld-pins.md) |
| Download the firmware, its pin file and the test kernel together | [Releases](https://github.com/Builder68/MacPi_SE/releases) |
| Know how it was tested without a Mac | [The simulation workbench](../hardware/macpi-se/docs/workbench.md) |
| Know which tools were used, and run some tests | [The tools](../hardware/macpi-se/docs/toolchain.md) |
| Compare the firmware with Aurora68's Card P | [Firmware comparison](../hardware/macpi-se/docs/firmware-comparison.md) |

## Where it stands

| Step | Done? |
|---|---|
| Schematic and 4-layer board, V1.0 prototype | Yes |
| CPLD firmware compiled for 200 MHz | Yes |
| Firmware passes the simulated Macintosh SE | Yes |
| Card assembled | **No** |
| Tested in a real Macintosh SE | **No** |

**Reviews are welcome**

Found a mistake, or have a question? Open an [issue](https://github.com/Builder68/MacPi_SE/issues). Reviews of the schematic, the
slot's pinout and the firmware's timing help the most. For Aurora68 itself, go to [farsonic's repository](https://github.com/farsonic/Aurora68).

## About this repository

This is a fork of [farsonic/Aurora68](https://github.com/farsonic/Aurora68), based on release 0.23.1.
[Aurora68's own README](../README.md) is here too, unchanged.

So what's different here?

- **MacPi SE is new.** Everything about the card is in [`hardware/macpi-se`](../hardware/macpi-se/README.md).
- **There are a few patches** to Aurora68's kernel (branch 0.23.1) and to Card P's firmware, listed below. Farsonic's GitHub says Card P's firmware hasn't been compiled with Quartus yet, so [we tried it](../hardware/macpi-se/docs/firmware-comparison.md#about-the-card-p-compile). Each one is its own commit.
- **Made to be merged.** The patches start from release 0.23.1 and follow Aurora68's own conventions for code, commits and documents. If farsonic wants any of them, they should be easy to merge.

### Patches to Aurora68 0.23.1

| Patch | For | Tested so far |
|---|---|---|
| USB and Bluetooth keyboards and mice work from the start, before the System loads | A Pi alone (`mac.board=solo`) | Emulator. Mouse confirmed on a real Pi Zero 2 W |
| System 7 runs in 24-bit mode, and the Mac's own choice of 24-bit or 32-bit is kept | A Pi alone. The memory fix is in code that every board uses | Emulator, and a real Pi Zero 2 W |
| The reset button restarts the Mac (part of farsonic's own branch `se-report-0.23`) | SE and other compact Macs | Emulator start only |
| The log names our boards' CPLD firmware | MacPi SE and [MacPi](https://github.com/Builder68/MacPi) | Compiled only |
| `mac.cpldclk=100`: a 100 MHz clock, for CPLD files made for it. **Not for MacPi SE** | Compact Macs | Emulator start only |
| `mac.board=512ke-scsi`: a Macintosh 512Ke with an added SCSI chip | 512Ke | Emulator, with no disk attached |
| Card P holds address and data for 50 ns, not 30 | Card P's CPLD firmware | Simulation: passes. [Trial compile](../hardware/macpi-se/docs/firmware-comparison.md#about-the-card-p-compile): too big for the EPM240 |
| [A guide to every `cmdline.txt` setting](../docs/cmdline.md) | Everyone | Checked against the source |


## Credits

MacPi SE follows the circuit of the [PiStorm](https://github.com/captain-amygdala/pistorm) Rev B, by [Claude Schwarz](https://github.com/captain-amygdala/pistorm), Niklas Ekstrom
and the PiStorm developers, as adapted to the SE's slot by [Aurora68](https://github.com/farsonic/Aurora68)'s Card P. The firmware
was tested with [Kai Robinson](https://github.com/kr239)'s models of the SE's chips. [Full credits](../hardware/macpi-se/README.md#credits).

The schematic and Gerber files are for non-commercial use only ([CC BY-NC-SA 4.0](../hardware/macpi-se/LICENSES/CC-BY-NC-SA-4.0.txt)).
[All licences](../hardware/macpi-se/README.md#licence).

A hobby project, not connected with Apple or Raspberry Pi. No warranty of any kind.
