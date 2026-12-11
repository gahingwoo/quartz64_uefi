/** @file
*  TaishanPi 1M: the two I2C buses Windows has a use for, and what is on
*  them. The controllers are for woa-rk3576 rk3xi2c (ACPI\RKCP3001,
*  CoolStar's rk3x I2C driver; its rk3x_i2c_v1_calc_timings covers
*  rk3399/rk356x/rk3588, the same IP). The devices on them have HIDs of
*  their own that no driver binds yet; PLAN.md lists the drivers.
*
*  Controllers (rk356x-base.dtsi):
*    i2c0  0xfdd40000  GIC_SPI 46 = GSIV 78   PMU domain
*    i2c1  0xfe5a0000  GIC_SPI 47 = GSIV 79
*  I2C2..I2C5 are not declared: nothing Windows can use is on them (I2C4
*  is the camera connector). The firmware muxes the I2C0 pins (GPIO0 PB1,
*  PB2; BoardInitPmic) and the I2C1 pins (GPIO0 PB3, PB4; BoardInitTouch)
*  on every boot.
*
*  "rockchip,bclk" is the controller input clock rk3x needs for its SCL
*  dividers; it refuses to start without it. Neither rate has been read
*  back on this board, so each is the highest the clock can plausibly
*  run at: if the real rate is lower, SCL only runs slower.
*    i2c1  clk_i2c, CRU_CLKSEL_CON71[9:8], reset value 0 = gpll_200m;
*          the firmware never changes it (I2cLib.c reads it).
*    i2c0  clk_i2c0 = clk_pdpmu (PPLL or GPLL) / PMU_CLKSEL_CON3 divider,
*          set by the loader; U-Boot runs clk_pdpmu at 100 MHz. I2cLib.c
*          assumes 24 MHz for its default divider.
*
*  Bus speeds: i2c0 has no clock-frequency in the device tree (100 kHz);
*  the screen's touch controller needs 400 kHz on i2c1 (it returns one
*  byte and then 0xff at 100 kHz; Armbian overlay and TouchKeysDxe).
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (I2C0) {
    Name (_HID, "RKCP3001")
    Name (_CID, "PRP0001")
    Name (_UID, 0)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDD40000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 78 }
    })
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "rockchip,rk3568-i2c", "rockchip,rk3399-i2c" } },
            Package () { "clock-frequency", 100000 },
            Package () { "rockchip,bclk", 100000000 },
            Package () { "#address-cells", 1 },
            Package () { "#size-cells", 0 },
        }
    })
    Method (_STA) { Return (0xF) }

    //
    // RK809 PMIC at 0x20 (rk3566-lckfb-tspi.dts pmic@20), INT on GPIO0 PA3
    // (pin 3), level low. The firmware sets every regulator before boot
    // (BoardInitPmic) and Windows has no driver for it: RKCP0809 is for
    // the woa-rk3576 null driver (rk3576-null.inf lists the RK806 as
    // RKCP0806 the same way). The RK809's 32 kHz CLKOUT2 is the LPO of
    // the AP6212 Wi-Fi/Bluetooth module. Its power key is PWRK below.
    // Shared, because the codec and PWRK below are the same chip at the
    // same address, and PWRK uses the same interrupt line.
    //
    Device (PMIC) {
        Name (_HID, "RKCP0809")
        Name (_UID, 0)
        Name (_CRS, ResourceTemplate () {
            I2cSerialBusV2 (0x0020, ControllerInitiated, 100000,
                            AddressingMode7Bit, "\\_SB.I2C0",
                            0x00, ResourceConsumer, , Shared,)
            GpioInt (Level, ActiveLow, Shared, PullUp, 0, "\\_SB.GPI0") { 3 }
        })
        Method (_STA) { Return (0xF) }
    }

    //
    // The RK809's power key (PWRON) as the OS's power button: a second
    // device on the PMIC's address, the same shape as edk2-rk3576's
    // \_SB.I2C1.PWRK (RKCP806B) for the RK806. The key is wired to the
    // PMIC, which reports a press and a release as PWRON_FALL and
    // PWRON_RISE, INT_STS_REG0 (0xf8) bits 0 and 1, and holds its INT
    // line (GPIO0_A3, level low, pull-up) low until the status is
    // written back as 1 (mainline rk808.h RK817_INT_STS_REG0,
    // rk8xx-core.c rk817_irq_chip: masks 0xf9/0xfb/0xfd, set = masked;
    // polarity RK817_SYS_CFG(1) 0xf2 bit 1, 0 = active low).
    //
    // RKCP809B is for woa rk806pwrkey with an RK809 register variant
    // (the RK806's are INT_STS0 0x77 and its own masks). BoardInitDxe, in
    // ACPI mode, makes GPIO0_A3 a pulled-up GPIO input and at
    // ExitBootServices sets the interrupt active low with only the two
    // PWRON sources unmasked and clears what is pending. The PMIC's own
    // long press (power off) is untouched.
    //
    Device (PWRK) {
        Name (_HID, "RKCP809B")
        Name (_UID, 0)
        Name (_CRS, ResourceTemplate () {
            I2cSerialBusV2 (0x0020, ControllerInitiated, 100000,
                            AddressingMode7Bit, "\\_SB.I2C0",
                            0x00, ResourceConsumer, , Shared,)
            GpioInt (Level, ActiveLow, Shared, PullUp, 0, "\\_SB.GPI0") { 3 }
        })
        Method (_STA) { Return (0xF) }
    }

    //
    // The RK809's audio codec, on I2S1 (Audio.asl). Data only: no Windows
    // driver for it exists. The board has a speaker connector and no
    // headphone jack: the codec must be routed to SPK (Armbian bsp
    // lckfb-tspi-1m-speaker sets "Playback Mux" to SPK); the device tree's
    // hp-det pin GPIO4 PC6 is wired to nothing and is not declared.
    // MCLK is I2S1_MCLKOUT_TX on i2s1m0_mclk.
    //
    Device (CODC) {
        Name (_HID, "RKCP6809")
        Name (_UID, 0)
        Name (_CRS, ResourceTemplate () {
            I2cSerialBusV2 (0x0020, ControllerInitiated, 100000,
                            AddressingMode7Bit, "\\_SB.I2C0",
                            0x00, ResourceConsumer, , Shared,)
        })
        Name (_DSD, Package () {
            ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
                Package () { "compatible", "rockchip,rk809-codec" },
                Package () { "rockchip,mic-in-differential", 1 },
                Package () { "rockchip,output", "speaker" },
                Package () { "rockchip,i2s", "\\_SB.I2S1" },
                Package () { "rockchip,mclk-fs", 256 },
            }
        })
        Method (_STA) { Return (0xF) }
    }
}

Device (I2C1) {
    Name (_HID, "RKCP3001")
    Name (_CID, "PRP0001")
    Name (_UID, 1)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFE5A0000, 0x1000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 79 }
    })
    Name (_DSD, Package () {
        ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
        Package () {
            Package () { "compatible", Package () { "rockchip,rk3568-i2c", "rockchip,rk3399-i2c" } },
            Package () { "clock-frequency", 400000 },
            Package () { "rockchip,bclk", 200000000 },
            Package () { "#address-cells", 1 },
            Package () { "#size-cells", 0 },
        }
    })
    Method (_STA) { Return (0xF) }

    //
    // The 3.1 inch DSI screen's touch controller, a CST128-A whose firmware
    // speaks the FocalTech FT5x06 registers, at 0x38 (Armbian overlay
    // lckfb-tspi-1m-dsi-c42388916: edt,edt-ft5406). INT GPIO1 PA0 (pin 0),
    // falling edge, needs the pull-up; RST GPIO1 PA1 (pin 1), active low.
    // 480 x 800, X axis runs right to left. BoardInitTouch resets it on
    // every boot. Present only with the screen plugged in; the table does
    // not know whether it is.
    //
    // RKCP5406: no Windows FT5x06 driver here; gt9271 (RKCP9271) is
    // Goodix-only.
    //
    Device (TCH0) {
        Name (_HID, "RKCP5406")
        Name (_UID, 0)
        Name (_CRS, ResourceTemplate () {
            I2cSerialBusV2 (0x0038, ControllerInitiated, 400000,
                            AddressingMode7Bit, "\\_SB.I2C1",
                            0x00, ResourceConsumer, , Exclusive,)
            GpioInt (Edge, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GPI1") { 0 }
            GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                    "\\_SB.GPI1", 0, ResourceConsumer) { 1 }
        })
        Name (_DSD, Package () {
            ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
                Package () { "compatible", "edt,edt-ft5406" },
                Package () { "touchscreen-size-x", 480 },
                Package () { "touchscreen-size-y", 800 },
                Package () { "touchscreen-inverted-x", 1 },
            }
        })
        Method (_STA) { Return (0xF) }
    }

    //
    // The screen's GP7101 I2C-to-PWM backlight chip at 0x58: register 0x03
    // takes an 8-bit duty, 0xFF turns the backlight off, so the largest
    // usable value is 0xFE; the firmware writes 0x80. Which direction is
    // brighter is disputed (the Armbian overlay sets lckfb,pwm-inverted,
    // the firmware's notes say larger is brighter); check on the board.
    // Enable GPIO0 PC4 (pin 20), active high, which the firmware leaves
    // high. RKCP7101: no Windows driver yet.
    //
    Device (BKL0) {
        Name (_HID, "RKCP7101")
        Name (_UID, 0)
        Name (_CRS, ResourceTemplate () {
            I2cSerialBusV2 (0x0058, ControllerInitiated, 400000,
                            AddressingMode7Bit, "\\_SB.I2C1",
                            0x00, ResourceConsumer, , Exclusive,)
            GpioIo (Exclusive, PullNone, 0, 0, IoRestrictionOutputOnly,
                    "\\_SB.GPI0", 0, ResourceConsumer) { 20 }
        })
        Name (_DSD, Package () {
            ToUUID("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
            Package () {
                Package () { "compatible", "lckfb,gp7101-backlight" },
                Package () { "max-brightness", 254 },
                Package () { "default-brightness", 128 },
            }
        })
        Method (_STA) { Return (0xF) }
    }
}
