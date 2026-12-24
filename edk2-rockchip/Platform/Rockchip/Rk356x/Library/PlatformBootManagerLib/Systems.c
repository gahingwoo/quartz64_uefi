/** @file
 *
 *  This board for the start list, edk2-extras' SystemPickerLib: its name and
 *  link, Armbian's own U-Boot (docs/ARMBIAN-ONCE.md) and the GPU that can be
 *  hidden from Windows.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <ConfigVars.h>
#include <Guid/GlobalVariable.h>
#include <Library/ArmbianOnceLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/SystemPickerLib.h>
#include <Library/UefiBootManagerLib.h>

#include "PlatformBm.h"
#include "ProjectLink.h"

//
// Settings of a firmware before the start list: "Default Boot" (1: Armbian
// (U-Boot)), and the mark of the boot option having been put first for it.
//
#define OLD_DEFAULT_BOOT_VARIABLE  L"DefaultBoot"
#define OLD_FIRST_VARIABLE         L"ArmbianOnceFirst"

//
// The boot command the SPL gives Armbian's U-Boot (uboot/v2026.10/tspi1m/
// spl.config): boot.scr of partitions 1 to 4 of mmc 0, the eMMC, and only
// then U-Boot's own order, which starts with the SD card.
//
STATIC CONST BOOT_ENTRY_UBOOT_FIRST  mUBootFirst = { BootEntryDriveEmmc, 4 };

STATIC CHAR16  mBoard[64];

STATIC
BOOLEAN
EFIAPI
SystemsHaveTouchKeys (
  VOID
  )
{
  return PlatformHasTouchKeys ();
}

STATIC
EFI_STATUS
EFIAPI
SystemsProbeUBoot (
  IN OUT CHAR16  *Name,
  IN     UINTN   NameChars
  )
{
  return ArmbianOnceProbe ();
}

/**
  The SD card's path starts with the memory of its controller (MshcDxe) and
  has no SD node.  The eMMC's has one, but not in QEMU (Platform/QemuTest).
**/
STATIC
BOOT_ENTRY_DRIVE
EFIAPI
SystemsDriveOf (
  IN CONST EFI_DEVICE_PATH_PROTOCOL  *DevicePath
  )
{
  ARMBIAN_ONCE_DISK  Emmc;
  UINTN              Size;

  if (  (DevicePathType (DevicePath) == HARDWARE_DEVICE_PATH)
     && (DevicePathSubType (DevicePath) == HW_MEMMAP_DP)
     && (((CONST MEMMAP_DEVICE_PATH *)DevicePath)->StartingAddress == FixedPcdGet32 (PcdMshcDxeBaseAddress)))
  {
    return BootEntryDriveSd;
  }

  if (ArmbianOnceFindEmmc (&Emmc)) {
    Size = GetDevicePathSize (Emmc.DevicePath) - END_DEVICE_PATH_LENGTH;
    if ((GetDevicePathSize (DevicePath) > Size) && (CompareMem (DevicePath, Emmc.DevicePath, Size) == 0)) {
      return BootEntryDriveEmmc;
    }
  }

  return BootEntryDriveUnknown;
}

STATIC
BOOLEAN
EFIAPI
SystemsWindowsHasGpu (
  VOID
  )
{
  return (BOOLEAN)(  (PcdGet32 (PcdSystemTableMode) != SYSTEM_TABLE_MODE_DT)
                  && (PcdGet8 (PcdAcpiGpu) == ACPI_GPU_ON));
}

STATIC
EFI_STATUS
EFIAPI
SystemsHideGpu (
  IN BOOLEAN  Hide
  )
{
  return PcdSetBoolS (PcdAcpiGpuHideOnce, Hide);
}

STATIC SYSTEM_PICKER_PLATFORM  mSystems = {
  mBoard,
  NULL,                                  // PlatformSystemsInit
  PROJECT_LINK,
  PROJECT_LINK_MORE,
  mProjectQr,
  PROJECT_QR_SIZE,
  &gConfigDxeFormSetGuid,
  SystemsDriveOf,
  SystemsHaveTouchKeys,
  FixedPcdGetBool (PcdArmbianOnceEnable) ? &gRockchipArmbianOnceFileGuid : NULL,
  SystemsProbeUBoot,
  &mUBootFirst,
  SystemsWindowsHasGpu,
  NULL                                   // PlatformSystemsInit
};

VOID
PlatformSystemsInit (
  VOID
  )
{
  UnicodeSPrint (mBoard, sizeof (mBoard), L"%a", (CHAR8 *)FixedPcdGetPtr (PcdPlatformName));
  mSystems.Version = (CONST CHAR16 *)FixedPcdGetPtr (PcdFirmwareVersionString);
  if (FeaturePcdGet (PcdGpuAcpiPowerOn)) {
    mSystems.HideGpu = SystemsHideGpu;
  }

  SystemPickerInit (&mSystems);
}

/**
  Is "Armbian (U-Boot)" the first active option of BootOrder?  Before the
  start list it was active and could be moved there by hand.
**/
STATIC
BOOLEAN
SystemsArmbianIsFirst (
  VOID
  )
{
  EFI_BOOT_MANAGER_LOAD_OPTION  *Options;
  UINTN                         Count;
  UINTN                         Index;
  EFI_DEVICE_PATH_PROTOCOL      *Node;
  EFI_GUID                      *File;
  BOOLEAN                       First;

  First   = FALSE;
  Options = EfiBootManagerGetLoadOptions (&Count, LoadOptionTypeBoot);
  for (Index = 0; Index < Count; Index++) {
    if ((Options[Index].Attributes & (LOAD_OPTION_ACTIVE | LOAD_OPTION_HIDDEN)) != LOAD_OPTION_ACTIVE) {
      continue;
    }

    for (Node = Options[Index].FilePath; !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
      File = EfiGetNameGuidFromFwVolDevicePathNode ((CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Node);
      if ((File != NULL) && CompareGuid (File, &gRockchipArmbianOnceFileGuid)) {
        First = TRUE;
      }
    }

    break;
  }

  EfiBootManagerFreeLoadOptions (Options, Count);
  return First;
}

VOID
PlatformSystemsFind (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT8       Old;
  UINTN       Size;

  if (FixedPcdGetBool (PcdArmbianOnceEnable) && !SystemPickerHasDefault ()) {
    Size = sizeof (Old);
    if (EFI_ERROR (gRT->GetVariable (OLD_DEFAULT_BOOT_VARIABLE, &gConfigDxeFormSetGuid, NULL, &Size, &Old))) {
      Old = 0;
    }

    Status = SystemPickerSetDefaultArmbian ((BOOLEAN)((Old == 1) || SystemsArmbianIsFirst ()));
    DEBUG ((DEBUG_INFO, "%a: Default Boot %u of an older firmware taken over: %r\n", __func__, Old, Status));
    if (!EFI_ERROR (Status)) {
      gRT->SetVariable (OLD_DEFAULT_BOOT_VARIABLE, &gConfigDxeFormSetGuid, 0, 0, NULL);
      gRT->SetVariable (OLD_FIRST_VARIABLE, &gRk356xTokenSpaceGuid, 0, 0, NULL);
    }
  }

  //
  // Which disk the variables are on is not known here: only entries of a disk
  // this firmware has seen are deleted.
  //
  SystemPickerFindSystems (NULL);
}
