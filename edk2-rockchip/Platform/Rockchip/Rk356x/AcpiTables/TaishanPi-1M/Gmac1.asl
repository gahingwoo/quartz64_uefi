/** @file
*  TaishanPi 1M: GMAC1, the Ethernet port on the bottom expansion board
*  (39-pin, "4G HUB2.0 ET100 HS"), for woa-rk3576 dwc_eqos (ACPI\RKCP6543).
*
*  Shaped like edk2-rk3576's Gmac1.asl (same HID, _CID, _DSD keys and
*  _DSM), with the RK3566's block: GMAC1 at 0xFE010000, macirq GIC_SPI 32
*  and eth_wake_irq GIC_SPI 29 (rk356x-base.dtsi gmac1), GSIV 64 and 61.
*  dwc_eqos uses the first interrupt. The compatible list is the one the
*  shared Gmac.asl gives Linux's dwc-qos-eth (PRP0001).
*
*  The firmware has done everything the OS cannot: pins (M1), the 125 MHz
*  CRU clock, the tx/rx delays 0x4f/0x25, the PHY reset and its delay
*  setup, and the MAC address in MAC_ADDRESS0 (BoardInitDxe,
*  BoardInitGmac1). dwc_eqos accepts the MAC only if its MAC_VERSION
*  SNPSVER is 0x51..0x52; the firmware logs the register at boot.
*
*  The RGMII TX clock has to follow the link speed: dwc_eqos calls _DSM
*  function 1 with 1000, 100 or 10, which sets clk_gmac1_rgmii_speed,
*  CRU_CLKSEL_CON33 (0xFDD20184) bits [5:4]: 0 = clk_gmac1 (125 MHz),
*  3 = /5 (25 MHz), 2 = /50 (2.5 MHz) (clk-rk3568.c). The register is
*  write-masked (upper 16 bits).
*
*  Present whether or not the expansion board is fitted: without it the
*  driver starts and reports no link.
*
*  Copyright (c) 2022, Jared McNeill <jmcneill@invisible.ca>
*  Copyright (c) 2023, Mario Bălănică <mariobalanica02@gmail.com>
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (MAC1) {
    Name (_HID, "RKCP6543")
    Name (_CID, Package () { "PRP0001" })
    Name (_UID, 3)
    Name (_CCA, Zero)
    Method (_STA) { Return (0xF) }

    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE010000, 0x10000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 64, 61 }
    })

    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "snps,dwc-qos-ethernet-4.10", "snps,dwmac-4.20a", "snps,dwmac" } },
            Package () { "interrupt-names", Package () { "macirq", "eth_wake_irq" } },
            Package () { "phy-mode", "rgmii" },
            Package () { "snps,mixed-burst", 1 },
            Package () { "snps,tso", 1 },
            Package () { "snps,axi-config", "AXIC" },
        }
    })

    Name (AXIC, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "snps,wr_osr_lmt", 4 },
            Package () { "snps,rd_osr_lmt", 8 },
            Package () { "snps,blen", Package () { 0, 0, 0, 0, 16, 8, 4 } },
        }
    })

    OperationRegion (CRUS, SystemMemory, 0xFDD20184, 0x4)
    Field (CRUS, DWordAcc, NoLock, Preserve) {
        CS33, 32
    }

    Method (_DSM, 4, Serialized) {
        If (Arg0 == ToUUID ("d637828d-556c-4829-966a-237072f00ff1")) {
            Switch (ToInteger (Arg2)) {
                //
                // Function 0: function 1 is supported
                //
                Case (0) {
                    Return (Buffer () { 0x03 })
                }

                //
                // Function 1: set the RGMII TX clock for a link speed
                //
                Case (1) {
                    Switch (ToInteger (DerefOf (Arg3[0]))) {
                        Case (1000) {
                            CS33 = 0x00300000   // clk_gmac1, 125 MHz
                        }
                        Case (100) {
                            CS33 = 0x00300030   // clk_gmac1 / 5, 25 MHz
                        }
                        Case (10) {
                            CS33 = 0x00300020   // clk_gmac1 / 50, 2.5 MHz
                        }
                    }
                    Return (Buffer () { 0x00 })
                }
            }
        }
        Return (Buffer () { 0x00 })
    }
}
