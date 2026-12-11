/** @file
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/BaseLib.h>
#include <Library/CruLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <IndustryStandard/Rk356x.h>

/*
 * Register layout and values: mainline drivers/thermal/rockchip_thermal.c,
 * rk3568_tsadc_data (rk_tsadcv7_initialize, rk_tsadcv3_control,
 * rk_tsadcv2_get_temp, rk_tsadcv2_tshut_temp, rk_tsadcv2_tshut_mode,
 * rk3568_code_table).  Two channels: 0 CPU, 1 GPU.
 */

/* SYS_GRF (RK3568_GRF_TSADC_CON) */
#define GRF_TSADC_CON               (SYS_GRF + 0x0600)
#define  TSADC_ANA_REG(n)           (1U << (n))
#define  TSADC_TSEN                 BIT8

/* TS-ADC */
#define TSADC_USER_CON              (TSADC_BASE + 0x0000)   /* TSADCV2_USER_CON */
#define  INTER_PD_SOC_SHIFT         6
#define TSADC_AUTO_CON              (TSADC_BASE + 0x0004)   /* TSADCV2_AUTO_CON */
#define  AUTO_EN                    BIT0                    /* TSADCV2_AUTO_EN */
#define  TSADC_Q_SEL                BIT1                    /* TSADCV3_AUTO_Q_SEL_EN */
#define  SRC_EN(chn)                (BIT4 << (chn))         /* TSADCV2_AUTO_SRC_EN */
#define  TSHUT_POLARITY_HIGH        BIT8                    /* TSADCV2_AUTO_TSHUT_POLARITY_HIGH */
#define TSADC_INT_EN                (TSADC_BASE + 0x0008)   /* TSADCV2_INT_EN */
#define  SHUT_2GPIO_SRC_EN(chn)     (BIT4 << (chn))         /* TSADCV2_SHUT_2GPIO_SRC_EN */
#define  SHUT_2CRU_SRC_EN(chn)      (BIT8 << (chn))         /* TSADCV2_SHUT_2CRU_SRC_EN */
#define TSADC_INT_PD                (TSADC_BASE + 0x000C)   /* TSADCV2_INT_PD */
/*
 * [3:0] high-temperature and [7:4] TSHUT status per source; the bits
 * above are not documented in mainline (v2 irq_ack leaves bit 8 alone),
 * so any of [15:0] set counts as "already fired".
 */
#define  INT_PD_STATUS              0xFFFF
#define TSADC_DATA(chn)             (TSADC_BASE + 0x0020 + (chn) * 4)   /* TSADCV2_DATA */
#define TSADC_COMP_INT(chn)         (TSADC_BASE + 0x0030 + (chn) * 4)   /* TSADCV2_COMP_INT */
#define TSADC_COMP_SHUT(chn)        (TSADC_BASE + 0x0040 + (chn) * 4)   /* TSADCV2_COMP_SHUT */
#define TSADC_HIGHT_INT_DEBOUNCE    (TSADC_BASE + 0x0060)
#define TSADC_HIGHT_TSHUT_DEBOUNCE  (TSADC_BASE + 0x0064)
#define TSADC_AUTO_PERIOD           (TSADC_BASE + 0x0068)
#define TSADC_AUTO_PERIOD_HT        (TSADC_BASE + 0x006C)

#define TSADC_DATA_MASK             0xFFF                   /* TSADCV2_DATA_MASK */
#define TSADC_CHANNELS              2

/* CRU_GLB_RST_CON (clk.h RK3568_GLB_RST_CON): logged only, never written */
#define CRU_GLB_RST_CON             (CRU_BASE + 0x00DC)

/*
 * The TSADC's resets, as the mainline DT lists them (resets = SRST_P_TSADC,
 * SRST_TSADC, SRST_TSADCPHY; rk3568-cru.h ids 385, 386, 471, linear:
 * CRU_SOFTRST_CON (id / 16), bit id % 16).
 */
#define SRST_P_TSADC_CON            24
#define SRST_P_TSADC_BIT            1
#define SRST_TSADC_CON              24
#define SRST_TSADC_BIT              2
#define SRST_TSADCPHY_CON           29
#define SRST_TSADCPHY_BIT           7

/*
 * Samples are 1622 TSADC clocks apart (TSADCV5_AUTO_PERIOD_TIME, 2.5 ms
 * at the 700 kHz of CLK_TSADC); a few periods give each channel a value.
 */
#define TSADC_FIRST_SAMPLE_US       20000

/*
 * Before the shutdown is routed to the CRU: 12 periods, three times the
 * HIGHT_TSHUT_DEBOUNCE of 4, so a comparator that would fire has fired.
 */
#define TSADC_SETTLE_US             30000

/* After routing: the status is read again once more than a debounce later */
#define TSADC_RECHECK_US            15000

typedef struct {
  UINT32    Code;
  INT32     Temp;     // millidegrees Celsius
} TSADC_TABLE;

/* rk3568_code_table, ADC_INCREMENT */
STATIC CONST TSADC_TABLE  mRk3568CodeTable[] = {
  { 0,               -40000 },
  { 1584,            -40000 },
  { 1620,            -35000 },
  { 1652,            -30000 },
  { 1688,            -25000 },
  { 1720,            -20000 },
  { 1756,            -15000 },
  { 1788,            -10000 },
  { 1824,            -5000  },
  { 1856,            0      },
  { 1892,            5000   },
  { 1924,            10000  },
  { 1956,            15000  },
  { 1992,            20000  },
  { 2024,            25000  },
  { 2060,            30000  },
  { 2092,            35000  },
  { 2128,            40000  },
  { 2160,            45000  },
  { 2196,            50000  },
  { 2228,            55000  },
  { 2264,            60000  },
  { 2300,            65000  },
  { 2332,            70000  },
  { 2368,            75000  },
  { 2400,            80000  },
  { 2436,            85000  },
  { 2468,            90000  },
  { 2500,            95000  },
  { 2536,            100000 },
  { 2572,            105000 },
  { 2604,            110000 },
  { 2636,            115000 },
  { 2672,            120000 },
  { 2704,            125000 },
  { TSADC_DATA_MASK, 125000 },
};

#define TABLE_LENGTH  (sizeof (mRk3568CodeTable) / sizeof (mRk3568CodeTable[0]))

/**
  rk_tsadcv2_temp_to_code () for an ADC_INCREMENT table: the code for Temp,
  interpolated between the entries around it.  The last entry is not
  used; a temperature outside -40..125 C gives TSADC_DATA_MASK.
**/
STATIC
UINT32
TsadcTempToCode (
  IN INT32  Temp
  )
{
  UINTN  Index;

  if ((Temp < mRk3568CodeTable[0].Temp) || (Temp > mRk3568CodeTable[TABLE_LENGTH - 2].Temp)) {
    return TSADC_DATA_MASK;
  }

  for (Index = 1; Index < TABLE_LENGTH - 1; Index++) {
    if (Temp == mRk3568CodeTable[Index].Temp) {
      return mRk3568CodeTable[Index].Code;
    }

    if (Temp < mRk3568CodeTable[Index].Temp) {
      return mRk3568CodeTable[Index - 1].Code +
             (UINT32)(((mRk3568CodeTable[Index].Code - mRk3568CodeTable[Index - 1].Code) *
                       (UINT32)(Temp - mRk3568CodeTable[Index - 1].Temp)) /
                      (UINT32)(mRk3568CodeTable[Index].Temp - mRk3568CodeTable[Index - 1].Temp));
    }
  }

  return TSADC_DATA_MASK;
}

/**
  rk_tsadcv2_code_to_temp () for an ADC_INCREMENT table.

  @retval TRUE   *Temp is the temperature, in millidegrees.
  @retval FALSE  The code is below the table (no valid sample yet).
**/
STATIC
BOOLEAN
TsadcCodeToTemp (
  IN  UINT32  Code,
  OUT INT32   *Temp
  )
{
  UINTN  Index;

  Code &= TSADC_DATA_MASK;
  if (Code < mRk3568CodeTable[1].Code) {
    return FALSE;
  }

  for (Index = 2; Index < TABLE_LENGTH; Index++) {
    if (Code <= mRk3568CodeTable[Index].Code) {
      *Temp = mRk3568CodeTable[Index - 1].Temp +
              (INT32)(((UINT32)(mRk3568CodeTable[Index].Temp - mRk3568CodeTable[Index - 1].Temp) *
                       (Code - mRk3568CodeTable[Index - 1].Code)) /
                      (mRk3568CodeTable[Index].Code - mRk3568CodeTable[Index - 1].Code));
      return TRUE;
    }
  }

  return FALSE;
}

/**
  rk_tsadcv7_initialize () with TSHUT_LOW_ACTIVE: AUTO_CON is written as 0,
  so no channel compares against anything until its COMP_SHUT is set.
**/
STATIC
VOID
TsadcInitialize (
  VOID
  )
{
  UINT32  Index;

  MmioWrite32 (TSADC_USER_CON, 0x3F << INTER_PD_SOC_SHIFT);
  MmioWrite32 (TSADC_AUTO_PERIOD, 1622);
  MmioWrite32 (TSADC_HIGHT_INT_DEBOUNCE, 4);
  MmioWrite32 (TSADC_AUTO_PERIOD_HT, 1622);
  MmioWrite32 (TSADC_HIGHT_TSHUT_DEBOUNCE, 4);
  MmioWrite32 (TSADC_AUTO_CON, 0);

  MmioWrite32 (GRF_TSADC_CON, (TSADC_TSEN << 16) | TSADC_TSEN);
  MicroSecondDelay (100);
  for (Index = 0; Index <= 2; Index++) {
    MmioWrite32 (GRF_TSADC_CON, (TSADC_ANA_REG (Index) << 16) | TSADC_ANA_REG (Index));
  }

  MicroSecondDelay (200);
}

/**
  rockchip_thermal_reset_controller (): every TSADC register back to its
  reset value, including the status bits in INT_PD.  The GRF TSEN and
  ANA_REG bits are dropped first, so TsadcInitialize () gives the analog
  part the rising edges the RK3568 TRM (18.5) sequence is written for.
**/
STATIC
VOID
TsadcResetController (
  VOID
  )
{
  MmioWrite32 (GRF_TSADC_CON, (TSADC_TSEN | TSADC_ANA_REG (0) | TSADC_ANA_REG (1) | TSADC_ANA_REG (2)) << 16);
  CruAssertSoftReset (SRST_P_TSADC_CON, SRST_P_TSADC_BIT);
  CruAssertSoftReset (SRST_TSADC_CON, SRST_TSADC_BIT);
  CruAssertSoftReset (SRST_TSADCPHY_CON, SRST_TSADCPHY_BIT);
  MicroSecondDelay (20);
  CruDeassertSoftReset (SRST_P_TSADC_CON, SRST_P_TSADC_BIT);
  CruDeassertSoftReset (SRST_TSADC_CON, SRST_TSADC_BIT);
  CruDeassertSoftReset (SRST_TSADCPHY_CON, SRST_TSADCPHY_BIT);
}

/**
  Read both channels.

  @retval TRUE  Both channels have a valid sample below Threshold.
**/
STATIC
BOOLEAN
TsadcReadBelow (
  IN  INT32   Threshold,
  OUT UINT32  Code[TSADC_CHANNELS],
  OUT INT32   Temp[TSADC_CHANNELS]
  )
{
  UINT32   Chn;
  BOOLEAN  Below;

  Below = TRUE;
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    Code[Chn] = MmioRead32 (TSADC_DATA (Chn)) & TSADC_DATA_MASK;
    Temp[Chn] = 0;
    if (!TsadcCodeToTemp (Code[Chn], &Temp[Chn]) || (Temp[Chn] >= Threshold)) {
      Below = FALSE;
    }
  }

  return Below;
}

/**
  Take the shutdown back off the CRU and say why.  Sampling goes on.
**/
STATIC
VOID
TsadcDisarm (
  IN CONST CHAR8  *Why
  )
{
  UINT32  IntPd;

  IntPd = MmioRead32 (TSADC_INT_PD);
  MmioWrite32 (TSADC_INT_EN, 0);
  DEBUG ((
    DEBUG_ERROR,
    "TSADC: TSHUT NOT armed (%a): INT_PD 0x%x DATA %u %u COMP_SHUT 0x%x 0x%x AUTO_CON 0x%x\n",
    Why,
    IntPd,
    MmioRead32 (TSADC_DATA (0)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_DATA (1)) & TSADC_DATA_MASK,
    MmioRead32 (TSADC_COMP_SHUT (0)),
    MmioRead32 (TSADC_COMP_SHUT (1)),
    MmioRead32 (TSADC_AUTO_CON)
    ));
}

/**
  Hardware thermal shutdown: when a channel reads above the threshold for
  HIGHT_TSHUT_DEBOUNCE samples in a row, the TSADC resets the SoC through
  the CRU, whatever the software is doing.

  CRU mode, not the GPIO mode of the mainline tree (hw-tshut-mode 1, the
  TSHUT pin to the PMIC, active low): the pin is not touched.  Linux's
  driver resets the TSADC at probe and sets its own (GPIO, 95 C); an OS
  without one (Windows) keeps this.

  The sampling done before this (InitializeTsadc ()) runs with SRC_EN set
  and COMP_SHUT at its reset value (0, as far as can be told), so every
  sample is "above" it and the TSHUT condition is already met; routing it
  to the CRU then resets the SoC at once, at any threshold and any
  temperature.  06a4b57 did that and looped at 55 C.  The INT_PD and
  COMP_SHUT values logged with the first temperature line show what the
  sampling left behind.  So, as rockchip_thermal_probe () does it:

   1. rockchip_thermal_reset_controller (): the stale status goes;
   2. rk_tsadcv7_initialize (): AUTO_CON 0, nothing compared;
   3. per channel rk_tsadcv2_tshut_temp (): COMP_SHUT first, then SRC_EN
      (COMP_INT too, the same code: its status is an early warning, its
      interrupt stays off);
   4. rk_tsadcv3_control (true);

  then, which mainline does not do: wait TSADC_SETTLE_US with the shutdown
  not yet routed, and route it (rk_tsadcv2_tshut_mode (TSHUT_MODE_CRU))
  only if both channels read below the threshold and no status bit in
  INT_PD is set.  Otherwise nothing is routed and the reason is logged,
  so a wrong threshold or a wrong sequence can no longer reset the board.
  After routing the status is read once more; if a bit is set by then
  (and the CRU has not acted) the routing is taken off again.
**/
STATIC
VOID
TsadcArmShutdown (
  IN INT32    Threshold,
  IN BOOLEAN  Valid[TSADC_CHANNELS],
  IN INT32    Temp[TSADC_CHANNELS]
  )
{
  UINT32   Code;
  UINT32   IntEn;
  UINT32   IntPd;
  UINT32   AutoCon;
  UINT32   Chn;
  UINT32   Data[TSADC_CHANNELS];
  INT32    Now[TSADC_CHANNELS];
  BOOLEAN  Ok;

  Code = TsadcTempToCode (Threshold);
  if (Code == TSADC_DATA_MASK) {
    DEBUG ((DEBUG_ERROR, "TSADC: TSHUT %d mC is outside the RK3568 table, not armed\n", Threshold));
    return;
  }

  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    if (!Valid[Chn]) {
      DEBUG ((DEBUG_ERROR, "TSADC: channel %u has no valid sample, TSHUT not armed\n", Chn));
      return;
    }

    if (Temp[Chn] >= Threshold) {
      DEBUG ((DEBUG_ERROR, "TSADC: channel %u reads %d mC, at or above TSHUT %d mC; not armed\n",
              Chn, Temp[Chn], Threshold));
      return;
    }
  }

  TsadcResetController ();
  TsadcInitialize ();

  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    MmioWrite32 (TSADC_COMP_INT (Chn), Code);
    MmioWrite32 (TSADC_COMP_SHUT (Chn), Code);
    MmioOr32 (TSADC_AUTO_CON, SRC_EN (Chn));
  }

  MmioOr32 (TSADC_AUTO_CON, AUTO_EN | TSADC_Q_SEL);

  //
  // The shutdown is not routed yet: let the comparators run.
  //
  MicroSecondDelay (TSADC_SETTLE_US);
  IntPd = MmioRead32 (TSADC_INT_PD);
  if ((IntPd & INT_PD_STATUS) != 0) {
    TsadcDisarm ("status set before routing");
    return;
  }

  if (!TsadcReadBelow (Threshold, Data, Now)) {
    TsadcDisarm ("a channel is invalid or not below the threshold");
    return;
  }

  // rk_tsadcv2_tshut_mode (chn, TSHUT_MODE_CRU)
  IntEn = MmioRead32 (TSADC_INT_EN);
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    IntEn &= ~SHUT_2GPIO_SRC_EN (Chn);
    IntEn |= SHUT_2CRU_SRC_EN (Chn);
  }

  MmioWrite32 (TSADC_INT_EN, IntEn);

  MicroSecondDelay (TSADC_RECHECK_US);
  IntPd = MmioRead32 (TSADC_INT_PD);
  if ((IntPd & INT_PD_STATUS) != 0) {
    TsadcDisarm ("status set after routing");
    return;
  }

  //
  // Read back.
  //
  IntEn   = MmioRead32 (TSADC_INT_EN);
  AutoCon = MmioRead32 (TSADC_AUTO_CON);
  Ok      = ((AutoCon & (AUTO_EN | TSADC_Q_SEL)) == (AUTO_EN | TSADC_Q_SEL));
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    Ok = Ok &&
         ((MmioRead32 (TSADC_COMP_SHUT (Chn)) & TSADC_DATA_MASK) == Code) &&
         ((AutoCon & SRC_EN (Chn)) != 0) &&
         ((IntEn & SHUT_2CRU_SRC_EN (Chn)) != 0) &&
         ((IntEn & SHUT_2GPIO_SRC_EN (Chn)) == 0);
  }

  DEBUG ((
    Ok ? DEBUG_INFO : DEBUG_ERROR,
    "TSADC: TSHUT %a: %d mC (code %u) on CPU and GPU, CRU reset; now %d %d mC; COMP_SHUT 0x%x 0x%x "
    "INT_EN 0x%x INT_PD 0x%x AUTO_CON 0x%x HIGHT_TSHUT_DEBOUNCE %u CRU_GLB_RST_CON 0x%x\n",
    Ok ? "armed" : "NOT as written",
    Threshold,
    Code,
    Now[0],
    Now[1],
    MmioRead32 (TSADC_COMP_SHUT (0)),
    MmioRead32 (TSADC_COMP_SHUT (1)),
    IntEn,
    IntPd,
    AutoCon,
    MmioRead32 (TSADC_HIGHT_TSHUT_DEBOUNCE),
    MmioRead32 (CRU_GLB_RST_CON)
    ));
}

EFI_STATUS
EFIAPI
InitializeTsadc (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  UINT32   Index;
  UINT32   Code[TSADC_CHANNELS];
  INT32    Temp[TSADC_CHANNELS];
  BOOLEAN  Valid[TSADC_CHANNELS];
  INT32    Threshold;

  //
  // Sampling only.  COMP_SHUT keeps its reset value here, so the TSHUT
  // status may get set; harmless while nothing routes it (INT_EN 0), and
  // logged below.  Arming starts again from a controller reset.
  //
  TsadcInitialize ();
  MmioOr32 (TSADC_AUTO_CON, SRC_EN (0) | SRC_EN (1));
  MmioOr32 (TSADC_AUTO_CON, AUTO_EN | TSADC_Q_SEL);

  //
  // The temperature now, as Linux's get_temp reads it.
  //
  MicroSecondDelay (TSADC_FIRST_SAMPLE_US);
  for (Index = 0; Index < TSADC_CHANNELS; Index++) {
    Code[Index]  = MmioRead32 (TSADC_DATA (Index)) & TSADC_DATA_MASK;
    Temp[Index]  = 0;
    Valid[Index] = TsadcCodeToTemp (Code[Index], &Temp[Index]);
  }

  DEBUG ((DEBUG_INFO, "TSADC: CPU %d mC (code %u%a), GPU %d mC (code %u%a); INT_PD 0x%x COMP_SHUT 0x%x 0x%x INT_EN 0x%x\n",
          Temp[0], Code[0], Valid[0] ? "" : ", invalid",
          Temp[1], Code[1], Valid[1] ? "" : ", invalid",
          MmioRead32 (TSADC_INT_PD),
          MmioRead32 (TSADC_COMP_SHUT (0)),
          MmioRead32 (TSADC_COMP_SHUT (1)),
          MmioRead32 (TSADC_INT_EN)));

  Threshold = (INT32)PcdGet32 (PcdTsadcTshutTemp);
  if (Threshold == 0) {
    DEBUG ((DEBUG_INFO, "TSADC: no hardware thermal shutdown (PcdTsadcTshutTemp 0)\n"));
    return EFI_SUCCESS;
  }

  TsadcArmShutdown (Threshold, Valid, Temp);

  return EFI_SUCCESS;
}
