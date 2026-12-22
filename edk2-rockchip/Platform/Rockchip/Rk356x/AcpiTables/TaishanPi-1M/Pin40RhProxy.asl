/** @file
*  TaishanPi 1M: the 40-pin header's GPIO, I2C and SPI for Windows
*  applications (Windows.Devices.Gpio, .I2c, .Spi) through the inbox
*  rhproxy.sys (MSFT8000), as edk2-rk3576's RhProxy.asl does it. Installed
*  only when "40-pin GPIO/I2C/SPI for apps" is on in setup
*  (PcdPin40RhProxy, off by default); Pin40.c sets the pins and clocks
*  under the same option.
*
*  Buses. The DSDT does not declare these controllers, so they are here:
*
*    _CRS 0  SPI3 M1 CS0  "SPI3"  MOSI pin 19, MISO 21, SCLK 23, CS0 24
*    _CRS 1  I2C2 M0      "I2C2"  SDA pin 3, SCL pin 5
*    _CRS 2  I2C3 M1      "I2C3"  SDA pin 27, SCL pin 28
*
*    spi3  0xfe640000  GIC_SPI 106 = GSIV 138   (rk356x-base.dtsi)
*    i2c2  0xfe5b0000  GIC_SPI 48  = GSIV 80
*    i2c3  0xfe5c0000  GIC_SPI 49  = GSIV 81
*
*  GPIO pins (Windows pin number = position below; header pin; SoC pin):
*
*     0  pin 7   GPIO1_A4       7  pin 26  GPIO3_A7
*     1  pin 11  GPIO3_A1       8  pin 29  GPIO3_B0
*     2  pin 13  GPIO3_A2       9  pin 31  GPIO3_C2
*     3  pin 15  GPIO3_A3      10  pin 36  GPIO3_C3
*     4  pin 16  GPIO3_A4      11  pin 37  GPIO0_B7
*     5  pin 18  GPIO3_A5      12  pin 38  GPIO3_B3
*     6  pin 22  GPIO3_A6      13  pin 40  GPIO3_B4
*
*    then, while "40-pin PWM" is off:
*
*    14  pin 12  GPIO3_C4      16  pin 33  GPIO3_B1
*    15  pin 32  GPIO3_C5      17  pin 35  GPIO3_B2
*
*    then, while "40-pin UART" is off:
*
*    18  pin 8   GPIO3_B7      19  pin 10  GPIO3_C0
*
*  Pin numbers are positions (GPIO-UseDescriptorPinNumbers is not set).
*  This table must not name anything another optional table declares:
*  whether the PWM and UART pins are in _CRS is PWON and UAON, which
*  Pin40.c sets to 1 when it lets those tables through.
*
*  Pulls are PullDefault: the RK3566's power-on pulls were not checked pin
*  by pin, and rk3xgpio does not change a pull.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#define RHPX_GPIO(Controller, Pin) \
  GpioIo (Shared, PullDefault, 0, 0, IoRestrictionNone, Controller, 0, ResourceConsumer, , ) { Pin } \
  GpioInt (Edge, ActiveBoth, Shared, PullDefault, 0, Controller, 0, ResourceConsumer, , ) { Pin }

DefinitionBlock ("Pin40RhProxy.aml", "SSDT", 2, "RKCP  ", "RKRHPX  ", 1)
{
  External (\_SB.GPI0, DeviceObj)
  External (\_SB.GPI1, DeviceObj)
  External (\_SB.GPI3, DeviceObj)

  Scope (\_SB_) {
    //
    // The same controller and driver as I2C1 (I2c.asl), and the same
    // clk_i2c: CRU_CLKSEL_CON71[9:8] = 0, 200 MHz.
    //
    Device (I2C2) {
      Name (_HID, "RKCP3001")
      Name (_CID, "PRP0001")
      Name (_UID, 2)
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE5B0000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 80 }
      })
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "compatible", Package () { "rockchip,rk3568-i2c", "rockchip,rk3399-i2c" } },
          Package () { "clock-frequency", 100000 },
          Package () { "rockchip,bclk", 200000000 },
          Package () { "#address-cells", 1 },
          Package () { "#size-cells", 0 },
        }
      })
      Method (_STA) { Return (0xF) }
    }

    Device (I2C3) {
      Name (_HID, "RKCP3001")
      Name (_CID, "PRP0001")
      Name (_UID, 3)
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE5C0000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 81 }
      })
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "compatible", Package () { "rockchip,rk3568-i2c", "rockchip,rk3399-i2c" } },
          Package () { "clock-frequency", 100000 },
          Package () { "rockchip,bclk", 200000000 },
          Package () { "#address-cells", 1 },
          Package () { "#size-cells", 0 },
        }
      })
      Method (_STA) { Return (0xF) }
    }

    // clk_spi3 = 200 MHz (Pin40.c); rk3xspi, 8-bit frames only
    Device (SPI3) {
      Name (_HID, "RKCP3003")
      Name (_CID, "PRP0001")
      Name (_UID, 3)
      Name (_CCA, 0)
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE640000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 138 }
      })
      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "compatible", Package () { "rockchip,rk3568-spi", "rockchip,rk3066-spi" } },
          Package () { "clock-frequency", 200000000 },
          Package () { "num-cs", 1 },
        }
      })
      Method (_STA) { Return (0xF) }
    }

    Device (RHPX) {
      Name (_HID, "MSFT8000")
      Name (_CID, "MSFT8000")
      Name (_UID, 1)

      Name (RBUF, ResourceTemplate () {
        SPISerialBusV2 (0, PolarityLow, FourWireMode, 8, ControllerInitiated, 4000000,
                        ClockPolarityLow, ClockPhaseFirst, "\\_SB.SPI3",
                        0, ResourceConsumer, , Exclusive, )
        I2CSerialBusV2 (0xFFFF, ControllerInitiated, 0, AddressingMode7Bit, "\\_SB.I2C2",
                        0, ResourceConsumer, , Exclusive, )
        I2CSerialBusV2 (0xFFFF, ControllerInitiated, 0, AddressingMode7Bit, "\\_SB.I2C3",
                        0, ResourceConsumer, , Exclusive, )
        RHPX_GPIO ("\\_SB.GPI1", 4)
        RHPX_GPIO ("\\_SB.GPI3", 1)
        RHPX_GPIO ("\\_SB.GPI3", 2)
        RHPX_GPIO ("\\_SB.GPI3", 3)
        RHPX_GPIO ("\\_SB.GPI3", 4)
        RHPX_GPIO ("\\_SB.GPI3", 5)
        RHPX_GPIO ("\\_SB.GPI3", 6)
        RHPX_GPIO ("\\_SB.GPI3", 7)
        RHPX_GPIO ("\\_SB.GPI3", 8)
        RHPX_GPIO ("\\_SB.GPI3", 18)
        RHPX_GPIO ("\\_SB.GPI3", 19)
        RHPX_GPIO ("\\_SB.GPI0", 15)
        RHPX_GPIO ("\\_SB.GPI3", 11)
        RHPX_GPIO ("\\_SB.GPI3", 12)
      })
      Name (PBUF, ResourceTemplate () {
        RHPX_GPIO ("\\_SB.GPI3", 20)
        RHPX_GPIO ("\\_SB.GPI3", 21)
        RHPX_GPIO ("\\_SB.GPI3", 9)
        RHPX_GPIO ("\\_SB.GPI3", 10)
      })
      Name (UBUF, ResourceTemplate () {
        RHPX_GPIO ("\\_SB.GPI3", 15)
        RHPX_GPIO ("\\_SB.GPI3", 16)
      })

      //
      // 1: the PWM or UART table is installed and owns those pins. Pin40.c
      // patches them: keep each a plain Name with a 0 initialiser.
      //
      Name (PWON, 0)
      Name (UAON, 0)

      Method (_CRS, 0x0, NotSerialized) {
        Local0 = RBUF
        If (!PWON) {
          Local0 = ConcatenateResTemplate (Local0, PBUF)
        }
        If (!UAON) {
          Local0 = ConcatenateResTemplate (Local0, UBUF)
        }
        Return (Local0)
      }

      Name (_DSD, Package () {
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
          Package () { "bus-SPI-SPI3", Package () { 0 } },
          Package () { "SPI3-MinClockInHz", 3100 },
          Package () { "SPI3-MaxClockInHz", 50000000 },
          Package () { "SPI3-SupportedDataBitLengths", Package () { 8 } },
          Package () { "bus-I2C-I2C2", Package () { 1 } },
          Package () { "bus-I2C-I2C3", Package () { 2 } },
          Package () { "GPIO-SupportedDriveModes", 0x9 },
        }
      })
      Method (_STA) { Return (0xF) }
    }
  }
}
