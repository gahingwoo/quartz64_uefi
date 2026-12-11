/** @file
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/BaseLib.h>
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
#define TSADC_DATA(chn)             (TSADC_BASE + 0x0020 + (chn) * 4)   /* TSADCV2_DATA */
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
 * Samples are 1622 TSADC clocks apart (TSADCV5_AUTO_PERIOD_TIME, 2.5 ms
 * at the 700 kHz of CLK_TSADC); a few periods give each channel a value.
 */
#define TSADC_FIRST_SAMPLE_US       20000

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
  Hardware thermal shutdown: when a channel reads above the threshold for
  HIGHT_TSHUT_DEBOUNCE samples in a row, the TSADC resets the SoC through
  the CRU, whatever the software is doing.

  CRU mode, not the GPIO mode of the mainline tree (hw-tshut-mode 1, the
  TSHUT pin to the PMIC, active low): the pin is not touched, so a wrong
  pin setup cannot hold the board in reset or power it off at every boot.
  Programmed as rockchip_thermal_probe () does it: the sampling off, then
  per channel rk_tsadcv2_tshut_mode () and rk_tsadcv2_tshut_temp (), then
  rk_tsadcv3_control () on.  Linux's driver resets the TSADC at probe and
  sets its own (GPIO, 95 C); an OS without one (Windows) keeps this.

  Not armed when a channel has no valid sample or already reads at or
  above the threshold: the reset would come at once, on every boot.
**/
STATIC
VOID
TsadcArmShutdown (
  IN INT32  Threshold,
  IN BOOLEAN  Valid[TSADC_CHANNELS],
  IN INT32  Temp[TSADC_CHANNELS]
  )
{
  UINT32   Code;
  UINT32   IntEn;
  UINT32   AutoCon;
  UINT32   Chn;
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

  MmioAnd32 (TSADC_AUTO_CON, ~(UINT32)AUTO_EN);

  IntEn = MmioRead32 (TSADC_INT_EN);
  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    // rk_tsadcv2_tshut_mode (chn, TSHUT_MODE_CRU)
    IntEn &= ~SHUT_2GPIO_SRC_EN (Chn);
    IntEn |= SHUT_2CRU_SRC_EN (Chn);
  }

  MmioWrite32 (TSADC_INT_EN, IntEn);

  for (Chn = 0; Chn < TSADC_CHANNELS; Chn++) {
    // rk_tsadcv2_tshut_temp (chn)
    MmioWrite32 (TSADC_COMP_SHUT (Chn), Code);
    MmioOr32 (TSADC_AUTO_CON, SRC_EN (Chn));
  }

  // rk_tsadcv3_control (enable)
  MmioOr32 (TSADC_AUTO_CON, AUTO_EN | TSADC_Q_SEL);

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
    "TSADC: TSHUT %a: %d mC (code %u) on CPU and GPU, CRU reset; COMP_SHUT 0x%x 0x%x INT_EN 0x%x AUTO_CON 0x%x "
    "HIGHT_TSHUT_DEBOUNCE %u CRU_GLB_RST_CON 0x%x\n",
    Ok ? "armed" : "NOT as written",
    Threshold,
    Code,
    MmioRead32 (TSADC_COMP_SHUT (0)),
    MmioRead32 (TSADC_COMP_SHUT (1)),
    IntEn,
    AutoCon,
    MmioRead32 (TSADC_HIGHT_TSHUT_DEBOUNCE),
    MmioRead32 (CRU_GLB_RST_CON)
    ));
}

EFI_STATUS
EFIAPI
InitializeTsadc (
    IN EFI_HANDLE            ImageHandle,
    IN EFI_SYSTEM_TABLE      *SystemTable
    )
{
    UINT32   Index;
    UINT32   Code[TSADC_CHANNELS];
    INT32    Temp[TSADC_CHANNELS];
    BOOLEAN  Valid[TSADC_CHANNELS];
    INT32    Threshold;

    MmioWrite32 (TSADC_USER_CON, 0x3F << INTER_PD_SOC_SHIFT);
    MmioWrite32 (TSADC_AUTO_PERIOD, 1622);
    MmioWrite32 (TSADC_AUTO_PERIOD_HT, 1622);
    MmioWrite32 (TSADC_HIGHT_INT_DEBOUNCE, 4);
    MmioWrite32 (TSADC_HIGHT_TSHUT_DEBOUNCE, 4);
    MmioWrite32 (TSADC_AUTO_CON, SRC_EN (0) | SRC_EN (1));

    MmioWrite32 (GRF_TSADC_CON, (TSADC_TSEN << 16) | TSADC_TSEN);
    MicroSecondDelay (100);
    for (Index = 0; Index <= 2; Index++) {
        MmioWrite32 (GRF_TSADC_CON, (TSADC_ANA_REG (Index) << 16) | TSADC_ANA_REG (Index));
    }
    MicroSecondDelay (200);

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

    DEBUG ((DEBUG_INFO, "TSADC: CPU %d mC (code %u%a), GPU %d mC (code %u%a)\n",
            Temp[0], Code[0], Valid[0] ? "" : ", invalid",
            Temp[1], Code[1], Valid[1] ? "" : ", invalid"));

    Threshold = (INT32)PcdGet32 (PcdTsadcTshutTemp);
    if (Threshold == 0) {
        DEBUG ((DEBUG_INFO, "TSADC: no hardware thermal shutdown (PcdTsadcTshutTemp 0)\n"));
        return EFI_SUCCESS;
    }

    TsadcArmShutdown (Threshold, Valid, Temp);

    return EFI_SUCCESS;
}
