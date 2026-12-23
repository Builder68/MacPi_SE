<!-- SPDX-License-Identifier: MIT -->
# MacPi SE CPLD firmware on a Macintosh SE

*The untested firmware of the MacPi SE card, 00105D01, compared with Aurora68 Card P 0.23.1*

## What this document compares

MacPi SE is a card for the Macintosh SE’s expansion slot (PDS). It lets a Raspberry Pi Zero 2 W do the work of the SE’s 68000 processor, which stays in place. A small logic chip on the card, the EPM240 CPLD, turns the Pi’s requests into the signals the Macintosh expects. Its firmware decides whether memory, floppy, SCSI, serial ports, keyboard and mouse are accessed safely and at the right moment.

- **MacPi SE, 00105D01:** the firmware of the MacPi SE card [1]. It is built on Card P, made smaller and faster, and holds address and write data for 50 ns after each access.
- **Card P 0.23.1:** the slot firmware of farsonic’s Aurora68 project [2]. It is the design MacPi SE’s firmware comes from, and is here as the reference. This is the version farsonic released, with 30 ns of hold; the copy in this repository has our patch to 50 ns.

**The key difference is size.** Card P is drawn with an EPM240, a chip with 240 logic elements. In our trial compile, its firmware needed 248, so it did not fit. MacPi SE’s firmware needs 163 and meets the 200 MHz it was made for ([details](#about-the-card-p-compile)).

> **Status, 23 December 2026: no MacPi SE card has been assembled, and its firmware has never run on real hardware. Every result below comes from source code, Quartus or simulation.**

## How to read the comparison

Both firmwares are made for the same use: a card in the SE’s slot, working beside its 68000. Each needs its own board, because their CPLD pins differ. Card P is published as a design that has not been compiled with Quartus. This project made a trial compile of it (see [About the Card P compile](#about-the-card-p-compile)), and nobody is known to have run it on a chip, so a “Caution” in its column marks something still to be solved, not a failure seen on a real machine.

### Two floppy settings

In an SE, one large chip, the BBU, makes the select signals for the other chips. After an access ends, the floppy chip’s select ends a little later, and the floppy chip needs its data for 10 ns more [7]. Apple’s data sheet for the BBU allows at most 30 ns from /AS to a chip select, as quoted in the BBU model’s own notes [8]. It gives a maximum, not a typical value, so two settings were used:

- **On time:** the select ends together with the access.
- **30 ns late:** the data sheet’s maximum. It is also the latest that suits every 68000: Motorola only promises 40 ns of hold [4], and the floppy chip needs 10 of them.

A typical chip is probably in between, **at about 20 ns**. This is our estimate, not a measurement: the same data sheet allows 25 ns for the 8 MHz clock, which was seen about 17 ns late on a real SE [13], and the same share of 30 ns is about 20.

The BBU model can’t give this figure itself. It copies the chip’s logic, clock step by clock step, but this select is a plain gate on /AS with no clock in between. How many nanoseconds such a gate takes depends on the silicon, not on the logic.

The other delays follow figures published for real SEs: the processor clock 17 ns and /DTACK 10 ns after the main clock [13], and floppy data 100 ns after its select [7].

### Terms used in the tables

- **S1 to S7:** the half-clock steps of a 68000 bus cycle, about 63.8 ns each at 7.8336 MHz.
- **/AS, /DTACK, /BERR:** /AS starts a bus access; /DTACK ends a normal access; /BERR reports a failed one.
- **/BR, /BG, /BGACK:** bus request, bus grant and bus grant acknowledge: how a card takes the bus from the 68000.
- **E clock:** the 783 kHz clock that paces the VIA. The 68000 keeps making it even while off the bus [4].
- **VIA, SCC, IWM, 5380:** the chips for keyboard, mouse and timers (VIA), serial ports (SCC), floppy drive (IWM) and SCSI (5380).

**Good:** meets what the SE needs. **Varies:** depends on conditions. **Caution:** misses a specification, fails a test, or is not solved yet. **Not tested:** no result yet. Cells without a label are plain facts.

## 1. Bus timing

How closely each firmware follows the bus timing of a real 8 MHz 68000 [4]. Numbers in brackets refer to the sources at the end.

| What is compared | MacPi SE 00105D01 | Card P 0.23.1 |
|---|---|---|
| **Clock that runs the logic** | The Pi’s 200 MHz clock | The Pi’s 200 MHz clock |
| **Address ready before /AS** | **Good:** about 61 ns (a 68000 gives at least 30 ns) | **Good:** about 61 ns |
| **When /DTACK is checked** | **Good:** end of S4, like a 68000 | **Good:** end of S4, like a 68000 |
| **Is /DTACK synchronised to the logic’s clock first?** | **Good:** yes, two registers | **Good:** yes, two registers |
| **When read data is captured** | **Good:** entering S7, like a 68000 | **Good:** entering S7, like a 68000 |
| **Address and write data held after the strobes (a 68000 gives at least 40 ns) [4]** | **Good:** 50 ns in the design, 54 ns seen in simulation | **Caution:** 30 ns in the design, 34 ns seen in simulation |
| **When the Pi may start the next access** | **Good:** after the 50 ns hold | **Good:** after the 30 ns hold |
| **VIA read, time after E rises (Rockwell needs 365 ns, MOS 395 ns) [5][6]** | **Good:** about 412 to 447 ns, enough for both | **Good:** about 412 to 447 ns, enough for both |

## 2. Simulated tests

Each firmware’s own source file was connected to a model of the SE’s BBU chip [8], with models of its memory, VIA, serial, SCSI and floppy chips [9][10]. The model is stricter than real hardware: a check fails as soon as a data-sheet rule is broken. The screen is being drawn during every run, so memory accesses compete with the video.

| Test | MacPi SE 00105D01 | Card P 0.23.1 |
|---|---|---|
| **Published SE delays, floppy select on time** | **Good:** 0 failures in 8,468 checks | **Good:** 0 failures in 8,499 checks |
| **Floppy write data held after its select ends (10 ns needed) [7]** | **Good:** 49 ns | **Good:** 29 ns |
| **Published SE delays, floppy select 30 ns late (the data sheet’s maximum)** | **Good:** 0 failures in 8,497 checks | **Caution:** 6 failures in 13,358 checks. Writes to the floppy chip are lost |
| **Floppy write data held, select 30 ns late (10 ns needed) [7]** | **Good:** 19 ns | **Caution:** none; the data is gone about 1 ns before the select ends |
| **Latest floppy select that passes** | **Good:** 39 ns; fails at 40 | **Caution:** 19 ns; fails at 20 |
| **Processor clock 0, 10, 20, 30 and 40 ns late** | **Good:** 0 failures in all five runs | **Good:** 0 failures in all five runs |
| **Late clock (30 ns), late /DTACK (40 ns), slow floppy data (244 ns) and a fast Pi together** | **Good:** 0 failures in 8,402 checks | **Good:** 0 failures in 8,606 checks |
| **Spare time when read data is captured, published SE delays** | **Good:** RAM 80, ROM 160, VIA 59, SCC 402, SCSI 119, floppy 210 ns | **Good:** RAM 80, ROM 160, VIA 59, SCC 403, SCSI 119, floppy 210 ns |
| **Working re-creations of the 68000, VIA and serial chip [11]** | **Good:** 0 failures in 622 checks, in each of three runs | **Varies:** 0 failures with its hold raised to 50 ns. At 30 ns, two runs of three show serial errors; see below |
| **Taking the bus, resets, /BERR and stock mode (Card P’s own test, adapted)** | **Good:** 0 failures in 4,036 checks | **Good:** 0 failures in 1,609 checks |

**About the serial errors.** The re-created serial chip works on its own clock and looks at the address once more just after a read has ended. With 30 ns of hold, the address is sometimes gone by then. MacPi SE’s logic shows the same errors when its hold is cut to 30 ns. This comes from how the model is built, and is not proof that a real serial chip would fail.

## 3. E clock

The VIA only responds in step with E, and that E comes from the SE’s own 68000.

| What is compared | MacPi SE 00105D01 | Card P 0.23.1 |
|---|---|---|
| **Where the firmware’s E comes from** | The SE’s own 68000 | The SE’s own 68000 |
| **In step with the VIA** | **Good:** follows the same E as the VIA | **Good:** follows the same E as the VIA |
| **Effect on keyboard, mouse and timers** | **Good:** same timing after every start (all 10 E phases tested) | **Good:** same timing after every start (all 10 E phases tested) |

## 4. Working beside the 68000

| What is compared | MacPi SE 00105D01 | Card P 0.23.1 |
|---|---|---|
| **Asks the 68000 for the bus** | **Good:** uses /BR, /BG and /BGACK, and waits for an idle bus | **Good:** uses /BR, /BG and /BGACK, and waits for an idle bus |
| **Bus error (/BERR)** | **Good:** ends the access and tells the Pi | **Good:** ends the access and tells the Pi |
| **When the SE is reset** | **Good:** releases the bus, then asks again | **Good:** releases the bus, then asks again |
| **Handing the SE back to its own 68000** | **Good:** hold the Interrupt button through a reset. Works with no Pi running | **Good:** hold the Interrupt button through a reset, or by a command from the Pi |
| **Fan control and slot power sensing** | None; the MacPi SE card has no fan | Included, for its own board |

## 5. Origin, size and status

| What is compared | MacPi SE 00105D01 | Card P 0.23.1 |
|---|---|---|
| **Origin** | Built on Card P. All changes written by Claude, Anthropic’s AI assistant [1] | farsonic’s Aurora68 project, based on PiStorm [2][3] |
| **Compiled speed, worst case (Quartus 20.1) [12]** | **Good:** 202.55 MHz; 200 MHz wanted | **Caution:** 99.8 MHz on the larger EPM570; 200 MHz wanted (compiled by this project) |
| **Space used in the CPLD** | **Good:** 163 of 240 logic elements (68%) | **Caution:** 248 logic elements, 8 more than an EPM240 has; fits an EPM570 |
| **CPLD pins** | The MacPi SE card’s own | Card P’s own, which follow the PiStorm Rev B |
| **Firmware ID (JTAG usercode)** | 00105D01 | None: 0.23.1 has no compiled file |
| **Compiled file** | MacPi_SE_CPLD_00105D01_untested (.svf and .pof), 21 December 2026 | None in 0.23.1; the source is public [2] |
| **Pi software** | Aurora68 with mac.board=se | Aurora68 with mac.board=se |
| **Use in a real Macintosh SE** | **Not tested:** no card assembled yet | **Not tested:** no real SE result known |

### About the Card P compile

Aurora68’s documents say that Card P has been simulated but not compiled with Quartus. The Quartus figures here come from a first compile by this project, on 18 December 2026, with the hold time set to 50 ns and the pins of this project’s own card. They are worst-case figures, not a result published by Aurora68. The simulation results in the Card P column are for 0.23.1 as released, with 30 ns of hold, unless a row says otherwise.

### Whose work these firmwares build on

- **PiStorm,** by [Claude Schwarz](https://github.com/captain-amygdala/pistorm), Niklas Ekström and the PiStorm developers [3]: the Rev B board, the Pi-to-CPLD protocol and the original CPLD code.
- **Aurora68,** by farsonic and contributors [2]: the Macintosh software and Card P, which introduced taking the bus from the slot, following the SE’s E clock, and 68000-like /DTACK and read timing.
- **Emu68,** by Michal Schulz and contributors [15]: the 68040 emulator Aurora68 is built on.
- **Kai Robinson** [8][9]: the Verilog models of the SE’s BBU and of Apple’s IWM floppy controller.

## From Card P to MacPi SE, step by step

MacPi SE’s firmware started as Card P’s, with our 50 ns hold. Each step below was compiled with Quartus Prime Lite 20.1 on 18 December 2026, for the EPM240 and with MacPi SE’s pins. The Pi’s clock needs 200 MHz.

| Step | What changed | Logic elements (of 240) | Speed, worst case |
|---|---|---|---|
| 1. Start | Card P’s design, with the 50 ns hold | 248: **does not fit** | 99.8 MHz, on the larger EPM570 |
| 2. Cleaning | Left out: fan control, the tachometer, the slot power input, the kernel’s own switch to stock mode, and the extra time that keeps the activity light visible | 180 | 97.4 MHz |
| 3. New structure | The one large state machine split into three small ones; safer detection of the Mac’s clock edges | 177 | 143.9 MHz |
| 4. Quartus set for speed | Nothing in the design | 164 | 188.6 MHz |
| 5. Last slow paths | The strobes, read/write and the end of a cycle taken out of the state machine | **163** | **202.55 MHz** |

Cleaning made it fit. The new structure made it fast. The cycles on the Mac’s bus were meant to stay the same, and the simulations agree.

## The differences that matter most

- **The hold time.** MacPi SE holds address and data for 50 ns, Card P for 30 ns. If the BBU ends the floppy select on time, both are enough. MacPi SE still passes when the select ends up to 39 ns late, Card P up to 19 ns. The BBU’s data sheet allows up to 30 ns.
- **Speed.** One large state machine was split into three small ones, and signals are prepared earlier. MacPi SE’s firmware meets the Pi’s 200 MHz clock in Quartus’s worst case, with little to spare: 0.063 ns.
- **Size.** Fan control, the tachometer and other extras were left out, so the firmware fits the EPM240 with room left ([step by step](#from-card-p-to-macpi-se-step-by-step)).
- **The rest is the same.** Taking the bus, following E, checking /DTACK, capturing data and handling /BERR all come from Card P and behave alike in simulation.

## What real hardware tells us

Neither firmware has run in a real SE, but several of their design choices rest on what others have found on real machines:

| Question | What is known | What it means here |
|---|---|---|
| **Can a card take the bus from the SE’s 68000?** | Yes. WarpSE, an accelerator in the SE’s slot, does it on real SEs [13]. A PiStorm Rev B wired to an SE’s slot, with other firmware, started System 7.1 this way [2]. | Both firmwares ask in the same way, and also wait for the grant. |
| **Must address and data be held after the strobes?** | Yes. Memory tests on an Amiga expansion card failed without extra hold and passed with it [14]. | MacPi SE holds 50 ns, Card P 30 ns. |
| **Can a fast Pi disturb an access still in progress?** | Yes. On an Amiga PiStorm, reporting ready early let the Pi change the address too soon [14]. | Both report ready only after the hold time. |
| **Can the original 68000 stay on the board?** | Yes. PiStorm-Retained68000 ran on a real Amiga 500 with its 68000 in place [16]. | Both read E and /BG from the 68000 in the Mac. |

## Before a first test

- **Use the matching firmware only:** this card takes files named MacPi_SE_CPLD_00105Dnn. Load no Card P, PiStorm or other file: the pins differ, and two chips could drive the same line.
- **Use only an Aurora68 SD card.** Emu68’s own card for the original PiStorm can program the CPLD by itself at start-up.
- **Fit SN74CB3T3384 parts** for U6 and U7, not SN74CB3Q3384A, which lets 5 V through.
- **Never power the Pi from its own USB** while the card is in the SE.

## Conclusion

Both firmwares are written for a card that works beside the SE’s 68000, and in simulation they behave almost alike. MacPi SE’s firmware adds what a working card needs: it fits the EPM240, meets 200 MHz in Quartus’s worst case, has a compiled file, and keeps more margin for the floppy chip. It owes most of its behaviour to Card P. It stays untested until a card is built and starts a real Macintosh SE.

## Limits of these results

- Simulation only. Nothing here has been measured on a real SE by this project.
- The BBU model is a re-creation that its author describes as not yet proven on hardware [8].
- The delay of the floppy select has not been measured on a real SE. The data sheet allows up to 30 ns [8]. If a real one stays at 19 ns or less, the shorter hold of Card P is enough too.
- Firmware speed is not tested by the simulations, which use a fixed 5 ns output delay. For that, see the Quartus figures.
- Electrical behaviour is not covered: signal levels, ringing, connector contacts and supply noise.
- No Macintosh software has run from start to finish on this model.

## The simulation workbench

Icarus Verilog [12] runs the real firmware source against the model of the Macintosh.

![Diagram: a simulated Raspberry Pi drives the firmware under test, which connects through latches to a model of the Macintosh SE made of its BBU chip, the 68000, RAM, ROM, VIA, serial, SCSI and floppy chips. Automatic checkers watch both sides.](bench.png)

*Figure 1. The workbench. Green is the firmware under test, blue is the SE’s BBU chip, and grey parts are timed stand-ins for the other chips.*

### What stands in for each real part

| Real part | Stand-in | How it behaves |
|---|---|---|
| **Raspberry Pi Zero 2 W** | Aurora68’s register sequence [2] | 20 ns for each step; the fast-Pi tests start the next access as soon as the firmware allows. |
| **CPLD** | The real source code [1][2] | Runs on a 200 MHz clock, with 5 ns added to /AS. |
| **BBU, the SE’s main chip** | BBU.v [8] | Makes the 8 MHz clock, /DTACK, /BERR, the chip selects and the RAM signals, and shares the RAM with screen and sound. |
| **The SE’s 68000** | Timed model; a working re-creation in a further set [11] | Makes E and grants the bus. A reference 68000 mode checks the checkers themselves. |
| **RAM and ROM** | Timed models | 150 ns parts. The data disappears as soon as the RAM signals end. |
| **VIA** | Timed model [6]; a working re-creation in a further set [11] | The slowest 1 MHz MOS part, 395 ns read delay. |
| **Serial and SCSI chips** | Timed models; a working serial chip in a further set [11] | 200 ns (serial) and 100 ns (SCSI) read delay, both assumed. |
| **Floppy controller (IWM)** | iwm.v [9] | The full controller; the bytes it writes are decoded and compared. |

### How the workbench itself was checked

- **A reference 68000** runs through the same checks and passes.
- **Planted faults:** seven copies of MacPi SE’s firmware, each with one deliberate mistake, such as taking the bus without permission or making a VIA access twice, were all caught.

## Sources and references

### Firmware

| No. | Source | Used for |
|---|---|---|
| [1] | MacPi SE CPLD firmware, ID 00105D01, compiled 21 December 2026 (Quartus 20.1, seed 1). MIT licence. Derived from [2] and [3]. | The MacPi SE column. |
| [2] | farsonic and contributors. Aurora68, release 0.23.1, 2026: Card P (aurora68_pds.v, MIT) and its documents (MPL-2.0). [github.com/farsonic/Aurora68](https://github.com/farsonic/Aurora68) | The Card P column, the Pi bus sequence, and the report of a PiStorm on an SE’s slot (docs/22, section 11). |
| [3] | C. Schwarz, N. Ekström and contributors. PiStorm, rtl/pistorm.v, 2021. MIT licence. [github.com/captain-amygdala/pistorm](https://github.com/captain-amygdala/pistorm) | The Pi-to-CPLD protocol and the original CPLD code. |

### Manufacturers’ documents

| No. | Source | Used for |
|---|---|---|
| [4] | Motorola. M68000 User’s Manual, M68000UM/AD Rev. 8, 1993. [bitsavers.trailing-edge.com](https://bitsavers.trailing-edge.com/components/motorola/68000/68000/M68000UM_AD_M68000_Microprocessor_Users_Manual_Rev8_1993.pdf) | 8 MHz bus timing, E and bus arbitration. |
| [5] | Rockwell. R6522 VIA, 1987 Controller Products Databook. [bitsavers mirror](https://bitsavers.mirrorservice.org/components/rockwell/_dataBooks/1987_Rockwell_Controller_Products_Databook.pdf) | VIA read delay, 365 ns. |
| [6] | Commodore Semiconductor Group (MOS). 6522 VIA data sheet. [docs.ampnuts.ru](https://docs.ampnuts.ru/eevblog.docs/Tektronix/TLA_Ensoniq/Datasheets/6522-Commodore.pdf) | VIA read delay, 395 ns (used in simulation). |
| [7] | Apple Computer. IWM specification, 343-0041-B. [archive.org, SWIMDesignDocs](https://archive.org/details/SWIMDesignDocs) | The 10 ns write-data hold and the 100 ns read delay. |

### Models and tools

| No. | Source | Used for |
|---|---|---|
| [8] | Kai Robinson. BBU.v, a Verilog re-creation of the SE’s BBU, 2026, based on Furrtek’s schematic of the chip. No licence stated. | The SE side of every simulation. Not redistributed. |
| [9] | Kai Robinson. IWM.v, a Verilog re-creation of Apple’s IWM, 2026. No licence stated. | Floppy controller. Not redistributed. |
| [10] | tb_card_bbu.v and tb_card.v, extended from Aurora68’s testbenches [2], December 2026. MPL-2.0. | All simulation results except the working-chip set. |
| [11] | Jorge Cwik, fx68k (GPL-3.0); Gideon Zweijtzer, via6522 (GPL-3.0); Naftaly Blum, z8530_scc (no licence stated). | The working 68000, VIA and serial chip. Not redistributed. |
| [12] | Icarus Verilog 14.0 (OSS CAD Suite, [github.com/YosysHQ/oss-cad-suite-build](https://github.com/YosysHQ/oss-cad-suite-build)); Intel Quartus Prime Lite 20.1. | Simulation; compiled speed and size. |

### Other projects

| No. | Source | Used for |
|---|---|---|
| [13] | Zane Kaminski. WarpSE thread on TinkerDifferent, with a photo of a logic analyser on an SE’s slot, 7 April 2023. | The clock and /DTACK delays, read from the photo by this project, and taking the bus from the slot. |
| [14] | codewiz. PiStorm pull requests, May to June 2026. MIT licence. [PR 87 to 89](https://github.com/captain-amygdala/pistorm/pull/87) | Amiga results on hold time and a fast Pi. |
| [15] | Michal Schulz and contributors. Emu68, 2026. [github.com/michalsc/Emu68](https://github.com/michalsc/Emu68) | The emulator Aurora68 is built on. |
| [16] | adamcb. PiStorm-Retained68000, October 2026. MIT licence. [github.com/adamcb/PiStorm-Retained68000](https://github.com/adamcb/PiStorm-Retained68000) | Leaving the original 68000 in place. |

### Credit and preparation

- **Ownership:** each firmware and model belongs to its authors under the licence shown. “No licence stated” means permission to reuse should not be assumed.
- **Independence:** this comparison was prepared by the MacPi SE project, so it is not independent.
- **Written by AI:** Claude, Anthropic’s AI assistant, wrote all of MacPi SE’s changes to Card P’s firmware. It was also used to analyse the code, run the simulations and draft this document. No independent expert has reviewed the results.
- **Feedback:** corrections, measurements from a real SE, and reports of a first test are very welcome.
