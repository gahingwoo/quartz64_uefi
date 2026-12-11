/** @file
 *
 *  Secondary System Description Table (SSDT): a WFI-only idle state (_LPI)
 *  for the four Cortex-A55 cores of the RK356x (\_SB.CPU0..CPU3, Cpu.asl).
 *
 *  Ported from edk2-rk3576 Silicon/Rockchip/RK3576/AcpiTables/CpuIdleWfi.asl
 *  (OEM table ID "RKWFI"), which has the full reasoning. In short: without
 *  any idle state Windows' PoIdle() calls HalProcessorIdle() directly and
 *  never stops the active-time accumulation, so with no _CPC or PEP the
 *  "% Processor Utility" counter, which Task Manager draws, is wall time
 *  over wall time: 100 % on every core whatever the load. The inbox
 *  processor driver (fxppm.sys) registers idle states only from _LPI; an
 *  FFH entry with address 0xFFFFFFFF is its WFI routine, used when the HAL
 *  reports PSCI CPU_SUSPEND. Nothing here calls CPU_SUSPEND: the state is
 *  the same plain WFI the idle loop already runs, so nothing is powered
 *  down and no timer stops.
 *
 *  The Rk356x tables have no _LPI and no \_SB._OSC elsewhere, so there is
 *  nothing to collide with. _OSC grants "Platform Coordinated LPI" (bit 7)
 *  only, which Linux needs before it uses _LPI.
 *
 *  Only boards whose AcpiTables .inf lists this file install it; the
 *  table is ACPI-only and Device Tree mode does not see it.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

DefinitionBlock ("CpuIdleWfi.aml", "SSDT", 2, "RKCP  ", "RKWFI   ", 1)
{
  External (\_SB.CPU0, DeviceObj)
  External (\_SB.CPU1, DeviceObj)
  External (\_SB.CPU2, DeviceObj)
  External (\_SB.CPU3, DeviceObj)

  Scope (\_SB)
  {
    //
    // Platform-wide _OSC (ACPI 6.5, 6.2.11.2). Arg3 is the capabilities
    // buffer: DWORD 0 status, DWORD 1 the OS's support bits. Grant bit 7
    // (_LPI, platform coordinated) and clear the rest.
    //
    Method (_OSC, 4, NotSerialized)
    {
      CreateDWordField (Arg3, 0x00, STS0)
      If (Arg0 == ToUUID ("0811b06e-4a27-44f9-8d60-3cbbc22e7b48"))
      {
        If (Arg1 != One)
        {
          STS0 |= 0x0A          // unrecognized revision
          Return (Arg3)
        }

        If (SizeOf (Arg3) < 8)
        {
          STS0 |= 0x02          // _OSC failure
          Return (Arg3)
        }

        CreateDWordField (Arg3, 0x04, CAP0)
        If ((CAP0 & ~0x80) != Zero)
        {
          STS0 |= 0x10          // capabilities masked
        }

        CAP0 &= 0x80
        Return (Arg3)
      }

      STS0 |= 0x06              // unrecognized UUID
      Return (Arg3)
    }

    Name (PLPI, Package () {
      0,                        // Version
      0,                        // Level Index
      1,                        // Count
      Package () {              // State 0: WFI
        1,                      // Min Residency (us)
        1,                      // Worst Case Wakeup Latency (us)
        1,                      // Flags: enabled
        0,                      // Arch Context Lost Flags: none
        0,                      // Residency Counter Frequency
        0,                      // Enabled Parent State: none
        ResourceTemplate () {   // Entry Method: FFH, WFI
          Register (FFixedHW, 0x20, 0x00, 0xFFFFFFFF, 0x03)
        },
        ResourceTemplate () {   // Residency Counter: none
          Register (SystemMemory, 0, 0, 0, 0)
        },
        ResourceTemplate () {   // Usage Counter: none
          Register (SystemMemory, 0, 0, 0, 0)
        },
        "WFI"
      }
    })
  }

  Scope (\_SB.CPU0) { Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) } }
  Scope (\_SB.CPU1) { Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) } }
  Scope (\_SB.CPU2) { Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) } }
  Scope (\_SB.CPU3) { Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) } }
}
