/** @file
*  TaishanPi 1M: the RGB status LED, for woa-rk3576 rkled (RKCP1ED0).
*
*  rk3566-lckfb-tspi.dts leds, all active low:
*    red    GPIO1 PB2 (pin 10)
*    green  GPIO1 PB1 (pin 9)
*    blue   GPIO1 PB0 (pin 8)
*  BoardInitDxe lights blue only during boot. Under Windows: green
*  heartbeat, red and blue off.
*
*  _DSD, one entry per GpioIo in _CRS, in order:
*    rockchip,led-active-low   1 = on when the pin is low
*    rockchip,led-trigger      0 off, 1 on, 2 heartbeat, 3 disk activity
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (LEDS) {
    Name (_HID, "RKCP1ED0")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
        GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                "\\_SB.GPI1", 0, ResourceConsumer, ,) { 10 }
        GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                "\\_SB.GPI1", 0, ResourceConsumer, ,) { 9 }
        GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                "\\_SB.GPI1", 0, ResourceConsumer, ,) { 8 }
    })
    Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "rockchip,led-active-low", Package () { 1, 1, 1 } },
            Package () { "rockchip,led-trigger", Package () { 0, 2, 0 } },
        }
    })
    Method (_STA) { Return (0xF) }
}
