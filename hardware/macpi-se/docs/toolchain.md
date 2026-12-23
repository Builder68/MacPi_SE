<!-- SPDX-License-Identifier: MIT -->
# The Tools

*How the card's CPLD firmware goes from source code to a programming file, and which tests you can run yourself. 23 December 2026.*

> **Nothing here has run on a real Mac yet.** For what the tests cover and how far they can be trusted, see
> [The Simulation](workbench.md).

## 1. The path

| Step | Tool | What must be true before the next step |
|---|---|---|
| 1. Board | KiCad 10 | Every CPLD pin in the firmware's pin file matches the board |
| 2. Quick test | Icarus Verilog | A simple simulated SE accepts the firmware. Takes seconds |
| 3. Full test | Icarus Verilog, with models of the SE's own chips | Every run gives the result expected of it, including the runs that must fail |
| 4. Compile | Quartus Prime Lite 20.1 | Every timing figure is positive at 200 MHz, and the compiled pins match the pin file |
| 5. Name | – | The file gets an ID and a state: [see the firmware page](../firmware/README.md) |

## 2. The tools

| Tool | What it does here | Cost |
|---|---|---|
| [Icarus Verilog](https://steveicarus.github.io/iverilog/) 14.0 (development version) | `iverilog` turns the firmware and the simulated Mac into one program; `vvp` runs it | Free |
| [Yosys](https://github.com/YosysHQ/yosys) 0.71 | Translates the working 68000 so that Icarus accepts it, and gives a rough size | Free |
| Python 3 | Makes the firmware copies with planted faults | Free |
| Quartus Prime Lite 20.1 (Intel) | Compiles for the EPM240T100C5, checks the speed, and writes the `.svf` and `.pof` files | Free |
| [KiCad](https://www.kicad.org/) 10 | Schematic, board, Gerbers, and the design checks | Free |

Icarus Verilog and Yosys come together in the [OSS CAD Suite](https://github.com/YosysHQ/oss-cad-suite-build).

## 3. What you can run yourself

MacPi SE's firmware source and its extended tests are not published. Card P's are: it is the design MacPi SE's firmware came
from, and its tests work the same way. With Icarus Verilog and Python 3 installed, from the top of this repository:

```bash
cd hardware/pds-card/rtl && ./run_tests.sh
```

It takes a few seconds. It should print `1609 checks, 0 failures` and `PASS`, then report four planted faults as caught.

The larger test puts Card P against models of the SE's own chips, `BBU.v` and `iwm.v` by Kai Robinson. They are not included
here; ask their author, through the [BBU](https://tinkerdifferent.com/threads/recreating-the-bbu-in-fpga.5844/) and
[IWM](https://tinkerdifferent.com/threads/recreating-the-iwm-in-cpld.5846/) threads:

```bash
cd hardware/pds-card/rtl && BBU=/path/to/BBU.v IWM=/path/to/iwm.v ./run_bbu_tests.sh
```

To check that a downloaded firmware file is complete, compare this with the [firmware page](../firmware/README.md):

```bash
shasum -a 256 hardware/macpi-se/firmware/*_untested.*
```

## 4. How one run works

1. **Compile.** `iverilog` reads the simulated Mac, the firmware and the test program, plus the settings of this run.
2. **Run.** `vvp` runs the result. The simulated Pi asks for thousands of accesses, and each one is checked: when signals change,
   how long data stays, and who drives the bus.
3. **Read.** A run ends with a line such as `8468 checks, 0 failures`, and lists the first failures in words.

The settings changed most often:

| Setting | Meaning |
|---|---|
| `LAG` | How late the Mac's clock reaches the card. About 17 ns on a real SE |
| `DTD` | How late the Mac's reply, /DTACK, reaches the card. About 10 to 13 ns on a real SE |
| `HOLD_TICKS` | How long address and data stay after an access, in steps of 5 ns. MacPi SE: 10 (50 ns); Card P 0.23.1: 6 (30 ns), and 10 with this repository's patch |
| `IWM_TDV`, `DEVD` | How slow the floppy data is, and how late the floppy select arrives |
| `PICTURE` | The screen is being drawn, so that memory accesses meet the video |
| `MASTER` | A reference 68000 takes the card's place, to test the test |

Card P's published test has `LAG`, `HOLD_TICKS`, `IWM_TDV` and `MASTER`; the others belong to the extended version.

## 5. Compiling

Quartus places the logic differently for each starting number ("seed"), and only some placements reach 200 MHz. Six were
compiled for MacPi SE on 21 December 2026, and seed 1 was chosen:

| Figure | MacPi SE 00105D01 |
|---|---|
| Chip | EPM240T100C5 |
| Speed, worst case | 202.55 MHz; 200 MHz needed |
| Time to spare | 0.063 ns |
| Logic elements | 163 of 240 (68%) |

This is Quartus's calculation for the slowest allowed chip, not a measurement.

## 6. The Pi's kernel

The kernel builds in Docker with GCC 13, as [Aurora68's build notes](../../../CLAUDE.md#building-each-artifact) describe. QEMU
starts it without a Macintosh. QEMU has no CPLD, so this checks that the kernel starts, not that it can talk to the card.

## 7. Preparation

Claude, Anthropic's AI assistant, wrote all of MacPi SE's changes to Card P's firmware, and helped to run the tools and write this page. No independent expert has reviewed it.
