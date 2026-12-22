/** @file
 *
 *  The TaishanPi 1M's 40-pin header for an OS with no pin or clock driver
 *  of its own (Windows with woa-rockchip's rk3xuart, rk3xgpio, rk3xi2c,
 *  rk3xspi and rkpwm). Each part follows a setup option, all off by default
 *  (Platform Configuration > 40-pin header):
 *
 *    PcdPin40Uart     Pin40Uart.asl     "RKUART40"  UART3
 *    PcdPin40RhProxy  Pin40RhProxy.asl  "RKRHPX  "  GPIO, I2C2, I2C3, SPI3
 *    PcdPin40Pwm      Pin40Pwm.asl      "RKPWM40 "  PWM8, 9, 14, 15
 *
 *  With all three off no register is written and no table is installed.
 *
 *  Pins (pinctrl rk3568-pinctrl.dtsi, routes pinctrl-rockchip.c
 *  rk3568_mux_route_data):
 *
 *    uart3m1  GPIO3_B7 TX, C0 RX       function 4, GRF 0x30c bit 12 = 1
 *    i2c2m0   GPIO0_B5 SCL, B6 SDA     function 1, GRF 0x300 bit 14 = 0
 *    i2c3m1   GPIO3_B5 SCL, B6 SDA     function 4, GRF 0x304 bit 0 = 1
 *    spi3m1   GPIO4_C2 CLK, C3 MOSI, C5 MISO, C6 CS0
 *                                      function 2, GRF 0x30c bit 6 = 1
 *    pwm8m0   GPIO3_B1                 function 5, GRF 0x304 bit 14 = 0
 *    pwm9m0   GPIO3_B2                 function 5, GRF 0x308 bit 0 = 0
 *    pwm14m0  GPIO3_C4                 function 1, GRF 0x308 bit 10 = 0
 *    pwm15m0  GPIO3_C5                 function 1, GRF 0x308 bit 12 = 0
 *
 *  Clocks (clk-rk3568.c; reset n is CRU_SOFTRST_CON(n / 16) bit n % 16):
 *
 *    UART3  gates 28.4, 28.7; CLKSEL56[13:12] = 2, xin24m; resets 402, 403
 *    I2C2   gates 30.2, 30.3; resets 356, 357. clk_i2c (gate 32.10,
 *    I2C3   gates 30.4, 30.5; resets 358, 359.  CLKSEL71[9:8] = 0, 200 MHz)
 *           is shared with the screen's I2C1 and gets the value
 *           BoardInitTouch gives it.
 *    SPI3   gates 31.0, 31.1; CLKSEL72[7:6] = 0, 200 MHz; resets 380, 381
 *    PWM2   gates 31.13, 31.14; CLKSEL72[11:10] = 1, xin24m; resets 370, 371
 *    PWM3   gates 32.0, 32.1; CLKSEL72[13:12] = 1, xin24m; resets 372, 373
 *           (the DT's pwm8..11 and pwm12..15 blocks)
 *
 *  Not run on a board yet.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CruLib.h>
#include <Library/DebugLib.h>
#include <Library/GpioLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <IndustryStandard/Rk356x.h>
#include <IndustryStandard/Rk356xCru.h>

#include "Pin40.h"

#define PIN40_TABLE_UART     SIGNATURE_64 ('R', 'K', 'U', 'A', 'R', 'T', '4', '0')
#define PIN40_TABLE_RHPROXY  SIGNATURE_64 ('R', 'K', 'R', 'H', 'P', 'X', ' ', ' ')
#define PIN40_TABLE_PWM      SIGNATURE_64 ('R', 'K', 'P', 'W', 'M', '4', '0', ' ')

#define AML_NAME_OP  0x08
#define AML_ZERO_OP  0x00
#define AML_ONE_OP   0x01

/* Write Value to the field Mask of a register with a write mask on top */
#define HIWORD_UPDATE(Mask, Value)  (((UINT32)(Mask) << 16) | (UINT32)(Value))

typedef struct {
  UINT8    Con;
  UINT8    Bit;
} PIN40_CRU_BIT;

STATIC CONST GPIO_IOMUX_CONFIG  mUartPins[] = {
  { "uart3_txm1", 3, GPIO_PIN_PB7, 4, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_DEFAULT },
  { "uart3_rxm1", 3, GPIO_PIN_PC0, 4, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_DEFAULT },
};

STATIC CONST GPIO_IOMUX_CONFIG  mI2cPins[] = {
  { "i2c2_sclm0", 0, GPIO_PIN_PB5, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2c2_sdam0", 0, GPIO_PIN_PB6, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2c3_sclm1", 3, GPIO_PIN_PB5, 4, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2c3_sdam1", 3, GPIO_PIN_PB6, 4, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
};

STATIC CONST GPIO_IOMUX_CONFIG  mSpiPins[] = {
  { "spi3_clkm1",  4, GPIO_PIN_PC2, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "spi3_mosim1", 4, GPIO_PIN_PC3, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "spi3_misom1", 4, GPIO_PIN_PC5, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "spi3_cs0m1",  4, GPIO_PIN_PC6, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
};

STATIC CONST GPIO_IOMUX_CONFIG  mPwmPins[] = {
  { "pwm8_m0",  3, GPIO_PIN_PB1, 5, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "pwm9_m0",  3, GPIO_PIN_PB2, 5, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "pwm14_m0", 3, GPIO_PIN_PC4, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "pwm15_m0", 3, GPIO_PIN_PC5, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
};

/* {GPIO bank, pin}, GPIOs whatever the other options say */
STATIC CONST UINT8  mGpioPins[][2] = {
  { 1, GPIO_PIN_PA4 }, { 3, GPIO_PIN_PA1 }, { 3, GPIO_PIN_PA2 }, { 3, GPIO_PIN_PA3 },
  { 3, GPIO_PIN_PA4 }, { 3, GPIO_PIN_PA5 }, { 3, GPIO_PIN_PA6 }, { 3, GPIO_PIN_PA7 },
  { 3, GPIO_PIN_PB0 }, { 3, GPIO_PIN_PC2 }, { 3, GPIO_PIN_PC3 }, { 0, GPIO_PIN_PB7 },
  { 3, GPIO_PIN_PB3 }, { 3, GPIO_PIN_PB4 },
};

STATIC CONST PIN40_CRU_BIT  mUartGates[]  = { { 28, 4 }, { 28, 7 } };
STATIC CONST PIN40_CRU_BIT  mUartResets[] = { { 25, 2 }, { 25, 3 } };
STATIC CONST PIN40_CRU_BIT  mBusGates[]   = {
  { 30, 2 }, { 30, 3 }, { 30, 4 }, { 30, 5 }, { 32, 10 }, { 31, 0 }, { 31, 1 }
};
STATIC CONST PIN40_CRU_BIT  mBusResets[]  = {
  { 22, 4 }, { 22, 5 }, { 22, 6 }, { 22, 7 }, { 23, 12 }, { 23, 13 }
};
STATIC CONST PIN40_CRU_BIT  mPwmGates[]   = { { 31, 13 }, { 31, 14 }, { 32, 0 }, { 32, 1 } };
STATIC CONST PIN40_CRU_BIT  mPwmResets[]  = { { 23, 2 }, { 23, 3 }, { 23, 4 }, { 23, 5 } };

STATIC
VOID
Pin40ClocksOn (
  IN CONST PIN40_CRU_BIT  *Gates,
  IN UINTN                GateCount,
  IN CONST PIN40_CRU_BIT  *Resets,
  IN UINTN                ResetCount
  )
{
  UINTN  Index;

  for (Index = 0; Index < GateCount; Index++) {
    CruEnableClock (Gates[Index].Con, Gates[Index].Bit);
  }

  for (Index = 0; Index < ResetCount; Index++) {
    CruDeassertSoftReset (Resets[Index].Con, Resets[Index].Bit);
  }
}

/*
 * Turn the one "Name (Name4, Zero)" of Table into "Name (Name4, One)". The
 * table's length does not change; its checksum is computed at install.
 */
STATIC
BOOLEAN
Pin40SetFlag (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Table,
  IN     CONST CHAR8                  *Name4
  )
{
  UINT8  *Aml;
  UINTN  Index;

  Aml = (UINT8 *)Table;
  for (Index = sizeof (*Table); Index + 6 <= Table->Length; Index++) {
    if ((Aml[Index] == AML_NAME_OP) &&
        (CompareMem (&Aml[Index + 1], Name4, 4) == 0) &&
        (Aml[Index + 5] == AML_ZERO_OP))
    {
      Aml[Index + 5] = AML_ONE_OP;
      return TRUE;
    }
  }

  return FALSE;
}

BOOLEAN
Pin40CheckTable (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Table
  )
{
  if (!FixedPcdGetBool (PcdPin40Supported) ||
      (Table->Signature != EFI_ACPI_6_0_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE))
  {
    return TRUE;
  }

  switch (ReadUnaligned64 ((CONST UINT64 *)&Table->OemTableId)) {
    case PIN40_TABLE_UART:
      return PcdGet8 (PcdPin40Uart) != 0;

    case PIN40_TABLE_PWM:
      return PcdGet8 (PcdPin40Pwm) != 0;

    case PIN40_TABLE_RHPROXY:
      if (PcdGet8 (PcdPin40RhProxy) == 0) {
        return FALSE;
      }

      //
      // A pin must not be a GPIO and a UART or PWM pin at once: without
      // the edit the table is not installed.
      //
      if (((PcdGet8 (PcdPin40Uart) != 0) && !Pin40SetFlag (Table, "UAON")) ||
          ((PcdGet8 (PcdPin40Pwm) != 0) && !Pin40SetFlag (Table, "PWON")))
      {
        DEBUG ((DEBUG_ERROR, "AcpiPlatform: Pin40: RhProxy table has no UAON/PWON, not installed\n"));
        return FALSE;
      }

      return TRUE;

    default:
      return TRUE;
  }
}

VOID
Pin40Init (
  VOID
  )
{
  UINTN  Index;

  if (!FixedPcdGetBool (PcdPin40Supported)) {
    return;
  }

  if (PcdGet8 (PcdPin40Uart) != 0) {
    MmioWrite32 (CRU_CLKSEL_CON (56), HIWORD_UPDATE (BIT13 | BIT12, BIT13));
    Pin40ClocksOn (mUartGates, ARRAY_SIZE (mUartGates), mUartResets, ARRAY_SIZE (mUartResets));
    MmioWrite32 (SYS_GRF + 0x30C, HIWORD_UPDATE (BIT12, BIT12));
    GpioSetIomuxConfig (mUartPins, ARRAY_SIZE (mUartPins));
    DEBUG ((DEBUG_INFO, "AcpiPlatform: Pin40: UART3 on the header\n"));
  }

  if (PcdGet8 (PcdPin40Pwm) != 0) {
    MmioWrite32 (CRU_CLKSEL_CON (72), HIWORD_UPDATE (BIT13 | BIT12 | BIT11 | BIT10, BIT12 | BIT10));
    Pin40ClocksOn (mPwmGates, ARRAY_SIZE (mPwmGates), mPwmResets, ARRAY_SIZE (mPwmResets));
    MmioWrite32 (SYS_GRF + 0x304, HIWORD_UPDATE (BIT14, 0));
    MmioWrite32 (SYS_GRF + 0x308, HIWORD_UPDATE (BIT12 | BIT10 | BIT0, 0));
    GpioSetIomuxConfig (mPwmPins, ARRAY_SIZE (mPwmPins));
    DEBUG ((DEBUG_INFO, "AcpiPlatform: Pin40: PWM8, 9, 14, 15 on the header\n"));
  }

  if (PcdGet8 (PcdPin40RhProxy) != 0) {
    MmioWrite32 (CRU_CLKSEL_CON (71), HIWORD_UPDATE (BIT9 | BIT8, 0));
    MmioWrite32 (CRU_CLKSEL_CON (72), HIWORD_UPDATE (BIT7 | BIT6, 0));
    Pin40ClocksOn (mBusGates, ARRAY_SIZE (mBusGates), mBusResets, ARRAY_SIZE (mBusResets));
    MmioWrite32 (SYS_GRF + 0x300, HIWORD_UPDATE (BIT14, 0));
    MmioWrite32 (SYS_GRF + 0x304, HIWORD_UPDATE (BIT0, BIT0));
    MmioWrite32 (SYS_GRF + 0x30C, HIWORD_UPDATE (BIT6, BIT6));
    GpioSetIomuxConfig (mI2cPins, ARRAY_SIZE (mI2cPins));
    for (Index = 0; Index < ARRAY_SIZE (mI2cPins); Index++) {
      GpioPinSetInput (mI2cPins[Index].Group, mI2cPins[Index].Pin, GPIO_PIN_INPUT_SCHMITT);
    }

    GpioSetIomuxConfig (mSpiPins, ARRAY_SIZE (mSpiPins));

    //
    // GPIO function only: direction, level and pull stay as they are, only
    // the user knows what is wired to a pin.
    //
    for (Index = 0; Index < ARRAY_SIZE (mGpioPins); Index++) {
      GpioPinSetFunction (mGpioPins[Index][0], mGpioPins[Index][1], 0);
    }

    if (PcdGet8 (PcdPin40Uart) == 0) {
      for (Index = 0; Index < ARRAY_SIZE (mUartPins); Index++) {
        GpioPinSetFunction (mUartPins[Index].Group, mUartPins[Index].Pin, 0);
      }
    }

    if (PcdGet8 (PcdPin40Pwm) == 0) {
      for (Index = 0; Index < ARRAY_SIZE (mPwmPins); Index++) {
        GpioPinSetFunction (mPwmPins[Index].Group, mPwmPins[Index].Pin, 0);
      }
    }

    DEBUG ((DEBUG_INFO, "AcpiPlatform: Pin40: GPIO, I2C2, I2C3, SPI3 on the header\n"));
  }
}
