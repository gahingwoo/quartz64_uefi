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
