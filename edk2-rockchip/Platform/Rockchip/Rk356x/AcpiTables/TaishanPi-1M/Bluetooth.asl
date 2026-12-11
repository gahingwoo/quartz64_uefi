/** @file
*  TaishanPi 1M: Bluetooth of the AP6212 module (BCM43430A1) on UART1,
*  for the woa-rk3576 bcm4345bt driver, which runs the UART itself and
*  picks the patchram by HID. RKCP4343, because the patchram is
*  BCM43430A1.hcd, not the BCM4345C5 (RKCP4345) or BCM4362A2 (RKCP4362)
*  one; the INF needs an entry for it.
*
*  From rk356x-base.dtsi (uart1: serial@fe650000, GIC_SPI 117 = GSIV 149,
*  reg-shift 2, reg-io-width 4) and rk3566-lckfb-tspi.dts (&uart1 with
*  uart1m0_xfer, _ctsn, _rtsn; bluetooth: brcm,bcm43430a1-bt,
*  max-speed 1500000, LPO = RK809 CLKOUT2).
*
*  Resources, in the order the driver expects them:
*    0  Memory     UART1 registers
*    1  Interrupt  UART1
*    2  GpioIo     BT_REG_ON, GPIO2 PB7 (pin 15 of GPI2), active high
*    3  GpioIo     BT_WAKE (host to module), GPIO2 PC1 (pin 17 of GPI2)
*  BT_HOST_WAKE (GPIO2 PC0, module to host) is not declared, as on the
*  RK3576 boards: the driver does not sleep the module.
*
*  When these tables are installed, BoardInitDxe (BoardInitWireless) has
*  muxed UART1 onto its M0 pins with RTS/CTS, ungated it with SCLK_UART1
*  from xin24m ("clock-frequency" below), left BT_REG_ON and BT_WAKE low
*  as GPIO outputs, and turned on the RK809 32 kHz CLKOUT2 (the LPO).
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (BTH0) {
    Name (_HID, "RKCP4343")
    Name (_UID, 0)
    Name (_DDN, "AP6212 BCM43430A1 Bluetooth on UART1")

    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE650000, 0x100)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 149 }
        GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                "\\_SB.GPI2", 0, ResourceConsumer) { 15 }
        GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                "\\_SB.GPI2", 0, ResourceConsumer) { 17 }
    })

    Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "brcm,bcm43430a1-bt" },
            Package () { "clock-frequency", 24000000 },
            Package () { "max-speed", 1500000 },
            Package () { "reg-shift", 2 },
            Package () { "reg-io-width", 4 },
        }
    })

    Method (_STA) { Return (0xF) }
}
