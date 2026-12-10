/** @file
*  RK356x GPIO banks GPIO0..GPIO4, for Windows (woa-rk3576 rk3xgpio,
*  ACPI\RKCP3002, which is CoolStar's rk3x GPIO driver and handles the
*  RK356x "v2" gpio-bank as well as the RK3576/RK3588 one).
*
*  From rk356x-base.dtsi:
*    gpio0  0xfdd60000  GIC_SPI 33 = GSIV 65
*    gpio1  0xfe740000  GIC_SPI 34 = GSIV 66
*    gpio2  0xfe750000  GIC_SPI 35 = GSIV 67
*    gpio3  0xfe760000  GIC_SPI 36 = GSIV 68
*    gpio4  0xfe770000  GIC_SPI 37 = GSIV 69
*
*  A GpioIo/GpioInt pin number is the pin within the bank, 0..31:
*  PA0..PA7 = 0..7, PB0..PB7 = 8..15, PC0..PC7 = 16..23, PD0..PD7 = 24..31.
*
*  No pin controller device is declared: the firmware muxes every pin a
*  device in this table relies on, and no Windows driver programs the IOMUX.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (GPI0) {
    Name (_HID, "RKCP3002")
    Name (_CID, "PRP0001")
    Name (_UID, 0)
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,gpio-bank" },
        }
    })
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDD60000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 65 }
    })
    Method (_STA) { Return (0xF) }
}

Device (GPI1) {
    Name (_HID, "RKCP3002")
    Name (_CID, "PRP0001")
    Name (_UID, 1)
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,gpio-bank" },
        }
    })
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE740000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 66 }
    })
    Method (_STA) { Return (0xF) }
}

Device (GPI2) {
    Name (_HID, "RKCP3002")
    Name (_CID, "PRP0001")
    Name (_UID, 2)
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,gpio-bank" },
        }
    })
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE750000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 67 }
    })
    Method (_STA) { Return (0xF) }
}

Device (GPI3) {
    Name (_HID, "RKCP3002")
    Name (_CID, "PRP0001")
    Name (_UID, 3)
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,gpio-bank" },
        }
    })
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE760000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 68 }
    })
    Method (_STA) { Return (0xF) }
}

Device (GPI4) {
    Name (_HID, "RKCP3002")
    Name (_CID, "PRP0001")
    Name (_UID, 4)
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,gpio-bank" },
        }
    })
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE770000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 69 }
    })
    Method (_STA) { Return (0xF) }
}
