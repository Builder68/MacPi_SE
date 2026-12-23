// SPDX-License-Identifier: MPL-2.0
/*
 * tb_card_bbu.v - Card P's CPLD (aurora68_pds.v) against a re-implementation of the SE's own gate array.
 *
 * tb_card.v puts the card against a behavioural SE whose /DTACK and data timing are round numbers from
 * Apple's text. This testbench puts it against BBU.v instead: a re-implementation of the BBU (344S0603 /
 * 343S0107-A) that is cycle-exact with a gate-level model of the die. BBU.v is not part of this repository;
 * run_bbu_tests.sh takes its path (BBU=...) and skips this testbench when it is absent.
 *
 * What is the BBU's own (from BBU.v, nothing re-modelled): C8M, C2M and the 16-state machine; RAM /RAS,
 * /CAS, RAM R/W and /EN245 with the video and sound fetches interleaved; /DTACK, /VPA, /BERR; the ROM overlay;
 * VIA_CS1; the SCC's /SCCEN, /SCCRD and /IOW with its recovery counter; the 5380's /SCSI, /DACK and /IOW
 * with /DRQ holding /DTACK off.
 * What is modelled here around it (each a parameter, each the worst case of its part where one is known):
 *  - C8M at the slot LAG ns behind the BBU's pin (Apple: 10 ns typical; 25-30 ns is the worst case swept);
 *    E from the SE's own 68000 (bus granted away, still running), 20 ns after the BBU's C8M falls.
 *  - The card's 74LVC16373 latches (4 ns), the Pi (psmac_gpio.c's register sequences, GPIO_NS a register
 *    access; FAST_PI makes it react to PI_TXN_IN_PROGRESS within 1 ns and strobe every 5 ns: a stress case).
 *  - DRAM (150 ns parts): tRAS >= 150, tRP >= 100, tRAC 150, tCAC 75, tRAH/tCAH/tDH; data through the 245s
 *    only while /EN245 is low. ROM: 150 ns access from /ROMEN.
 *  - A 6522 VIA on D8-D15: CS1 = VIA_CS1, /CS2 = /VMA, RS = A9-A12; read data valid VIA_TCDR after E rises
 *    (395 ns, a 1 MHz part's worst case), held 10 ns after E falls; select and RS setup >= 180 ns before E
 *    rises and held while E is high; write data setup >= 300 ns before E falls.
 *  - A Z8530 on D8-D15: /CE = /SCCEN, /RD = /SCCRD, /WR = /IOW; a reset when /RD and /WR are low together
 *    (the BBU makes that for a read in $9xxxxx with /LDS low).
 *  - An NCR 5380 on D8-D15: /DACK pseudo-DMA with /DRQ immediate, delayed or stalled (a stall ends in the
 *    BBU's /BERR; the frame counter is preset to 15 so that it comes after one frame, not sixteen).
 *  - An IWM (iwm.v, a re-implementation of the 343-0041-A; compile with -DNO_IWM to leave it out): /DEV = the
 *    BBU's /IWM, A0-A3 = A9-A12, D0-D7 on the low byte (the Mac reaches it at $DFE1FF + n x $200); FCLK is
 *    C16M (IWM_FCLK16 = 1, mode $17 as the SE ROM writes it) or C8M (0, mode $1F as the Plus ROM writes it);
 *    read data assumed valid IWM_TDV after /DEV falls; write data taken on /DEV's rise and held >= 10 ns
 *    (the IWM specification's tDH, as iwm.v cites it). A GCR stream on RDDATA is read through the data
 *    register, GCR bytes are written through the handshake register and decoded back from WRDATA.
 *  - A reference 68000 (MASTER=1): the same cycles at the MC68000-8's timing (address 35 ns after S1 starts,
 *    /AS REF_TAS after S2 starts, write strobes in S4, data in S3, /DTACK sampled at the end of S4, data
 *    latched entering S7). It calibrates the checkers: what it does is by definition what the SE expects.
 *
 * Checked continuously: /AS from the card falls while the BBU's C8M is high (S2), and how far into that
 * C16M state (the margin to the next edge is printed; a real 68000 may use up to 60 ns of 63.8); every /RAS
 * low pulse >= tRAS and every precharge >= tRP; the address stable from /RAS to tRAH after it and from /CAS
 * to tCAH after it; write data stable to tDH after /CAS; no change of the driven address or data within
 * HOLD_NS of /AS or the strobes rising (the 68000 holds both 30 ns); no contention on D; every word read
 * back equal to what was written; the SCC's address stable through its strobes and its write data held;
 * the VIA's setup and hold; the read latch closing after the device's data is valid (the margin is printed
 * per device). Coverage: the BBU state /AS falls in (all eight C8M-high states) and the E phase each VIA
 * cycle starts in (all ten).
 */
`timescale 1ns/10ps

module lvc_half #(parameter real TPD = 4.0) (input [7:0] d, input le, input oe_n, output [7:0] q);
  reg [7:0] l = 8'h00;
  always @(*) if (le) l = d;
  assign #(TPD) q = oe_n ? 8'bz : l;
endmodule

module tb_bbu;
  parameter real LAG = 10.0;              // C8M at the slot behind the BBU's pin, ns
  parameter real PI_HALF = 2.5;           // the Pi's GPCLK0: 2.5 = 200 MHz, 5.0 = 100 MHz
  parameter MASTER = 0;                   // 0: the card; 1: the reference 68000 (checker calibration)
  parameter real REF_TAS = 30.0;          // reference 68000: /AS after C8M rises (MC68000-8: 60 max)
  parameter real VIA_TCDR = 395.0;
  parameter integer C8M_STAGES = 3;      // passed to the card
  parameter integer HOLD_TICKS = 10;     // passed to the card: PI_CLK ticks of address and data hold after the strobes
  parameter real TCO = 0.0;               // the CPLD's clock-to-output and the bus switch on /AS (EPM240-C5: about 5 ns)
  parameter integer DS_S4 = 0;            // informational: set by run_bbu_tests.sh for the S4 write-strobe variant
  parameter integer IWM_FCLK16 = 1;       // the IWM's FCLK: 1 = C16M (mode $17, SE), 0 = C8M (mode $1F, Plus)
  parameter real IWM_TDV = 150.0;         // IWM read data valid after /DEV falls (assumed: the ROM's 150 ns)
  localparam real TRAS = 150.0, TRP = 100.0, TRAC = 150.0, TCAC = 75.0, TRAH = 15.0, TCAH = 25.0, TDH = 25.0;
  localparam real IWM_TDH = 10.0;         // IWM write data hold after /DEV rises (its specification, via iwm.v)
  localparam real HOLD_NS = 30.0;         // address and write data held this long after the strobes rise (MC68000-8: 30)

  // ---------------- clocks ----------------
  reg c16m = 0; always #31.915 c16m = ~c16m;
  reg pclk = 0; always #(PI_HALF) pclk = ~pclk;
  wire c8m_b;                             // the BBU's C8M pin
  wire c8m_s;                             // the slot's C8M, LAG behind
  assign #(LAG) c8m_s = c8m_b;
  reg [3:0] ecnt = 0; reg e68 = 0;       // E from the SE's 68000 (6 C8M clocks low, 4 high)
  always @(negedge c8m_b) begin
    ecnt <= (ecnt == 9) ? 4'd0 : ecnt + 4'd1;
    if (ecnt == 9) e68 <= #20 1'b0; else if (ecnt == 5) e68 <= #20 1'b1;
  end

  // ---------------- the bus ----------------
  tri1 as_n, uds_n, lds_n, rw, vma_n, br_n, bgack_n, reset_n, berr_n;
  tri1 [23:1] a;                          // pulled up in the model (an undriven bus reads as $FFFFFE, not RAM)
  tri  [15:0] d;
  tri  [2:0] fc;
  wire dtack_n, vpa_n;
  reg  por = 1; assign reset_n = por ? 1'b0 : 1'bz;
  wire bg_n; assign #100 bg_n = MASTER ? 1'b1 : br_n;   // the SE's 68000 grants (MASTER=1: it is the reference and keeps the bus)

  // ---------------- the BBU ----------------
  wire c2m, c37m, ipl0_n, romen_n, iwm_n, scsi_n, dack_n, sccen_n, sccrd_n, iow_n, via_cs1, exp_n;
  wire ras_n, cas0l_n, cas0h_n, cas1l_n, cas1h_n, ramrw, en245_n, pmcyc_n, hs_n, vs_n, vid_n, snd_n, pwm;
  wire [9:0] ra; wire ra_oe, drv_oe;
  reg  drq = 1'b1;
  wire berr_b;
  assign berr_n = (berr_b === 1'b0) ? 1'b0 : 1'bz;
  BBU bbu (.C16M(c16m), .A23(a[23]), .A22(a[22]), .A21(a[21]), .A20(a[20]), .A19(a[19]), .A17(a[17]), .A9(a[9]),
    .AS_n(as_n), .RW(rw), .UDS_n(uds_n), .LDS_n(lds_n), .RESET_n(reset_n), .ROW2(1'b0), .MBRAM(1'b0),
    .SCSI_DRQ(drq), .IPL1_n(1'b1), .VIA_IRQ_n(1'b1), .EXT_DTK_n(1'b1), .VID_PG2_n(1'b1), .SNDRES(1'b1),
    .RDQ(16'h0000), .C8M(c8m_b), .C2M(c2m), .C3_7M(c37m), .DTACK_n(dtack_n), .VPA_n(vpa_n), .BERR_n(berr_b),
    .IPL0_n(ipl0_n), .ROMEN_n(romen_n), .IWM_n(iwm_n), .SCSI_n(scsi_n), .DACK_n(dack_n), .SCCEN_n(sccen_n),
    .SCCRD_n(sccrd_n), .IOW_n(iow_n), .VIA_CS1(via_cs1), .EXP_EN_n(exp_n), .RAS_n(ras_n), .CAS0L_n(cas0l_n),
    .CAS0H_n(cas0h_n), .CAS1L_n(cas1l_n), .CAS1H_n(cas1h_n), .RAMRW(ramrw), .EN245_n(en245_n),
    .PMCYC_n(pmcyc_n), .RA(ra), .HSYNC_n(hs_n), .VSYNC_n(vs_n), .VIDOUT_n(vid_n), .SND_n(snd_n), .PWM(pwm),
    .RA_OE(ra_oe), .DRV_OE(drv_oe));

  // ---------------- the card ----------------
  tri [15:0] pi_d;
  reg [1:0] pi_a = 0; reg pi_rd = 0, pi_wr = 0; reg [15:0] pi_dv = 0; reg pi_doe = 0;
  assign pi_d = pi_doe ? pi_dv : 16'bz;
  wire txn, iplz, pi_reset, fan_pwm, led_act;
  wire la0, la8, la16, la24, la_oe_n, ldru, ldrl, ldr_oe_n, ldwu, ldwl, ldw_oe_n;
  wire card_e = e68;
  tri1 as_card;
  assign #(TCO) as_n = (MASTER == 0) ? as_card : 1'bz;
  aurora68_pds #(.STOCK_BITS(1), .C8M_STAGES(C8M_STAGES), .HOLD_TICKS(HOLD_TICKS)) dut (
    .PI_TXN_IN_PROGRESS(txn), .PI_IPL_ZERO(iplz), .PI_A(pi_a), .PI_CLK(pclk), .PI_RESET(pi_reset),
    .PI_RD(pi_rd), .PI_WR(pi_wr), .PI_D(pi_d),
    .LTCH_A_0(la0), .LTCH_A_8(la8), .LTCH_A_16(la16), .LTCH_A_24(la24), .LTCH_A_OE_n(la_oe_n),
    .LTCH_D_RD_U(ldru), .LTCH_D_RD_L(ldrl), .LTCH_D_RD_OE_n(ldr_oe_n),
    .LTCH_D_WR_U(ldwu), .LTCH_D_WR_L(ldwl), .LTCH_D_WR_OE_n(ldw_oe_n),
    .M68K_CLK(c8m_s), .M68K_FC(fc), .M68K_AS_n(as_card), .M68K_UDS_n(uds_n), .M68K_LDS_n(lds_n), .M68K_RW(rw),
    .M68K_DTACK_n(dtack_n), .M68K_BERR_n(berr_n), .M68K_VPA_n(vpa_n), .M68K_E(card_e), .M68K_VMA_n(vma_n),
    .M68K_IPL_n(3'b111), .M68K_RESET_n(reset_n), .M68K_BR_n(br_n),
    .M68K_BGACK_n(bgack_n), .M68K_BG_n(bg_n), .SLOT_PWR(1'b1),
    .FAN_PWM(fan_pwm), .FAN_TACH(1'b1), .LED_ACT(led_act));
  wire [15:0] la_q, la2_q, lw_q, lr_q;
  lvc_half ua1l(pi_d[7:0],  la0,  la_oe_n, la_q[7:0]);
  lvc_half ua1h(pi_d[15:8], la8,  la_oe_n, la_q[15:8]);
  lvc_half ua2l(pi_d[7:0],  la16, la_oe_n, la2_q[7:0]);
  lvc_half ua2h(pi_d[15:8], la24, 1'b1,    la2_q[15:8]);
  lvc_half uwl(pi_d[7:0],  ldwl, ldw_oe_n, lw_q[7:0]);
  lvc_half uwh(pi_d[15:8], ldwu, ldw_oe_n, lw_q[15:8]);
  lvc_half url(d[7:0],  ldrl, ldr_oe_n, lr_q[7:0]);
  lvc_half urh(d[15:8], ldru, ldr_oe_n, lr_q[15:8]);
  assign a = {la2_q[7:0], la_q[15:1]};
  assign d = lw_q;
  assign pi_d = lr_q;
  wire card_drv_d = (ldw_oe_n === 1'b0);
  wire card_drv_a = (la_oe_n === 1'b0);

  // ---------------- the reference 68000 (MASTER=1) ----------------
  reg r_oe = 0, r_as = 1, r_uds = 1, r_lds = 1, r_rw = 1, r_doe = 0;
  reg [23:1] r_a = 0; reg [15:0] r_d = 0;
  assign as_n = r_oe ? r_as : 1'bz;
  assign uds_n = r_oe ? r_uds : 1'bz;
  assign lds_n = r_oe ? r_lds : 1'bz;
  assign rw = r_oe ? r_rw : 1'bz;
  assign a = r_oe ? r_a : 23'bz;
  assign d = r_doe ? r_d : 16'bz;

  // ---------------- counters ----------------
  integer errors = 0, checks = 0;
  task fail(input [8*96-1:0] msg); begin errors = errors + 1; if (errors < 40) $display("FAIL %t: %0s", $time, msg); end endtask
  reg chk = 0;                            // continuous checks armed (after the start-up)

  // ---------------- DRAM ----------------
  reg [15:0] mem [0:262143];
  realtime t_ras_f = 0, t_ras_r = -1000, t_cas_f = 0, t_a_chg = 0, t_d_chg = 0, t_dhi_chg = 0;
  reg ras_cpu = 0; reg [19:1] a_at_ras;
  realtime min_ras_low = 1.0e9, min_ras_high = 1.0e9;
  integer runts = 0;
  always @(a) t_a_chg = $realtime;
  always @(d) t_d_chg = $realtime;
  always @(d[15:8]) t_dhi_chg = $realtime;
  always @(negedge ras_n) begin
    t_ras_f = $realtime; ras_cpu = (pmcyc_n === 1'b0); a_at_ras = a[19:1];
    if (chk && $realtime - t_ras_r < min_ras_high) min_ras_high = $realtime - t_ras_r;
    if (chk && $realtime - t_ras_r < TRP) begin checks = checks + 1; fail("RAS precharge shorter than tRP"); end
  end
  always @(posedge ras_n) begin
    t_ras_r = $realtime;
    if (chk) begin
      checks = checks + 1;
      if ($realtime - t_ras_f < min_ras_low) min_ras_low = $realtime - t_ras_f;
      if ($realtime - t_ras_f < TRAS) begin runts = runts + 1; $display("FAIL %t: RAS low only %0.1f ns (tRAS %0.0f)", $time, $realtime - t_ras_f, TRAS); errors = errors + 1; end
    end
  end
  // the row address must hold tRAH after /RAS (a CPU cycle: the F257s pass the 68000's address)
  always @(a) if (chk && ras_cpu && ras_n === 1'b0 && $realtime - t_ras_f < TRAH && $realtime > t_ras_f) begin
    checks = checks + 1; fail("address changed within tRAH of RAS");
  end
  // CAS: a CPU access when the BBU does not own RA
  reg [15:0] rd_word; reg rd_valid = 0; realtime t_rd_valid = 0; reg rd_cyc = 0; reg [18:1] cas_a;
  wire cas_any = !(cas0l_n === 1'b1 && cas0h_n === 1'b1);
  wire cas_cpu_now = (ra_oe === 1'b0);
  always @(posedge cas_any) if (cas_cpu_now && ras_n === 1'b0) begin : cas_fall
    realtime tf;
    t_cas_f = $realtime; tf = $realtime;
    cas_a = a[18:1];
    if (chk) begin
      checks = checks + 1;
      if (ras_cpu && a[19:1] !== a_at_ras) fail("address changed between RAS and CAS of one CPU access");
    end
    if (ramrw === 1'b0) begin                              // early write: data at CAS's fall, held tDH
      #(TDH);
      if (chk) begin checks = checks + 1; if (t_d_chg > tf) fail("write data changed within tDH of CAS"); end
      if (cas0h_n === 1'b0) mem[cas_a][15:8] = d[15:8];
      if (cas0l_n === 1'b0) mem[cas_a][7:0] = d[7:0];
    end else begin
      rd_cyc = 1; rd_valid = 0;
      #(TCAC);
      if ($realtime - t_ras_f < TRAC) #(TRAC - ($realtime - t_ras_f));
      if (cas_any) begin rd_word = mem[cas_a]; rd_valid = 1; t_rd_valid = $realtime; end
    end
  end
  always @(negedge cas_any) begin rd_valid = 0; rd_cyc = 0; end
  always @(a) if (chk && cas_any && cas_cpu_now && ras_n === 1'b0 && $realtime - t_cas_f < TCAH && $realtime > t_cas_f) begin
    checks = checks + 1; fail("address changed within tCAH of CAS");
  end
  wire ram_rd_drive = (en245_n === 1'b0) && (rw === 1'b1) && rd_cyc;
  assign d = ram_rd_drive ? (rd_valid ? rd_word : 16'hBAD1) : 16'bz;

  // ---------------- ROM ($400000): 150 ns from /ROMEN ----------------
  reg rom_valid = 0; realtime t_rom_valid = 0;
  always @(negedge romen_n) begin rom_valid = 0; #150; if (romen_n === 1'b0) begin rom_valid = 1; t_rom_valid = $realtime; end end
  always @(posedge romen_n) rom_valid = 0;
  assign d = (romen_n === 1'b0) ? (rom_valid ? {a[8:1], ~a[8:1]} : 16'hBAD2) : 16'bz;

  // ---------------- the VIA ----------------
  reg [7:0] via_r [0:15]; reg [7:0] vq; reg vdrive = 0, v_sel_rise = 0; realtime t_via_valid = 0, t_sel_chg = 0;
  integer via_cycles = 0; realtime via_min_setup = 1.0e9, via_min_wsetup = 1.0e9;
  wire via_sel = (via_cs1 === 1'b1) && (vma_n === 1'b0);
  always @(via_cs1 or vma_n or a[12:9]) begin
    t_sel_chg = $realtime;
    if (chk && e68 && v_sel_rise && !(vma_n === 1'b1)) begin checks = checks + 1; fail("VIA select or RS changed while E high"); end
  end
  assign d[15:8] = vdrive ? vq : 8'bz;
  always @(posedge e68) begin
    v_sel_rise = via_sel;
    if (via_sel) begin
      via_cycles = via_cycles + 1;
      if ($realtime - t_sel_chg < via_min_setup) via_min_setup = $realtime - t_sel_chg;
      if (chk) begin checks = checks + 1; if ($realtime - t_sel_chg < 180.0) fail("VIA select/RS setup < 180 ns before E rose"); end
      if (rw === 1'b1) begin vdrive = 1; vq = 8'hC3; #(VIA_TCDR); vq = via_r[a[12:9]]; t_via_valid = $realtime; end
    end
  end
  always @(negedge e68) begin
    if (v_sel_rise && via_sel && rw === 1'b0) begin
      if ($realtime - t_dhi_chg < via_min_wsetup) via_min_wsetup = $realtime - t_dhi_chg;
      if (chk) begin checks = checks + 1; if ($realtime - t_dhi_chg < 300.0) fail("VIA write data setup < 300 ns before E fell"); end
      via_r[a[12:9]] = d[15:8];
    end
    v_sel_rise = 0;
    #10 vdrive = 0;
  end

  // ---------------- the SCC ----------------
  reg [7:0] scc_r [0:3]; integer scc_resets = 0, scc_acc = 0;
  realtime t_scc_st = 0, scc_min_asu = 1.0e9, scc_min_dsu = 1.0e9, scc_min_rec = 1.0e9, t_scc_end = -1.0e6;
  realtime t_scc_valid = 0; reg scc_valid = 0;
  wire scc_rd = (sccrd_n === 1'b0);
  wire scc_wr = (iow_n === 1'b0) && (sccen_n === 1'b0);
  wire scc_any = scc_rd || scc_wr;
  always @(posedge scc_any) begin
    t_scc_st = $realtime; scc_acc = scc_acc + 1;
    if ($realtime - t_a_chg < scc_min_asu) scc_min_asu = $realtime - t_a_chg;
    if ($realtime - t_scc_end < scc_min_rec) scc_min_rec = $realtime - t_scc_end;
  end
  always @(posedge scc_rd) begin scc_valid = 0; #200; if (scc_rd && !scc_wr) begin scc_valid = 1; t_scc_valid = $realtime; end end
  always @(posedge scc_wr) if (scc_rd) scc_resets = scc_resets + 1;
  always @(posedge scc_rd) if (scc_wr) scc_resets = scc_resets + 1;
  always @(a[2:1]) if (chk && scc_any) begin checks = checks + 1; fail("SCC A/B or D/C changed during its strobe"); end
  reg scc_wr_was = 0; always @(scc_wr or scc_rd) if (scc_wr || scc_rd) scc_wr_was = scc_wr && !scc_rd;
  always @(negedge scc_any) begin
    t_scc_end = $realtime;
    if (scc_wr_was) begin
      if ($realtime - t_dhi_chg < scc_min_dsu) scc_min_dsu = $realtime - t_dhi_chg;
      scc_r[a[2:1]] = d[15:8];
    end
    scc_valid = 0;
  end
  assign d[15:8] = (scc_rd && !scc_wr) ? (scc_valid ? scc_r[a[2:1]] : 8'h3C) : 8'bz;

  // ---------------- the 5380 (pseudo-DMA on D8-D15) ----------------
  reg [7:0] dma_out = 8'h00, dma_in_last = 8'h00; integer dma_rd = 0, dma_wr = 0, dack_no_drq = 0, iow_dma = 0;
  reg [1:0] drq_mode = 0;                 // 0 immediate, 1 delayed 2 us, 2 stalled
  reg dma_valid = 0; realtime t_dma_valid = 0;
  always @(negedge dack_n) begin
    if (!drq) dack_no_drq = dack_no_drq + 1;
    if (rw === 1'b1) begin dma_valid = 0; #100; if (dack_n === 1'b0) begin dma_valid = 1; t_dma_valid = $realtime; end end
  end
  always @(posedge dack_n) begin
    if (rw === 1'b1) begin dma_rd = dma_rd + 1; dma_out = dma_out + 8'h11; end
    dma_valid = 0;
    if (drq_mode == 1) begin drq = 0; #2000 drq = 1; end
  end
  always @(posedge iow_n) if (dack_n === 1'b0) begin dma_wr = dma_wr + 1; dma_in_last = d[15:8]; end
  always @(negedge iow_n) if (dack_n === 1'b0) iow_dma = iow_dma + 1;
  assign d[15:8] = (dack_n === 1'b0 && rw === 1'b1) ? (dma_valid ? dma_out : 8'h99) : 8'bz;

  // ---------------- the IWM (D0-D7) ----------------
  integer iwm_acc = 0, iwm_first_miss = 0;                    // IWM accesses the test made (counted by the access tasks)
`ifdef NO_IWM
  wire iwm_rd_drive = 1'b0; reg iwm_valid = 0; realtime t_iwm_valid = 0;
`else
  tri  [7:0] iwm_d;
  reg  rddata = 1'b1;
  wire [3:0] iwm_ph; wire iwm_en1_n, iwm_en2_n, iwm_wrreq_n, iwm_wrdata;
  wire iwm_fclk = IWM_FCLK16 ? c16m : c8m_b;
  iwm u_iwm (.FCLK(iwm_fclk), .RESET_n(reset_n), .DEV_n(iwm_n), .A(a[12:9]), .D(iwm_d), .RDDATA(rddata),
    .SENSE(1'b1), .PHASE(iwm_ph), .ENBL1_n(iwm_en1_n), .ENBL2_n(iwm_en2_n), .WRREQ_n(iwm_wrreq_n), .WRDATA(iwm_wrdata));
  assign iwm_d = (rw === 1'b0) ? d[7:0] : 8'bz;            // a write: the bus into the chip
  reg iwm_valid = 0; realtime t_iwm_valid = 0;
  always @(negedge iwm_n) begin iwm_valid = 0; #(IWM_TDV); if (iwm_n === 1'b0) begin iwm_valid = 1; t_iwm_valid = $realtime; end end
  always @(posedge iwm_n) iwm_valid = 0;
  wire iwm_rd_drive = (iwm_n === 1'b0) && (rw === 1'b1) && (a[9] === 1'b0);   // the chip drives D when A0 is 0
  assign d[7:0] = iwm_rd_drive ? (iwm_valid ? iwm_d : 8'hB5) : 8'bz;
  // the bus as the IWM sees it: one /DEV per access; A0-A3 before /DEV falls (latched then); write data before
  // /DEV rises and held after it (taken on that edge)
  integer iwm_devs = 0, iwm_wcaps = 0;
  realtime t_dev_r = -1.0e6, t_dlo_chg = 0, iwm_asu_min = 1.0e9, iwm_dsu_min = 1.0e9, iwm_hold_drv = 1.0e9, iwm_hold_val = 1.0e9;
  reg iwm_wcyc = 0, iwm_watch_drv = 0, iwm_watch_val = 0; reg [7:0] iwm_wbyte = 0;
  always @(negedge iwm_n) begin
    iwm_devs = iwm_devs + 1; iwm_watch_drv = 0; iwm_watch_val = 0;
    if ($realtime - t_a_chg < iwm_asu_min) iwm_asu_min = $realtime - t_a_chg;
    iwm_wcyc = (rw === 1'b0);
  end
  always @(posedge iwm_n) begin
    t_dev_r = $realtime;
    if (iwm_wcyc && a[9] === 1'b1) begin
      iwm_wcaps = iwm_wcaps + 1; iwm_wbyte = d[7:0];
      if ($realtime - t_dlo_chg < iwm_dsu_min) iwm_dsu_min = $realtime - t_dlo_chg;
      iwm_watch_drv = 1; iwm_watch_val = 1;
    end
  end
  always @(d[7:0]) begin
    if (iwm_watch_drv) begin                                // the first change of any kind, a release included
      iwm_watch_drv = 0;
      if ($realtime - t_dev_r < iwm_hold_drv) iwm_hold_drv = $realtime - t_dev_r;
      if (chk) begin checks = checks + 1; if ($realtime - t_dev_r < IWM_TDH) fail("IWM write data not held 10 ns after /DEV rose"); end
    end
    if (iwm_watch_val && ^d[7:0] !== 1'bx && d[7:0] !== iwm_wbyte) begin   // the first other value driven
      iwm_watch_val = 0;
      if ($realtime - t_dev_r < iwm_hold_val) iwm_hold_val = $realtime - t_dev_r;
    end
    t_dlo_chg = $realtime;
  end
  // the drive: a GCR stream on RDDATA (a falling edge for every 1 in a 2.04 us cell), WRDATA recorded
  localparam real CELL = 2042.5;
  reg [7:0] flux_bytes [0:15]; integer flux_n = 0; reg flux_go = 0;
  always @(posedge flux_go) begin : flux
    integer fi, fb;
    for (fi = 0; fi < flux_n; fi = fi + 1)
      for (fb = 7; fb >= 0; fb = fb - 1)
        if (flux_bytes[fi][fb]) begin rddata = 1'b0; #500.0 rddata = 1'b1; #(CELL - 500.0); end
        else #(CELL);
    flux_go = 0;
  end
  realtime wr_t [0:1023]; integer wr_tn = 0; reg wr_rec = 0;
  always @(iwm_wrdata) if (wr_rec && wr_tn < 1024) begin wr_t[wr_tn] = $realtime; wr_tn = wr_tn + 1; end
`endif

  // ---------------- /AS against the BBU's clock, holds, contention, read margins ----------------
  realtime t_c16 = 0, t_c8r = 0, as_off_min = 1.0e9, as_off_max = 0, t_as_r = -1.0e6, t_ds_r = -1.0e6;
  realtime hold_a_min = 1.0e9, hold_d_min = 1.0e9;
  always @(posedge c16m) t_c16 = $realtime;
  always @(posedge c8m_b) t_c8r = $realtime;
  integer st_hist [0:15]; integer e_hist [0:9]; integer as_in_s3 = 0, i;
  initial for (i = 0; i < 16; i = i + 1) begin st_hist[i] = 0; if (i < 10) e_hist[i] = 0; end
  always @(negedge as_n) if (chk) begin
    checks = checks + 1;
    st_hist[bbu.st] = st_hist[bbu.st] + 1;
    if ($realtime - t_c16 < as_off_min) as_off_min = $realtime - t_c16;
    if ($realtime - t_c16 > as_off_max) as_off_max = $realtime - t_c16;
    if (c8m_b !== 1'b1) begin as_in_s3 = as_in_s3 + 1; fail("AS fell while the BBU's C8M was low (S3 at the gate array)"); end
  end
  always @(posedge as_n) t_as_r = $realtime;
  always @(posedge uds_n or posedge lds_n) t_ds_r = $realtime;
  always @(a) if (chk && a !== 23'bz && !(^a === 1'bx) && $realtime - t_as_r < hold_a_min && $realtime > t_as_r && (card_drv_a || r_oe)) begin
    hold_a_min = $realtime - t_as_r;
  end
  // the address's release counts too (the line above sees only changes while it is still driven): the first change
  // of any kind after the strobes rose, the release to the pull-ups included; HOLD_TICKS counts from the strobes
  reg awatch = 0; realtime hold_arel_min = 1.0e9;
  always @(posedge uds_n or posedge lds_n) if (card_drv_a || r_oe) awatch = 1;
  always @(negedge as_n) awatch = 0;
  always @(a) if (awatch) begin
    awatch = 0;
    if (chk && $realtime - t_ds_r < hold_arel_min) hold_arel_min = $realtime - t_ds_r;
  end
  reg prev_rw_w = 0; always @(negedge as_n) prev_rw_w = (rw === 1'b0);
  // write data still driven HOLD_NS after the strobes rose: the first event on D after them, a release included
  realtime hold_drv_min = 1.0e9, t_dsw = 0; reg dwatch = 0;
  always @(negedge as_n) dwatch = 0;
  always @(posedge uds_n or posedge lds_n) if (prev_rw_w && (card_drv_d || r_doe) && !dwatch) begin dwatch = 1; t_dsw = $realtime; end
  always @(d) if (dwatch) begin
    dwatch = 0;
    if (chk && $realtime - t_dsw < hold_drv_min) hold_drv_min = $realtime - t_dsw;
    if (chk) begin checks = checks + 1; if ($realtime - t_dsw < HOLD_NS) fail("write data no longer driven 30 ns after the strobes rose"); end
  end
  always @(d) if (chk && prev_rw_w && (card_drv_d || r_doe) && ^d !== 1'bx && $realtime > t_ds_r && $realtime - t_ds_r < hold_d_min && as_n === 1'b1)
    hold_d_min = $realtime - t_ds_r;
  always @(d) if (chk && ^d === 1'bx && (card_drv_d || r_doe) && (ram_rd_drive || vdrive || romen_n === 1'b0 || scc_rd || dack_n === 1'b0 || iwm_rd_drive)) begin
    checks = checks + 1; fail("contention on D");
  end
  // the card's read latch closes: how long the device's data had been valid
  realtime m_ram = 1.0e9, m_rom = 1.0e9, m_via = 1.0e9, m_scc = 1.0e9, m_dma = 1.0e9, m_iwm = 1.0e9;
  task margin(input integer kind); realtime m; begin
    case (kind)
      0: begin m = rd_valid ? $realtime - t_rd_valid : -1.0; if (m < m_ram) m_ram = m; end
      1: begin m = rom_valid ? $realtime - t_rom_valid : -1.0; if (m < m_rom) m_rom = m; end
      2: begin m = vdrive ? $realtime - t_via_valid : -1.0; if (m < m_via) m_via = m; end
      3: begin m = scc_valid ? $realtime - t_scc_valid : -1.0; if (m < m_scc) m_scc = m; end
      4: begin m = dma_valid ? $realtime - t_dma_valid : -1.0; if (m < m_dma) m_dma = m; end
      5: begin m = iwm_valid ? $realtime - t_iwm_valid : -1.0; if (m < m_iwm) m_iwm = m; end
    endcase
  end endtask
  integer cur_kind = -1;                  // what the cycle in flight reads (set by the test)
  always @(negedge ldru) if (chk && cur_kind >= 0 && MASTER == 0) margin(cur_kind);

  // ---------------- the Pi ----------------
  real gpio_ns = 20.0; real poll_ns = 20.0;
  task reg_write(input [1:0] r, input [15:0] v); begin
    pi_doe = 1; pi_dv = v; pi_a = r; #(gpio_ns) pi_wr = 1; #(gpio_ns) pi_wr = 0; #(gpio_ns) pi_dv = 0; pi_a = 0;
  end endtask
  task txn_wait(input real limit_ns, output ok); real n; begin
    ok = 1; n = 0;
    while (txn === 1'b1 && n < limit_ns) begin #(poll_ns); n = n + poll_ns; end
    if (txn === 1'b1) ok = 0;
  end endtask
  task status_write(input [15:0] v); begin reg_write(3, v); pi_doe = 0; #(gpio_ns); end endtask
  task status_read(output [15:0] v); begin
    pi_doe = 0; pi_a = 3; #20 pi_rd = 1; #80 v = pi_d; pi_rd = 0; pi_a = 0; #20;
  end endtask
  reg ok;
  task c_write(input [23:0] ad, input [15:0] v, input byte_); begin
    reg_write(0, byte_ ? {v[7:0], v[7:0]} : v); reg_write(1, ad[15:0]); reg_write(2, {6'h00, 1'b0, byte_, ad[23:16]}); pi_doe = 0;
    txn_wait(1.0e6, ok); if (!ok) fail("write never finished");
  end endtask
  task c_read(input [23:0] ad, input byte_, input real limit, output [15:0] v); begin
    reg_write(1, ad[15:0]); reg_write(2, {6'h00, 1'b1, byte_, ad[23:16]}); pi_doe = 0;
    pi_a = 0; #(gpio_ns) pi_rd = 1;
    txn_wait(limit, ok); #(gpio_ns) v = pi_d; pi_rd = 0; #(gpio_ns);
    if (!ok) begin fail("read never finished"); v = 16'hFFFF; end
  end endtask

  // ---------------- the reference 68000's cycles ----------------
  task r_cycle(input [23:0] ad, input rd, input byte_, input [15:0] wv, output [15:0] v); integer w; begin
    @(posedge c8m_b);                                   // S0
    @(negedge c8m_b);                                   // S1
    #35 r_oe = 1; r_a = ad[23:1];
    @(posedge c8m_b);                                   // S2
    #(REF_TAS); r_as = 0;
    if (!rd) r_rw = 0;
    if (rd) begin r_uds = byte_ ? ad[0] : 1'b0; r_lds = byte_ ? !ad[0] : 1'b0; end
    @(negedge c8m_b);                                   // S3
    if (!rd) begin #35 r_doe = 1; r_d = wv; end
    @(posedge c8m_b);                                   // S4
    if (!rd) begin #(REF_TAS); r_uds = byte_ ? ad[0] : 1'b0; r_lds = byte_ ? !ad[0] : 1'b0; end
    w = 0;
    @(negedge c8m_b);                                   // end of S4: /DTACK (20 ns setup)
    while (!(dtack_n === 1'b0 || berr_n === 1'b0) && w < 400000) begin @(negedge c8m_b); w = w + 1; end
    @(negedge c8m_b);                                   // entering S7: data latched (15 ns setup)
    v = d;
    if (rd && cur_kind >= 0) begin
      case (cur_kind)
        0: if (!(rd_valid && $realtime - t_rd_valid >= 15)) fail("reference 68000: RAM data not valid 15 ns before S7");
        1: if (!(rom_valid && $realtime - t_rom_valid >= 15)) fail("reference 68000: ROM data not valid 15 ns before S7");
        3: if (!(scc_valid && $realtime - t_scc_valid >= 15)) fail("reference 68000: SCC data not valid 15 ns before S7");
        5: if (!(iwm_valid && $realtime - t_iwm_valid >= 15)) fail("reference 68000: IWM data not valid 15 ns before S7");
        default: ;
      endcase
      margin(cur_kind);
    end
    #40 r_as = 1; r_uds = 1; r_lds = 1;
    @(posedge c8m_b);                                   // S0 of the next
    #30 r_doe = 0; r_rw = 1;
  end endtask

  // ---------------- one access, either master ----------------
  reg [15:0] rv;
  task wr16(input [23:0] ad, input [15:0] v); reg [15:0] x; begin if (ad[23:20] == 4'hD) iwm_acc = iwm_acc + 1; if (MASTER) r_cycle(ad, 0, 0, v, x); else c_write(ad, v, 0); end endtask
  task wr8(input [23:0] ad, input [7:0] v); reg [15:0] x; begin if (ad[23:20] == 4'hD) iwm_acc = iwm_acc + 1; if (MASTER) r_cycle(ad, 0, 1, {v, v}, x); else c_write(ad, {v, v}, 1); end endtask
  task rd16(input [23:0] ad, output [15:0] v); begin if (ad[23:20] == 4'hD) iwm_acc = iwm_acc + 1; if (MASTER) r_cycle(ad, 1, 0, 0, v); else c_read(ad, 0, 1.0e6, v); end endtask
  task rd8(input [23:0] ad, output [7:0] v); reg [15:0] w; begin
    if (ad[23:20] == 4'hD) iwm_acc = iwm_acc + 1;
    if (MASTER) r_cycle(ad, 1, 1, 0, w); else c_read(ad, 1, 1.0e6, w);
    v = ad[0] ? w[7:0] : w[15:8];
  end endtask
  task expect16(input [8*48-1:0] what, input [15:0] got, input [15:0] want); begin
    checks = checks + 1;
    if (got !== want) begin errors = errors + 1; if (errors < 40) $display("FAIL %t: %0s: got %h, want %h", $time, what, got, want); end
  end endtask
  task expect1(input [8*64-1:0] what, input c); begin
    checks = checks + 1;
    if (c !== 1'b1) begin errors = errors + 1; $display("FAIL %t: %0s", $time, what); end
  end endtask
  task gap(input integer j); begin #(7.0 * j + 3.0); end endtask

`ifndef NO_IWM
  // ---------------- the IWM's test: what the Sony driver does, through the bus under test ----------------
  function [23:0] IWM(input [3:0] n); IWM = 24'hDFE1FF + 24'h000200 * n; endfunction   // line n/2 := n & 1
  reg [7:0] dec [0:63]; integer dec_n;
  task wr_decode; integer i, kk, q, nb; reg [7:0] cur; begin    // WRDATA's toggles back to bytes: a toggle is a 1
    dec_n = 0; nb = 0; cur = 0;
    if (wr_tn > 0) begin
      cur = 8'h01; nb = 1;
      for (i = 1; i < wr_tn; i = i + 1) begin
        kk = (wr_t[i] - wr_t[i - 1]) / CELL;               // real to integer: rounded
        for (q = 1; q <= kk; q = q + 1) begin
          cur = {cur[6:0], (q == kk) ? 1'b1 : 1'b0}; nb = nb + 1;
          if (nb == 8) begin if (dec_n < 64) dec[dec_n] = cur; dec_n = dec_n + 1; nb = 0; cur = 0; end
        end
      end
      if (nb != 0) begin if (dec_n < 64) dec[dec_n] = cur << (8 - nb); dec_n = dec_n + 1; end   // its trailing zeros
    end
  end endtask
  // IWM_SWEEP: the access that enters the write state (Q7 high, with the first byte) moved across 160 positions
  // against the BBU's cycle and the video; how long /DEV stays low, and how often the first load comes before the
  // byte. Run for the card and for the reference 68000: the two are compared, nothing here fails
  task iwm_first_byte_sweep; reg [7:0] b8; integer k, bad; realtime tf, low_max; begin
    bad = 0; low_max = 0;
    rd8(IWM(8), b8); rd8(IWM(13), b8); wr8(IWM(15), IWM_FCLK16 ? 8'h17 : 8'h1F); rd8(IWM(14), b8);
    for (k = 0; k < 160; k = k + 1) begin
      rd8(IWM(14), b8); rd8(IWM(9), b8); rd8(IWM(13), b8);
      #(31.915 * (k % 16) + 11.0 + 997.0 * (k / 16));
      fork
        begin @(negedge iwm_n); tf = $realtime; @(posedge iwm_n); if ($realtime - tf > low_max) low_max = $realtime - tf; end
        wr8(IWM(15), 8'hFF);
      join
      #4000; rd8(IWM(12), b8);
      if (!b8[6]) bad = bad + 1;
      rd8(IWM(14), b8); rd8(IWM(8), b8);
    end
    $display("  IWM_SWEEP %0s: %0d of 160 first bytes missed the IWM's first load; /DEV held low up to %0.0f ns",
             MASTER ? "reference 68000" : "card", bad, low_max);
  end endtask
  task iwm_tests(input integer fast); reg [7:0] b8, mode; reg [7:0] nib [0:63]; reg [7:0] wb [0:7];
    integer i, n, got, dev0, acc0, found, under, first_miss; real g0, p0; realtime tf, q7_low; begin
    g0 = gpio_ns; p0 = poll_ns;
    if (fast) begin gpio_ns = 2.0 * PI_HALF + 1.0; poll_ns = 1.0; end
    mode = IWM_FCLK16 ? 8'h17 : 8'h1F;
    dev0 = iwm_devs; acc0 = iwm_acc;
    // the mode register: motor off, Q6 high, the mode to Q7 high; read back from the status register (Q7 low)
    cur_kind = -1;
    rd8(IWM(8), b8); rd8(IWM(13), b8); wr8(IWM(15), mode);
    cur_kind = 5; rd8(IWM(14), b8);
    expect16("IWM: the status register reads the mode back", {8'h00, b8 & 8'h1F}, {8'h00, mode & 8'h1F});
    expect16("IWM: status: SENSE high, motor off", {8'h00, b8 & 8'hE0}, 16'h0080);
    // the state lines: CA0-CA2 and LSTRB set and cleared, the motor on drive 2, then drive 1
    cur_kind = -1;
    for (i = 0; i < 4; i = i + 1) rd8(IWM(2 * i + 1), b8);
    expect1("IWM: PHASE0-3 set by their four accesses", iwm_ph === 4'hF);
    for (i = 0; i < 4; i = i + 1) rd8(IWM(2 * i), b8);
    expect1("IWM: PHASE0-3 cleared by their four accesses", iwm_ph === 4'h0);
    rd8(IWM(11), b8); rd8(IWM(9), b8);
    expect1("IWM: motor on, drive 2 enabled", iwm_en2_n === 1'b0 && iwm_en1_n === 1'b1);
    rd8(IWM(10), b8);
    expect1("IWM: drive 1 selected", iwm_en1_n === 1'b0 && iwm_en2_n === 1'b1);
    // read: a GCR stream, the data register polled with Q6 and Q7 low; after a nibble the next access waits
    // 2 us (the kernel's mac.iwmgap: the register is cleared 14 FCLK after a read that saw bit 7)
    flux_bytes[0] = 8'hFF; flux_bytes[1] = 8'hFF; flux_bytes[2] = 8'hFF; flux_bytes[3] = 8'hD5; flux_bytes[4] = 8'hAA;
    flux_bytes[5] = 8'h96; flux_bytes[6] = 8'hDE; flux_bytes[7] = 8'hAA; flux_bytes[8] = 8'hEB; flux_n = 9;
    cur_kind = 5; rd8(IWM(12), b8);
    flux_go = 1; got = 0; n = 0;
    while (flux_go && n < 4000) begin
      rd8(IWM(12), b8); n = n + 1;
      if (b8[7]) begin if (got < 64) nib[got] = b8; got = got + 1; #2000; end
    end
    found = 0;
    for (i = 0; i + 4 < got && i + 4 < 64; i = i + 1)
      if (nib[i] == 8'hD5 && nib[i + 1] == 8'hAA && nib[i + 2] == 8'h96 && nib[i + 3] == 8'hDE && nib[i + 4] == 8'hAA) found = 1;
    $write("  IWM read%0s: %0d nibbles in %0d polls:", fast ? " (fast Pi)" : "", got, n);
    for (i = 0; i < got && i < 12; i = i + 1) $write(" %h", nib[i]); $write("\n");
    expect1("IWM read: D5 AA 96 DE AA came through the data register in order, none lost or doubled", found == 1);
    // write: Q6 high, the first byte to Q7 high (the write state), then for each byte the handshake register
    // polled (Q6 low) until the buffer is empty and the byte written to Q6 high; WRDATA decoded back
    wb[0] = 8'hFF; wb[1] = 8'hD5; wb[2] = 8'hAA; wb[3] = 8'hAD; wb[4] = 8'h96; wb[5] = 8'hB7; wb[6] = 8'hDE; wb[7] = 8'hAA;
    if (fast) begin wb[3] = 8'hEB; wb[5] = 8'hF7; end
    cur_kind = -1; rd8(IWM(9), b8); rd8(IWM(13), b8);
    wr_tn = 0; wr_rec = 1; under = 0; first_miss = 0; q7_low = 0;
    fork
      begin @(negedge iwm_n); tf = $realtime; @(posedge iwm_n); q7_low = $realtime - tf; end
      wr8(IWM(15), wb[0]);
    join
    for (i = 1; i < 8; i = i + 1) begin
      n = 0; cur_kind = 5;
      rd8(IWM(12), b8);
      while (!b8[7] && n < 400) begin rd8(IWM(12), b8); n = n + 1; end
      if (!b8[6]) begin if (i == 1) first_miss = 1; else if (!first_miss) under = under + 1; end
      cur_kind = -1; wr8(IWM(13), wb[i]);
    end
    #(CELL * 24.0);
    rd8(IWM(14), b8); rd8(IWM(8), b8);                      // Q7 low: out of the write state; motor off
    wr_rec = 0; wr_decode;
    $write("  IWM write%0s: decoded from WRDATA:", fast ? " (fast Pi)" : "");
    for (i = 0; i < dec_n && i < 10; i = i + 1) $write(" %h", dec[i]); $write("\n");
    if (first_miss) begin
      iwm_first_miss = iwm_first_miss + 1;
      $display("  IWM write%0s: the first byte missed the IWM's first load: the Q7-high access held /DEV low %0.0f ns (the BBU's",
               fast ? " (fast Pi)" : "", q7_low);
      $display("    /DTACK waited for its next cycle); a 68000 there does the same (IWM_SWEEP); the underrun flag hides any later one");
    end
    expect1("IWM write: no underrun after the first byte was loaded", under == 0);
    n = 0; for (i = 0; i < 8; i = i + 1) if (i < dec_n && dec[i] === wb[i]) n = n + 1;
    expect1("IWM write: the eight bytes written came out on WRDATA, in order", n == 8);
    expect1("IWM: exactly one /DEV pulse per IWM access (no glitch, none missed)", iwm_devs - dev0 == iwm_acc - acc0);
    gpio_ns = g0; poll_ns = p0; cur_kind = -1;
  end endtask
`endif

  // ---------------- the tests ----------------
  reg [15:0] v, st; reg [7:0] b; integer j, k, n0, n1, r0;
  initial begin
    for (j = 0; j < 262144; j = j + 1) mem[j] = j[15:0] ^ 16'h5A5A;
    for (j = 0; j < 16; j = j + 1) via_r[j] = 8'h40 + j;
    for (j = 0; j < 4; j = j + 1) scc_r[j] = 8'h20 + j;
    #2000 por = 0;
    if (MASTER != 0) begin status_write(2); #5000; end   // the card lets go of /RESET; it is never granted the bus
    if (MASTER == 0) begin
      // the kernel's start: INIT, 0, the reset pulse; then the card takes the bus
      status_write(1); #1500; status_write(0); #100;
      status_write(0); #20000; status_write(2); #5000;
      status_read(st);
      expect1("card identity (bit 12) and bus granted (bit 11)", st[12] === 1'b1 && st[11] === 1'b1);
    end
    // the ROM overlay is on after every reset (BBU section 10): RAM is at $600000 until $4xxxxx is read
    expect1("overlay on after reset", bbu.overlay === 1'b1);
    cur_kind = 1; rd16(24'h400100, v); expect16("ROM word", v, {8'h80, ~8'h80});
    expect1("overlay off after the first ROM read", bbu.overlay === 1'b0);
    chk = 1;

`ifdef IWM_SWEEP
    iwm_first_byte_sweep; $display("PASS"); $finish;
`endif
    // 1. RAM: words and bytes, the cycle's start swept across the BBU's 16 states and the video slots
    cur_kind = -1;
    for (j = 0; j < 96; j = j + 1) begin gap(j); wr16(24'h010000 + 2 * j, 16'h1111 * (j % 15) ^ j); end
    cur_kind = 0;
    for (j = 0; j < 96; j = j + 1) begin gap(j + 5); rd16(24'h010000 + 2 * j, v); expect16("RAM word", v, 16'h1111 * (j % 15) ^ j); end
    cur_kind = -1;
    for (j = 0; j < 32; j = j + 1) begin gap(j); wr8(24'h011000 + j, 8'h80 + j); end
    cur_kind = 0;
    for (j = 0; j < 16; j = j + 1) begin gap(j + 3); rd16(24'h011000 + 2 * j, v); expect16("RAM bytes as a word", v, 16'h8081 + 16'h0202 * j); end
    for (j = 0; j < 16; j = j + 1) begin gap(j); rd8(24'h011001 + 2 * j, b); expect16("RAM odd byte", {8'h00, b}, 8'h81 + 2 * j); end
    cur_kind = 1;
    for (j = 0; j < 32; j = j + 1) begin gap(j); rd16(24'h400000 + 2 * j, v); expect16("ROM", v, {j[7:0], ~j[7:0]}); end

    // 2. The VIA at every E phase: the cycle's start moved one C8M clock at a time
    cur_kind = 2;
    if (MASTER == 0)
      for (j = 0; j < 30; j = j + 1) begin
        #(127.66 * (j % 10) + 9.0 * (j / 10));
        e_hist[ecnt] = e_hist[ecnt] + 1;
        if (j % 3 == 2) begin cur_kind = -1; wr8(24'hEFE1FE - 512 * 9, 8'hA0 + j); cur_kind = 2; rd8(24'hEFE1FE - 512 * 9, b); expect16("VIA write then read", {8'h00, b}, 8'hA0 + j); end
        else begin rd8(24'hEFE000 + 512 * (j % 7), b); expect16("VIA read", {8'h00, b}, 8'h40 + (j % 7)); end
      end

    // 3. The SCC: byte reads at $9FFFF8/A (upper byte, no reset), writes at $BFFFF9/B; then a word read
    cur_kind = -1;
    r0 = scc_resets;
    wr8(24'hBFFFF9, 8'h5C); wr8(24'hBFFFFB, 8'hC5);
    cur_kind = 3;
    for (j = 0; j < 12; j = j + 1) begin gap(j); rd8(24'h9FFFF8 + 2 * (j & 1), b); expect16("SCC read", {8'h00, b}, (j & 1) ? 8'hC5 : 8'h5C); end
    expect1("SCC: byte reads and writes never reset it", scc_resets == r0);
    cur_kind = -1;
    rd16(24'h9FFFF8, v);
    expect1("SCC: a word read in $9xxxxx resets it (LDS low with SCCRD: BBU section 13)", scc_resets == r0 + 1);

    // 4. The 5380's pseudo-DMA: /DRQ immediate, then delayed
    cur_kind = 4; drq_mode = 0; drq = 1; n0 = dma_rd;
    for (j = 0; j < 6; j = j + 1) begin gap(j); rd8(24'h5FF200, b); expect16("pseudo-DMA read, DRQ immediate", {8'h00, b}, dma_out - 8'h11); end
    expect1("pseudo-DMA: one DACK per read", dma_rd == n0 + 6);
    cur_kind = -1; n1 = dma_wr;
    for (j = 0; j < 4; j = j + 1) begin gap(j); wr8(24'h5FF200, 8'h70 + j); expect16("pseudo-DMA write: the byte at /IOW's rise", {8'h00, dma_in_last}, 8'h70 + j); end
    expect1("pseudo-DMA: one IOW per write", dma_wr == n1 + 4);
    drq_mode = 1; cur_kind = 4;
    for (j = 0; j < 4; j = j + 1) begin rd8(24'h5FF200, b); expect16("pseudo-DMA read, DRQ 2 us late", {8'h00, b}, dma_out - 8'h11); end
    expect1("pseudo-DMA: never a DACK without DRQ", dack_no_drq == 0);

    if (MASTER == 0) begin
      // 5. A stalled pseudo-DMA read: no DRQ ever; the BBU's /BERR ends it (its frame counter preset to 15)
      #3000 drq_mode = 2; drq = 0; cur_kind = -1; n0 = dma_rd; n1 = iow_dma;
      fork
        begin wait (as_n === 1'b0); #300 bbu.berr_cnt = 5'd15; end
        c_read(24'h5FF200, 1, 4.0e7, v);
      join
      status_read(st);
      $display("  stall: status %h, BERR seen by card %b, dma_rd %0d->%0d, iow %0d->%0d, as_n %b", st, dut.last_berr, n0, dma_rd, n1, iow_dma, as_n);
      expect1("stalled pseudo-DMA: ended by /BERR, status bit 9 set", st[9] === 1'b1);
      expect1("stalled pseudo-DMA: no DACK and no IOW", dma_rd == n0 && iow_dma == n1);
      drq = 1; drq_mode = 0;
      rd16(24'h010000, v); status_read(st);
      expect1("BERR clears with the next cycle", st[9] === 1'b0);

      // 6. A fast Pi: the next transaction begun as soon as PI_TXN_IN_PROGRESS drops (writes, then reads)
      $display("  hold with the testbench's usual Pi (%0.0f ns a GPIO access): address %0.1f ns, write data %0.1f ns", gpio_ns, hold_a_min, hold_d_min);
      hold_a_min = 1.0e9; hold_d_min = 1.0e9;
      gpio_ns = 2.0 * PI_HALF + 1.0; poll_ns = 1.0;
      for (j = 0; j < 40; j = j + 1) wr16(24'h012000 + 2 * j, 16'hF00F ^ (j * 16'h0101));
      cur_kind = 0;
      for (j = 0; j < 40; j = j + 1) begin rd16(24'h012000 + 2 * j, v); expect16("RAM, fast Pi", v, 16'hF00F ^ (j * 16'h0101)); end
      gpio_ns = 20.0; poll_ns = 20.0;

`ifndef NO_IWM
      // 7a. The IWM, at the usual Pi and at the fast one
      iwm_tests(0); iwm_tests(1);
`endif
      // 7. The SE's own reset (the programmer's switch): the overlay comes back, RAM writes to $0xxxxx are lost
      //    until the kernel reads the ROM again (docs/22: se_overlay_off after every reset)
      por = 1; #30000; por = 0; #40000;
      status_read(st); expect1("after the SE's reset: the card has the bus again", st[11] === 1'b1);
      expect1("after the SE's reset: the overlay is on again", bbu.overlay === 1'b1);
      chk = 0;
      wr16(24'h013000, 16'h7777);
      rd16(24'h400000, v);
      rd16(24'h013000, v);
      expect1("a RAM write made while the overlay was on did not reach RAM", v !== 16'h7777);
      wr16(24'h013000, 16'h7777); rd16(24'h013000, v); expect16("RAM after the overlay is off again", v, 16'h7777);
    end

`ifndef NO_IWM
    if (MASTER != 0) iwm_tests(0);
`endif
    // ---------------- the report ----------------
    $display("MASTER %0d  LAG %0.1f ns  PI_CLK %0.0f MHz  TCO %0.1f ns  C8M_STAGES %0d%0s", MASTER, LAG, 500.0 / PI_HALF, TCO, C8M_STAGES, DS_S4 ? "  (write strobes in S4)" : "");
    $display("  /AS fell %0.1f..%0.1f ns into a BBU state (margin to the next C16M edge %0.1f ns; a 68000 at 60 ns has 3.8); in S3: %0d",
             as_off_min, as_off_max, 63.83 - as_off_max, as_in_s3);
    $write("  BBU state at /AS:"); for (j = 0; j < 16; j = j + 1) $write(" %0d", st_hist[j]); $write("\n");
    if (MASTER == 0) begin $write("  E phase at VIA cycle start:"); for (j = 0; j < 10; j = j + 1) $write(" %0d", e_hist[j]); $write("\n"); end
    $display("  RAS low min %0.1f ns, precharge min %0.1f ns, runts %0d", min_ras_low, min_ras_high, runts);
    $display("  hold after /AS rose: address %0.1f ns; after the strobes rose: write data %0.1f ns%0s; write data driven %0.1f ns after the strobes rose",
             hold_a_min, hold_d_min, MASTER ? "" : " (fast Pi)", hold_drv_min);
    $display("  address let go or changed %0.1f ns after the strobes rose", hold_arel_min);
    $display("  read data valid before the latch closed: RAM %0.1f, ROM %0.1f, VIA %0.1f, SCC %0.1f, 5380 %0.1f ns",
             m_ram, m_rom, m_via, m_scc, m_dma);
`ifndef NO_IWM
    $display("  IWM (FCLK %0s): /DEV pulses %0d, accesses %0d; A0-A3 set up %0.1f ns before /DEV fell; write data set up %0.1f ns before /DEV rose,",
             IWM_FCLK16 ? "C16M, mode $17" : "C8M, mode $1F", iwm_devs, iwm_acc, iwm_asu_min, iwm_dsu_min);
    $display("       driven %0.1f ns and unchanged %0.1f ns after it (the IWM wants 10); read data valid %0.1f ns before the latch closed (%0d writes taken)",
             iwm_hold_drv, iwm_hold_val, m_iwm, iwm_wcaps);
    $display("       first bytes that missed the IWM's first load: %0d (an SE property, see IWM_SWEEP)", iwm_first_miss);
`endif
    $display("  VIA select setup %0.1f ns (>= 180), write data setup %0.1f ns (>= 300); VIA cycles %0d",
             via_min_setup, via_min_wsetup, via_cycles);
    $display("  SCC: address setup %0.1f ns, write data setup to /WR rise %0.1f ns, recovery %0.1f ns, accesses %0d, resets %0d",
             scc_min_asu, scc_min_dsu, scc_min_rec, scc_acc, scc_resets);
    if (MASTER == 0) begin
      checks = checks + 1;
      k = 0; for (j = 0; j < 16; j = j + 1) if (st_hist[j] != 0) k = k + 1;
      if (k < 8) fail("coverage: /AS fell in fewer than eight BBU states");
      k = 0; for (j = 0; j < 10; j = j + 1) if (e_hist[j] != 0) k = k + 1;
      checks = checks + 1; if (k < 10) fail("coverage: VIA cycles began in fewer than ten E phases");
      checks = checks + 1; if (m_ram < 2.0 || m_rom < 2.0 || m_via < 2.0 || m_scc < 2.0 || m_dma < 2.0 || m_iwm < 2.0) fail("a read latch closed before its data was valid");
      checks = checks + 1; if (hold_arel_min < HOLD_NS || hold_d_min < HOLD_NS) fail("address or write data changed too soon after the cycle ended");
    end
    $display("%0d checks, %0d failures", checks, errors);
    if (errors == 0) $display("PASS"); else $display("FAIL");
    $finish;
  end
  initial begin #60000000 $display("FAIL: simulation time limit"); $finish; end
endmodule
