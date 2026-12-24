<!-- SPDX-License-Identifier: MIT -->
# MacPi SE

A card for the **Macintosh SE**'s processor direct slot (PDS) that carries a **Raspberry Pi Zero 2 W** running Aurora68. The
Pi takes over the SE's bus and runs the Mac's software; the SE's own 68000 stays in its socket.

> ## ⚠️ Untested prototype
> **This card has never been assembled, and its firmware has never run on real hardware.** Everything here has been checked
> only with KiCad, Quartus and simulation. There may be mistakes that damage the card, the Pi or the Macintosh. The files are
> published for review, not as a recommendation to order the board. Don't build it unless you accept that risk and can
> debug it yourself.

![Top of the board](docs/board-top.png)

![Bottom of the board](docs/board-bottom.png)

## Status

| Step | State |
|---|---|
| Schematic | Done ([PDF](docs/schematic.pdf)). KiCad's electrical check: 0 errors, some warnings |
| Board layout | Done, 4 layers, V1.0 prototype. KiCad's design check: nothing unconnected, board and schematic match, 2 reviewed exceptions: U4's footprint differs from KiCad's library, and pin 37 of U1 has fewer copper spokes to ground than the rule asks |
| CPLD firmware | Compiled for the EPM240T100C5: 202.55 MHz, 200 MHz needed |
| Firmware simulation | Passes against a model of the SE's main chip: [how it was tested](docs/workbench.md), [comparison with Card P](docs/firmware-comparison.md) |
| Card assembled | **No** |
| Firmware run on hardware | **No** |
| Tested in a Macintosh SE | **No** |

## What is here

| Folder | Contents |
|---|---|
| [`gerbers/`](gerbers) | Gerber and drill files, exported from KiCad 10 |
| [`bom/`](bom/MacPi_SE_V1.0_bom.csv) | the parts list |
| [`docs/`](docs) | the [schematic](docs/schematic.pdf), [the simulation](docs/workbench.md), [the tools](docs/toolchain.md), the [firmware comparison](docs/firmware-comparison.md) and pictures |
| [`firmware/`](firmware/README.md) | the compiled CPLD firmware, `.svf` and `.pof`. The [pin file](docs/cpld-pins.md) is in the release |

The KiCad project and the firmware's source are not in this repository.

## How it works

| Part | Job |
|---|---|
| J1 | Plugs into the SE's 96-pin slot |
| U1, EPM240 CPLD | Makes the 68000's bus cycles for the Pi |
| U2-U5, 74LVC16373 | Hold the address and data between the Pi and the SE |
| U6, U7, SN74CB3T3384 | Bus switches that bring the SE's 5 V control signals down to 3.3 V |
| U9, 74LVC1G17 | Buffers the SE's 8 MHz clock into the CPLD |
| U8, AMS1117-3.3 | Makes 3.3 V from the slot's 5 V |
| J2 | Right-angle 2x20 header; the Pi lies beside the card |

The CPLD asks the SE's 68000 for the bus (/BR, /BG, /BGACK) and keeps it for as long as the Pi runs. Holding the SE's Interrupt
button through a reset gives the SE back to its own 68000.

**Why it has its own firmware.** Card P's firmware did not fit the EPM240 when we compiled it: it needed 248 logic elements, and the
chip has 240. MacPi SE's is the same design made smaller and faster: 163 logic elements, at 200 MHz. We
left out extras this card doesn't use, such as fan control, and split one large state machine into three small ones:
[step by step](docs/firmware-comparison.md#from-card-p-to-macpi-se-step-by-step). All these changes were written by Claude, Anthropic's AI assistant, and no independent expert has reviewed them.

The Pi's software is Aurora68 with `mac.board=se` in `cmdline.txt`: see [Aurora68's README](../../README.md) and
[every setting explained](../../docs/cmdline.md). We develop with this repository's patched kernel:
[what the patches do](../../.github/README.md#patches-to-aurora68-0231).

## Before you try it

- **Load only the firmware in `firmware/`.** A file made for a PiStorm, for Card P or for any other board has different pins,
  even if it fits the same EPM240 chip. It can make two chips drive the same line, and may damage the card, the Pi or the Mac.
- **The CPLD's pins are not those of the PiStorm Rev B,** although both use an EPM240: [CPLD pins](docs/cpld-pins.md).
- **Use only an Aurora68 SD card.** Aurora68's Macintosh kernel reads the CPLD's ID and never programs it (checked in 0.23.1).
  Emu68's own kernel for the original PiStorm can program the CPLD by itself at start-up.
- **Never power the Pi from its own USB while the card is in the SE.** The slot's +5 V feeds the card and the Pi with no fuse.
- **Do not fit an SN74CB3Q3384A for U6 or U7.** It looks the same, but lets 5 V through to the CPLD.
- J1 and J2 are soldered by hand; every other part is surface-mount, on the top side.

Reviews are very welcome, especially of the schematic, the slot's pinout and the firmware's timing.

## Credits

- [PiStorm](https://github.com/captain-amygdala/pistorm), by [Claude Schwarz](https://github.com/captain-amygdala/pistorm), Niklas Ekstrom and the PiStorm developers: the
  idea, the Pi protocol, the CPLD code this firmware comes from, and the Rev B board, whose circuit (the CPLD, four latches,
  two bus switches and the 3.3 V regulator) this card follows.
- [Aurora68](https://github.com/farsonic/Aurora68), by farsonic: the Macintosh software, and Card P, which adapted
  the Rev B's circuit and CPLD code to the SE's slot. This card started from that adaptation; its schematic was redrawn and
  its board layout is new.
- [Kai Robinson](https://github.com/kr239): the Verilog models of the SE's BBU and IWM used to test the firmware. The BBU
  model builds on Furrtek's schematic of the chip ([SiliconRE](https://github.com/furrtek/SiliconRE)).

## Licence

| Files | Licence |
|---|---|
| The [schematic](docs/schematic.pdf) and the [Gerber and drill files](gerbers) | [CC BY-NC-SA 4.0](LICENSES/CC-BY-NC-SA-4.0.txt) |
| The compiled firmware, documents and pictures | [MIT](LICENSES/MIT.txt) |

A hobby project, not connected with Apple or Raspberry Pi. No warranty of any kind.
