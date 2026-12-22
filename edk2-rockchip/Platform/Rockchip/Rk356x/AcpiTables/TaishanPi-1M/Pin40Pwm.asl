/** @file
*  TaishanPi 1M: the 40-pin header's PWM pins for Windows applications
*  (woa-rockchip rkpwm, ACPI\RKCP3007), one device per channel. Installed
*  only when "40-pin PWM" is on in setup (PcdPin40Pwm, off by default);
*  Pin40.c sets the pins and clocks under the same option.
*
*    PWM8  M0  header pin 33 (GPIO3_B1)  0xfe6f0000
*    PWM9  M0  header pin 35 (GPIO3_B2)  0xfe6f0010
*    PWM14 M0  header pin 12 (GPIO3_C4)  0xfe700020
*    PWM15 M0  header pin 32 (GPIO3_C5)  0xfe700030
*
*  Addresses from rk356x-base.dtsi. "clock-frequency" is the clock the
*  counters run from, xin24m.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#define PIN40_PWM(Name4, Uid, Base) \
    Device (Name4) { \
      Name (_HID, "RKCP3007") \
      Name (_UID, Uid) \
      Name (_CRS, ResourceTemplate () { \
        Memory32Fixed (ReadWrite, Base, 0x10) \
      }) \
      Name (_DSD, Package () { \
        ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"), \
        Package () { \
          Package () { "clock-frequency", 24000000 }, \
        } \
      }) \
      Method (_STA) { Return (0xF) } \
    }

DefinitionBlock ("Pin40Pwm.aml", "SSDT", 2, "RKCP  ", "RKPWM40 ", 1)
{
  Scope (\_SB_) {
    PIN40_PWM (PWM8, 8, 0xFE6F0000)
    PIN40_PWM (PWM9, 9, 0xFE6F0010)
    PIN40_PWM (PWME, 14, 0xFE700020)
    PIN40_PWM (PWMF, 15, 0xFE700030)
  }
}
