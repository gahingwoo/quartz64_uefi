/** @file
 *
 *  Armbian (U-Boot): boot Armbian's own U-Boot once, then come back here.
 *
 *  The TaishanPi 1M SPL (mainline U-Boot with uboot/v2026.10) boots a
 *  different U-Boot FIT (its own TF-A, U-Boot and U-Boot device tree) for
 *  exactly one boot when it finds a request record on the eMMC.  It erases
 *  the record before it loads anything, so the boot after that is ours
 *  again.  This application, ported from edk2-rk3576:
 *
 *    1. checks that the SPL at eMMC sector 64 knows about requests,
 *    2. puts Armbian's U-Boot FIT into the eMMC slot (sectors 0x2000 to
 *       0x3FFF, free space of the loader partition), copied from, in this
 *       order:
 *         - sector 0x4000 of another whole disk (an Armbian SD card or USB
 *           disk), where Armbian's images have it,
 *         - the newest \armbian\u-boot-rockchip.bin or
 *           \usr\lib\linux-u-boot-*\u-boot-rockchip.bin on any volume the
 *           firmware can read (the FIT is at (0x4000 - 64) * 512 in it),
 *         - or it uses what an earlier run (or rkdeveloptool) left there,
 *    3. writes the request to eMMC sector 0x77FF and restarts.
 *
 *  The request is on the eMMC, as on the RK3576 boards, where nothing on
 *  the chip survives a reset.  docs/ARMBIAN-ONCE.md has the layout.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <ArmbianOnce.h>
#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootEntryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/FdtLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/PartitionInfo.h>
#include <Protocol/SimpleFileSystem.h>

#define SECTOR          512
#define FIT_HEADER_MAX  SIZE_64KB
#define COPY_CHUNK      SIZE_256KB
#define SLOT_BYTES      (ARMBIAN_ONCE_SLOT_SECTORS * SECTOR)

STATIC_ASSERT (sizeof (ARMBIAN_ONCE_REQUEST) == SECTOR, "the request is one sector");

//
// Armbian writes u-boot-rockchip.bin at sector 64, so the FIT inside it,
// which lands on sector 0x4000, starts this far into the file.
//
#define UBOOT_ROCKCHIP_BIN_FIT_OFFSET  ((ARMBIAN_ONCE_UBOOT_FIT_LBA - 64) * SECTOR)

typedef struct {
  EFI_HANDLE                  Handle;
  EFI_DEVICE_PATH_PROTOCOL    *DevicePath;
  EFI_BLOCK_IO_PROTOCOL       *BlockIo;
  EFI_DISK_IO_PROTOCOL        *DiskIo;
} AO_DISK;

/**
  Wait for a key, or 10 seconds: this may run as the default boot with
  nobody at the board, and the boot manager goes on to the next boot option
  when it returns.
**/
STATIC
VOID
WaitForKey (
  VOID
  )
{
  EFI_INPUT_KEY  Key;
  EFI_EVENT      Events[2];
  UINTN          Index;

  Print (L"\nPress any key to go back (or wait 10 seconds).\n");
  gST->ConIn->Reset (gST->ConIn, FALSE);
  Events[0] = gST->ConIn->WaitForKey;
  if (  EFI_ERROR (gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &Events[1]))
     || EFI_ERROR (gBS->SetTimer (Events[1], TimerRelative, 10 * 10000000ULL)))
  {
    gBS->WaitForEvent (1, Events, &Index);
  } else {
    gBS->WaitForEvent (2, Events, &Index);
    gBS->CloseEvent (Events[1]);
  }

  gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
}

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
STATIC
BOOLEAN
OpenDisk (
  IN  EFI_HANDLE  Handle,
  OUT AO_DISK     *Disk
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

STATIC
BOOLEAN
FindEmmc (
  OUT AO_DISK  *Disk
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
            OpenDisk (Handles[Index], Disk);
  }

  FreePool (Handles);
  return Found;
}

STATIC
EFI_STATUS
DiskRead (
  IN  AO_DISK  *Disk,
  IN  UINT64   Offset,
  IN  UINTN    Size,
  OUT VOID     *Buffer
  )
{
  return Disk->DiskIo->ReadDisk (Disk->DiskIo, Disk->BlockIo->Media->MediaId, Offset, Size, Buffer);
}

STATIC
EFI_STATUS
DiskWriteVerify (
  IN AO_DISK  *Disk,
  IN UINT64   Offset,
  IN UINTN    Size,
  IN VOID     *Buffer
  )
{
  EFI_STATUS  Status;
  VOID        *Check;

  Check = AllocatePool (Size);
  if (Check == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = Disk->DiskIo->WriteDisk (Disk->DiskIo, Disk->BlockIo->Media->MediaId, Offset, Size, Buffer);
  if (!EFI_ERROR (Status)) {
    Status = Disk->BlockIo->FlushBlocks (Disk->BlockIo);
  }

  if (!EFI_ERROR (Status)) {
    Status = DiskRead (Disk, Offset, Size, Check);
  }

  if (!EFI_ERROR (Status) && (CompareMem (Check, Buffer, Size) != 0)) {
    Status = EFI_DEVICE_ERROR;
  }

  FreePool (Check);
  return Status;
}

/**
  TRUE if the SPL left the failure record: the last request was taken but
  its U-Boot did not load.  The record is cleared, so asking again works.
  Without this, Default Boot = Armbian (U-Boot) with a broken slot would
  restart the board for ever.
**/
STATIC
BOOLEAN
LastRequestFailed (
  IN AO_DISK  *Emmc
  )
{
  ARMBIAN_ONCE_REQUEST  Record;
  UINT64                Offset = MultU64x32 (ARMBIAN_ONCE_REQUEST_LBA, SECTOR);

  if (  EFI_ERROR (DiskRead (Emmc, Offset, sizeof (Record), &Record))
     || (CompareMem (Record.Magic, ARMBIAN_ONCE_FAIL_MAGIC, sizeof (Record.Magic)) != 0))
  {
    return FALSE;
  }

  ZeroMem (&Record, sizeof (Record));
  if (EFI_ERROR (DiskWriteVerify (Emmc, Offset, sizeof (Record), &Record))) {
    Print (L"Could not clear eMMC sector 0x%x.\n", ARMBIAN_ONCE_REQUEST_LBA);
  }

  return TRUE;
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
STATIC
BOOLEAN
IsUBootFit (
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

STATIC
BOOLEAN
IsUBootFitOnDisk (
  IN  AO_DISK  *Disk,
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

  if (!EFI_ERROR (DiskRead (Disk, Offset, FIT_HEADER_MAX, Header))) {
    Found = IsUBootFit (Header, FIT_HEADER_MAX, Extent);
  }

  FreePool (Header);
  return Found;
}

/**
  TRUE if the idbloader at sector 64 of the eMMC has an SPL that takes
  requests.  The idbloader is a few hundred KiB; 1 MiB covers it.
**/
STATIC
BOOLEAN
SplTakesRequests (
  IN AO_DISK  *Emmc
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

  if (!EFI_ERROR (DiskRead (Emmc, ARMBIAN_ONCE_IDB_LBA * SECTOR, Size, Buffer))) {
    for (Index = 0; Index + TagSize <= Size && !Found; Index++) {
      Found = (Buffer[Index] == Tag[0]) && (CompareMem (Buffer + Index, Tag, TagSize) == 0);
    }
  }

  FreePool (Buffer);
  return Found;
}

/**
  TRUE if the slot is in no partition of the eMMC other than the loader
  partition of the firmware image itself.  On FALSE because of a
  partition, its first and last sector are returned.
**/
STATIC
BOOLEAN
SlotIsFree (
  IN AO_DISK  *Emmc
  )
{
  EFI_HANDLE                   *Handles;
  UINTN                        Count;
  UINTN                        Index;
  EFI_PARTITION_INFO_PROTOCOL  *Info;
  EFI_DEVICE_PATH_PROTOCOL     *DevicePath;
  UINTN                        PrefixSize;
  UINT64                       Start;
  UINT64                       End;
  BOOLEAN                      Free = TRUE;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiPartitionInfoProtocolGuid, NULL, &Count, &Handles))) {
    return TRUE;
  }

  PrefixSize = GetDevicePathSize (Emmc->DevicePath) - END_DEVICE_PATH_LENGTH;
  for (Index = 0; Index < Count && Free; Index++) {
    DevicePath = DevicePathFromHandle (Handles[Index]);
    if (  (DevicePath == NULL)
       || (GetDevicePathSize (DevicePath) <= PrefixSize)
       || (CompareMem (DevicePath, Emmc->DevicePath, PrefixSize) != 0)
       || EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiPartitionInfoProtocolGuid, (VOID **)&Info)))
    {
      continue;
    }

    if (Info->Type == PARTITION_TYPE_GPT) {
      //
      // The firmware image's own table: "loader" is 64..20479.
      //
      if (StrnCmp (Info->Info.Gpt.PartitionName, L"loader", ARRAY_SIZE (Info->Info.Gpt.PartitionName)) == 0) {
        continue;
      }

      Start = Info->Info.Gpt.StartingLBA;
      End   = Info->Info.Gpt.EndingLBA + 1;
    } else if (Info->Type == PARTITION_TYPE_MBR) {
      Start = ReadUnaligned32 ((UINT32 *)Info->Info.Mbr.StartingLBA);
      End   = Start + ReadUnaligned32 ((UINT32 *)Info->Info.Mbr.SizeInLBA);
    } else {
      continue;
    }

    if ((Start < ARMBIAN_ONCE_SLOT_LBA + ARMBIAN_ONCE_SLOT_SECTORS) && (End > ARMBIAN_ONCE_SLOT_LBA)) {
      Print (L"The eMMC slot (sectors 0x%x..0x%x) is inside the partition at %lu..%lu.\n",
        ARMBIAN_ONCE_SLOT_LBA, ARMBIAN_ONCE_SLOT_LBA + ARMBIAN_ONCE_SLOT_SECTORS - 1, Start, End - 1);
      Free = FALSE;
    }
  }

  FreePool (Handles);
  return Free;
}

/**
  Put the FIT in Buffer into the eMMC slot, unless it is already there.
**/
STATIC
EFI_STATUS
WriteSlot (
  IN AO_DISK  *Emmc,
  IN UINT8    *Buffer,
  IN UINTN    Size
  )
{
  EFI_STATUS  Status;
  UINT8       *Current;
  UINTN       Done;
  UINTN       Chunk;
  UINT64      Offset = MultU64x32 (ARMBIAN_ONCE_SLOT_LBA, SECTOR);

  if (Size > SLOT_BYTES) {
    Print (L"That U-Boot FIT is %lu bytes, the eMMC slot holds %u.\n", (UINT64)Size, SLOT_BYTES);
    return EFI_BAD_BUFFER_SIZE;
  }

  if (!SlotIsFree (Emmc)) {
    return EFI_ACCESS_DENIED;
  }

  Current = AllocatePool (Size);
  if (Current == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = DiskRead (Emmc, Offset, Size, Current);
  if (!EFI_ERROR (Status) && (CompareMem (Current, Buffer, Size) == 0)) {
    Print (L"The eMMC slot already holds that U-Boot.\n");
    FreePool (Current);
    return EFI_SUCCESS;
  }

  FreePool (Current);

  Print (L"Copying it to the eMMC slot at sector 0x%x (%lu KiB)...\n", ARMBIAN_ONCE_SLOT_LBA, (UINT64)(Size / SIZE_1KB));
  for (Done = 0; Done < Size; Done += Chunk) {
    Chunk  = MIN (Size - Done, COPY_CHUNK);
    Status = DiskWriteVerify (Emmc, Offset + Done, Chunk, Buffer + Done);
    if (EFI_ERROR (Status)) {
      Print (L"Writing the eMMC at byte 0x%lx failed: %r\n", Offset + Done, Status);
      return Status;
    }
  }

  return EFI_SUCCESS;
}

/**
  Armbian's image layout on another disk (SD card, USB): its U-Boot FIT at
  sector 0x4000.  The SPL loads only from the eMMC slot here, so it is
  copied.
**/
STATIC
EFI_STATUS
CopyFromOtherDisk (
  IN AO_DISK  *Emmc
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;
  AO_DISK     Disk;
  UINTN       Extent;
  UINT8       *Buffer;
  CHAR16      *Text;
  EFI_STATUS  Status = EFI_NOT_FOUND;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    return EFI_NOT_FOUND;
  }

  for (Index = 0; Index < Count && Status == EFI_NOT_FOUND; Index++) {
    if (  (Handles[Index] == Emmc->Handle)
       || IsOnController (Handles[Index], FixedPcdGet32 (PcdEmmcDxeBaseAddress))
       || !OpenDisk (Handles[Index], &Disk)
       || !IsUBootFitOnDisk (&Disk, ARMBIAN_ONCE_UBOOT_FIT_LBA, &Extent))
    {
      continue;
    }

    Text = ConvertDevicePathToText (Disk.DevicePath, TRUE, TRUE);
    Print (L"Found a U-Boot FIT on %s\n", Text != NULL ? Text : L"a disk");
    if (Text != NULL) {
      FreePool (Text);
    }

    Buffer = AllocatePool (Extent);
    if (Buffer == NULL) {
      Status = EFI_OUT_OF_RESOURCES;
      break;
    }

    Status = DiskRead (&Disk, MultU64x32 (ARMBIAN_ONCE_UBOOT_FIT_LBA, SECTOR), Extent, Buffer);
    if (!EFI_ERROR (Status)) {
      Status = WriteSlot (Emmc, Buffer, Extent);
    }

    FreePool (Buffer);
  }

  FreePool (Handles);
  return Status;
}

STATIC
UINT64
TimeKey (
  IN EFI_TIME  *Time
  )
{
  return LShiftU64 (Time->Year, 40) | LShiftU64 (Time->Month, 32) | LShiftU64 (Time->Day, 24) |
         LShiftU64 (Time->Hour, 16) | LShiftU64 (Time->Minute, 8) | Time->Second;
}

STATIC
EFI_FILE_INFO *
GetInfo (
  IN EFI_FILE_PROTOCOL  *File
  )
{
  EFI_FILE_INFO  *Info = NULL;
  UINTN          Size  = 0;

  if (File->GetInfo (File, &gEfiFileInfoGuid, &Size, NULL) != EFI_BUFFER_TOO_SMALL) {
    return NULL;
  }

  Info = AllocatePool (Size);
  if ((Info != NULL) && EFI_ERROR (File->GetInfo (File, &gEfiFileInfoGuid, &Size, Info))) {
    FreePool (Info);
    Info = NULL;
  }

  return Info;
}

typedef struct {
  UINT8     *Fit;
  UINTN     Size;
  UINT64    Time;
  CHAR16    Path[128];
} AO_BEST;

/**
  Consider one u-boot-rockchip.bin: keep its FIT in Best if it is newer.
**/
STATIC
VOID
ConsiderFile (
  IN     EFI_FILE_PROTOCOL  *Root,
  IN     CONST CHAR16       *Path,
  IN OUT AO_BEST            *Best
  )
{
  EFI_FILE_PROTOCOL  *File;
  EFI_FILE_INFO      *Info;
  UINT8              *Data = NULL;
  UINTN              Size;
  UINTN              Extent;

  if (EFI_ERROR (Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0))) {
    return;
  }

  Info = GetInfo (File);
  if (  (Info == NULL)
     || (Info->FileSize <= UBOOT_ROCKCHIP_BIN_FIT_OFFSET)
     || (Info->FileSize > UBOOT_ROCKCHIP_BIN_FIT_OFFSET + SLOT_BYTES)
     || ((Best->Fit != NULL) && (TimeKey (&Info->ModificationTime) <= Best->Time)))
  {
    goto Done;
  }

  Size = (UINTN)Info->FileSize;
  Data = AllocatePool (Size);
  if (  (Data == NULL)
     || EFI_ERROR (File->Read (File, &Size, Data))
     || (Size != Info->FileSize)
     || !IsUBootFit (Data + UBOOT_ROCKCHIP_BIN_FIT_OFFSET, Size - UBOOT_ROCKCHIP_BIN_FIT_OFFSET, &Extent)
     || (UBOOT_ROCKCHIP_BIN_FIT_OFFSET + Extent > ALIGN_VALUE (Size, SECTOR)))
  {
    goto Done;
  }

  if (Best->Fit != NULL) {
    FreePool (Best->Fit);
  }

  //
  // The file need not end on a sector; the FIT's last image may.
  //
  Best->Fit = AllocateZeroPool (Extent);
  if (Best->Fit != NULL) {
    CopyMem (Best->Fit, Data + UBOOT_ROCKCHIP_BIN_FIT_OFFSET, MIN (Extent, Size - UBOOT_ROCKCHIP_BIN_FIT_OFFSET));
    Best->Size = Extent;
    Best->Time = TimeKey (&Info->ModificationTime);
    StrCpyS (Best->Path, ARRAY_SIZE (Best->Path), Path);
  }

Done:
  if (Data != NULL) {
    FreePool (Data);
  }

  if (Info != NULL) {
    FreePool (Info);
  }

  File->Close (File);
}

/**
  Armbian's U-Boot package installs u-boot-rockchip.bin (idbloader plus
  FIT, as written to sector 64) under /usr/lib/linux-u-boot-<branch>-<board>;
  a copy of that file can also be put at \armbian\u-boot-rockchip.bin on the
  EFI system partition, which the firmware reads without an ext4 driver.
  The newest one on any volume wins.
**/
STATIC
EFI_STATUS
CopyFromFiles (
  IN AO_DISK  *Emmc
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *Dir;
  EFI_FILE_INFO                    *Entry;
  UINTN                            EntrySize;
  CHAR16                           Path[128];
  AO_BEST                          Best;
  EFI_STATUS                       Status;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return EFI_NOT_FOUND;
  }

  Entry = AllocatePool (SIZE_4KB);
  if (Entry == NULL) {
    FreePool (Handles);
    return EFI_OUT_OF_RESOURCES;
  }

  ZeroMem (&Best, sizeof (Best));
  for (Index = 0; Index < Count; Index++) {
    if (  EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))
       || EFI_ERROR (Fs->OpenVolume (Fs, &Root)))
    {
      continue;
    }

    ConsiderFile (Root, L"\\armbian\\u-boot-rockchip.bin", &Best);

    if (!EFI_ERROR (Root->Open (Root, &Dir, L"\\usr\\lib", EFI_FILE_MODE_READ, 0))) {
      for ( ; ;) {
        EntrySize = SIZE_4KB;
        if (EFI_ERROR (Dir->Read (Dir, &EntrySize, Entry)) || (EntrySize == 0)) {
          break;
        }

        if (  ((Entry->Attribute & EFI_FILE_DIRECTORY) == 0)
           || (StrnCmp (Entry->FileName, L"linux-u-boot-", 13) != 0)
           || (StrLen (Entry->FileName) > 80))
        {
          continue;
        }

        UnicodeSPrint (Path, sizeof (Path), L"\\usr\\lib\\%s\\u-boot-rockchip.bin", Entry->FileName);
        ConsiderFile (Root, Path, &Best);
      }

      Dir->Close (Dir);
    }

    Root->Close (Root);
  }

  FreePool (Entry);
  FreePool (Handles);

  if (Best.Fit == NULL) {
    return EFI_NOT_FOUND;
  }

  Print (L"Found Armbian's U-Boot in %s\n", Best.Path);
  Status = WriteSlot (Emmc, Best.Fit, Best.Size);
  FreePool (Best.Fit);
  return Status;
}

STATIC
EFI_STATUS
WriteRequest (
  IN AO_DISK  *Emmc
  )
{
  ARMBIAN_ONCE_REQUEST  Request;
  ARMBIAN_ONCE_REQUEST  Old;
  UINT64                Offset = MultU64x32 (ARMBIAN_ONCE_REQUEST_LBA, SECTOR);

  if (  !EFI_ERROR (DiskRead (Emmc, Offset, sizeof (Old), &Old))
     && (CompareMem (Old.Magic, ARMBIAN_ONCE_MAGIC, sizeof (Old.Magic)) == 0))
  {
    Print (L"Note: an earlier request was still on the eMMC; the SPL did not take it.\n");
  }

  ZeroMem (&Request, sizeof (Request));
  CopyMem (Request.Magic, ARMBIAN_ONCE_MAGIC, sizeof (Request.Magic));
  Request.Version    = ARMBIAN_ONCE_VERSION;
  Request.Target     = ARMBIAN_ONCE_TARGET_EMMC_SLOT;
  Request.SlotSector = ARMBIAN_ONCE_SLOT_LBA;
  Request.Crc32      = CalculateCrc32 (&Request, OFFSET_OF (ARMBIAN_ONCE_REQUEST, Crc32));

  return DiskWriteVerify (Emmc, Offset, sizeof (Request), &Request);
}

/**
  The boot policy may have left the SD card or USB disks unconnected.
**/
STATIC
VOID
ConnectAll (
  VOID
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;

  if (EFI_ERROR (gBS->LocateHandleBuffer (AllHandles, NULL, NULL, &Count, &Handles))) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
  }

  FreePool (Handles);
}

/**
  Everything but the return value of UefiMain ().
**/
STATIC
EFI_STATUS
RequestOnce (
  VOID
  )
{
  EFI_STATUS  Status;
  AO_DISK     Emmc;

  Print (L"\nArmbian (U-Boot): the next boot runs Armbian's own U-Boot, once.\n\n");

  ConnectAll ();

  if (!BootEntryUBootSystemIsHere ()) {
    Print (L"No Armbian found on any connected drive. Nothing was changed.\n");
    WaitForKey ();
    return EFI_NO_MEDIA;
  }

  if (!FindEmmc (&Emmc)) {
    Print (L"No eMMC found. The SPL and the request are on the eMMC.\n");
    WaitForKey ();
    return EFI_NOT_FOUND;
  }

  if (LastRequestFailed (&Emmc)) {
    Print (L"The last time, the SPL could not load the U-Boot in the eMMC slot and\n");
    Print (L"booted this firmware instead (see the serial log). Not asking again now:\n");
    Print (L"the next boot option starts. Choose Armbian (U-Boot) to try again.\n");
    WaitForKey ();
    return EFI_ABORTED;
  }

  if (!SplTakesRequests (&Emmc)) {
    Print (L"The SPL on the eMMC does not take requests (no \"%a\" in it).\n", ARMBIAN_ONCE_SPL_TAG);
    Print (L"It needs the mainline U-Boot SPL built by scripts/build-spl.sh.\n");
    WaitForKey ();
    return EFI_UNSUPPORTED;
  }

  Status = CopyFromOtherDisk (&Emmc);
  if (Status == EFI_NOT_FOUND) {
    Status = CopyFromFiles (&Emmc);
  }

  //
  // Nothing to copy from, but the slot already holds a U-Boot (an earlier
  // run, or written with rkdeveloptool): boot that one.
  //
  if (  (Status == EFI_NOT_FOUND)
     && SlotIsFree (&Emmc)
     && IsUBootFitOnDisk (&Emmc, ARMBIAN_ONCE_SLOT_LBA, NULL))
  {
    Print (L"Using the U-Boot already in the eMMC slot at sector 0x%x.\n", ARMBIAN_ONCE_SLOT_LBA);
    Status = EFI_SUCCESS;
  }

  if (Status == EFI_NOT_FOUND) {
    Print (L"No Armbian U-Boot found: none at sector 0x4000 of an SD card or USB\n");
    Print (L"disk, no \\armbian\\u-boot-rockchip.bin or\n");
    Print (L"/usr/lib/linux-u-boot-*/u-boot-rockchip.bin on any volume, and none\n");
    Print (L"in the eMMC slot at sector 0x%x.\n", ARMBIAN_ONCE_SLOT_LBA);
  }

  if (EFI_ERROR (Status)) {
    WaitForKey ();
    return Status;
  }

  Status = WriteRequest (&Emmc);
  if (EFI_ERROR (Status)) {
    Print (L"Writing the request to eMMC sector 0x%x failed: %r\n", ARMBIAN_ONCE_REQUEST_LBA, Status);
    WaitForKey ();
    return Status;
  }

  Print (L"Request written. Restarting; the boot after Armbian's is this firmware again.\n");
  gBS->Stall (1000 * 1000);
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);

  return EFI_SUCCESS;
}

/**
  @retval EFI_ABORTED  it did not work; the user has been told why and has
                       pressed a key (the Boot Manager then adds nothing)
**/
EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return EFI_ERROR (RequestOnce ()) ? EFI_ABORTED : EFI_SUCCESS;
}
