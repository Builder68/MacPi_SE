<!-- SPDX-License-Identifier: MPL-2.0 -->
# Aurora68 Card P: the CPLD firmware

Card P is farsonic's design for a Raspberry Pi in the Macintosh SE's processor direct slot (`docs/22-pds-card.md`,
sections 5.1 and 9). In this fork, this folder keeps its CPLD firmware and its documents:

| Path | What |
|---|---|
| `rtl/` | the CPLD design, its pin assignments and timing constraints, and the testbenches (`rtl/README.md`) |
| `PROTOCOL.md` | the register map between the Pi and the CPLD, which the kernel follows |
| `se-pds-pinout.csv` | the slot's pinout |

**The board is not here.** Card P's KiCad project was a first draft: not reviewed, not built, and with 40 connections
still open. It was taken out of this fork on 23 December 2026 so that nobody orders it by mistake. The complete draft,
with its long README, is in farsonic's repository:
[hardware/pds-card at release 0.23.1](https://github.com/farsonic/Aurora68/tree/d0e05b5/hardware/pds-card).

This fork's own SE card is [MacPi SE](../macpi-se/README.md). Its CPLD pins are different: neither firmware may be loaded
on the other's board.

## Licences and credits

- **The PiStorm** (github.com/captain-amygdala/pistorm, MIT licence, "Copyright (c) 2021 PiStorm developers"):
  `rtl/aurora68_pds.v` is derived from the PiStorm's `rtl/pistorm.v` (Claude Schwarz 2020, Niklas Ekstrom's Verilog
  rewrite 2020). The MIT notice is kept in that file, which stays MIT, as do `rtl/aurora68_pds.qsf` and `.sdc`.
- **Frimples' MacSE-PiStorm-DirectSocket** was read as the nearest prior work for taking the bus. It states no licence, so
  no code was copied from it.
- **Apple Computer**, *Designing Cards and Drivers for the Macintosh Family*, 3rd edition (1992): the pinout and the bus
  timing. **Chris Adams**'s Mac SE pinout page (via docs/22).
- Everything else here (the documents and the testbenches) is Aurora68's, MPL-2.0.
