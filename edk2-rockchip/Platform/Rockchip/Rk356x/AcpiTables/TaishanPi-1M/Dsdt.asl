/** @file
*  Differentiated System Description Table Fields (DSDT) for the LCKFB TaishanPi 1M (RK3566).
*  Derived from the Firefly ROC-RK3566-PC DSDT.
*
*  Installed only when System Table Mode is ACPI or Both in setup; the
*  default is Device Tree (TaishanPi-1M.dsc), which this table does not
*  affect.
*
*  Windows HIDs: a device whose Windows driver (woa-rk3576) works on the
*  RK3566's IP as it is gets that driver's HID (GPIO RKCP3002, I2C
*  RKCP3001, LEDs RKCP1ED0). A device whose RK3576 driver writes RK3576
*  registers at fixed physical addresses gets an RK3566 HID of its own
*  (RKCP6xxx), so that driver cannot bind: 0x27xxxxxx, where the RK3576
*  keeps its CRU, VOP2 and HDMI, is DRAM on the RK3566. The eMMC is one of
*  them: woa-rk3576 dwcsdhc writes the RK3576 CRU at 0x27200464 to set the
*  card clock. RKCP6D40 replaces RKCP0D40 here, at the cost of NetBSD and
*  FreeBSD, which match RKCP0D40, not seeing the eMMC on this board in
*  ACPI mode. See board-session-prep/tspi1m-windows/PLAN.md.
*
*  Copyright (c) 2022, Jared McNeill <jmcneill@invisible.ca>
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <IndustryStandard/Acpi60.h>

#define RK356X_EMMC_HID "RKCP6D40"

//
// EHC0 and EHC1 (the top Type-A port is on EHC1) are present, but as
// RKCP0D20, not PNP0D20: the inbox usbehci would bind to PNP0D20 and hit
// WHEA_UNCORRECTABLE_ERROR (Usb2.asl says why). Windows needs the
// usbehci_nointerlocked package for RKCP0D20. _CCA stays 0: the USB2
// masters do not snoop the CPU caches. OHC0/OHC1 (PRP0001) stay, Windows
// has no driver for them, so full/low-speed devices on the USB2 ports do
// not work in Windows.
//
#define RK356X_EHCI_HID "RKCP0D20"

//
// SARADC channel 0: the RECOVERY key (adc-keys in rk3566-lckfb-tspi.dts:
// key-up 1.8 V, pressed 108 uV, KEY_RESTART 0x198). Channel 1 is the
// hardware ID divider, not a key.
//
#define BOARD_SARADC_KEYS_CHANNEL     0
#define BOARD_SARADC_KEYS_KEYUP_UV    1800000
#define BOARD_SARADC_KEYS_PRESS_UV    108
#define BOARD_SARADC_KEYS_CODE        0x198

DefinitionBlock ("DsdtTable.aml", "DSDT",
                 EFI_ACPI_6_0_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_REVISION,
                 "RKCP  ", "RK356X  ", FixedPcdGet32 (PcdAcpiDefaultOemRevision)) {
  Scope (_SB) {

    include ("Cpu.asl")
    include ("Tsadc.asl")
    include ("Uart.asl")
    // No WDOG (PRP0001 dw-wdt): Windows has no driver for it (code 28).
    // The watchdog is described by the WDAT (Wdat.aslc) instead, which
    // Windows' inbox driver and Linux's wdat_wdt both use.
    include ("Usb2.asl")
    include ("Usb3.asl")
    include ("Emmc.asl")

    // GPIO banks first: everything below names them
    include ("Gpio.asl")

    // SD slot and AP6212 SDIO Wi-Fi, in place of Mshc.asl
    include ("TaishanPi-1M/Sdmmc.asl")

    // I2C0 (RK809 PMIC and codec), I2C1 (screen touch and backlight)
    include ("TaishanPi-1M/I2c.asl")

    // AP6212 Bluetooth on UART1
    include ("TaishanPi-1M/Bluetooth.asl")

    // RGB status LED
    include ("TaishanPi-1M/Leds.asl")

    // RECOVERY key on SARADC channel 0
    include ("Saradc.asl")

    // Mali-G52 2EE
    include ("Gpu.asl")

    // I2S1 to the RK809 codec (data only)
    include ("TaishanPi-1M/Audio.asl")

    // GMAC1: Ethernet on the bottom expansion board
    include ("TaishanPi-1M/Gmac1.asl")

  } // Scope (_SB)
}
