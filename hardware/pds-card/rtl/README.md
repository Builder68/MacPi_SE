<!-- SPDX-License-Identifier: MPL-2.0 -->
# Card P's CPLD

| File | What |
|---|---|
| `aurora68_pds.v` | the design (MIT, derived from the classic PiStorm's `rtl/pistorm.v`; its notice is kept in the file) |
| `aurora68_pds.qsf` | Quartus pin assignments, written from the same table as the draft board's schematic (that board is not in this fork; it is in farsonic's repository, release 0.23.1) |
| `aurora68_pds.sdc` | the 200 MHz clock; every slot input is synchronised, so the inputs are false paths |
| `tb/tb_card.v` | the testbench: a behavioural Macintosh SE (C16M, C8M, E, the 68000 still in its socket, the gate array's /DTACK, /VPA, /BERR and video hold-off, RAM, a VIA), the card's latches, and the Pi's register sequences from `psmac_gpio.c` |
| `run_tests.sh` | runs the testbench, then four broken copies of the design that it must catch |
| `tb/tb_card_bbu.v` | the card against `BBU.v`, a re-implementation of the SE's gate array that is cycle-exact with a gate-level model of its die (not in this repository): RAM with the video and sound fetches, the overlay, /DTACK, /VPA, /BERR, the SCC's and the 5380's strobes come from the gate array itself; DRAM, VIA, SCC and 5380 timing checkers; a reference 68000 that calibrates them |
| `run_bbu_tests.sh` | `BBU=/path/to/BBU.v IWM=/path/to/iwm.v ./run_bbu_tests.sh`: the C8M-lag and Pi-clock corners, the reference 68000, three broken copies; skipped without `BBU.v`, the IWM's checks left out without `iwm.v` |
| `../PROTOCOL.md` | the register map |

## What it does

The classic PiStorm's cycle machine (docs/18 section 4) with the changes docs/18 C2 asks for and the slot's own
needs (docs/22 sections 2-4 and 10): bus arbitration with /BR held for as long as the card owns the bus and
through every reset, as the MicroMac Performer did it, plus /BGACK after /BG as insurance; 6800 cycles against
the board's E, which is an input here; /AS only on C8M rising edges (S2); read data latched on the falling edge
entering S7, where a 68000 latches, with PI_TXN_IN_PROGRESS dropped only after; /BERR ending a cycle and reported;
stock mode from the kernel or from the programmer's Interrupt switch held through a reset (in C8M's clock domain,
so it works with no Pi); a fan PWM and tachometer; status bits. /PMCYC is no longer used. The file's header has
the detail and the reasons.

## Simulated (25 November 2026)

Icarus Verilog 13.0 (installed from conda-forge into a scratch directory, not part of the repository):

    ./run_tests.sh          # IVERILOG=... VVP=... if they are not on PATH

**1608 checks pass, 0 fail** (most are the continuous /BR watch, one per C8M clock while it is on): power-up
(/RESET and /BR held by the card, nothing driven, fan on); the kernel's start sequence (INIT, the reset pulse)
ending with the card holding /BGACK **and /BR**; word and byte reads and writes to RAM with video hold-off and
garbage on the data bus until 15 ns before the 68000's latch point; a ROM-space read; VIA reads and writes through
/VPA and the board's E; /BERR; **/BR held on every C8M clock across a kernel reset pulse, the SE's own reset and the
cycles between**, with a 68000 that grants at once after reset and with one that runs a cycle of its own first (the
card waits for /BG; the two never drive together); stock mode from the kernel and back; **stock mode from the
Interrupt switch held through the SE's reset**: /BR let go during the reset, the SE's 68000 running its ROM after it,
still so after Interrupt is let go, and the card back with the next reset; **cancelled** when Interrupt is let go
before Reset (/BR asserted again at once, the card owns the bus after the reset); **with the Pi's clock stopped**
and the card holding /RESET as at power-up, Interrupt alone makes it let go of /RESET and /BR and the 68000 runs,
and once the clock returns the status shows the switch's stock mode and the next reset brings the card back; no SE
power; the fan's duty and tachometer; the status bits. Throughout, the testbench checks that /AS falls only 0-45 ns
after a C8M rising edge (S2, never S3 or S4), that the address is stable 15 ns before /AS, that /VMA falls while E
is low at least 200 ns before E rises and rises after E falls, and that the card never drives the strobes while the
68000 does. `run_tests.sh` then breaks the design four times (the read latch closed straight after /DTACK, as the
classic machine effectively does; /AS on a falling edge; /BR released once /BGACK is asserted, the earlier
arbitration; an Interrupt let go before the reset ends not cancelling) and confirms the testbench fails all four.

**/VMA against the VIA.** /VMA falls on a C8M falling edge while E is low with at least two C8M clocks (255 ns)
before E rises, less the synchroniser and switch delays (about 20 ns): about 235 ns. A 1 MHz 6522 wants chip select
and register select stable about 180 ns before its clock rises (R6522 data sheet, tACR/tACW, from memory: check the
part the SE actually carries). The Performer's GAL can assert /VMA as little as one C16M half-period before E rises
(docs/22 section 10.2), which is why this card does not copy its rule.

What the simulation does not show: the real SE's timing (the model's delays are round numbers from Apple's text,
not measurements), metastability (the synchronisers are the usual two and three stages), the CBTD3384's and the
latches' propagation delays (4 ns in the model for the latches, 0 for the switches), and how a real 68000 behaves
coming out of reset with /BR asserted (docs/22 open question 1): the Performer's working is evidence that it stays
off the bus, both behaviours are modelled and handled, and a scope on a real SE has the last word.

## Against the gate array (12 December 2026)

An outside audit wrote `tb/tb_card_bbu.v` and `run_bbu_tests.sh` and ran them; their figures follow. They have not
been rerun in the environment that merged them (it has no Icarus Verilog). `run_bbu_tests.sh` with Icarus Verilog 14
(dev): **every corner passes**, 7451 checks without `iwm.v` and 8488-8489 with it (C8M at the slot 10 and 30 ns
behind the gate array's pin, the Pi's clock at 200 and 100 MHz, 5 ns for the CPLD's output and the switch on /AS),
and the reference 68000 passes the same checkers with /AS 30 ns and 60 ns (its limit) after C8M rises. What it showed:

- **/AS against the gate array's clock.** /AS falls 25-30 ns into the C8M-high state at 10 ns lag and 45-50 ns at
  30 ns (13.9 ns before the next C16M edge; a 68000 at its 60 ns limit leaves 3.8). With the Pi's clock at 100 MHz
  and 30 ns lag the third synchroniser stage put /AS into S3 on about one cycle in ten: `C8M_STAGES = 2` takes it out
  (8.9 ns left). At 200 MHz the default is right.
- **The end of a cycle.** Until 12 December the address and write data stayed driven until the C8M rising edge in S0,
  while PI_TXN_IN_PROGRESS had dropped 5 ns after the strobes: a Pi that began its next transaction at once
  (its latches are transparent while its strobe is high) put the next address and data on the bus 10-15 ns after /AS
  rose, inside the 30 ns a 68000 holds them. Now both are let go together with PI_TXN_IN_PROGRESS, `HOLD_TICKS`
  after the strobes; the Pi's next latch writes cannot reach the bus of a cycle that is ending. The first version of
  that fix (the same afternoon) let go after two ticks, 10 ns: with the IWM in the testbench (the evening of 12
  December, `iwm.v`, a re-implementation of the 343-0041-A) that left its write data driven only 9 ns after /DEV
  rose, against its 10 ns hold, and 14 ns after the strobes against a 68000's 30. `HOLD_TICKS = 6` (30 ns at
  200 MHz; 3 at 100 MHz) drives them 34 ns after the strobes and 29 ns after /DEV, and costs PI_TXN_IN_PROGRESS
  20 ns more at the end of each cycle.
- **50 ns of hold, for the Plus (14 December 2026).** A testbench that puts the card on a Mac Plus built from the
  Plus's own PALs (their fuse maps turned into Verilog) found 30 ns has no margin there. On the Plus, the IWM's /DEV
  and the SCC's /CE are PAL decodes of /AS. With typical PALs (12-18 ns) the IWM's write data stays 11-17 ns after
  /DEV rises (it wants 10). At the 25 ns data-sheet maximum of Apple's "A"-grade PALs it stays only 4 ns, and with
  30 ns PALs the address goes before /SCCEN and /IWM rise. A real Plus works because its 68000 holds data 60-75 ns,
  about twice its data sheet's 30. `HOLD_TICKS = 10` (50 ns at 200 MHz) passes at every PAL speed the Plus's own
  logic runs with, even 30 ns. It ends before the C8M rising edge that S0 waits for, so RAM, ROM, SCC, IWM and SCSI
  cycles keep their length. A VIA cycle ends on E rather than on C8M, so there the hold runs past the next rising
  edge and the cycle gets one C8M clock (128 ns) longer; at 30 ns no cycle did. At 100 MHz use 4 ticks (40 ns),
  enough for Apple's 25 ns PALs (14 ns of IWM hold), at the same cost. A fifth tick costs a C8M clock on about 60%
  of cycles, and only helps with 30 ns PALs, which Apple did not use. The full Plus set (43 runs) and the SE set
  pass as expected with these settings. `tb_card_bbu.v` now also counts the address's release in its address-hold
  figure (it saw only changes while the address was still driven).
- **The IWM.** The gate array's /IWM is a decode of $Dxxxxx and /AS with nothing registered, so /DEV follows /AS
  directly; the IWM latches A0-A3 when /DEV falls and takes write data when it rises. Through the card: one /DEV per
  access, never a glitch; A0-A3 set up 61 ns or more; the mode register read back from the status register; the
  four phase lines and both drive enables; a GCR stream read through the data register in order (a 2 us pause after each nibble, as
  `mac.iwmgap` once was; 1.2, 0.9 and 0.6 us read as cleanly, though a card access is too slow here to test the guard
  closely) and eight GCR bytes written through the handshake register and decoded back from
  WRDATA without an underrun, at the usual Pi and at the fast one, with the IWM on C16M (mode $17, as the SE ROM
  writes it; docs/08 item 191) and on C8M (mode $1F, the Plus-class boards). One exception, which is not the card's: when the access that sets Q7 and carries
  the first byte waits for the video (the BBU holds /DTACK back, /DEV low up to 965 ns), the IWM model's first load
  (one bit cell after Q7) can come before the byte, which it takes when /DEV rises. A sweep over 160 positions
  (`-DIWM_SWEEP`) gave 2 such misses for the card and 2 for the reference 68000; the testbench reports a miss of the
  first byte and fails any later underrun.
- **Write strobes in S3** (a 68000 asserts them in S4): harmless here, because the data has been driven since S2 and
  the gate array times CAS, /IOW and the SCC's strobes from its own states. Moving them to S4 changed no margin.
- Read data was valid 72-93 ns (RAM), 160 (ROM), 52-72 (VIA, a 1 MHz part's 395 ns), 395-415 (SCC) and 112-132 (5380)
  before the read latch closed; no /RAS shorter than tRAS, no address change inside tRAH or tCAH; VIA select setup
  250 ns or more; a stalled pseudo-DMA read ends in the gate array's /BERR with status bit 9 set and no /DACK or /IOW;
  a word read in $9xxxxx resets the SCC (/SCCRD and /IOW together), byte reads never do.

## Size

No Quartus here, so no fit. yosys 0.71 (also from conda-forge, removed afterwards) mapped the design to generic
4-input LUTs: **145 LUTs and 117 flip-flops** on 25 November 2026, down from 154 and 122 (`synth -flatten -lut 4`,
with PI_D's input side given its own port for the estimate, since yosys otherwise reads the bidirectional bus back
through its own driver). A MAX II logic element is one 4-input LUT and one flip-flop, so the design needs between
145 LEs (every flip-flop packed with a LUT) and about 220 (few packed). The EPM240 has 240: it probably fits. The board is wired like the PiStorm Rev B's
for an EPM570 (its pins 37, 39, 88 and 90 are power), which an EPM240 also fits, so if the fitter says no the
EPM570T100C5N goes in the same footprint. To cut LEs if needed: the fan PWM (24 LEs or so) and the tachometer
(8) are the first candidates.

I/O: 59 pins (the PiStorm's 59 less CLK_SEL, C1, C3 and its /HALT pin 68, plus SLOT_PWR, FAN_PWM, FAN_TACH,
LED_ACT), of 80 on the EPM240 and 76 on the EPM570. Pins 68 (/PMCYC until 25 November) and 82 (the stock switch)
are free. The design has a second, small clock domain on C8M (pin 62, a global clock pin) for the Interrupt-switch
stock mode; Quartus will want C8M declared as a clock (`aurora68_pds.sdc`).

## Building it in Quartus (not done)

Quartus Prime Lite with MAX II support: open `aurora68_pds.qsf` (device EPM240T100C5; change to EPM570T100C5 if
it does not fit), compile, then `quartus_cpf -c -q 100.0kHz -g 3.3 -n p output_files/aurora68_pds.pof
aurora68_pds.svf` for an SVF that Emu68's `ps_cpld_load` or `pistormflash` can program over the Pi's GPIO 24-27,
as on a PiStorm. Check the timing report for the 200 MHz domain: the classic design meets it on a C5 part.
