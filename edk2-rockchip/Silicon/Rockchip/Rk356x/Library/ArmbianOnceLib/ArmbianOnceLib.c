/** @file
 *
 *  What the ArmbianOnce application and the boot manager both have to know
 *  about Armbian's own U-Boot on a TaishanPi 1M: whether the SPL takes a
 *  request, and where a U-Boot is.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <ArmbianOnce.h>
#include <Guid/FileInfo.h>
#include <Library/ArmbianOnceLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/SimpleFileSystem.h>

#define SECTOR          512
#define FIT_HEADER_MAX  SIZE_64KB

/**
  TRUE if Handle is on the MMC controller at BaseAddress: the eMMC (SDHCI,
  a NonDiscoverable device, see EmmcDxe) or the SD card (MshcDxe, whose
  device path starts with a memory-mapped node at its base).
**/
STATIC
BOOLEAN
IsOnController (
  IN EFI_HANDLE  Handle,
  IN UINT64      BaseAddress
  )
{
  EFI_DEVICE_PATH_PROTOCOL           *DevicePath;
  EFI_HANDLE                         DeviceHandle;
  NON_DISCOVERABLE_DEVICE            *Device;
  EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR  *Descriptor;

  DevicePath = DevicePathFromHandle (Handle);
  if ((DevicePath == NULL) || (DevicePathType (DevicePath) != HARDWARE_DEVICE_PATH)) {
    return FALSE;
  }

  if (DevicePathSubType (DevicePath) == HW_MEMMAP_DP) {
    return ((MEMMAP_DEVICE_PATH *)DevicePath)->StartingAddress == BaseAddress;
  }

  if (  (DevicePathSubType (DevicePath) != HW_VENDOR_DP)
     || EFI_ERROR (gBS->LocateDevicePath (&gEdkiiNonDiscoverableDeviceProtocolGuid, &DevicePath, &DeviceHandle))
     || EFI_ERROR (gBS->HandleProtocol (DeviceHandle, &gEdkiiNonDiscoverableDeviceProtocolGuid, (VOID **)&Device)))
  {
    return FALSE;
  }

  Descriptor = &Device->Resources[0];
  return (Descriptor->Desc == ACPI_ADDRESS_SPACE_DESCRIPTOR) &&
         (Descriptor->ResType == ACPI_ADDRESS_SPACE_TYPE_MEM) &&
         (Descriptor->AddrRangeMin == BaseAddress);
}

/**
  TRUE if the device path ends in an eMMC hardware partition other than the
  user data area (boot1, boot2, general purpose ones): EmmcDxe ends those
  in Ctrl(n) with n > 0.
**/
STATIC
BOOLEAN
IsEmmcHwPartition (
  IN EFI_DEVICE_PATH_PROTOCOL  *DevicePath
  )
{
  EFI_DEVICE_PATH_PROTOCOL  *Last = NULL;

  for ( ; !IsDevicePathEnd (DevicePath); DevicePath = NextDevicePathNode (DevicePath)) {
    Last = DevicePath;
  }

  return (Last != NULL) &&
         (DevicePathType (Last) == HARDWARE_DEVICE_PATH) &&
         (DevicePathSubType (Last) == HW_CONTROLLER_DP) &&
         (((CONTROLLER_DEVICE_PATH *)Last)->ControllerNumber != 0);
}

/**
  Open Handle as a whole disk with media: not a partition, not an eMMC boot
  or general purpose hardware partition.
**/
BOOLEAN
EFIAPI
ArmbianOnceOpenDisk (
  IN  EFI_HANDLE  Handle,
  OUT ARMBIAN_ONCE_DISK     *Disk
  )
{
  ZeroMem (Disk, sizeof (*Disk));
  Disk->Handle     = Handle;
  Disk->DevicePath = DevicePathFromHandle (Handle);

  if (  (Disk->DevicePath == NULL)
     || EFI_ERROR (gBS->HandleProtocol (Handle, &gEfiBlockIoProtocolGuid, (VOID **)&Disk->BlockIo))
     || EFI_ERROR (gBS->HandleProtocol (Handle, &gEfiDiskIoProtocolGuid, (VOID **)&Disk->DiskIo)))
  {
    return FALSE;
  }

  return Disk->BlockIo->Media->MediaPresent &&
         !Disk->BlockIo->Media->LogicalPartition &&
         !IsEmmcHwPartition (Disk->DevicePath);
}

BOOLEAN
EFIAPI
ArmbianOnceFindEmmc (
  OUT ARMBIAN_ONCE_DISK  *Disk
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;
  BOOLEAN     Found = FALSE;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }

  for (Index = 0; Index < Count && !Found; Index++) {
    Found = IsOnController (Handles[Index], FixedPcdGet32 (PcdEmmcDxeBaseAddress)) &&
            ArmbianOnceOpenDisk (Handles[Index], Disk);
  }

  FreePool (Handles);
  return Found;
}

EFI_STATUS
EFIAPI
ArmbianOnceDiskRead (
  IN  ARMBIAN_ONCE_DISK  *Disk,
  IN  UINT64   Offset,
  IN  UINTN    Size,
  OUT VOID     *Buffer
  )
{
  return Disk->DiskIo->ReadDisk (Disk->DiskIo, Disk->BlockIo->Media->MediaId, Offset, Size, Buffer);
}

STATIC
BOOLEAN
PropIs (
  IN CONST VOID   *Fdt,
  IN INT32        Node,
  IN CONST CHAR8  *Name,
  IN CONST CHAR8  *Value
  )
{
  CONST CHAR8  *Prop;
  INT32        Len;

  Prop = FdtGetProp (Fdt, Node, Name, &Len);
  return (Prop != NULL) && (Len == (INT32)AsciiStrSize (Value)) &&
         (CompareMem (Prop, Value, Len) == 0);
}

/**
  The FIT os property, compared as U-Boot does (genimg_get_os_id() uses
  strcasecmp): binman writes "U-Boot", mkimage users often "u-boot".
**/
STATIC
BOOLEAN
OsIs (
  IN CONST VOID   *Fdt,
  IN INT32        Node,
  IN CONST CHAR8  *Value
  )
{
  CONST CHAR8  *Prop;
  INT32        Len;

  Prop = FdtGetProp (Fdt, Node, "os", &Len);
  return (Prop != NULL) && (Len > 0) && (Prop[Len - 1] == '\0') &&
         (AsciiStriCmp (Prop, Value) == 0);
}

/**
  TRUE if Header starts an arm64 U-Boot FIT: one of its images is os
  "u-boot", arch "arm64", and no image names another architecture.  Extent
  gets how many bytes it spans with its external data, rounded up to a
  sector.
**/
BOOLEAN
EFIAPI
ArmbianOnceIsUBootFit (
  IN  VOID   *Header,
  IN  UINTN  Size,
  OUT UINTN  *Extent  OPTIONAL
  )
{
  UINT32        Total;
  INT32         Images;
  INT32         Node;
  INT32         Len;
  CONST UINT32  *Prop;
  UINT64        Start;
  UINT64        DataSize;
  UINT64        Max;
  BOOLEAN       UBoot = FALSE;

  if ((Size < sizeof (FDT_HEADER)) || (FdtCheckHeader (Header) != 0)) {
    return FALSE;
  }

  Total = FdtTotalSize (Header);
  if ((Total > Size) || (Total > FIT_HEADER_MAX)) {
    return FALSE;
  }

  Images = FdtPathOffset (Header, "/images");
  if (Images < 0) {
    return FALSE;
  }

  //
  // This firmware's own FIT ("uboot", described "UEFI"; "edk2" in
  // edk2-rk3576's) is no Armbian U-Boot.
  //
  if (FdtSubnodeOffset (Header, Images, "edk2") >= 0) {
    return FALSE;
  }

  Node = FdtSubnodeOffset (Header, Images, "uboot");
  if ((Node >= 0) && PropIs (Header, Node, "description", "UEFI")) {
    return FALSE;
  }

  //
  // mkimage -E puts each image's data after the device tree: at an absolute
  // data-position, or at data-offset from the 4-byte aligned end of the tree.
  //
  Max = Total;
  for (Node = FdtFirstSubnode (Header, Images); Node >= 0; Node = FdtNextSubnode (Header, Node)) {
    if (FdtGetProp (Header, Node, "arch", &Len) != NULL) {
      if (!PropIs (Header, Node, "arch", "arm64")) {
        return FALSE;     // built for another CPU
      }

      if (OsIs (Header, Node, "u-boot")) {
        UBoot = TRUE;
      }
    }

    Prop = FdtGetProp (Header, Node, "data-size", &Len);
    if ((Prop == NULL) || (Len != sizeof (UINT32))) {
      continue;     // data inside the tree
    }

    DataSize = Fdt32ToCpu (*Prop);
    Prop     = FdtGetProp (Header, Node, "data-position", &Len);
    if ((Prop != NULL) && (Len == sizeof (UINT32))) {
      Start = Fdt32ToCpu (*Prop);
    } else {
      Prop = FdtGetProp (Header, Node, "data-offset", &Len);
      if ((Prop == NULL) || (Len != sizeof (UINT32))) {
        return FALSE;
      }

      Start = ALIGN_VALUE ((UINT64)Total, 4) + Fdt32ToCpu (*Prop);
    }

    Max = MAX (Max, Start + DataSize);
  }

  if (UBoot && (Extent != NULL)) {
    *Extent = (UINTN)ALIGN_VALUE (Max, SECTOR);
  }

  return UBoot;
}

BOOLEAN
EFIAPI
ArmbianOnceIsUBootFitOnDisk (
  IN  ARMBIAN_ONCE_DISK  *Disk,
  IN  UINT64   Lba,
  OUT UINTN    *Extent  OPTIONAL
  )
{
  VOID     *Header;
  BOOLEAN  Found = FALSE;
  UINT64   Offset;
  UINT64   DiskBytes;

  Offset    = MultU64x32 (Lba, SECTOR);
  DiskBytes = MultU64x32 (Disk->BlockIo->Media->LastBlock + 1, Disk->BlockIo->Media->BlockSize);
  if (Offset + FIT_HEADER_MAX > DiskBytes) {
    return FALSE;
  }

  Header = AllocatePool (FIT_HEADER_MAX);
  if (Header == NULL) {
    return FALSE;
  }

  if (!EFI_ERROR (ArmbianOnceDiskRead (Disk, Offset, FIT_HEADER_MAX, Header))) {
    Found = ArmbianOnceIsUBootFit (Header, FIT_HEADER_MAX, Extent);
  }

  FreePool (Header);
  return Found;
}

/**
  TRUE if the idbloader at sector 64 of the eMMC has an SPL that takes
  requests.  The idbloader is a few hundred KiB; 1 MiB covers it.
**/
BOOLEAN
EFIAPI
ArmbianOnceSplTakesRequests (
  IN ARMBIAN_ONCE_DISK  *Emmc
  )
{
  CONST CHAR8  *Tag    = ARMBIAN_ONCE_SPL_TAG;
  UINTN        TagSize = AsciiStrLen (ARMBIAN_ONCE_SPL_TAG);
  UINTN        Size    = SIZE_1MB;
  UINT8        *Buffer;
  UINTN        Index;
  BOOLEAN      Found = FALSE;

  Buffer = AllocatePool (Size);
  if (Buffer == NULL) {
    return FALSE;
  }

  if (!EFI_ERROR (ArmbianOnceDiskRead (Emmc, ARMBIAN_ONCE_IDB_LBA * SECTOR, Size, Buffer))) {
    for (Index = 0; Index + TagSize <= Size && !Found; Index++) {
      Found = (Buffer[Index] == Tag[0]) && (CompareMem (Buffer + Index, Tag, TagSize) == 0);
    }
  }

  FreePool (Buffer);
  return Found;
}

BOOLEAN
EFIAPI
ArmbianOnceIsOnEmmc (
  IN EFI_HANDLE  Handle
  )
{
  return IsOnController (Handle, FixedPcdGet32 (PcdEmmcDxeBaseAddress));
}

/**
  Has one of the volumes a u-boot-rockchip.bin where the application looks
  for it?  Only whether it is there; the application checks what is in it.
**/
STATIC
BOOLEAN
VolumesHaveUBoot (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *File;
  EFI_FILE_INFO                    *Entry;
  UINTN                            Size;
  BOOLEAN                          Found;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }

  Found = FALSE;
  Entry = AllocatePool (SIZE_4KB);
  for (Index = 0; (Entry != NULL) && (Index < Count) && !Found; Index++) {
    if (  EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))
       || EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
    {
      continue;
    }

    if (!EFI_ERROR (Root->Open (Root, &File, L"\\armbian\\u-boot-rockchip.bin", EFI_FILE_MODE_READ, 0))) {
      File->Close (File);
      Found = TRUE;
    } else if (!EFI_ERROR (Root->Open (Root, &File, L"\\usr\\lib", EFI_FILE_MODE_READ, 0))) {
      while (!Found) {
        Size = SIZE_4KB;
        if (EFI_ERROR (File->Read (File, &Size, Entry)) || (Size == 0)) {
          break;
        }

        Found = (BOOLEAN)(  ((Entry->Attribute & EFI_FILE_DIRECTORY) != 0)
                         && (StrnCmp (Entry->FileName, L"linux-u-boot-", 13) == 0));
      }

      File->Close (File);
    }

    Root->Close (Root);
  }

  if (Entry != NULL) {
    FreePool (Entry);
  }

  FreePool (Handles);
  return Found;
}

EFI_STATUS
EFIAPI
ArmbianOnceProbe (
  VOID
  )
{
  ARMBIAN_ONCE_DISK  Emmc;
  ARMBIAN_ONCE_DISK  Disk;
  EFI_HANDLE         *Handles;
  UINTN              Count;
  UINTN              Index;
  CONST CHAR8        *Where;

  if (!ArmbianOnceFindEmmc (&Emmc)) {
    return EFI_NO_MEDIA;
  }

  if (!ArmbianOnceSplTakesRequests (&Emmc)) {
    DEBUG ((DEBUG_INFO, "%a: the SPL on the eMMC takes no requests\n", __func__));
    return EFI_UNSUPPORTED;
  }

  Where = NULL;
  if (ArmbianOnceIsUBootFitOnDisk (&Emmc, ARMBIAN_ONCE_SLOT_LBA, NULL)) {
    Where = "the eMMC slot";
  } else if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    for (Index = 0; (Index < Count) && (Where == NULL); Index++) {
      if (  !ArmbianOnceIsOnEmmc (Handles[Index])
         && ArmbianOnceOpenDisk (Handles[Index], &Disk)
         && ArmbianOnceIsUBootFitOnDisk (&Disk, ARMBIAN_ONCE_UBOOT_FIT_LBA, NULL))
      {
        Where = "another disk";
      }
    }

    FreePool (Handles);
  }

  if ((Where == NULL) && VolumesHaveUBoot ()) {
    Where = "a file";
  }

  DEBUG ((DEBUG_INFO, "%a: Armbian's U-Boot: %a\n", __func__, (Where != NULL) ? Where : "none"));
  return (Where != NULL) ? EFI_SUCCESS : EFI_NOT_FOUND;
}
