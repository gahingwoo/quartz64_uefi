/** @file
 *
 *  RK3566/RK3568 TSADC: the data registers and the code <-> temperature
 *  conversion, for TsadcDxe and for whatever else reads the temperature
 *  (the overheat notice in PlatformBootManagerLib).
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK356X_TSADC_H__
#define RK356X_TSADC_H__

#include <IndustryStandard/Rk356x.h>

/*
 * Mainline drivers/thermal/rockchip_thermal.c, rk3568_tsadc_data.
 * Two channels: 0 CPU, 1 GPU.
 */
#define TSADC_DATA(chn)             (TSADC_BASE + 0x0020 + (chn) * 4)   /* TSADCV2_DATA */
#define TSADC_DATA_MASK             0xFFF                   /* TSADCV2_DATA_MASK */
#define TSADC_CHANNELS              2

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
STATIC inline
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
STATIC inline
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

#endif // RK356X_TSADC_H__
