<!-- SPDX-License-Identifier: MIT -->
# MacPi SE CPLD firmware 00105D01 (untested)

> **Untested: simulated only, never run on hardware.** For the EPM240T100C5 on the MacPi SE card and no other board. The pins
> of a PiStorm, of Card P or of any other card are different, and two chips could end up driving the same line.

| File | For | SHA-256 |
|---|---|---|
| `MacPi_SE_CPLD_00105D01_untested.svf` | JTAG programmers that play SVF files (100 kHz, 3.3 V, with verify) | `138f42efc4e311c08f6bf51bff4a068cf31f44da6fb543841de6a97a17918c92` |
| `MacPi_SE_CPLD_00105D01_untested.pof` | the Quartus Programmer | `9995436b985068717c8a31699f3e0b23f95d71814c1989edeef2afb43ebe8405` |

> **The pins are not those of the PiStorm Rev B,** although the chip is the same: 54 of the 55 shared signals moved.
> The pin assignments, `MacPi_SE_CPLD_pins.qsf`, are in the [release](https://github.com/Builder68/Aurora68/releases).

## Which firmware fits which board

| Board | Firmware | Aurora68 kernel, with `mac.board=se` |
|---|---|---|
| MacPi SE V1.0 | `00105D01` | 0.23.1, or this repository's test kernel |

The board and the firmware have their own version numbers. A changed firmware file always gets a new ID.

## About these files

- **The name** is `<Board>_CPLD_<ID>_<state>`. The ID is the CPLD's JTAG usercode; MacPi SE's are `00105Dnn`. The state is
  `untested` (simulated only), `beta` (runs on hardware, under test) or `release`.
- **Compiled** on 21 December 2026 with Quartus Prime Lite 20.1: 163 of 240 logic elements, 202.55 MHz in the worst case
  for the 200 MHz it needs, so only 0.063 ns to spare.
- **In the log:** the kernel prints the ID at start. This repository's kernel adds "MacPi SE, version 1"; the standard 0.23.1 says
  that it is not a usercode Emu68 knows, which is expected.
- **Only the compiled files are here,** not the source. How the firmware compares with Card P's:
  [firmware-comparison.md](../docs/firmware-comparison.md).

It is derived from Aurora68's Card P (`../../pds-card/rtl/`), which comes from the PiStorm's CPLD code. **All of MacPi SE's
changes to it were written by Claude, Anthropic's AI assistant,** and no independent expert has reviewed them. The copyright notices and
the MIT licence are in [LICENSES/MIT.txt](../LICENSES/MIT.txt).
