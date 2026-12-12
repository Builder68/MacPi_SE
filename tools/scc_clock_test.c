/*
 * scc_clock_test.c - the SE's SCC clock (emu68/src/psmac/psmac_scc_clock.h, docs/08 item 189) on the host:
 * the Serial Driver's rates at 3.672 MHz, character times, and the clock sources the solo board lacks.
 * Run by tools/scc_clock_test.sh (make -C mac check).
 */
#include <stdio.h>
#include <string.h>
#include "psmac_scc_clock.h"

static int fails, checks;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL: %s\n", what);
    }
}

/* the Serial Driver's way: asynchronous, x16, the generator from RTxC, 8 data bits, 1 stop bit, no parity */
static void async(uint8_t wr[16], uint16_t tc)
{
    memset(wr, 0, 16);
    wr[4] = 0x44;                               /* x16, 1 stop bit */
    wr[5] = 0x68;                               /* Tx 8 bits, Tx enable */
    wr[11] = 0x50;                              /* Rx and Tx clocks from the generator */
    wr[12] = (uint8_t)tc;
    wr[13] = (uint8_t)(tc >> 8);
    wr[14] = 0x01;                              /* generator on, from RTxC */
}

int main(void)
{
    /* Inside Macintosh II's baud constants, at the SE's 3.672 MHz */
    static const struct { uint16_t tc; uint32_t x100; } rates[] = {
        { 380, 30039 },                         /* baud300: 300.39 */
        { 94, 119531 },                         /* baud1200: 1195.31 */
        { 46, 239063 },                         /* baud2400 */
        { 10, 956250 },                         /* baud9600: 9562.5, not 9600 */
        { 4, 1912500 },                         /* baud19200 */
        { 0, 5737500 },                         /* baud57600: 57375 */
    };
    char what[160];
    uint8_t wr[16];

    for (unsigned i = 0; i < sizeof rates / sizeof rates[0]; i++) {
        async(wr, rates[i].tc);
        uint32_t r = psmac_scc_rate_x100(wr, 0, 0);
        snprintf(what, sizeof what, "time constant %u: %u.%02u bit/s, wanted %u.%02u", rates[i].tc, r / 100, r % 100,
                 rates[i].x100 / 100, rates[i].x100 % 100);
        check(r == rates[i].x100, what);
    }

    /* 9562.5 bit/s, 10 bits a character: 1.0458 ms */
    async(wr, 10);
    unsigned long long ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "a character at baud9600: %llu ns, wanted 1045752", ns);
    check(ns == 1045752, what);
    wr[4] = 0x4d;                               /* 2 stop bits and parity: 12 bits */
    ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "with parity and 2 stop bits: %llu ns, wanted 1254902", ns);
    check(ns == 1254902, what);
    wr[4] = 0x49;                               /* 1.5 stop bits and parity: 11.5 bits */
    ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "with parity and 1.5 stop bits: %llu ns, wanted 1202614", ns);
    check(ns == 1202614, what);
    wr[5] = 0x28;                               /* 7 data bits, 1 stop bit, no parity: 9 bits */
    wr[4] = 0x44;
    ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "7 data bits: %llu ns, wanted 941176", ns);
    check(ns == 941176, what);

    /* synchronous (SDLC): the data bits alone, no clock-mode divisor; RTxC straight: 3.672 Mbit/s */
    memset(wr, 0, sizeof wr);
    wr[4] = 0x20;                               /* x1, SDLC, sync modes */
    wr[5] = 0x68;
    wr[11] = 0x00;                              /* Tx clock from RTxC */
    check(psmac_scc_rate_x100(wr, 0, 0) == 367200000u, "SDLC from RTxC: 3.672 Mbit/s");
    ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "SDLC from RTxC: %llu ns a byte, wanted 2179", ns);
    check(ns == 2179, what);
    /* from the DPLL fed by RTxC in FM mode: 3.672 MHz / 16 = 229.5 kbit/s (the Mac II's 3.6864 gives 230.4) */
    wr[11] = 0x18;
    check(psmac_scc_rate_x100(wr, 0, 1) == 22950000u, "DPLL from RTxC, FM: 229,500 bit/s");
    ns = psmac_scc_char_ns(wr, 0, 1);
    snprintf(what, sizeof what, "DPLL from RTxC, FM: %llu ns a byte, wanted 34858", ns);
    check(ns == 34858, what);
    check(psmac_scc_rate_x100(wr, 0, 0) == 11475000u, "DPLL from RTxC, NRZI: / 32");
    /* the DPLL fed by the generator: it must run */
    wr[12] = 0;
    wr[14] = 0x00;
    check(psmac_scc_char_ns(wr, 1, 1) == 0, "DPLL from a stopped generator: no clock");
    wr[14] = 0x01;
    check(psmac_scc_rate_x100(wr, 1, 1) == 5737500u, "DPLL from the generator (tc 0), FM: 57,375 bit/s");

    /* no clock: TRxC (nothing plugged into the port), or the generator stopped */
    async(wr, 10);
    wr[11] = 0x08;                              /* Tx clock from TRxC */
    check(psmac_scc_char_ns(wr, 0, 0) == 0 && psmac_scc_rate_x100(wr, 0, 0) == 0, "TRxC: no clock");
    async(wr, 10);
    wr[14] = 0x00;
    check(psmac_scc_char_ns(wr, 0, 0) == 0, "the generator stopped: no clock");

    /* the slowest: time constant 65535, x64, 8 bits, parity, 2 stop: no overflow */
    async(wr, 0xffff);
    wr[4] = 0xcd;
    ns = psmac_scc_char_ns(wr, 0, 0);
    snprintf(what, sizeof what, "the slowest character: %llu ns, wanted 27414169935", ns);
    check(ns == 27414169935ull, what);

    printf("scc_clock_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
