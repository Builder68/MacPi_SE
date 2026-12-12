/*
 * psmac_scc_clock.h — the SE's Z8530 clock: how fast a channel sends what the Mac programmed.
 * Copyright (c) 2026 Aurora68 project. MPL-2.0.
 *
 * The SE's glue chip (the BBU) makes the SCC's clock from the 15.6672 MHz crystal, 15 cycles in 64:
 * 3.672 MHz, not the 3.6864 MHz of the Mac II family (docs/08 item 188). It drives the chip's PCLK
 * and both channels' RTxC pins; the TRxC pins come from the ports (GPi), where a MIDI interface or a
 * modem may put a clock, and the solo board has nothing plugged in.
 *
 * A character goes out at the transmit clock WR11 bits 4-3 choose:
 *   00 the RTxC pin (3.672 MHz)
 *   01 the TRxC pin (from the port: none here)
 *   10 the baud-rate generator: its source (WR14 bit 1: PCLK, else RTxC) / (2 x (time constant + 2)),
 *      the time constant in WR13:WR12, running only while WR14 bit 0 is set
 *   11 the DPLL: its source (WR14 command 100 the generator, 101 RTxC) / 16 in FM mode, / 32 in NRZI
 * divided in the asynchronous modes by the clock mode (WR4 bits 7-6: x1, x16, x32, x64). A character is
 * the data bits (WR5 bits 6-5) and, asynchronously, a start bit, the parity bit (WR4 bit 0) and the stop
 * bits (WR4 bits 3-2: 1, 1.5 or 2); in the synchronous modes (stop bits 00) the data bits alone.
 *
 * So the Serial Driver's baud9600 (time constant 10, x16, the generator from RTxC) is 9,562.5 bit/s on
 * an SE, not 9,600; its 57600 (time constant 0) is 57,375.
 */
#ifndef PSMAC_SCC_CLOCK_H
#define PSMAC_SCC_CLOCK_H

#include <stdint.h>

#define PSMAC_SCC_CLOCK_HZ 3672000u             /* 15.6672 MHz x 15 / 64: PCLK and RTxC on the SE */

/* The divisor from the 3.672 MHz clock to one bit, and the half bits in one character; 0 when the
   transmit clock comes from nowhere (the TRxC pin, or a generator that is stopped). dpll_brg: the last
   DPLL source command chose the generator; dpll_fm: the last mode command chose FM. */
static inline uint32_t psmac_scc_divisor(const uint8_t wr[16], int dpll_brg, int dpll_fm, uint32_t *halfbits)
{
    static const uint8_t data_bits[4] = { 5, 7, 6, 8 };
    static const uint8_t mode_div[4] = { 1, 16, 32, 64 };
    uint32_t stop = (wr[4] >> 2) & 3;
    uint32_t brg = 2u * (((uint32_t)wr[13] << 8 | wr[12]) + 2u);
    uint32_t brg_on = wr[14] & 0x01;            /* the generator runs (PCLK and RTxC are the same 3.672 MHz here) */
    uint32_t div;

    switch ((wr[11] >> 3) & 3) {
    case 0:
        div = 1;
        break;
    case 2:
        if (!brg_on) {
            return 0;
        }
        div = brg;
        break;
    case 3:
        if (dpll_brg && !brg_on) {
            return 0;
        }
        div = (dpll_brg ? brg : 1u) * (dpll_fm ? 16u : 32u);
        break;
    default:
        return 0;                               /* TRxC: a clock from the port, and nothing is plugged in */
    }
    *halfbits = 2u * data_bits[(wr[5] >> 5) & 3];
    if (stop) {
        div *= mode_div[wr[4] >> 6];
        *halfbits += 2u + ((wr[4] & 1) ? 2u : 0u) + 1u + stop;      /* start, parity, stop: 2, 3 or 4 halves */
    }
    return div;
}

/* nanoseconds for one character, 0 with no clock (up to 27 s: a time constant of 65535 at x64) */
static inline uint64_t psmac_scc_char_ns(const uint8_t wr[16], int dpll_brg, int dpll_fm)
{
    uint32_t halfbits = 0;
    uint32_t div = psmac_scc_divisor(wr, dpll_brg, dpll_fm, &halfbits);

    if (!div) {
        return 0;
    }
    return ((uint64_t)halfbits * div * 1000000000u + PSMAC_SCC_CLOCK_HZ) / (2u * PSMAC_SCC_CLOCK_HZ);
}

/* the bit rate in hundredths of a bit a second, 0 with no clock (for the log) */
static inline uint32_t psmac_scc_rate_x100(const uint8_t wr[16], int dpll_brg, int dpll_fm)
{
    uint32_t halfbits = 0;
    uint32_t div = psmac_scc_divisor(wr, dpll_brg, dpll_fm, &halfbits);

    return div ? (uint32_t)(((uint64_t)PSMAC_SCC_CLOCK_HZ * 100u + div / 2u) / div) : 0;
}

#endif
