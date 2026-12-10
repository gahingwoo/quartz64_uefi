/** @file
*  TaishanPi 1M: the SD card slot and the SDIO Wi-Fi slot (DesignWare
*  MSHC, rockchip,rk3568-dw-mshc). They replace Mshc.asl's MSH0 and MSH1
*  on this board: the same registers, interrupts and properties, with
*  _CID PRP0001 so an ACPI Linux still matches the "compatible", and a
*  _HID for Windows.
*
*  The HIDs are RKCP6E2C (SD) and RKCP6E2D (SDIO), not the RK3576's
*  RKCPFE2C and RKCPFE2D: woa-rk3576 dwcmshc sets the card clock by
*  writing the RK3576 CRU at 0x272004A0/0x272004A4, which on the RK3566 is
*  DRAM, and tells SDIO from SD by the RK3576 SDIO base 0x2A320000. An
*  RK3566 path sets CCLK_SDMMC0/1 in CRU_CLKSEL_CON30 (0xFDD20178) and the
*  sample/drive phases in the CRU (the RK3576 uses the controller's
*  internal phases), then adds these HIDs to its INF.
*
*  rk356x-base.dtsi and rk3566-lckfb-tspi.dts:
*    sdmmc0  0xfe2b0000  GIC_SPI 98 = GSIV 130  SD slot, 4 bit, vqmmc
*            vccio_sd (RK809 LDO5, set to 3.3 V by the firmware: no UHS)
*    sdmmc1  0xfe2c0000  GIC_SPI 99 = GSIV 131  AP6212 Wi-Fi, 4 bit,
*            non-removable, cap-sdio-irq, vqmmc vcc_1v8
*
*  Copyright (c) 2022, Jared McNeill <jmcneill@invisible.ca>
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (MSH0) {
    Name (_HID, "RKCP6E2C")
    Name (_CID, "PRP0001")
    Name (_UID, 4)
    Name (_CCA, Zero)

    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "rockchip,rk3568-dw-mshc", "rockchip,rk3288-dw-mshc" } },
            Package () { "fifo-depth", 0x100 },
            Package () { "max-frequency", 50000000 },
            Package () { "bus-width", 4 },
            Package () { "cap-sd-highspeed", 1 },
            Package () { "disable-wp", 1 },
            Package () { "no-1-8-v", 1 },
        }
    })

    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE2B0000, 0x4000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 130 }
    })

    Method (_STA) { Return (0xF) }

    Device (SDMM) {
        Name (_ADR, 0)
        Method (_RMV) { Return (1) }
    }
}

//
// The AP6212 (BCM43430A1) Wi-Fi. Powered and clocked by nothing yet: the
// firmware does not raise WL_REG_ON (GPIO2 PB1), mux the sdmmc1 pins or
// turn on the RK809 32 kHz CLKOUT2, which a Windows driver will need (as
// Cm5ioWifi.c does for the CM5-IO, behind a setup option). Host wake is
// GPIO2 PB2 (pin 10), level high; not declared until a driver uses
// out-of-band wake. The SDIO IDs are 02D0:A9A6, which woa-rk3576
// bcmwlsdio does not list.
//
Device (SDIO) {
    Name (_HID, "RKCP6E2D")
    Name (_CID, "PRP0001")
    Name (_UID, 5)
    Name (_CCA, Zero)

    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "rockchip,rk3568-dw-mshc", "rockchip,rk3288-dw-mshc" } },
            Package () { "fifo-depth", 0x100 },
            Package () { "max-frequency", 50000000 },
            Package () { "bus-width", 4 },
            Package () { "cap-sd-highspeed", 1 },
            Package () { "cap-sdio-irq", 1 },
            Package () { "non-removable", 1 },
            Package () { "no-sd", 1 },
            Package () { "no-mmc", 1 },
            Package () { "no-1-8-v", 1 },
            Package () { "disable-wp", 1 },
        }
    })

    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE2C0000, 0x4000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 131 }
    })

    Method (_STA) { Return (0xF) }

    Device (WLAN) {
        Name (_ADR, 0)
        Method (_RMV) { Return (0) }
    }
}
