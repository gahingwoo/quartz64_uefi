/** @file
*  TaishanPi 1M: UART3 on the 40-pin header for Windows applications
*  (woa-rockchip rk3xuart, ACPI\RKCP3006). Installed only when "40-pin
*  UART" is on in setup (PcdPin40Uart, off by default); Pin40.c sets the
*  pins and the clock under the same option.
*
*    UART3 M1  TX header pin 8 (GPIO3_B7), RX pin 10 (GPIO3_C0)
*              0xfe670000, GIC SPI 119 (GSIV 151), port name "UART3"
*
*  Uart.asl already has a \_SB.URT3 (HISI0031) for the same registers,
*  hidden on this board (PcdUart3Status 0), hence the name UA3H.
*
*  "SerCx-FriendlyName" makes SerCx2 publish the port to applications under
*  that name. UART2 is the console and must never be declared this way.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Pin40Uart.aml", "SSDT", 2, "RKCP  ", "RKUART40", 1)
{
  Scope (\_SB_) {
    Device (UA3H) {
      Name (_HID, "RKCP3006")
      Name (_CID, "PRP0001")
      Name (_UID, 3)
      Name (_CCA, 0)
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE670000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 151 }
      })
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "SerCx-FriendlyName", "UART3" },
          Package () { "compatible", Package () { "rockchip,rk3568-uart", "snps,dw-apb-uart" } },
          Package () { "reg-shift", 2 },
          Package () { "reg-io-width", 4 },
          Package () { "clock-frequency", 24000000 },
        }
      })
      Method (_STA) { Return (0xF) }
    }
  }
}
