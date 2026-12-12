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
  /*
   * clk_i2c (CRU_CLKSEL_CON71[9:8]) feeds I2C1..I2C5. The loader leaves it
   * at 2 = xin24m (read back under Windows: 0x203), while the ACPI tables
   * tell rk3x it is 200 MHz, so Windows ran I2C1 at about 48 kHz instead
   * of 400 kHz and the touch controller returned one byte, then 0xff.
   * Select 0 = gpll_200m. I2cLib reads the select, so the firmware's own
   * dividers follow.
   */
  MmioWrite32 (CRU_CLKSEL_CON (71), (0x3U << (8 + 16)) | (0U << 8));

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
 * Ethernet on the bottom expansion board (39-pin, "4G HUB2.0 ET100 HS",
 * LCSC C22440611): GMAC1 in RGMII mode on its M1 pins, PHY at MDIO
 * address 0, PHY reset GPIO0_C7 active low. Values from LCKFB's SDK
 * (tspi-rk3566-gmac1-v10.dtsi, the vendor rk3566-lckfb-tspi.dts &gmac1)
 * and Armbian's lckfb-tspi-1m-exp39-4g-hub overlay:
 *
 *   clock_in_out = "output": the RGMII TX clock comes from the CRU, not
 *     from the PHY. CRU_CLKSEL_CON(33) (clk-rk3568.c): [9:8] clk_mac1_2top
 *     = 0 (cpll_125m), [2] clk_gmac1 = 0 (clk_mac1_2top, not gmac1_clkin),
 *     [5:4] clk_gmac1_rgmii_speed = 0 (clk_gmac1, 125 MHz; 3 = /5 for
 *     100M, 2 = /50 for 10M, which GmacPlatformDxe and the DSDT's _DSM
 *     switch with the link), [1:0] clk_gmac1_rx_tx = 0 (rgmii_speed).
 *     The other boards here take clk_gmac1 from the PHY (0x00370004).
 *   tx_delay 0x4f, rx_delay 0x25 in GRF_MAC1_CON0, delay lines on and
 *     RGMII selected in GRF_MAC1_CON1 (dwmac-rk.c rk3568_set_to_rgmii).
 *   pins: gmac1m1_miim, _tx_bus2, _rx_bus2, _rgmii_clk, _rgmii_bus
 *     (rk3568-pinctrl.dtsi), all function 3; GPIO4_C1 (mclkinout) is not
 *     in the list and stays as it is. M1 is selected by GRF_IOFUNC_SEL0
 *     bit 8 (pinctrl-rockchip.c rk3568_mux_route_data).
 *   reset: 20 ms low, then 100 ms before the PHY is used.
 *
 * None of these pins is used on the main board (mainline
 * rk3566-lckfb-tspi.dts), so this runs whether or not the expansion board
 * is there; without it the PHY ID reads back as FFFF FFFF.
 */
#define GMAC1_MAC_ADDRESS0_LOW    (GMAC1_BASE + 0x0304)
#define GMAC1_MAC_ADDRESS0_HIGH   (GMAC1_BASE + 0x0300)
#define GMAC_MAC_MDIO_ADDRESS     0x0200
#define  MDIO_PA_SHIFT            21
#define  MDIO_RDA_SHIFT           16
#define  MDIO_CR_100_150          (1U << 8)
#define  MDIO_GOC_READ            (3U << 2)
#define  MDIO_GOC_WRITE           (1U << 2)
#define  MDIO_GB                  BIT0
#define GMAC_MAC_MDIO_DATA        0x0204

#define GRF_IOFUNC_SEL0           (SYS_GRF + 0x0300)
#define  GRF_GMAC1_IOMUX_M1       BIT8
#define GRF_MAC1_CON0             (SYS_GRF + 0x0388)
#define  CLK_RX_DL_CFG_SHIFT      8
#define  CLK_TX_DL_CFG_SHIFT      0
#define GRF_MAC1_CON1             (SYS_GRF + 0x038C)
#define  PHY_INTF_SEL_MASK        (0x7U << 4)
#define  PHY_INTF_SEL_RGMII       (1U << 4)
#define  RXCLK_DLY_ENA            BIT1
#define  TXCLK_DLY_ENA            BIT0

#define GMAC1_TX_DELAY            0x4F
#define GMAC1_RX_DELAY            0x25

#define GMAC1_PHY_ADDR            0
#define GMAC1_PHY_RESET_GPIO      0
#define GMAC1_PHY_RESET_PIN       GPIO_PIN_PC7

STATIC CONST GPIO_IOMUX_CONFIG mGmac1M1Iomux[] = {
  { "gmac1_mdcm1",        4, GPIO_PIN_PB6, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_mdiom1",       4, GPIO_PIN_PB7, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_txd0m1",       4, GPIO_PIN_PA4, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_2 },
  { "gmac1_txd1m1",       4, GPIO_PIN_PA5, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_2 },
  { "gmac1_txenm1",       4, GPIO_PIN_PA6, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_rxd0m1",       4, GPIO_PIN_PA7, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_rxd1m1",       4, GPIO_PIN_PB0, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_rxdvcrsm1",    4, GPIO_PIN_PB1, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_rxclkm1",      4, GPIO_PIN_PA3, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_txclkm1",      4, GPIO_PIN_PA0, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_1 },
  { "gmac1_rxd2m1",       4, GPIO_PIN_PA1, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_rxd3m1",       4, GPIO_PIN_PA2, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "gmac1_txd2m1",       3, GPIO_PIN_PD6, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_2 },
  { "gmac1_txd3m1",       3, GPIO_PIN_PD7, 3, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_2 },
};

STATIC
BOOLEAN
Gmac1MdioWait (
  VOID
  )
{
  UINTN  Retry;

  for (Retry = 1000; Retry > 0; Retry--) {
    if ((MmioRead32 (GMAC1_BASE + GMAC_MAC_MDIO_ADDRESS) & MDIO_GB) == 0) {
      return TRUE;
    }
    MicroSecondDelay (10);
  }
  return FALSE;
}

STATIC
UINT16
Gmac1PhyRead (
  IN UINT16  Reg
  )
{
  MmioWrite32 (GMAC1_BASE + GMAC_MAC_MDIO_ADDRESS,
               MDIO_CR_100_150 | (GMAC1_PHY_ADDR << MDIO_PA_SHIFT) |
               ((UINT32)Reg << MDIO_RDA_SHIFT) | MDIO_GOC_READ | MDIO_GB);
  if (!Gmac1MdioWait ()) {
    return 0xFFFF;
  }
  return (UINT16)(MmioRead32 (GMAC1_BASE + GMAC_MAC_MDIO_DATA) & 0xFFFF);
}

STATIC
VOID
Gmac1PhyWrite (
  IN UINT16  Reg,
  IN UINT16  Value
  )
{
  MmioWrite32 (GMAC1_BASE + GMAC_MAC_MDIO_DATA, Value);
  MmioWrite32 (GMAC1_BASE + GMAC_MAC_MDIO_ADDRESS,
               MDIO_CR_100_150 | (GMAC1_PHY_ADDR << MDIO_PA_SHIFT) |
               ((UINT32)Reg << MDIO_RDA_SHIFT) | MDIO_GOC_WRITE | MDIO_GB);
  Gmac1MdioWait ();
}

/*
 * RTL8211F (the vendor DT's "rtl8211f" reset timing): with phy-mode
 * "rgmii" the delays are the MAC's (above), so Linux's realtek driver
 * (rtl8211f_config_init) turns the PHY's own TX and RX delays off,
 * whatever its straps say: page 0xd08, reg 0x11 bit 8 and reg 0x15 bit 3.
 * Do the same, since Windows and UEFI have no PHY driver. The LED setup
 * is the one the other Rk356x boards with this PHY use (page 0xd04).
 */
#define RTL8211F_PAGSR            0x1F
#define RTL8211F_TXDLY_REG        0x11
#define  RTL8211F_TXDLY_EN        BIT8
#define RTL8211F_RXDLY_REG        0x15
#define  RTL8211F_RXDLY_EN        BIT3
#define RTL8211F_LCR              0x10
#define  RTL8211F_LCR_VALUE       0x6940

STATIC
VOID
Gmac1PhyInit (
  VOID
  )
{
  UINT16  Id1;
  UINT16  Id2;
  UINT16  Tx;
  UINT16  Rx;

  Id1 = Gmac1PhyRead (2);
  Id2 = Gmac1PhyRead (3);

  if (((Id1 == 0xFFFF) && (Id2 == 0xFFFF)) || ((Id1 == 0) && (Id2 == 0))) {
    DEBUG ((DEBUG_ERROR, "BOARD: GMAC1: no PHY at MDIO 0 (ID %04x %04x): expansion board not fitted?\n",
            Id1, Id2));
    return;
  }

  if ((Id1 == 0x001C) && ((Id2 & 0xFFF0) == 0xC910 || Id2 == 0xC878)) {
    Gmac1PhyWrite (RTL8211F_PAGSR, 0xD08);
    Tx = Gmac1PhyRead (RTL8211F_TXDLY_REG);
    Rx = Gmac1PhyRead (RTL8211F_RXDLY_REG);
    Gmac1PhyWrite (RTL8211F_TXDLY_REG, Tx & ~RTL8211F_TXDLY_EN);
    Gmac1PhyWrite (RTL8211F_RXDLY_REG, Rx & ~RTL8211F_RXDLY_EN);
    Gmac1PhyWrite (RTL8211F_PAGSR, 0xD04);
    Gmac1PhyWrite (RTL8211F_LCR, RTL8211F_LCR_VALUE);
    Gmac1PhyWrite (RTL8211F_PAGSR, 0);
    DEBUG ((DEBUG_ERROR, "BOARD: GMAC1: RTL8211F (ID %04x %04x), PHY delays were TX %a RX %a, now off\n",
            Id1, Id2, (Tx & RTL8211F_TXDLY_EN) ? "on" : "off", (Rx & RTL8211F_RXDLY_EN) ? "on" : "off"));
  } else {
    DEBUG ((DEBUG_ERROR, "BOARD: GMAC1: PHY ID %04x %04x (not an RTL8211F, left as it is)\n", Id1, Id2));
  }
}

STATIC
VOID
BoardInitGmac1 (
  VOID
  )
{
  UINT32  MacLo;
  UINT32  MacHi;

  CruAssertSoftReset (14, 12);    /* SRST_A_GMAC1 */

  MmioWrite32 (GRF_IOFUNC_SEL0, (GRF_GMAC1_IOMUX_M1 << 16) | GRF_GMAC1_IOMUX_M1);
  GpioSetIomuxConfig (mGmac1M1Iomux, ARRAY_SIZE (mGmac1M1Iomux));

  /* [9:8] [5:4] [2] [1:0] all 0: 125 MHz from cpll_125m */
  MmioWrite32 (CRU_CLKSEL_CON (33), 0x03370000);

  MmioWrite32 (GRF_MAC1_CON0,
               0x7F7F0000U |
               (GMAC1_TX_DELAY << CLK_TX_DL_CFG_SHIFT) |
               (GMAC1_RX_DELAY << CLK_RX_DL_CFG_SHIFT));
  MmioWrite32 (GRF_MAC1_CON1,
               ((PHY_INTF_SEL_MASK | TXCLK_DLY_ENA | RXCLK_DLY_ENA) << 16) |
               PHY_INTF_SEL_RGMII | TXCLK_DLY_ENA | RXCLK_DLY_ENA);

  GpioPinSetFunction (GMAC1_PHY_RESET_GPIO, GMAC1_PHY_RESET_PIN, 0);
  GpioPinSetPull (GMAC1_PHY_RESET_GPIO, GMAC1_PHY_RESET_PIN, GPIO_PIN_PULL_NONE);
  GpioPinWrite (GMAC1_PHY_RESET_GPIO, GMAC1_PHY_RESET_PIN, FALSE);
  GpioPinSetDirection (GMAC1_PHY_RESET_GPIO, GMAC1_PHY_RESET_PIN, GPIO_PIN_OUTPUT);
  MicroSecondDelay (20000);
  GpioPinWrite (GMAC1_PHY_RESET_GPIO, GMAC1_PHY_RESET_PIN, TRUE);
  MicroSecondDelay (100000);

  CruDeassertSoftReset (14, 12);

  /*
   * The address GmacPlatformDxe gives UEFI's network stack (its first
   * and only instance: last octet even), so that Windows' dwc_eqos, which
   * reads it from these registers, uses the same one.
   */
  OtpGetMacAddress (&MacLo, &MacHi);
  MacHi &= ~0x100U;
  MmioWrite32 (GMAC1_MAC_ADDRESS0_LOW, MacLo);
  MmioWrite32 (GMAC1_MAC_ADDRESS0_HIGH, MacHi);

  Gmac1PhyInit ();

  DEBUG ((DEBUG_ERROR, "BOARD: GMAC1 RGMII M1 up: CLKSEL_CON33=0x%08x MAC1_CON0=0x%08x MAC1_CON1=0x%08x VER=0x%08x\n",
          MmioRead32 (CRU_CLKSEL_CON (33)), MmioRead32 (GRF_MAC1_CON0),
          MmioRead32 (GRF_MAC1_CON1), MmioRead32 (GMAC1_BASE + 0x0110)));
}

/*
 * I2S1 to the RK809 codec, for Windows (DSDT I2S1 RKCP6004 with
 * rk3xi2sbus + csaudiork3x, CODC RKCP6809 with rk809codec, DMA1
 * ARMH0330 with pl330dma). In Device Tree mode Linux's
 * rockchip-i2s-tdm and the CRU driver do all of this, so it runs only
 * when the ACPI tables are installed.
 *
 *   pins      i2s1m0_mclk GPIO1 PA2, _sclktx PA3, _lrcktx PA5, _sdo0 PA7,
 *             _sdi0 PB3, all function 1, no pull (rk3568-pinctrl.dtsi; the
 *             board's &i2s1_8ch pinctrl and the PMIC node's i2s1m0_mclk);
 *             M0 selected by GRF_IOFUNC_SEL4 (0x0310) bits [11:10] = 0
 *             (pinctrl-rockchip.c rk3568_mux_route_data)
 *   clocks    (clk-rk3568.c) clk_i2s1_8ch_tx_src: CLKSEL_CON15 [9:8] = 0
 *             gpll, [6:0] = 0 divide by 1 (rk356x-base.dtsi assigns it
 *             1188 MHz); clk_i2s1_8ch_tx: [11:10] = 1, the fractional
 *             divider; i2s1_mclkout_tx: [15] = 0, from clk_i2s1_8ch_tx.
 *             CLKSEL_CON16 = 128 / 12375: 1188 MHz -> 12.288 MHz, 256 fs
 *             at 48 kHz (mclk-fs 256 in the board DT). Gates CLKGATE_CON6
 *             bits 8..11 (tx src, frac, mclk tx, mclkout tx) and
 *             CLKGATE_CON5 bit 11 (hclk_i2s1_8ch) opened.
 *   GRF       rockchip,trcm-sync-tx-only as rockchip_i2s_tdm.c applies it
 *             (rk3568_txrx_config): SOC_CON1 (0x0504) bit 5 = 1, MCLK out
 *             from TX; SOC_CON2 (0x0508) bit 1 = 1, I2S1 MCLK TX output.
 *
 * GPLL is assumed at 1188 MHz (what the loader sets and the DT assigns);
 * its PLL registers are logged so the board test can check.
 */
STATIC CONST GPIO_IOMUX_CONFIG mI2s1M0Iomux[] = {
  { "i2s1m0_mclk",   1, GPIO_PIN_PA2, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2s1m0_sclktx", 1, GPIO_PIN_PA3, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2s1m0_lrcktx", 1, GPIO_PIN_PA5, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2s1m0_sdo0",   1, GPIO_PIN_PA7, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
  { "i2s1m0_sdi0",   1, GPIO_PIN_PB3, 1, GPIO_PIN_PULL_NONE, GPIO_PIN_DRIVE_DEFAULT },
};

#define GRF_IOFUNC_SEL4           (SYS_GRF + 0x0310)
#define  GRF_I2S1_IOMUX_MASK      (0x3U << 10)
#define GRF_SOC_CON1              (SYS_GRF + 0x0504)
#define  GRF_I2S1_MCLKOUT_FROM_TX BIT5
#define GRF_SOC_CON2              (SYS_GRF + 0x0508)
#define  GRF_I2S1_MCLK_TX_OE      BIT1

STATIC
VOID
BoardInitAudio (
  VOID
  )
{
  MmioWrite32 (GRF_IOFUNC_SEL4, GRF_I2S1_IOMUX_MASK << 16);
  GpioSetIomuxConfig (mI2s1M0Iomux, ARRAY_SIZE (mI2s1M0Iomux));

  MmioWrite32 (CRU_GATE_CON (5), BIT11 << 16);
  MmioWrite32 (CRU_GATE_CON (6), (0xFU << 8) << 16);
  MmioWrite32 (CRU_CLKSEL_CON (16), (128U << 16) | 12375U);
  MmioWrite32 (CRU_CLKSEL_CON (15), 0x8F7F0400U);

  MmioWrite32 (GRF_SOC_CON1, (GRF_I2S1_MCLKOUT_FROM_TX << 16) | GRF_I2S1_MCLKOUT_FROM_TX);
  MmioWrite32 (GRF_SOC_CON2, (GRF_I2S1_MCLK_TX_OE << 16) | GRF_I2S1_MCLK_TX_OE);

  DEBUG ((DEBUG_INFO, "BOARD: I2S1 audio (ACPI mode): GPLL_CON0/1=0x%08x/0x%08x CLKSEL_CON15=0x%08x CON16=0x%08x\n",
          MmioRead32 (CRU_PLL_CON0 (CRU_GPLL)), MmioRead32 (CRU_PLL_CON1 (CRU_GPLL)),
          MmioRead32 (CRU_CLKSEL_CON (15)), MmioRead32 (CRU_CLKSEL_CON (16))));
}

/*
 * The RK809's power key for Windows (DSDT \_SB.I2C0.PWRK, RKCP809B).
 * PWRON goes to the PMIC, not to the SoC; the PMIC reports a press and a
 * release as PWRON_FALL and PWRON_RISE, INT_STS_REG0 (0xf8) bits 0 and 1
 * (mainline rk808.h RK817_INT_STS_REG0, RK817_IRQ_PWRON_FALL/RISE;
 * rk8xx-core.c rk817_irq_chip: mask registers 0xf9/0xfb/0xfd, a set bit
 * masks, status written back as 1 to clear), and pulls its INT line,
 * GPIO0_A3 (pmic_int, pull-up, level low), low until that is done.
 * The polarity is RK817_GPIO_INT_CFG 0xfe bit 1, 0 = active low
 * (RK817_INT_POL_MSK; rk817_pre_init_reg).
 *
 * ACPI mode only, as in Device Tree mode Linux's rk8xx driver owns all of
 * it: the pin at the end of DXE, and at ExitBootServices (after every
 * firmware use of the PMIC) the interrupt set to active low with only the
 * two PWRON sources unmasked, pending status cleared. The driver does the
 * same when it starts.
 */
#define PMIC_INT_STS0           0xf8
#define PMIC_INT_MSK0           0xf9
#define PMIC_INT_STS1           0xfa
#define PMIC_INT_MSK1           0xfb
#define PMIC_INT_STS2           0xfc
#define PMIC_INT_MSK2           0xfd
#define  PMIC_INT_PWRON_FR      (BIT0 | BIT1)
#define PMIC_GPIO_INT_CFG       0xfe    /* RK817_GPIO_INT_CFG */
#define  PMIC_INT_POL_H         BIT1    /* RK817_INT_POL_MSK */

STATIC BOOLEAN  mAcpiMode;

STATIC
VOID
BoardPwrKeyPin (
  VOID
  )
{
  GpioPinSetFunction (0, GPIO_PIN_PA3, 0);
  GpioPinSetPull (0, GPIO_PIN_PA3, GPIO_PIN_PULL_UP);
  GpioPinSetDirection (0, GPIO_PIN_PA3, GPIO_PIN_INPUT);
}

STATIC
VOID
BoardPwrKeyExitBootServices (
  VOID
  )
{
  UINT8  Cfg;
  UINT8  Sts0;

  if (EFI_ERROR (PmicRead (PMIC_GPIO_INT_CFG, &Cfg))) {
    DEBUG ((DEBUG_ERROR, "BOARD: RK809 not answering, power key interrupt not set up\n"));
    return;
  }

  PmicWrite (PMIC_GPIO_INT_CFG, Cfg & ~PMIC_INT_POL_H);
  PmicWrite (PMIC_INT_MSK0, (UINT8)~PMIC_INT_PWRON_FR);
  PmicWrite (PMIC_INT_MSK1, 0xff);
  PmicWrite (PMIC_INT_MSK2, 0xff);
  PmicRead (PMIC_INT_STS0, &Sts0);
  PmicWrite (PMIC_INT_STS0, 0xff);
  PmicWrite (PMIC_INT_STS1, 0xff);
  PmicWrite (PMIC_INT_STS2, 0xff);

  DEBUG ((DEBUG_INFO, "BOARD: RK809 power key interrupt on (GPIO_INT_CFG 0x%02x, INT_STS0 was 0x%02x, GPIO0_A3 %u)\n",
          Cfg & ~PMIC_INT_POL_H, Sts0, GpioPinRead (0, GPIO_PIN_PA3) ? 1 : 0));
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
  if (mAcpiMode) {
    BoardPwrKeyExitBootServices ();
  }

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
    mAcpiMode = TRUE;
    BoardInitWireless ();
    BoardPwrKeyPin ();
    BoardInitAudio ();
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

  BoardInitGmac1 ();

  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, BoardWirelessEndOfDxe, NULL,
                      &gEfiEndOfDxeEventGroupGuid, &Event);

  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, BoardUsbVbusExitBootServices, NULL,
                      &gEfiEventExitBootServicesGuid, &Event);

  return EFI_SUCCESS;
}
