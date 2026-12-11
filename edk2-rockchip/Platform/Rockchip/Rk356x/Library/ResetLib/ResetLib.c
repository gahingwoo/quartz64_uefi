/** @file
 *
 *  Support ResetSystem Runtime call using PSCI calls.
 *  Signals the gRaspberryPiEventResetGuid event group on reset.
 *
 *  Copyright (c) 2018, Andrei Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2014, Linaro Ltd. All rights reserved.
 *  Copyright (c) 2013-2015, ARM Ltd. All rights reserved.
 *  Copyright (c) 2008-2009, Apple Inc. All rights reserved.
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <PiDxe.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>
#include <Library/ResetSystemLib.h>
#include <Library/ArmSmcLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/I2cLib.h>
#include <Library/IoLib.h>
#include <Library/ResetUtilityLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeLib.h>

#include <IndustryStandard/ArmStdSmc.h>
#include <IndustryStandard/Rk356x.h>

//
// Reset into MaskROM (the BootROM's USB download mode).
//
// The boot mode register of RK3566/RK3568 is PMU_GRF_OS_REG0, offset 0x200
// in the PMU GRF: mainline U-Boot's CONFIG_ROCKCHIP_BOOT_MODE_REG for
// rk3568 is 0xfdc20200 (arch/arm/mach-rockchip/rk3568/Kconfig). The PMU GRF
// is in the always-on PMU domain, so the value is expected to survive the
// PSCI SYSTEM_RESET below (not yet verified on a board).
//
// BOOT_BROM_DOWNLOAD, 0xEF08A53C (U-Boot's
// arch/arm/include/asm/arch-rockchip/boot_mode.h), is the value that asks for
// the BootROM's own download mode. U-Boot's set_back_to_bootrom_dnl_flag ()
// writes it there and resets; the first loader stage that runs after the
// BootROM sees it, clears it and returns to the BootROM, which then waits on
// USB as a MaskROM device (arch/arm/mach-rockchip/bootrom.c,
// check_back_to_brom_dnl_flag ()). On this firmware's boot chain that first
// stage is the rkbin DDR init blob, which makes the same check (it reads
// 0xFDC20200 and compares it with 0xEF08A53C).
//
// Not BOOT_BL_DOWNLOAD (0x5242C301, the "loader" mode of
// include/dt-bindings/soc/rockchip,boot-mode.h): that one asks a vendor
// U-Boot for its rockusb gadget, and nothing on this boot chain acts on it.
//
#define RK356X_BOOT_MODE_REG  (PMU_GRF + 0x200)
#define BOOT_BROM_DOWNLOAD    0xEF08A53CU

//
// RK809/RK817 power off, as mainline rk8xx-core.c rk808_power_off () does
// it for these two: DEV_OFF (bit 0) in SYS_CFG3, RK817_SYS_CFG(3) = 0xf4.
// The chip is told by CHIP_NAME/CHIP_VER (0xed/0xee), as BoardInitDxe
// reads them.
//
#define RK817_CHIP_NAME       0xED
#define RK817_CHIP_VER        0xEE
#define RK817_SYS_CFG3        0xF4
#define RK817_DEV_OFF         BIT0

/**
  Switch the board off through its RK809/RK817 PMIC on I2C0, at boot time.

  PSCI SYSTEM_OFF is handled by the closed rkbin BL31, and whether that
  cuts the PMIC's power on a given board is not known; Linux does not rely
  on it either (the PMIC node is the system-power-controller and Linux
  writes DEV_OFF itself).  So the firmware's own shutdown (the front
  page's Shut Down, the Shell's reset -s, a loader calling ResetSystem
  before ExitBootServices) writes DEV_OFF first.  If the board is still
  running 100 ms later, or the PMIC does not answer, PSCI SYSTEM_OFF
  follows as before.

  Does nothing unless the board sets PcdRk8xxPowerOffI2cAddr.
**/
STATIC
VOID
Rk8xxPowerOff (
  VOID
  )
{
  UINT8       Address;
  UINT8       Register;
  UINT8       Name;
  UINT8       Version;
  UINT8       Value;
  UINT16      Chip;
  EFI_STATUS  Status;

  Address = FixedPcdGet8 (PcdRk8xxPowerOffI2cAddr);
  if (Address == 0) {
    return;
  }

  Register = RK817_CHIP_NAME;
  Status   = I2cRead (I2C0_BASE, Address, &Register, 1, &Name, 1);
  if (!EFI_ERROR (Status)) {
    Register = RK817_CHIP_VER;
    Status   = I2cRead (I2C0_BASE, Address, &Register, 1, &Version, 1);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "ResetLib: PMIC at 0x%02x does not answer: %r\n", Address, Status));
    return;
  }

  Chip = (UINT16)(((UINT16)Name << 4) | (Version >> 4));
  if ((Chip != 0x809) && (Chip != 0x817)) {
    DEBUG ((DEBUG_ERROR, "ResetLib: PMIC at 0x%02x is RK%03X, not RK809/RK817\n", Address, Chip));
    return;
  }

  Register = RK817_SYS_CFG3;
  Status   = I2cRead (I2C0_BASE, Address, &Register, 1, &Value, 1);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "ResetLib: RK%03X SYS_CFG3 read: %r\n", Chip, Status));
    return;
  }

  DEBUG ((DEBUG_INFO, "ResetLib: RK%03X power off (SYS_CFG3 0x%02x)\n", Chip, Value));

  Value   |= RK817_DEV_OFF;
  Register = RK817_SYS_CFG3;
  Status   = I2cWrite (I2C0_BASE, Address, &Register, 1, &Value, 1);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "ResetLib: RK%03X DEV_OFF write: %r\n", Chip, Status));
    return;
  }

  MicroSecondDelay (100000);
  DEBUG ((DEBUG_ERROR, "ResetLib: still running after DEV_OFF, trying PSCI\n"));
}


/**
  Resets the entire platform.

  @param  ResetType             The type of reset to perform.
  @param  ResetStatus           The status code for the reset.
  @param  DataSize              The size, in bytes, of WatchdogData.
  @param  ResetData             For a ResetType of EfiResetCold, EfiResetWarm, or
                                EfiResetShutdown the data buffer starts with a Null-terminated
                                Unicode string, optionally followed by additional binary data.

**/
EFI_STATUS
EFIAPI
LibResetSystem (
  IN EFI_RESET_TYPE   ResetType,
  IN EFI_STATUS       ResetStatus,
  IN UINTN            DataSize,
  IN CHAR16           *ResetData OPTIONAL
  )
{
  ARM_SMC_ARGS ArmSmcArgs;
  UINT32 Delay;

  if (!EfiAtRuntime ()) {
    /*
     * Only if still in UEFI.
     */
    EfiEventGroupSignal (&gRk356xEventResetGuid);

    Delay = PcdGet32 (PcdPlatformResetDelay);
    if (Delay != 0) {
      MicroSecondDelay (Delay);
    }
  }

  switch (ResetType) {
  case EfiResetPlatformSpecific:
    // Map the platform specific reset as reboot
  case EfiResetWarm:
    // Map a warm reset into a cold reset
  case EfiResetCold:
    // Send a PSCI 0.2 SYSTEM_RESET command
    ArmSmcArgs.Arg0 = ARM_SMC_ID_PSCI_SYSTEM_RESET;
    break;
  case EfiResetShutdown:
    if (!EfiAtRuntime ()) {
      // after the variables were written out above; I2C is not mapped at runtime
      Rk8xxPowerOff ();
    }

    // Send a PSCI 0.2 SYSTEM_OFF command
    ArmSmcArgs.Arg0 = ARM_SMC_ID_PSCI_SYSTEM_OFF;
    break;
  default:
    ASSERT (FALSE);
    return EFI_UNSUPPORTED;
  }

  ArmCallSmc (&ArmSmcArgs);

  // We should never be here
  DEBUG ((DEBUG_ERROR, "%a: PSCI Reset failed\n", __FUNCTION__));
  CpuDeadLoop ();
  return EFI_UNSUPPORTED;
}

VOID
EFIAPI
ResetCold (
  VOID
  )
{
  LibResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
}

VOID
EFIAPI
ResetWarm (
  VOID
  )
{
  LibResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
}

VOID
EFIAPI
ResetShutdown (
  VOID
  )
{
  LibResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
}

VOID
EFIAPI
ResetPlatformSpecific (
  IN UINTN  DataSize,
  IN VOID   *ResetData
  )
{
  GUID  *ResetSubtype;

  //
  // The PMU GRF is not mapped for an OS calling at runtime: there this is
  // a plain cold reset.
  //
  if (!EfiAtRuntime () && (DataSize != 0) && (ResetData != NULL)) {
    ResetSubtype = GetResetPlatformSpecificGuid (DataSize, ResetData);
    if ((ResetSubtype != NULL) &&
        CompareGuid (ResetSubtype, &gRockchipResetTypeMaskromGuid))
    {
      DEBUG ((
        DEBUG_INFO,
        "ResetLib: MaskROM reset: writing 0x%08X to 0x%08X\n",
        BOOT_BROM_DOWNLOAD,
        RK356X_BOOT_MODE_REG
        ));
      MmioWrite32 (RK356X_BOOT_MODE_REG, BOOT_BROM_DOWNLOAD);
    }
  }

  ResetCold ();
}

/**
  Initialize any infrastructure required for LibResetSystem () to function.

  @param  ImageHandle   The firmware allocated handle for the EFI image.
  @param  SystemTable   A pointer to the EFI System Table.

  @retval EFI_SUCCESS   The constructor always returns EFI_SUCCESS.

**/
EFI_STATUS
EFIAPI
LibInitializeResetSystem (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return EFI_SUCCESS;
}
