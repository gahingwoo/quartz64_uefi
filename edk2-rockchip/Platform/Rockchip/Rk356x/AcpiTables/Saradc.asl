/** @file
*  RK356x SARADC, for a Windows ADC/keys driver.
*
*  Include inside Scope (\_SB) on a board that wires something the OS
*  should see to the ADC. The board may define, before including this
*  file, the woa-rk3576 rk3xsaradc names (driver README there):
*
*    BOARD_SARADC_KEYS_CHANNEL    adc-keys: io-channels = <&saradc N>
*    BOARD_SARADC_KEYS_KEYUP_UV   keyup-threshold-microvolt
*    BOARD_SARADC_KEYS_PRESS_UV   press-threshold-microvolt per button
*    BOARD_SARADC_KEYS_CODE       linux,code per button
*    BOARD_SARADC_VREF_UV         optional, 1800000
*
*  From rk356x-base.dtsi: saradc@fe720000, reg size 0x100, GIC_SPI 93 =
*  GSIV 125, compatible "rockchip,rk3568-saradc", "rockchip,rk3399-saradc".
*
*  The HID is RKCP6ADC, not the RK3576's RKCP0ADC: this is the "v1" SARADC
*  (DATA 0x00, STAS 0x04, CTRL 0x08, DLY_PU_SOC 0x0c), and rk3xsaradc
*  programs the RK3576's "v2" layout (CONV_CON 0x00, DATA 0x120 + 4 * ch).
*  A v1 path in that driver adds ACPI\RKCP6ADC to its INF. Linux does not
*  reset a v1 SARADC between conversions, so no RSTC method is declared.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef BOARD_SARADC_VREF_UV
#define BOARD_SARADC_VREF_UV          1800000
#endif

Device (ADC0) {
    Name (_HID, "RKCP6ADC")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE720000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 125 }
    })
    Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "rockchip,rk3568-saradc", "rockchip,rk3399-saradc" } },
            Package () { "rockchip,vref-microvolt", BOARD_SARADC_VREF_UV },
            Package () { "rockchip,poll-interval-ms", 100 },
#ifdef BOARD_SARADC_KEYS_CHANNEL
            Package () { "rockchip,adc-keys-channel", BOARD_SARADC_KEYS_CHANNEL },
            Package () { "rockchip,adc-keys-keyup-microvolt", BOARD_SARADC_KEYS_KEYUP_UV },
            Package () { "rockchip,adc-keys-press-microvolt", Package () { BOARD_SARADC_KEYS_PRESS_UV } },
            Package () { "rockchip,adc-keys-code", Package () { BOARD_SARADC_KEYS_CODE } },
#endif
        }
    })
    Method (_STA) { Return (0xF) }
}
