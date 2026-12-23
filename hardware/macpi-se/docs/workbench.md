<!-- SPDX-License-Identifier: MIT -->
# The simulation

*The simulation workbench behind MacPi SE's firmware, and how it compares with a real Macintosh SE.*

> **No MacPi SE card has been assembled yet.** Only a real machine can prove that the firmware works. This page explains what
> the simulation is, where its numbers come from, and how far it agrees with measurements from a real SE.

In short:

- **The real firmware is tested.** The same source file that Quartus compiles runs against a re-creation of the SE's main
  chip, with models of the memory and chips around it.
- **The simulated SE has been compared with a real one.** It replies after the same numbers of clock steps, including rare
  long waits that nothing in the workbench had been set to reproduce.
- **A pass is permission to try, not proof.** [Section 5](#5-what-only-a-real-se-can-settle) gives figures that anyone with a card, an SE and a logic
  analyser could check, and prove wrong.

Related: [the firmware comparison](firmware-comparison.md), [the tools](toolchain.md).

## Terms

- **Workbench:** the program that plays the Mac and the Pi around the firmware, and checks every access.
- **BBU:** the SE's main chip. It makes the clock, answers the processor and shares the RAM with the screen. **IWM:** the
  floppy controller. **VIA:** the chip for keyboard, mouse and timers. **SCC:** the serial chip.
- **/AS** starts an access; **/DTACK** is the Mac's reply that it can finish. **Hold:** how long address and data stay after
  the access ends.
- **C16M and C8M:** the SE's 15.67 MHz clock, and the processor's clock, half as fast.

## 1. The workbench

![The simulated Pi drives the firmware under test, which connects through latches to a model of the SE made of its BBU, 68000, RAM, ROM, VIA, serial, SCSI and floppy chips. Automatic checkers watch both sides](bench.png)

*Green is the firmware under test, blue is the SE's BBU chip, and grey parts are timed stand-ins for the other chips.*

A simulation is only as good as its numbers. "Assumed" means that no reliable figure was found, so several values are tried.

| Part | What stands in for it | Where its timing comes from |
|---|---|---|
| BBU | BBU.v, by Kai Robinson [5], based on Furrtek's schematic [4] | **Re-created.** Its notes say it matches a gate-level model of the chip on every clock. That covers what the chip does and on which clock, not how many nanoseconds its gates take. Not yet proven on hardware, says its author. Its pins have no delay, so delays are added outside it |
| Floppy controller | iwm.v, by Kai Robinson [5] | **Re-created.** Apple's specification gives the 10 ns data hold and the 100 ns read delay [13] |
| Floppy select | 0 to 45 ns after the BBU's decision | **Documented:** Apple's data sheet allows at most 30 ns, as quoted in the BBU model's notes [5]. The typical delay is not known, so several are tried |
| The SE's 68000 | A model of its bus cycles; in section 4, a working 68000 [7] | **Documented** in Motorola's manual [12] |
| RAM and ROM | Timed models of 150 ns parts | **Assumed:** usual figures for such parts |
| VIA | Data ready 395 ns after E rises; in section 4, a working VIA [8] | **Documented:** the slowest 1 MHz part found [14] |
| Serial and SCSI chips | Data ready after 200 and 100 ns; in section 4, a working serial chip [9] | **Assumed** |
| /DTACK at the slot | 0 to 40 ns after the BBU's clock | **Measured** by others on real SEs: about 13 ns [1] and 8 to 12 ns [2] |
| The Mac's clock at the slot | 0 to 40 ns late | **Measured** on a real SE: about 17 ns, read from a photo of an analyser's screen [2] |
| Raspberry Pi | Aurora68's own order of register steps, 6 to 100 ns each; a stress test is much faster | The order is read from Aurora68's source [10]; the time of each step is assumed |

## 2. The Results

Firmware ID 00105D01.

| Set | Runs | Result |
|---|---|---|
| MacPi SE, the clock 0 to 40 ns late, with and without the screen being drawn | 6 | All pass |
| Floppy data after 200, 250 and 300 ns, with late clocks and /DTACK | 12 | All pass |
| Aurora68's own order of Pi steps, 6 to 100 ns each | 10 | All pass |
| Everything at its worst together | 8 | All pass |
| RAM data that stays 0, 15 and 40 ns | 3 | All pass |
| Delays published for real SEs | 3 | All pass |
| Floppy select 30 and 39 ns late | 2 | Both pass |
| Reference 68000 within its limits | 4 | All pass |
| Settings and firmware that are wrong on purpose | 6 | All fail, as they must |

That is 54 runs and about 416,000 checks: 48 runs had to pass and 6 had to fail, and all did.

The hardest run puts everything at its worst together: floppy data after 244 ns, /DTACK 40 ns late, the clock 30 ns late and a Pi
at 6 ns a step. It passes. The comparison with Aurora68's Card P is on [its own page](firmware-comparison.md).

### How the checkers are checked

- **A correct processor must pass.** A reference 68000 with Motorola's timing runs the same tests. It passes at its normal and at
  its slowest timing, and fails when the floppy data comes later than the slowest 68000 allows, as it should.
- **Wrong settings and broken firmware must fail.** Copies of the firmware with one deliberate fault, or with too short a
  hold, all fail.
- **What was tested is counted.** Accesses start at all eight positions of the BBU's clock cycle, VIA accesses at all ten
  positions of the E clock, and a run in which too few RAM accesses meet the video fails.

### How it grew

Each step was added because the version before could have missed something. All dates are in December 2026.

| When | What was added | What it led to |
|---|---|---|
| Starting point | Aurora68's own test for Card P, with a simple SE [10] | The basis for everything that followed |
| 12 December | BBU.v in place of the simple SE, a reference 68000, a very fast Pi, broken firmware copies, then iwm.v | The hold after an access became 30 ns |
| 14 December | A separate test with the logic chips of a Macintosh Plus, as an independent check of the same bus logic | With the slowest of those chips, 30 ns of hold left the floppy controller 4 ns. The hold became 50 ns, which MacPi SE keeps |
| 19 December | Accesses while the screen is being drawn, after a comparison with the Snow emulator [16] | 74 of 338 RAM accesses now meet a video or sound fetch |
| 20 December | Slower floppy data, longer-lasting RAM data, two VIA writes in a row, a reset with the Mac running | Tests inspired by problems jasstrong found on a real SE [15]. No change to the firmware was needed |
| 20 December | A comparison with captures of a real SE [1], and working re-creations of three chips [6] | Sections 3 and 4 |

The workbench has had mistakes of its own, such as a check that came too early, or one that noticed changed data but not data
that was let go. They were corrected and the tests run again.

## 3. The simulated SE beside a real one

Frimples connected a logic analyser to the slot of a stock SE, with its own 68000, and published the captures [1]. The same
measurements were then taken in the simulation. The analyser sees steps of 10 ns, so one moment can appear as two values.

| Measured from the slot | Real SE | Simulated SE, 68000 model | Verdict |
|---|---|---|---|
| /AS falls, then /DTACK replies | 90 or 100 ns | 98 ns | **Agrees** |
| Longer waits for /DTACK | 350 or 360, 600 or 610, 860 or 870 ns | 353, 608 and 864 ns, and no others | **Agrees** |
| /AS stays low | 310 or 320 ns | 329 ns | **Agrees:** the same clock steps |
| /AS rises, then /DTACK ends | 100 or 110 ns | 88 ns | **Agrees:** the same clock step; the model's BBU has no pin delay |
| Write strobe after /AS | 120 or 130 ns | 128 ns | **Agrees** |
| Address ready before /AS | 50 or 60 ns | 59 ns | **Agrees,** but this value was chosen for the model, not predicted |
| How often the processor waits | About 7 in 100 accesses | 25 to 32 in 100, depending on the program | **Differs.** The program explains part of it; the rest is not explained |

![How long /DTACK can take: every wait listed for the real SE falls on a value that the simulation also gives](dtack-waits.png)

**The long waits are the test that could have failed.** They come from the way the BBU shares its time between the processor and
the screen, and nothing was adjusted to get them.

### Limits of this comparison

- The captures come from one SE with its own 68000; no Pi was fitted.
- They don't include the data lines, the E clock, the VIA or the floppy select. Those parts remain unconfirmed.
- They show that BBU.v replies like a real BBU in ordinary accesses. They don't show that MacPi SE works on a real SE.

## 4. The same Mac with working chips

Simple models check timing well, but their registers only store values. In a real VIA, reading one register can clear a flag
in another, and a real serial chip remembers which register was chosen last. A further set uses working re-creations of the
68000 [7], the VIA [8] and the serial chip [9], written by other people and found in LisaFPGA [6].

First the simulated SE was left alone. Its 68000 ran the start-up code of a real SE ROM [11]: it set up the VIA, the serial chip, the
floppy controller and SCSI, and was testing the RAM when the run ended. Then the firmware took the bus from it:

| What was tested | Result for MacPi SE |
|---|---|
| Taking the bus from a working 68000, also after further resets | Always with permission, and never two drivers at once |
| The E clock of the working 68000 | Even throughout; every VIA access fits it |
| VIA timers, flags and the shift register | Every value right; exactly as many accesses as the Pi asked for |
| Serial chip: registers, and eight bytes sent and received through a wire | Every register and byte right, with a usual and a very fast Pi |
| VIA and serial interrupts | Levels 1 and 2 arrive, and the VIA's goes away when it is cleared |
| Card switched off with the Interrupt button held through a reset | The SE's own 68000 runs its ROM; the next reset brings the card back |

MacPi SE passes all 622 checks in each of three runs, with the clock and /DTACK 0, 13 and 20 ns late. Seven copies of its firmware,
each with one deliberate fault, all fail.

These chips are re-creations too, and show what a part does, not how many nanoseconds it takes. The SCSI chip has no working
version here, and LocalTalk's data format is not tested.

## 5. What only a real SE can settle

- **Electrical behaviour:** noise, ringing, weak signals, temperature, and differences between chips.
- **The 68000 letting go of the bus,** above all after a reset. It works in the simulation, and WarpSE, an accelerator in the
  SE's slot, takes the bus this way on real SEs [2][3].
- **The speed of the real logic chip.** Quartus calculates that the firmware meets 200 MHz. That is also a calculation.
- **Complete software.** No System, program or driver has run through the card.

### Predictions that can be proved wrong

These are the simulation's figures for MacPi SE in the slot, with the Mac's clock 17 ns and /DTACK 13 ns late, as published. A
logic analyser at 100 MHz or faster can check them.

| What to measure, in an access without waiting | Prediction for MacPi SE | The real 68000, for comparison |
|---|---|---|
| /AS falls after C16M rises | 32 to 37 ns | About 43 ns |
| /AS falls, then /DTACK replies | 104 to 109 ns | 90 or 100 ns |
| /AS stays low | 320 to 325 ns | 310 or 320 ns |
| /AS rises, then /DTACK ends | 99 to 104 ns | 100 or 110 ns |
| Write strobe after /AS | 55 to 60 ns | 120 or 130 ns. The difference is expected: like Card P, MacPi SE starts the strobe earlier |
| Address ready before /AS | 61 to 66 ns | 50 or 60 ns |
| Address and data held after /AS rises | About 54 ns | Not captured. Motorola asks for at least 40 ns |

The most useful captures would be /AS, C8M and the floppy controller's select (IWM pin 7) together; /DTACK with one data line
during a floppy read; and /BR, /BG, /BGACK and /RESET at power-on.

## Sources

| No. | Source |
|---|---|
| [1] | Frimples. macintosh-se-bus-timing, stock Macintosh SE captures, October 2026. MIT licence. [github.com/Frimples/macintosh-se-bus-timing](https://github.com/Frimples/macintosh-se-bus-timing) |
| [2] | Zane Kaminski. [WarpSE thread](https://tinkerdifferent.com/threads/warpse-25-mhz-68hc000-based-accelerator-for-mac-se.253/page-15), TinkerDifferent: photo of a logic analyser on an SE, 7 April 2023. The values were read from the photo by this project |
| [3] | Zane Kaminski. WarpSE, CPLD source. No licence stated; read only. [github.com/garrettsworkshop/WarpSE](https://github.com/garrettsworkshop/WarpSE) |
| [4] | Furrtek. 344S0603-B schematics, traced from the BBU chip, in SiliconRE. GPL-2.0. [github.com/furrtek/SiliconRE](https://github.com/furrtek/SiliconRE). The basis of BBU.v, according to its author |
| [5] | Kai Robinson. BBU.v and IWM.v, re-creations of the SE's main chip and floppy controller, 2026. No licence stated. Threads: [BBU](https://tinkerdifferent.com/threads/recreating-the-bbu-in-fpga.5844/), [IWM](https://tinkerdifferent.com/threads/recreating-the-iwm-in-cpld.5846/) |
| [6] | alexthecat123. LisaFPGA. No licence stated for the whole. [github.com/alexthecat123/LisaFPGA](https://github.com/alexthecat123/LisaFPGA) |
| [7] | Jorge Cwik. fx68k, a re-creation of the 68000. GPL-3.0. Copy in [6] |
| [8] | Gideon Zweijtzer. via6522. GPL-3.0. Copy in [6] |
| [9] | Naftaly Blum. z8530_scc. No licence stated. Copy in [6] |
| [10] | farsonic and contributors. Aurora68, release 0.23.1, 2026. [github.com/farsonic/Aurora68](https://github.com/farsonic/Aurora68) |
| [11] | Apple Computer. Macintosh SE ROM, checksum B2E362A8. Copyright Apple; not redistributed |
| [12] | Motorola. M68000 User's Manual, M68000UM/AD Rev. 8, 1993 |
| [13] | Apple Computer. IWM specification, 343-0041-B. [archive.org, SWIMDesignDocs](https://archive.org/details/SWIMDesignDocs) |
| [14] | Commodore Semiconductor Group (MOS). 6522 Versatile Interface Adapter, data sheet |
| [15] | jasstrong. pistorm, branch big-se. [github.com/jasstrong/pistorm](https://github.com/jasstrong/pistorm) |
| [16] | T. W. (twvd). Snow, a Macintosh emulator. MIT licence; no code used. [github.com/twvd/snow](https://github.com/twvd/snow) |

**Credit and preparation.** The workbench stands on the work of the people named above. It was made by the project that develops
MacPi SE, so it is not independent. Claude, Anthropic's AI assistant, helped to build it, run the simulations and write this page. No independent
expert has reviewed it. Corrections are welcome, especially from anyone with measurements from a real SE.
