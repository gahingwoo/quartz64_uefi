/** @file
 *
 *  RK3566/RK3568 MIPI DSI output: the Synopsys DesignWare DSI host
 *  (DSI0 at 0xFE060000, DSI1 at 0xFE070000), its Innosilicon D-PHY
 *  (0xFE850000, 0xFE860000) and the clocks and GRF bits around them.
 *
 *  The register sequence and every computed value follow mainline Linux,
 *  which drives these blocks on this SoC:
 *
 *    drivers/gpu/drm/bridge/synopsys/dw-mipi-dsi.c    the host
 *    drivers/gpu/drm/rockchip/dw-mipi-dsi-rockchip.c  lane rate, hstt
 *                                                     table, GRF
 *    drivers/phy/rockchip/phy-rockchip-inno-dsidphy.c the D-PHY, with the
 *                                                     2.5 GHz timing table
 *                                                     of rk3568-dsi-dphy
 *    drivers/phy/phy-core-mipi-dphy.c                 D-PHY default timing
 *
 *  Linux order, kept here: VOP2 video port running, then the host's
 *  mode_set (host in command mode, D-PHY powered last), then the panel's
 *  prepare (DCS commands in LP), then video mode, then the backlight.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include "DisplayDxe.h"
#include <IndustryStandard/Rk356x.h>
#include <IndustryStandard/Rk356xCru.h>
#include <Library/CruLib.h>
#include <Library/DsiPanelLib.h>
#include "DwMipiDsi.h"

/*
 * DW MIPI DSI host registers (dw-mipi-dsi.c)
 */
#define DSI_VERSION                 0x00
#define  VERSION_MASK               0xFFFFFF00U
#define  HWVER_131                  0x31333100U
#define DSI_PWR_UP                  0x04
#define  POWERUP                    BIT0
#define DSI_CLKMGR_CFG              0x08
#define DSI_DPI_VCID                0x0c
#define DSI_DPI_COLOR_CODING        0x10
#define  DPI_COLOR_CODING_24BIT     0x5
#define DSI_DPI_CFG_POL             0x14
#define  HSYNC_ACTIVE_LOW           BIT2
#define  VSYNC_ACTIVE_LOW           BIT1
#define DSI_DPI_LP_CMD_TIM          0x18
#define DSI_PCKHDL_CFG              0x2c
#define  CRC_RX_EN                  BIT4
#define  ECC_RX_EN                  BIT3
#define  BTA_EN                     BIT2
#define  EOTP_TX_EN                 BIT0
#define DSI_MODE_CFG                0x34
#define  ENABLE_VIDEO_MODE          0
#define  ENABLE_CMD_MODE            BIT0
#define DSI_VID_MODE_CFG            0x38
#define  ENABLE_LOW_POWER           (0x3FU << 8)
#define  VID_MODE_TYPE_NON_BURST_SYNC_PULSES  0x0
#define  VID_MODE_TYPE_NON_BURST_SYNC_EVENTS  0x1
#define  VID_MODE_TYPE_BURST        0x2
#define  ENABLE_LOW_POWER_CMD       BIT15
#define DSI_VID_PKT_SIZE            0x3c
#define DSI_VID_HSA_TIME            0x48
#define DSI_VID_HBP_TIME            0x4c
#define DSI_VID_HLINE_TIME          0x50
#define DSI_VID_VSA_LINES           0x54
#define DSI_VID_VBP_LINES           0x58
#define DSI_VID_VFP_LINES           0x5c
#define DSI_VID_VACTIVE_LINES       0x60
#define DSI_CMD_MODE_CFG            0x68
#define  CMD_MODE_ALL_LP            0x010F7F00U
#define DSI_GEN_HDR                 0x6c
#define DSI_GEN_PLD_DATA            0x70
#define DSI_CMD_PKT_STATUS          0x74
#define  GEN_PLD_W_FULL             BIT3
#define  GEN_PLD_W_EMPTY            BIT2
#define  GEN_CMD_FULL               BIT1
#define  GEN_CMD_EMPTY              BIT0
#define DSI_TO_CNT_CFG              0x78
#define DSI_BTA_TO_CNT              0x8c
#define DSI_LPCLK_CTRL              0x94
#define  AUTO_CLKLANE_CTRL          BIT1
#define  PHY_TXREQUESTCLKHS         BIT0
#define DSI_PHY_TMR_LPCLK_CFG       0x98
#define DSI_PHY_TMR_CFG             0x9c
#define DSI_PHY_RSTZ                0xa0
#define  PHY_ENFORCEPLL             BIT3
#define  PHY_ENABLECLK              BIT2
#define  PHY_UNRSTZ                 BIT1
#define  PHY_UNSHUTDOWNZ            BIT0
#define DSI_PHY_IF_CFG              0xa4
#define DSI_PHY_STATUS              0xb0
#define  PHY_STOP_STATE_CLK_LANE    BIT2
#define  PHY_LOCK                   BIT0
#define DSI_PHY_TST_CTRL0           0xb4
#define  PHY_TESTCLR                BIT0
#define DSI_INT_ST0                 0xbc
#define DSI_INT_ST1                 0xc0
#define DSI_INT_MSK0                0xc4
#define DSI_INT_MSK1                0xc8
#define DSI_PHY_TMR_RD_CFG          0xf4

/* MIPI DSI data types */
#define MIPI_DSI_DCS_SHORT_WRITE        0x05
#define MIPI_DSI_DCS_SHORT_WRITE_PARAM  0x15
#define MIPI_DSI_DCS_LONG_WRITE         0x39

/*
 * GRF_VO_CON2/3 (dw-mipi-dsi-rockchip.c rk3568_chip_data): clear
 * SKEWCALHS, FORCETXSTOPMODE, TURNDISABLE and FORCERXMODE.
 */
#define GRF_VO_CON(n)               (SYS_GRF + 0x0360 + (n) * 4)
#define GRF_DSI_LANECFG1_MASK       ((0x1FU << 11) | (0xFU << 4) | BIT2 | BIT0)

/*
 * Clocks (clk-rk3568.c)
 */
#define  DCLK_VOP_SEL_SHIFT         10
#define  DCLK_VOP_SEL_VPLL          1U
#define PMUCRU_CLKSEL_CON(n)        (PMUCRU_BASE + 0x0100 + (n) * 4)

/*
 * Innosilicon D-PHY (phy-rockchip-inno-dsidphy.c)
 */
#define PART_ANALOG                 0
#define PART_DIGITAL                1
#define PART_CLOCK_LANE             2
#define PART_DATA3_LANE             6
#define PART_LVDS                   7

typedef struct {
  UINT64    Rate;
  UINT8     Lpx;
  UINT8     HsPrepare;
  UINT8     ClkLaneHsZero;
  UINT8     DataLaneHsZero;
  UINT8     HsTrail;
} INNO_DPHY_TIMING;

/* inno_mipi_dphy_timing_table_max_2_5ghz: RK3568 */
STATIC CONST INNO_DPHY_TIMING mInnoTiming[] = {
  {  110000000, 0x02, 0x7f, 0x16, 0x02, 0x02 },
  {  150000000, 0x02, 0x7f, 0x16, 0x03, 0x02 },
  {  200000000, 0x02, 0x7f, 0x17, 0x04, 0x02 },
  {  250000000, 0x02, 0x7f, 0x17, 0x05, 0x04 },
  {  300000000, 0x02, 0x7f, 0x18, 0x06, 0x04 },
  {  400000000, 0x03, 0x7e, 0x19, 0x07, 0x04 },
  {  500000000, 0x03, 0x7c, 0x1b, 0x07, 0x08 },
  {  600000000, 0x03, 0x70, 0x1d, 0x08, 0x10 },
  {  700000000, 0x05, 0x40, 0x1e, 0x08, 0x30 },
  {  800000000, 0x05, 0x02, 0x1f, 0x09, 0x30 },
  { 1000000000, 0x05, 0x08, 0x20, 0x09, 0x30 },
  { 1200000000, 0x06, 0x03, 0x32, 0x14, 0x0f },
  { 1400000000, 0x09, 0x03, 0x32, 0x14, 0x0f },
  { 1600000000, 0x0d, 0x42, 0x36, 0x0e, 0x0f },
  { 1800000000, 0x0e, 0x47, 0x7a, 0x0e, 0x0f },
  { 2000000000, 0x11, 0x64, 0x7a, 0x0e, 0x0b },
  { 2200000000, 0x13, 0x64, 0x7e, 0x15, 0x0b },
  { 2400000000, 0x13, 0x33, 0x7f, 0x15, 0x6a },
  { 2500000000, 0x15, 0x54, 0x7f, 0x15, 0x6a },
};

/* dw-mipi-dsi-rockchip.c hstt_table: maxfreq, clk_lp2hs, clk_hs2lp, data_lp2hs, data_hs2lp */
typedef struct {
  UINT32    MaxMbps;
  UINT16    ClkLp2Hs;
  UINT16    ClkHs2Lp;
  UINT16    DataLp2Hs;
  UINT16    DataHs2Lp;
} DW_DSI_HSTT;

STATIC CONST DW_DSI_HSTT mHstt[] = {
  {   90,  32, 20,  26, 13 }, {  100,  35, 23,  28, 14 }, {  110,  32, 22,  26, 13 },
  {  130,  31, 20,  27, 13 }, {  140,  33, 22,  26, 14 }, {  150,  33, 21,  26, 14 },
  {  170,  32, 20,  27, 13 }, {  180,  36, 23,  30, 15 }, {  200,  40, 22,  33, 15 },
  {  220,  40, 22,  33, 15 }, {  240,  44, 24,  36, 16 }, {  250,  48, 24,  38, 17 },
  {  270,  48, 24,  38, 17 }, {  300,  50, 27,  41, 18 }, {  330,  56, 28,  45, 18 },
  {  360,  59, 28,  48, 19 }, {  400,  61, 30,  50, 20 }, {  450,  67, 31,  55, 21 },
  {  500,  73, 31,  59, 22 }, {  550,  79, 36,  63, 24 }, {  600,  83, 37,  68, 25 },
  {  650,  90, 38,  73, 27 }, {  700,  95, 40,  77, 28 }, {  750, 102, 40,  84, 28 },
  {  800, 106, 42,  87, 30 }, {  850, 113, 44,  93, 31 }, {  900, 118, 47,  98, 32 },
  {  950, 124, 47, 102, 34 }, { 1000, 130, 49, 107, 35 }, { 1050, 135, 51, 111, 37 },
  { 1100, 139, 51, 114, 38 }, { 1150, 146, 54, 120, 40 }, { 1200, 153, 57, 125, 41 },
  { 1250, 158, 58, 130, 42 }, { 1300, 163, 58, 135, 44 }, { 1350, 168, 60, 140, 45 },
  { 1400, 172, 64, 144, 47 }, { 1450, 176, 65, 148, 48 }, { 1500, 181, 66, 153, 50 },
};

/* dw-mipi-dsi.c minimum_lbccs, indexed by lanes - 1 */
STATIC CONST UINT32 mMinimumLbcc[] = { 10, 5, 4, 3 };

typedef struct {
  EFI_PHYSICAL_ADDRESS    Host;
  EFI_PHYSICAL_ADDRESS    Phy;
  CONST DSI_PANEL_INFO    *Panel;
  UINT32                  LaneMbps;
} DW_DSI;

STATIC
VOID
DsiWrite (
  IN DW_DSI  *Dsi,
  IN UINT32  Reg,
  IN UINT32  Val
  )
{
  MmioWrite32 (Dsi->Host + Reg, Val);
}

STATIC
UINT32
DsiRead (
  IN DW_DSI  *Dsi,
  IN UINT32  Reg
  )
{
  return MmioRead32 (Dsi->Host + Reg);
}

STATIC
BOOLEAN
DsiPoll (
  IN DW_DSI  *Dsi,
  IN UINT32  Reg,
  IN UINT32  Mask,
  IN UINT32  Value,
  IN UINTN   TimeoutUs
  )
{
  while (TRUE) {
    if ((DsiRead (Dsi, Reg) & Mask) == Value) {
      return TRUE;
    }

    if (TimeoutUs == 0) {
      return FALSE;
    }

    MicroSecondDelay (10);
    TimeoutUs = (TimeoutUs > 10) ? TimeoutUs - 10 : 0;
  }
}

STATIC
VOID
PhyUpdateBits (
  IN DW_DSI  *Dsi,
  IN UINT8   First,
  IN UINT8   Second,
  IN UINT8   Mask,
  IN UINT8   Val
  )
{
  EFI_PHYSICAL_ADDRESS  Reg;
  UINT32                Tmp;

  Reg = Dsi->Phy + ((((UINT32)(First & 0x7) << 5) | (Second & 0x1F)) << 2);
  Tmp = MmioRead32 (Reg);
  Tmp = (Tmp & ~(UINT32)Mask) | (Val & Mask);
  MmioWrite32 (Reg, Tmp);
}

STATIC
UINT64
DivRoundUp64 (
  IN UINT64  N,
  IN UINT64  D
  )
{
  return DivU64x64Remainder (N + D - 1, D, NULL);
}

/*
 * inno_dsidphy_power_on() + inno_dsidphy_mipi_mode_enable() for the
 * timing phy_mipi_dphy_get_default_config() gives for HsClkRate.
 */
STATIC
VOID
InnoDphyPowerOn (
  IN DW_DSI  *Dsi,
  IN UINT64  HsClkRate
  )
{
  UINT64  Fref, Fout, Tmp, PllRate, Delta, MinDelta;
  UINT32  Prediv, MinPrediv, MaxPrediv, BestPrediv, Fbdiv, BestFbdiv;
  UINT64  Ui, TxByteClkHs, TTxByteClkHs, EscClkDiv, TxClkEsc, TTxClkEsc;
  UINT64  CfgHsExit, CfgClkPost, CfgClkPre, CfgTaGo, CfgTaSure, CfgTaGet;
  UINT32  HsExit, ClkPost, ClkPre, TaGo, TaSure, TaWait, Wakeup, HsZero;
  UINTN   Index;
  UINT8   Part;
  CONST INNO_DPHY_TIMING  *Timing;

  /* phy_mipi_dphy_calc_config */
  Ui         = DivU64x64Remainder (1000000000000ULL + HsClkRate - 1, HsClkRate, NULL);
  CfgHsExit  = 100000;
  CfgClkPost = 60000 + 52 * Ui;
  CfgClkPre  = 8;
  CfgTaGet   = 5 * 50000;
  CfgTaGo    = 4 * 50000;
  CfgTaSure  = 50000;

  /* inno_dsidphy_pll_calc_rate: PLL out = (fref / prediv * fbdiv), fref = ref / 2 */
  Fref      = 24000000 / 2;
  Fout      = (HsClkRate > 1000000000ULL) ? 1000000000ULL : HsClkRate;
  MinPrediv = (UINT32)DivRoundUp64 (Fref, 40000000);
  MaxPrediv = (UINT32)(Fref / 5000000);
  BestPrediv = 1;
  BestFbdiv  = 1;
  PllRate    = 0;
  MinDelta   = MAX_UINT64;
  for (Prediv = MinPrediv; Prediv <= MaxPrediv; Prediv++) {
    Fbdiv = (UINT32)DivU64x64Remainder (Fout * Prediv, Fref, NULL);
    if ((Fbdiv == 15) || (Fbdiv < 12) || (Fbdiv > 511)) {
      continue;
    }

    Tmp   = DivU64x64Remainder ((UINT64)Fbdiv * Fref, Prediv, NULL);
    Delta = (Fout > Tmp) ? Fout - Tmp : Tmp - Fout;
    if (Delta < MinDelta) {
      BestPrediv = Prediv;
      BestFbdiv  = Fbdiv;
      PllRate    = Tmp;
      MinDelta   = Delta;
      if (Delta == 0) {
        break;
      }
    }
  }

  DEBUG ((DEBUG_INFO, "DSI: D-PHY PLL prediv %u fbdiv %u -> %lu Hz (asked %lu)\n",
          BestPrediv, BestFbdiv, PllRate, HsClkRate));

  /* Bandgap power on, power work enable */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x00, BIT7, 0);
  PhyUpdateBits (Dsi, PART_ANALOG, 0x00, 0x03, 0x01);

  /* Select MIPI mode */
  PhyUpdateBits (Dsi, PART_LVDS, 0x03, 0x07, BIT0);
  /* PLL */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x03, 0x1F, (UINT8)BestPrediv);
  PhyUpdateBits (Dsi, PART_ANALOG, 0x03, BIT5, (UINT8)(((BestFbdiv >> 8) & 1) << 5));
  PhyUpdateBits (Dsi, PART_ANALOG, 0x04, 0xFF, (UINT8)BestFbdiv);
  /* MAX_2_5GHZ: post divider, clock lane VOD max range */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x08, BIT5, BIT5);
  PhyUpdateBits (Dsi, PART_ANALOG, 0x0b, 0x0F, 0x0F);
  /* PLL and LDO on */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x01, BIT1 | BIT0, 0);
  /* Reset analog */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x01, BIT2, BIT2);
  MicroSecondDelay (1);
  PhyUpdateBits (Dsi, PART_ANALOG, 0x01, BIT2, 0);
  /* Reset digital */
  PhyUpdateBits (Dsi, PART_DIGITAL, 0x00, BIT0, 0);
  MicroSecondDelay (1);
  PhyUpdateBits (Dsi, PART_DIGITAL, 0x00, BIT0, BIT0);

  TxByteClkHs  = PllRate / 8;
  TTxByteClkHs = DivU64x64Remainder (1000000000000ULL, TxByteClkHs, NULL);
  EscClkDiv    = DivRoundUp64 (TxByteClkHs, 20000000);
  TxClkEsc     = DivU64x64Remainder (TxByteClkHs, EscClkDiv, NULL);
  TTxClkEsc    = DivU64x64Remainder (1000000000000ULL, TxClkEsc, NULL);

  HsExit  = (UINT32)DivRoundUp64 (CfgHsExit, TTxByteClkHs);
  ClkPost = (UINT32)DivRoundUp64 (CfgClkPost, TTxByteClkHs);
  ClkPre  = (UINT32)DivRoundUp64 (CfgClkPre, 8);
  TaGo    = (UINT32)DivRoundUp64 (CfgTaGo, TTxClkEsc);
  TaSure  = (UINT32)DivRoundUp64 (CfgTaSure, TTxClkEsc);
  TaWait  = (UINT32)DivRoundUp64 (CfgTaGet, TTxClkEsc);
  Wakeup  = 0x3FF;

  for (Index = 0; Index < ARRAY_SIZE (mInnoTiming); Index++) {
    if (PllRate <= mInnoTiming[Index].Rate) {
      break;
    }
  }

  if (Index == ARRAY_SIZE (mInnoTiming)) {
    Index--;
  }

  Timing = &mInnoTiming[Index];

  DEBUG ((DEBUG_INFO, "DSI: D-PHY hs_exit %u clk_post %u clk_pre %u ta_go %u ta_sure %u ta_wait %u, table %lu\n",
          HsExit, ClkPost, ClkPre, TaGo, TaSure, TaWait, Timing->Rate));

  for (Part = PART_CLOCK_LANE; Part <= PART_DATA3_LANE; Part++) {
    HsZero = (Part == PART_CLOCK_LANE) ? Timing->ClkLaneHsZero : Timing->DataLaneHsZero;

    PhyUpdateBits (Dsi, Part, 0x05, 0x3F, Timing->Lpx);
    PhyUpdateBits (Dsi, Part, 0x06, 0x7F, Timing->HsPrepare);
    PhyUpdateBits (Dsi, Part, 0x06, BIT7, (UINT8)(((HsZero >> 6) & 1) << 7));
    PhyUpdateBits (Dsi, Part, 0x07, 0x3F, (UINT8)HsZero);
    PhyUpdateBits (Dsi, Part, 0x08, 0x7F, Timing->HsTrail);
    PhyUpdateBits (Dsi, Part, 0x11, BIT6, (UINT8)(((HsExit >> 5) & 1) << 6));
    PhyUpdateBits (Dsi, Part, 0x09, 0x1F, (UINT8)HsExit);
    PhyUpdateBits (Dsi, Part, 0x10, 0xC0, (UINT8)(((ClkPost >> 4) & 3) << 6));
    PhyUpdateBits (Dsi, Part, 0x0a, 0x0F, (UINT8)ClkPost);
    PhyUpdateBits (Dsi, Part, 0x0e, 0x0F, (UINT8)ClkPre);
    PhyUpdateBits (Dsi, Part, 0x0c, 0x03, (UINT8)(Wakeup >> 8));
    PhyUpdateBits (Dsi, Part, 0x0d, 0xFF, (UINT8)Wakeup);
    PhyUpdateBits (Dsi, Part, 0x10, 0x3F, (UINT8)TaGo);
    PhyUpdateBits (Dsi, Part, 0x11, 0x3F, (UINT8)TaSure);
    PhyUpdateBits (Dsi, Part, 0x12, 0x3F, (UINT8)TaWait);
  }

  /* Enable lanes on the analog part: clock + max_lanes (4) of rk3568 */
  PhyUpdateBits (Dsi, PART_ANALOG, 0x00, 0x7C, BIT6 | BIT5 | BIT4 | BIT3 | BIT2);
}

STATIC
UINT32
DsiHcomponentLbcc (
  IN DW_DSI  *Dsi,
  IN UINT32  Hcomponent
  )
{
  CONST DSI_PANEL_INFO  *P = Dsi->Panel;
  UINT64                Lbcc;
  UINT64                Rem;
  UINT32                Min;

  if (P->ModeFlags & MIPI_DSI_MODE_VIDEO_BURST) {
    Lbcc = (UINT64)Hcomponent * Dsi->LaneMbps * 1000 / 8;
  } else {
    Lbcc = DivU64x64Remainder ((UINT64)Hcomponent * P->PixelClockKHz * P->Bpp, P->Lanes * 8, NULL);
  }

  Lbcc = DivU64x64Remainder (Lbcc, P->PixelClockKHz, &Rem);
  if (Rem != 0) {
    Lbcc++;
  }

  Min = mMinimumLbcc[P->Lanes - 1];
  return (Lbcc < Min) ? Min : (UINT32)Lbcc;
}

STATIC
VOID
DsiSetMode (
  IN DW_DSI   *Dsi,
  IN BOOLEAN  Video
  )
{
  UINT32  Val;

  DsiWrite (Dsi, DSI_PWR_UP, 0);
  if (Video) {
    DsiWrite (Dsi, DSI_MODE_CFG, ENABLE_VIDEO_MODE);
    Val = ENABLE_LOW_POWER;
    if (Dsi->Panel->ModeFlags & MIPI_DSI_MODE_VIDEO_BURST) {
      Val |= VID_MODE_TYPE_BURST;
    } else if (Dsi->Panel->ModeFlags & MIPI_DSI_MODE_VIDEO_SYNC_PULSE) {
      Val |= VID_MODE_TYPE_NON_BURST_SYNC_PULSES;
    } else {
      Val |= VID_MODE_TYPE_NON_BURST_SYNC_EVENTS;
    }

    DsiWrite (Dsi, DSI_VID_MODE_CFG, Val);
  } else {
    DsiWrite (Dsi, DSI_MODE_CFG, ENABLE_CMD_MODE);
  }

  Val = PHY_TXREQUESTCLKHS;
  if (Dsi->Panel->ModeFlags & MIPI_DSI_CLOCK_NON_CONTINUOUS) {
    Val |= AUTO_CLKLANE_CTRL;
  }

  DsiWrite (Dsi, DSI_LPCLK_CTRL, Val);
  DsiWrite (Dsi, DSI_PWR_UP, POWERUP);
}

/*
 * mipi_dsi_dcs_write_buffer() through dw_mipi_dsi_host_transfer():
 * message config for LPM, payload into the FIFO, then the header.
 */
STATIC
EFI_STATUS
EFIAPI
DsiDcsWrite (
  IN VOID         *Context,
  IN CONST UINT8  *Data,
  IN UINTN        Length
  )
{
  DW_DSI  *Dsi = Context;
  UINT32  Header;
  UINT32  Word;
  UINTN   Index;
  UINTN   Chunk;
  BOOLEAN Lpm;

  if ((Data == NULL) || (Length == 0) || (Length > 0xFFFF)) {
    return EFI_INVALID_PARAMETER;
  }

  Lpm = (Dsi->Panel->ModeFlags & MIPI_DSI_MODE_LPM) != 0;

  DsiWrite (Dsi, DSI_DPI_LP_CMD_TIM, (16U << 16) | 4U);
  DsiWrite (Dsi, DSI_CMD_MODE_CFG, Lpm ? CMD_MODE_ALL_LP : 0);
  if (Lpm) {
    MmioOr32 (Dsi->Host + DSI_VID_MODE_CFG, ENABLE_LOW_POWER_CMD);
  } else {
    MmioAnd32 (Dsi->Host + DSI_VID_MODE_CFG, ~ENABLE_LOW_POWER_CMD);
  }

  if (Length == 1) {
    Header = MIPI_DSI_DCS_SHORT_WRITE | ((UINT32)Data[0] << 8);
  } else if (Length == 2) {
    Header = MIPI_DSI_DCS_SHORT_WRITE_PARAM | ((UINT32)Data[0] << 8) | ((UINT32)Data[1] << 16);
  } else {
    Header = MIPI_DSI_DCS_LONG_WRITE | ((UINT32)(Length & 0xFF) << 8) | ((UINT32)(Length >> 8) << 16);
    for (Index = 0; Index < Length; Index += 4) {
      Chunk = MIN (4, Length - Index);
      Word  = 0;
      CopyMem (&Word, &Data[Index], Chunk);
      DsiWrite (Dsi, DSI_GEN_PLD_DATA, Word);
      if (!DsiPoll (Dsi, DSI_CMD_PKT_STATUS, GEN_PLD_W_FULL, 0, 20000)) {
        DEBUG ((DEBUG_ERROR, "DSI: payload FIFO stuck full\n"));
        return EFI_TIMEOUT;
      }
    }
  }

  if (!DsiPoll (Dsi, DSI_CMD_PKT_STATUS, GEN_CMD_FULL, 0, 20000)) {
    DEBUG ((DEBUG_ERROR, "DSI: command FIFO stuck full\n"));
    return EFI_TIMEOUT;
  }

  DsiWrite (Dsi, DSI_GEN_HDR, Header);

  if (!DsiPoll (Dsi, DSI_CMD_PKT_STATUS, GEN_CMD_EMPTY | GEN_PLD_W_EMPTY, GEN_CMD_EMPTY | GEN_PLD_W_EMPTY, 20000)) {
    DEBUG ((DEBUG_ERROR, "DSI: command 0x%02x (%u bytes) not sent\n", Data[0], Length));
    return EFI_TIMEOUT;
  }

  return EFI_SUCCESS;
}

/*
 * VPLL to the panel's rate, DCLK_VOPn = VPLL / n, and the gates and
 * reference clock of the DSI host and its D-PHY.
 */
VOID
DsiSetupClocks (
  IN CONST DSI_PANEL_INFO  *Panel
  )
{
  UINT32  Div;
  UINT8   Vp = Panel->VideoPort;
  UINT8   Dsi = Panel->DsiIndex;

  if (Panel->VpllRate != 0) {
    CruSetVpllRate (Panel->VpllRate);
  }

  Div = (Panel->VpllRate + Panel->PixelClockKHz * 1000 / 2) / (Panel->PixelClockKHz * 1000);
  if (Div == 0) {
    Div = 1;
  }

  DEBUG ((DEBUG_INFO, "DSI: VPLL %lu Hz, DCLK_VOP%u = VPLL / %u\n", CruGetVpllRate (), Vp, Div));

  MmioWrite32 (CRU_CLKSEL_CON (39 + Vp),
               (0x3U << (DCLK_VOP_SEL_SHIFT + 16)) | (0xFFU << 16) |
               (DCLK_VOP_SEL_VPLL << DCLK_VOP_SEL_SHIFT) | (Div - 1));
  CruEnableClock (20, (UINT8)(10 + Vp));          /* DCLK_VOPn */
  CruEnableClock (20, 8);                         /* ACLK_VOP */
  CruEnableClock (20, 9);                         /* HCLK_VOP */
  CruEnableClock (21, (UINT8)(6 + Dsi));          /* PCLK_DSITX_n */
  CruEnableClock (33, (UINT8)(14 + Dsi));         /* PCLK_MIPIDSIPHYn */
  PmuCruEnableClock (2, (UINT8)(3 + Dsi));        /* XIN_OSC0_MIPIDSIPHYn_G */
  /* CLK_MIPIDSIPHYn_REF from xin_osc0_mipidsiphyn_g (24 MHz) */
  MmioWrite32 (PMUCRU_CLKSEL_CON (8), (1U << (2 + Dsi + 16)) | (1U << (2 + Dsi)));
}

EFI_STATUS
DsiEnable (
  IN CONST DSI_PANEL_INFO  *Panel
  )
{
  DW_DSI      Dsi;
  UINT32      HTotal, HSync, HBackPorch;
  UINT32      MpClk, EscDiv, Version, Val;
  UINT64      HsClkRate;
  UINTN       Index;
  EFI_STATUS  Status;

  if ((Panel->Lanes == 0) || (Panel->Lanes > 4) || (Panel->Bpp != 24)) {
    return EFI_UNSUPPORTED;
  }

  Dsi.Host  = DSI_BASE (Panel->DsiIndex);
  Dsi.Phy   = DSI_DPHY_BASE (Panel->DsiIndex);
  Dsi.Panel = Panel;

  /* GRF lane configuration */
  MmioWrite32 (GRF_VO_CON (2 + Panel->DsiIndex), GRF_DSI_LANECFG1_MASK << 16);

  /*
   * dw_mipi_dsi_get_lane_mbps (Rockchip, external PHY): the host is told
   * mpclk * bpp / lanes * 10 / 8 with mpclk rounded up to MHz, the PHY gets
   * the default D-PHY config for pixel clock * 10 / 8.
   */
  MpClk         = (Panel->PixelClockKHz + 999) / 1000;
  Dsi.LaneMbps  = MpClk * (Panel->Bpp / Panel->Lanes) * 10 / 8;
  HsClkRate     = DivU64x64Remainder ((UINT64)Panel->PixelClockKHz * 1000 * 10 / 8 * Panel->Bpp, Panel->Lanes, NULL);

  Version = DsiRead (&Dsi, DSI_VERSION) & VERSION_MASK;
  DEBUG ((DEBUG_INFO, "DSI%u: version 0x%08x, %u lanes, lane %u Mbps, D-PHY %lu Hz\n",
          Panel->DsiIndex, Version, Panel->Lanes, Dsi.LaneMbps, HsClkRate));

  /* dw_mipi_dsi_init */
  EscDiv = (Dsi.LaneMbps >> 3) / 20 + 1;
  DsiWrite (&Dsi, DSI_PWR_UP, 0);
  DsiWrite (&Dsi, DSI_CLKMGR_CFG, EscDiv & 0xFF);

  /* dw_mipi_dsi_dpi_config */
  DsiWrite (&Dsi, DSI_DPI_VCID, 0);
  DsiWrite (&Dsi, DSI_DPI_COLOR_CODING, DPI_COLOR_CODING_24BIT);
  Val = 0;
  if (Panel->VSyncActiveLow) {
    Val |= VSYNC_ACTIVE_LOW;
  }

  if (Panel->HSyncActiveLow) {
    Val |= HSYNC_ACTIVE_LOW;
  }

  DsiWrite (&Dsi, DSI_DPI_CFG_POL, Val);

  /* dw_mipi_dsi_packet_handler_config */
  Val = CRC_RX_EN | ECC_RX_EN | BTA_EN | EOTP_TX_EN;
  if (Panel->ModeFlags & MIPI_DSI_MODE_NO_EOT_PACKET) {
    Val &= ~EOTP_TX_EN;
  }

  DsiWrite (&Dsi, DSI_PCKHDL_CFG, Val);

  /* dw_mipi_dsi_video_mode_config */
  Val = ENABLE_LOW_POWER;
  if (Panel->ModeFlags & MIPI_DSI_MODE_VIDEO_BURST) {
    Val |= VID_MODE_TYPE_BURST;
  } else if (Panel->ModeFlags & MIPI_DSI_MODE_VIDEO_SYNC_PULSE) {
    Val |= VID_MODE_TYPE_NON_BURST_SYNC_PULSES;
  } else {
    Val |= VID_MODE_TYPE_NON_BURST_SYNC_EVENTS;
  }

  DsiWrite (&Dsi, DSI_VID_MODE_CFG, Val);

  /* dw_mipi_dsi_video_packet_config */
  DsiWrite (&Dsi, DSI_VID_PKT_SIZE, Panel->HActive & 0x3FFF);

  /* dw_mipi_dsi_command_mode_config */
  DsiWrite (&Dsi, DSI_TO_CNT_CFG, 0);
  DsiWrite (&Dsi, DSI_BTA_TO_CNT, 0xd00);
  DsiWrite (&Dsi, DSI_MODE_CFG, ENABLE_CMD_MODE);

  /* dw_mipi_dsi_line_timer_config */
  HSync      = Panel->HSync;
  HBackPorch = Panel->HBackPorch;
  HTotal     = Panel->HActive + Panel->HFrontPorch + HSync + HBackPorch;
  DsiWrite (&Dsi, DSI_VID_HLINE_TIME, DsiHcomponentLbcc (&Dsi, HTotal));
  DsiWrite (&Dsi, DSI_VID_HSA_TIME, DsiHcomponentLbcc (&Dsi, HSync));
  DsiWrite (&Dsi, DSI_VID_HBP_TIME, DsiHcomponentLbcc (&Dsi, HBackPorch));

  /* dw_mipi_dsi_vertical_timing_config */
  DsiWrite (&Dsi, DSI_VID_VACTIVE_LINES, Panel->VActive);
  DsiWrite (&Dsi, DSI_VID_VSA_LINES, Panel->VSync);
  DsiWrite (&Dsi, DSI_VID_VFP_LINES, Panel->VFrontPorch);
  DsiWrite (&Dsi, DSI_VID_VBP_LINES, Panel->VBackPorch);

  /* dw_mipi_dsi_dphy_init */
  DsiWrite (&Dsi, DSI_PHY_RSTZ, 0);
  DsiWrite (&Dsi, DSI_PHY_TST_CTRL0, 0);
  DsiWrite (&Dsi, DSI_PHY_TST_CTRL0, PHY_TESTCLR);
  DsiWrite (&Dsi, DSI_PHY_TST_CTRL0, 0);

  /* dw_mipi_dsi_dphy_timing_config */
  for (Index = 0; Index < ARRAY_SIZE (mHstt); Index++) {
    if (Dsi.LaneMbps < mHstt[Index].MaxMbps) {
      break;
    }
  }

  if (Index == ARRAY_SIZE (mHstt)) {
    Index--;
  }

  if (Version >= HWVER_131) {
    DsiWrite (&Dsi, DSI_PHY_TMR_CFG, ((UINT32)(mHstt[Index].DataHs2Lp & 0x3FF) << 16) |
                                     (mHstt[Index].DataLp2Hs & 0x3FF));
    DsiWrite (&Dsi, DSI_PHY_TMR_RD_CFG, 10000 & 0x7FFF);
  } else {
    DsiWrite (&Dsi, DSI_PHY_TMR_CFG, ((UINT32)(mHstt[Index].DataHs2Lp & 0xFF) << 24) |
                                     ((UINT32)(mHstt[Index].DataLp2Hs & 0xFF) << 16) |
                                     (10000 & 0x7FFF));
  }

  DsiWrite (&Dsi, DSI_PHY_TMR_LPCLK_CFG, ((UINT32)(mHstt[Index].ClkHs2Lp & 0x3FF) << 16) |
                                         (mHstt[Index].ClkLp2Hs & 0x3FF));

  /* dw_mipi_dsi_dphy_interface_config */
  DsiWrite (&Dsi, DSI_PHY_IF_CFG, (0x20U << 8) | ((Panel->Lanes - 1) & 0x3));

  /* dw_mipi_dsi_clear_err */
  DsiRead (&Dsi, DSI_INT_ST0);
  DsiRead (&Dsi, DSI_INT_ST1);
  DsiWrite (&Dsi, DSI_INT_MSK0, 0);
  DsiWrite (&Dsi, DSI_INT_MSK1, 0);

  /* dw_mipi_dsi_dphy_enable: Linux only logs a missing lock here */
  DsiWrite (&Dsi, DSI_PHY_RSTZ, PHY_ENFORCEPLL | PHY_ENABLECLK | PHY_UNRSTZ | PHY_UNSHUTDOWNZ);
  if (!DsiPoll (&Dsi, DSI_PHY_STATUS, PHY_LOCK, PHY_LOCK, 10000)) {
    DEBUG ((DEBUG_INFO, "DSI: no PHY lock yet\n"));
  }

  if (!DsiPoll (&Dsi, DSI_PHY_STATUS, PHY_STOP_STATE_CLK_LANE, PHY_STOP_STATE_CLK_LANE, 10000)) {
    DEBUG ((DEBUG_INFO, "DSI: clock lane not in stop state yet\n"));
  }

  /* dw_mipi_dsi_wait_for_two_frames */
  MicroSecondDelay (40 * 1000);

  /* Command mode for the panel's prepare */
  DsiSetMode (&Dsi, FALSE);

  /* phy_ops->power_on: the Innosilicon D-PHY */
  InnoDphyPowerOn (&Dsi, HsClkRate);

  DEBUG ((DEBUG_INFO, "DSI: PHY status 0x%08x\n", DsiRead (&Dsi, DSI_PHY_STATUS)));

  Status = DsiPanelPrepare (DsiDcsWrite, &Dsi);
  DEBUG ((DEBUG_INFO, "DSI: panel prepare %r, INT_ST0 0x%x INT_ST1 0x%x\n",
          Status, DsiRead (&Dsi, DSI_INT_ST0), DsiRead (&Dsi, DSI_INT_ST1)));

  /* bridge enable: video mode, then the panel's enable (backlight) */
  DsiSetMode (&Dsi, TRUE);
  DsiPanelEnable ();

  DEBUG ((DEBUG_INFO, "DSI: video mode, PHY status 0x%08x\n", DsiRead (&Dsi, DSI_PHY_STATUS)));

  return Status;
}

/**
  Log the DSI host's video timing, its state and the pixel clock as they
  are now, with Tag.  INT_ST0/INT_ST1 clear on read: they show the errors
  since the last look (INT_ST1 bit 7 dpi_pld_wr_err is a DPI pixel FIFO
  overflow, which leaves the picture shifted sideways).
**/
VOID
DsiLogState (
  IN CONST CHAR8           *Tag,
  IN CONST DSI_PANEL_INFO  *Panel
  )
{
  EFI_PHYSICAL_ADDRESS  Host;

  Host = DSI_BASE (Panel->DsiIndex);
  DEBUG ((
    DEBUG_INFO,
    "DSI%u %a: MODE_CFG 0x%x VID_MODE_CFG 0x%x LPCLK_CTRL 0x%x PKT_SIZE %u HSA %u HBP %u HLINE %u VSA %u VBP %u VFP %u VACTIVE %u PHY_STATUS 0x%x INT_ST0 0x%x INT_ST1 0x%x\n",
    Panel->DsiIndex,
    Tag,
    MmioRead32 (Host + DSI_MODE_CFG),
    MmioRead32 (Host + DSI_VID_MODE_CFG),
    MmioRead32 (Host + DSI_LPCLK_CTRL),
    MmioRead32 (Host + DSI_VID_PKT_SIZE),
    MmioRead32 (Host + DSI_VID_HSA_TIME),
    MmioRead32 (Host + DSI_VID_HBP_TIME),
    MmioRead32 (Host + DSI_VID_HLINE_TIME),
    MmioRead32 (Host + DSI_VID_VSA_LINES),
    MmioRead32 (Host + DSI_VID_VBP_LINES),
    MmioRead32 (Host + DSI_VID_VFP_LINES),
    MmioRead32 (Host + DSI_VID_VACTIVE_LINES),
    MmioRead32 (Host + DSI_PHY_STATUS),
    MmioRead32 (Host + DSI_INT_ST0),
    MmioRead32 (Host + DSI_INT_ST1)
    ));
  DEBUG ((
    DEBUG_INFO,
    "DSI%u %a: VPLL %lu Hz, CRU_CLKSEL_CON%u (DCLK_VOP%u) 0x%08x\n",
    Panel->DsiIndex,
    Tag,
    CruGetVpllRate (),
    39 + Panel->VideoPort,
    Panel->VideoPort,
    MmioRead32 (CRU_CLKSEL_CON (39 + Panel->VideoPort))
    ));
}
