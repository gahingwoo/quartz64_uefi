/** @file
*  TaishanPi 1M: I2S1, the RK809 codec's interface (rk3566-lckfb-tspi.dts
*  sound: simple-audio-card, format i2s, mclk-fs 256, cpu &i2s1_8ch, codec
*  &rk809). Data only: no Windows driver for the RK356x I2S-TDM exists.
*  RKCP6004, not RKCP3004: that is the RK3576 SAI (rk3xi2sbus), another IP.
*
*  rk356x-base.dtsi: i2s1_8ch: i2s@fe410000, rockchip,rk3568-i2s-tdm,
*  GIC_SPI 53 = GSIV 85; DMA from dmac1 requests 2 (tx) and 3 (rx).
*  Pins i2s1m0_sclktx, _lrcktx, _sdi0, _sdo0 and _mclk; not muxed by the
*  firmware.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (I2S1) {
    Name (_HID, "RKCP6004")
    Name (_UID, 1)
    Name (_CCA, 0)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE410000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 85 }
    })
    Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", "rockchip,rk3568-i2s-tdm" },
            Package () { "rockchip,trcm-sync-tx-only", 1 },
            Package () { "format", "i2s" },
            Package () { "mclk-fs", 256 },
            Package () { "codec", "\\_SB.I2C0.CODC" },
        }
    })
    Method (_STA) { Return (0xF) }
}
