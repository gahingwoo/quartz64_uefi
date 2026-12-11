/** @file
*  TaishanPi 1M: I2S1 to the RK809 codec (rk3566-lckfb-tspi.dts sound:
*  simple-audio-card, format i2s, mclk-fs 256, cpu &i2s1_8ch, codec
*  &rk809), and the PL330 that feeds it.
*
*  Windows drivers (woa-rk3576, branch tspi1m-audio): rk3xi2sbus and
*  csaudiork3x on I2S1 (RKCP6004; RKCP3004 is the RK3576 SAI, another IP),
*  rk809codec on I2C0.CODC (RKCP6809), pl330dma on DMA1 (ARMH0330).
*
*  rk356x-base.dtsi:
*    i2s1_8ch: i2s@fe410000, rockchip,rk3568-i2s-tdm, GIC_SPI 53 = GSIV 85,
*      dmas = <&dmac1 3>, <&dmac1 2>, dma-names = "rx", "tx"
*    dmac1: dma-controller@fe550000, arm,pl330, length 0x4000,
*      GIC_SPI 16 and 15 = GSIV 48 and 47
*  The board's &i2s1_8ch has rockchip,trcm-sync-tx-only: RX runs on the
*  TX clocks.
*
*  The firmware sets up what Windows cannot, in ACPI mode only
*  (BoardInitDxe, BoardInitAudio): i2s1m0 pins, a 12.288 MHz mclk (256 fs
*  at 48 kHz) from GPLL through the fractional divider, the I2S1 clock
*  gates, and the GRF MCLK direction for trcm-sync-tx-only. I2S1 and DMA1
*  report themselves only when CRU_CLKSEL_CON15 holds what BoardInitAudio
*  writes there (its reset value selects no fractional divider), as SAI1
*  does on the RK3576.
*
*  The PL330 programs are 32-bit: the audio buffer has to be below 4 GB
*  (the drivers allocate it so).
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

//
// CRU_CLKSEL_CON15 (0xFDD20000 + 0x100 + 15 * 4): clk_i2s1_8ch_tx_src from
// GPLL divided by 1, clk_i2s1_8ch_tx from the fractional divider,
// i2s1_mclkout_tx from clk_i2s1_8ch_tx (mask 0x8F7F, value 0x0400).
//
OperationRegion (I2SC, SystemMemory, 0xFDD2013C, 0x4)
Field (I2SC, DWordAcc, NoLock, Preserve) {
    C015, 32
}

Device (DMA1) {
    Name (_HID, "ARMH0330")
    Name (_UID, 1)
    Name (_CCA, 0)
    Method (_STA) {
        If ((C015 & 0x8F7F) == 0x0400) {
            Return (0xF)
        }
        Return (0x0)
    }
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE550000, 0x4000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 48 }
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 47 }
    })
    Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package (2) { "ctlrName", "DMA1" },
        }
    })
}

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
            Package () { "rockchip,dma", "DMA1" },
            Package () { "rockchip,tx", 2 },
            Package () { "rockchip,rx", 3 },
            Package () { "rockchip,tplg", "i2s-speaker" },
            Package () { "rockchip,mclk-fs", 256 },
            Package () { "rockchip,trcm-sync-tx-only", 1 },
            Package () { "format", "i2s" },
            Package () { "mclk-fs", 256 },
            Package () { "codec", "\\_SB.I2C0.CODC" },
        }
    })
    Name (_DEP, Package () { \_SB.DMA1 })
    Method (_STA) {
        If ((C015 & 0x8F7F) == 0x0400) {
            Return (0xF)
        }
        Return (0x0)
    }
}
