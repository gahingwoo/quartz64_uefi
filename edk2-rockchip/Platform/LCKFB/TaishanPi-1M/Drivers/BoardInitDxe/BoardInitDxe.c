/** @file
 *
 *  Board init for the LCKFB TaishanPi 1M (RK3566)
 *
 *  Derived from the Firefly ROC-RK3566-PC board init; both boards follow
 *  the Rockchip RK3566 reference power design (RK809 + TCS4525).
 *
 *  Board facts are taken from the mainline devicetree
 *  arch/arm64/boot/dts/rockchip/rk3566-lckfb-tspi.dts.
 *
 *  Copyright (c) 2021-2023, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Library/ArmLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Library/BaseLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/CruLib.h>
#include <Library/GpioLib.h>
#include <Library/I2cLib.h>
#include <Library/MultiPhyLib.h>
#include <Library/OtpLib.h>
#include <Library/SocLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>

#include <IndustryStandard/Rk356x.h>
#include <IndustryStandard/Rk356xCru.h>

/*
 * RK809 PMIC on I2C0 at 0x20 (RK817 register layout)
 */
#define PMIC_I2C_ADDR           0x20

#define PMIC_CHIP_NAME          0xed
#define PMIC_CHIP_VER           0xee
#define PMIC_POWER_EN1          0xb2
#define PMIC_POWER_EN2          0xb3
#define PMIC_POWER_EN3          0xb4
#define PMIC_LDO1_ON_VSEL       0xcc
#define PMIC_LDO2_ON_VSEL       0xce
#define PMIC_LDO3_ON_VSEL       0xd0
#define PMIC_LDO4_ON_VSEL       0xd2
#define PMIC_LDO5_ON_VSEL       0xd4
#define PMIC_LDO6_ON_VSEL       0xd6
#define PMIC_LDO7_ON_VSEL       0xd8
#define PMIC_LDO8_ON_VSEL       0xda
#define PMIC_LDO9_ON_VSEL       0xdc

/*
 * CPU_GRF registers
*/
#define GRF_CPU_COREPVTPLL_CON0               (CPU_GRF + 0x0010)
#define  CORE_PVTPLL_RING_LENGTH_SEL_SHIFT    3
#define  CORE_PVTPLL_RING_LENGTH_SEL_MASK     (0x1FU << CORE_PVTPLL_RING_LENGTH_SEL_SHIFT)
#define  CORE_PVTPLL_OSC_EN                   BIT1
#define  CORE_PVTPLL_START                    BIT0

/*
 * PMU registers
 */
#define PMU_NOC_AUTO_CON0                     (PMU_BASE + 0x0070)
#define PMU_NOC_AUTO_CON1                     (PMU_BASE + 0x0074)

STATIC
EFI_STATUS
PmicRead (
  IN UINT8 Register,
  OUT UINT8 *Value
  )
{
  return I2cRead (I2C0_BASE, PMIC_I2C_ADDR,
                  &Register, sizeof (Register),
                  Value, sizeof (*Value));
}

STATIC
EFI_STATUS
PmicWrite (
  IN UINT8 Register,
  IN UINT8 Value
  )
{
  return I2cWrite (I2C0_BASE, PMIC_I2C_ADDR,
                  &Register, sizeof (Register),
                  &Value, sizeof (Value));
}

STATIC
VOID
BoardInitPmic (
  VOID
  )
{
  EFI_STATUS Status;
  UINT16 ChipName;
  UINT8 ChipVer;
  UINT8 Value;

  DEBUG ((DEBUG_INFO, "BOARD: PMIC init\n"));

  /* I2C0 pins: GPIO0 PB1 (SCL), GPIO0 PB2 (SDA) */
  GpioPinSetPull (0, GPIO_PIN_PB1, GPIO_PIN_PULL_NONE);
  GpioPinSetInput (0, GPIO_PIN_PB1, GPIO_PIN_INPUT_SCHMITT);
  GpioPinSetFunction (0, GPIO_PIN_PB1, 1);
  GpioPinSetPull (0, GPIO_PIN_PB2, GPIO_PIN_PULL_NONE);
  GpioPinSetInput (0, GPIO_PIN_PB2, GPIO_PIN_INPUT_SCHMITT);
  GpioPinSetFunction (0, GPIO_PIN_PB2, 1);

  Status = PmicRead (PMIC_CHIP_NAME, &Value);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "Failed to read PMIC chip name! %r\n", Status));
    ASSERT (FALSE);
  }
  ChipName = (UINT16)Value << 4;

  Status = PmicRead (PMIC_CHIP_VER, &Value);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "Failed to read PMIC chip version! %r\n", Status));
    ASSERT (FALSE);
  }
  ChipName |= (Value >> 4) & 0xF;
  ChipVer = Value & 0xF;

  DEBUG ((DEBUG_INFO, "PMIC: Detected RK%03X ver 0x%X\n", ChipName, ChipVer));
  if (ChipName != 0x809) {
    /* Do not program an unknown PMIC with RK809 rail values */
    DEBUG ((DEBUG_ERROR, "PMIC: expected RK809, leaving rails as the loader set them\n"));
    return;
  }

  /*
   * LDO voltage = 0.6 V + 25 mV * sel. Rail names from the mainline DT.
   */
  PmicWrite (PMIC_LDO1_ON_VSEL, 0x0c);  /* 0.9V - vdda0v9_image (HDMI) */
  PmicWrite (PMIC_LDO2_ON_VSEL, 0x0c);  /* 0.9V - vdda_0v9 */
  PmicWrite (PMIC_LDO3_ON_VSEL, 0x0c);  /* 0.9V - vdda0v9_pmu */
  PmicWrite (PMIC_LDO4_ON_VSEL, 0x6c);  /* 3.3V - vccio_acodec */
  PmicWrite (PMIC_LDO5_ON_VSEL, 0x6c);  /* 3.3V - vccio_sd; UEFI has no UHS 1.8V switch */
  PmicWrite (PMIC_LDO6_ON_VSEL, 0x6c);  /* 3.3V - vcc3v3_pmu */
  PmicWrite (PMIC_LDO7_ON_VSEL, 0x30);  /* 1.8V - vcca_1v8 */
  PmicWrite (PMIC_LDO8_ON_VSEL, 0x30);  /* 1.8V - vcca1v8_pmu */
  PmicWrite (PMIC_LDO9_ON_VSEL, 0x30);  /* 1.8V - vcca1v8_image (HDMI) */

  /* Enable bits are BIT(n) with write-enable BIT(n + 4) */
  PmicWrite (PMIC_POWER_EN1, 0xff); /* LDO1, LDO2, LDO3, LDO4 */
  PmicWrite (PMIC_POWER_EN2, 0xff); /* LDO5, LDO6, LDO7, LDO8 */
  PmicWrite (PMIC_POWER_EN3, 0xdd); /* LDO9, SWITCH1 (vcc_3v3), SWITCH2 (vcc3v3_sd) */
}

/*
 * The 3.1 inch DSI screen's touch controller (CST128-A, FT5x06 registers)
 * on I2C1 at 0x38: INT GPIO1_A0 (needs a pull-up), RST GPIO1_A1 active
 * low. Reset it here, early, so that it has long left its bootloader
 * (0x1a) and answers at 0x38 by the time DisplayDxe looks for the screen
 * and TouchKeysDxe for the controller. Without the screen the pins are
 * the touch connector's only.
 */
STATIC
VOID
BoardInitTouch (
  VOID
  )
{
  /* I2C1: GPIO0_B3 SCL, GPIO0_B4 SDA */
  GpioPinSetFunction (0, GPIO_PIN_PB3, 1);
  GpioPinSetFunction (0, GPIO_PIN_PB4, 1);

  GpioPinSetFunction (1, GPIO_PIN_PA0, 0);
  GpioPinSetDirection (1, GPIO_PIN_PA0, GPIO_PIN_INPUT);
  GpioPinSetPull (1, GPIO_PIN_PA0, GPIO_PIN_PULL_UP);

  GpioPinSetFunction (1, GPIO_PIN_PA1, 0);
  GpioPinWrite (1, GPIO_PIN_PA1, FALSE);
  GpioPinSetDirection (1, GPIO_PIN_PA1, GPIO_PIN_OUTPUT);
  MicroSecondDelay (10 * 1000);
  GpioPinWrite (1, GPIO_PIN_PA1, TRUE);
}

EFI_STATUS
EFIAPI
BoardInitDriverEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  DEBUG ((DEBUG_INFO, "BOARD: BoardInitDriverEntryPoint() called\n"));

  /* IO domains, from &pmu_io_domains in the mainline DT */
  SocSetDomainVoltage (PMUIO2, VCC_3V3);  /* vcc3v3_pmu */
  SocSetDomainVoltage (VCCIO1, VCC_3V3);  /* vccio_acodec */
  SocSetDomainVoltage (VCCIO2, VCC_1V8);  /* vcc_1v8 (eMMC) */
  SocSetDomainVoltage (VCCIO4, VCC_1V8);  /* vcc_1v8 */
  SocSetDomainVoltage (VCCIO5, VCC_3V3);  /* vcc_3v3 */
  SocSetDomainVoltage (VCCIO6, VCC_1V8);  /* vcc_1v8 */
  SocSetDomainVoltage (VCCIO7, VCC_3V3);  /* vcc_3v3 */

  BoardInitPmic ();

  /* vccio_sd (LDO5) is now 3.3V */
  SocSetDomainVoltage (VCCIO3, VCC_3V3);

  /*
   * RGB status LED (active low): GPIO1 PB2 red, PB1 green, PB0 blue.
   * Light blue only, as a "UEFI board init ran" marker.
   */
  GpioPinSetDirection (1, GPIO_PIN_PB2, GPIO_PIN_OUTPUT);
  GpioPinWrite (1, GPIO_PIN_PB2, TRUE);
  GpioPinSetDirection (1, GPIO_PIN_PB1, GPIO_PIN_OUTPUT);
  GpioPinWrite (1, GPIO_PIN_PB1, TRUE);
  GpioPinSetDirection (1, GPIO_PIN_PB0, GPIO_PIN_OUTPUT);
  GpioPinWrite (1, GPIO_PIN_PB0, FALSE);

  /* Enable automatic clock gating */
  MmioWrite32 (PMU_NOC_AUTO_CON0, 0xFFFFFFFFU);
  MmioWrite32 (PMU_NOC_AUTO_CON1, 0x000F000FU);

  /* Set core_pvtpll ring length */
  MmioWrite32 (GRF_CPU_COREPVTPLL_CON0,
               ((CORE_PVTPLL_RING_LENGTH_SEL_MASK | CORE_PVTPLL_OSC_EN | CORE_PVTPLL_START) << 16) |
               (5U << CORE_PVTPLL_RING_LENGTH_SEL_SHIFT) | CORE_PVTPLL_OSC_EN | CORE_PVTPLL_START);

  /* Configure MULTI-PHY 0 and 1 for USB3 mode (combphy1 = USB3 host port) */
  MultiPhySetMode (0, MULTIPHY_MODE_USB3);
  MultiPhySetMode (1, MULTIPHY_MODE_USB3);

  /* GPIO4 PC4 (vcc5v0_host enable) high to power the USB host ports */
  GpioPinSetDirection (4, GPIO_PIN_PC4, GPIO_PIN_OUTPUT);
  GpioPinWrite (4, GPIO_PIN_PC4, TRUE);

  BoardInitTouch ();

  return EFI_SUCCESS;
}
