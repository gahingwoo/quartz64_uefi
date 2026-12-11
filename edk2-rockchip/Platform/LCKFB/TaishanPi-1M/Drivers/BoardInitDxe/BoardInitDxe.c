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

#include <ConfigVars.h>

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
#define PMIC_SYS_CFG1           0xf2    /* RK817_SYS_CFG(1) */
#define  PMIC_CLK32KOUT2_EN     BIT7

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

/*
 * The AP6212 (BCM43430A1) for Windows, from rk3566-lckfb-tspi.dts and
 * rk3568-pinctrl.dtsi. In Device Tree mode Linux does all of this itself
 * (sdio_pwrseq, &sdmmc1, &uart1 and its bluetooth node), so it runs only
 * when the ACPI tables are installed.
 *
 *   LPO       RK809 CLKOUT2, 32.768 kHz ("ext_clock" of sdio_pwrseq and
 *             "lpo" of the bluetooth node): RK817_SYS_CFG(1) 0xf2 bit 7
 *             (clk-rk808.c, rk817_clkout2_enable)
 *   sdmmc1    GPIO2 PA3..PA6 d0..d3, PA7 cmd, PB0 clk: function 1, pull up,
 *             drive level 2 (VCCIO4, 1.8 V); HCLK_SDMMC1 CLKGATE_CON(15)
 *             bit 2, CLK_SDMMC1 bit 3; SRST_H_SDMMC1/SRST_SDMMC1 = 213/214
 *             = SOFTRST_CON(13) bits 5/6 (clk-rk3568.c, rk3568-cru.h)
 *   WL_REG_ON GPIO2 PB1, sdio_pwrseq reset-gpios active low: low, LPO on,
 *             high, then post-power-on-delay-ms 200
 *   WL_HOST_WAKE GPIO2 PB2, GPIO input (not used by the Windows driver)
 *   UART1 M0  GPIO2 PB3 rx, PB4 tx (function 2, pull up), PB5 rts, PB6 cts
 *             (function 2, no pull); IO mux route GRF 0x030c bit 8 = 0
 *             (pinctrl-rockchip.c rk3568_mux_route_data); PCLK_UART1
 *             CLKGATE_CON(27) bit 12, clk_uart1_src 13, clk_uart1_frac 14,
 *             SCLK_UART1 15; sclk_uart1_mux CLKSEL_CON(52) [13:12] = 2,
 *             xin24m, for the 24 MHz the DSDT's BTH0 "clock-frequency"
 *             gives; SRST_P_UART1/SRST_S_UART1 = 394/395 = SOFTRST_CON(24)
 *             bits 10/11
 *   BT_REG_ON GPIO2 PB7, BT_WAKE GPIO2 PC1: GPIO outputs, low; bcm4345bt
 *             drives them through BTH0's GpioIo resources
 *   BT_HOST_WAKE GPIO2 PC0: GPIO input, pull down
 */
STATIC CONST GPIO_IOMUX_CONFIG mWirelessIomux[] = {
  { "sdmmc1_d0",    2, GPIO_PIN_PA3, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "sdmmc1_d1",    2, GPIO_PIN_PA4, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "sdmmc1_d2",    2, GPIO_PIN_PA5, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "sdmmc1_d3",    2, GPIO_PIN_PA6, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "sdmmc1_cmd",   2, GPIO_PIN_PA7, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "sdmmc1_clk",   2, GPIO_PIN_PB0, 1, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_2 },
  { "wifi_reg_on",  2, GPIO_PIN_PB1, 0, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "wifi_wake",    2, GPIO_PIN_PB2, 0, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "uart1_rxm0",   2, GPIO_PIN_PB3, 2, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_DEFAULT },
  { "uart1_txm0",   2, GPIO_PIN_PB4, 2, GPIO_PIN_PULL_UP,   GPIO_PIN_DRIVE_DEFAULT },
  { "uart1m0_rtsn", 2, GPIO_PIN_PB5, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "uart1m0_ctsn", 2, GPIO_PIN_PB6, 2, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "bt_reg_on",    2, GPIO_PIN_PB7, 0, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "bt_host_wake", 2, GPIO_PIN_PC0, 0, GPIO_PIN_PULL_DOWN, GPIO_PIN_DRIVE_DEFAULT },
  { "bt_wake",      2, GPIO_PIN_PC1, 0, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
};

#define GRF_IOFUNC_SEL3         (SYS_GRF + 0x030c)
#define  GRF_UART1_IOMUX_M1     BIT8

STATIC
VOID
BoardInitWireless (
  VOID
  )
{
  UINT8  Name;
  UINT8  Cfg;

  DEBUG ((DEBUG_INFO, "BOARD: AP6212 Wi-Fi/Bluetooth init (ACPI mode)\n"));

  /* Both REG_ONs low before anything else: the module stays off. */
  GpioPinWrite (2, GPIO_PIN_PB1, FALSE);
  GpioPinSetDirection (2, GPIO_PIN_PB1, GPIO_PIN_OUTPUT);
  GpioPinWrite (2, GPIO_PIN_PB7, FALSE);
  GpioPinSetDirection (2, GPIO_PIN_PB7, GPIO_PIN_OUTPUT);
  GpioPinWrite (2, GPIO_PIN_PC1, FALSE);
  GpioPinSetDirection (2, GPIO_PIN_PC1, GPIO_PIN_OUTPUT);
  GpioPinSetDirection (2, GPIO_PIN_PB2, GPIO_PIN_INPUT);
  GpioPinSetDirection (2, GPIO_PIN_PC0, GPIO_PIN_INPUT);

  /* UART1 on its M0 pins; mux, then the route. */
  MmioWrite32 (GRF_IOFUNC_SEL3, (GRF_UART1_IOMUX_M1 << 16) | 0);
  GpioSetIomuxConfig (mWirelessIomux, ARRAY_SIZE (mWirelessIomux));

  /* sdmmc1: clocks on, out of reset; the Windows driver picks the rate. */
  CruEnableClock (15, 2);
  CruEnableClock (15, 3);
  CruSetSdmmcClockRate (1, 50000000UL);
  CruDeassertSoftReset (13, 5);
  CruDeassertSoftReset (13, 6);

  /* UART1: clocks on, SCLK_UART1 from xin24m, out of reset. */
  CruEnableClock (27, 12);
  CruEnableClock (27, 13);
  CruEnableClock (27, 14);
  CruEnableClock (27, 15);
  MmioWrite32 (CRU_CLKSEL_CON (52), (0x3U << (12 + 16)) | (0x2U << 12));
  CruDeassertSoftReset (24, 10);
  CruDeassertSoftReset (24, 11);

  /* The 32.768 kHz LPO, needed by both halves before REG_ON goes high. */
  if (EFI_ERROR (PmicRead (PMIC_CHIP_NAME, &Name)) || (Name != 0x80)) {
    DEBUG ((DEBUG_ERROR, "BOARD: no RK809, AP6212 left off (no LPO)\n"));
    return;
  }

  if (EFI_ERROR (PmicRead (PMIC_SYS_CFG1, &Cfg))) {
    DEBUG ((DEBUG_ERROR, "BOARD: RK809 SYS_CFG1 not readable, AP6212 left off\n"));
    return;
  }

  if ((Cfg & PMIC_CLK32KOUT2_EN) == 0) {
    PmicWrite (PMIC_SYS_CFG1, Cfg | PMIC_CLK32KOUT2_EN);
    PmicRead (PMIC_SYS_CFG1, &Cfg);
  }

  DEBUG ((DEBUG_INFO, "BOARD: RK809 SYS_CFG1=0x%02x (CLKOUT2 %a)\n", Cfg,
          (Cfg & PMIC_CLK32KOUT2_EN) ? "on" : "OFF"));
  if ((Cfg & PMIC_CLK32KOUT2_EN) == 0) {
    return;
  }

  /*
   * mmc-pwrseq-simple: reset (WL_REG_ON low) held through power-on, then
   * released, then post-power-on-delay-ms. The low phase above has lasted
   * since the start of this function; give it 10 ms more with the LPO
   * running, as brcmfmac's power-up sequence expects a stable LPO.
   */
  MicroSecondDelay (10 * 1000);
  GpioPinWrite (2, GPIO_PIN_PB1, TRUE);
  MicroSecondDelay (200 * 1000);

  DEBUG ((DEBUG_INFO, "BOARD: AP6212 WL_REG_ON high, CLKSEL_CON30=0x%08x CLKSEL_CON52=0x%08x\n",
          MmioRead32 (CRU_CLKSEL_CON (30)), MmioRead32 (CRU_CLKSEL_CON (52))));
}

/*
 * vcc5v0_host (GPIO4 PC4) feeds VBUS of both Type-A ports: the USB 2.0
 * one on usb2phy1 host (EHC1/OHC1) and the USB2 half of the USB 3.0 one.
 */
#define USB_HOST_VBUS_GPIO      4
#define USB_HOST_VBUS_PIN       GPIO_PIN_PC4
#define USB_HOST_VBUS_OFF_US    250000

/*
 * At ExitBootServices EhciDxe halts and resets EHCI and OhciDxe resets
 * OHCI, but neither touches the device on the port: it stays powered, at
 * the address and configuration UEFI gave it. Windows' usbehci then fails
 * to start a stick that was present from firmware time (code 10), while
 * the same stick works after a replug. Cut VBUS briefly so the OS sees a
 * fresh connect, the same as a replug.
 */
STATIC
VOID
EFIAPI
BoardUsbVbusExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  DEBUG ((DEBUG_INFO, "BOARD: USB host VBUS off for %u ms at ExitBootServices\n",
          USB_HOST_VBUS_OFF_US / 1000));
  GpioPinWrite (USB_HOST_VBUS_GPIO, USB_HOST_VBUS_PIN, FALSE);
  MicroSecondDelay (USB_HOST_VBUS_OFF_US);
  GpioPinWrite (USB_HOST_VBUS_GPIO, USB_HOST_VBUS_PIN, TRUE);
}

/*
 * At the end of DXE the setup variables are readable, so the System Table
 * Selection the user chose is known.
 */
STATIC
VOID
EFIAPI
BoardWirelessEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);

  switch (PcdGet32 (PcdSystemTableMode)) {
  case SYSTEM_TABLE_MODE_ACPI:
  case SYSTEM_TABLE_MODE_BOTH:
    BoardInitWireless ();
    break;
  default:
    break;
  }
}

EFI_STATUS
EFIAPI
BoardInitDriverEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT  Event;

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
  GpioPinSetDirection (USB_HOST_VBUS_GPIO, USB_HOST_VBUS_PIN, GPIO_PIN_OUTPUT);
  GpioPinWrite (USB_HOST_VBUS_GPIO, USB_HOST_VBUS_PIN, TRUE);

  BoardInitTouch ();

  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, BoardWirelessEndOfDxe, NULL,
                      &gEfiEndOfDxeEventGroupGuid, &Event);

  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, BoardUsbVbusExitBootServices, NULL,
                      &gEfiEventExitBootServicesGuid, &Event);

  return EFI_SUCCESS;
}
