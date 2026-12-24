/** @file
 *
 *  Armbian's own U-Boot on a TaishanPi 1M, for the ArmbianOnce application
 *  and for the boot manager, which lists it only where it can be started
 *  (docs/ARMBIAN-ONCE.md).
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef ARMBIAN_ONCE_LIB_H_
#define ARMBIAN_ONCE_LIB_H_

#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/DiskIo.h>

typedef struct {
  EFI_HANDLE                  Handle;
  EFI_DEVICE_PATH_PROTOCOL    *DevicePath;
  EFI_BLOCK_IO_PROTOCOL       *BlockIo;
  EFI_DISK_IO_PROTOCOL        *DiskIo;
} ARMBIAN_ONCE_DISK;

/**
  Is there a U-Boot the application can start: an SPL on the eMMC that takes
  requests, and a U-Boot in the eMMC slot, on another disk or in a file?
  Reads only, of the disks that are connected.

  @retval EFI_SUCCESS      there is
  @retval EFI_NO_MEDIA     no eMMC
  @retval EFI_UNSUPPORTED  another SPL
  @retval EFI_NOT_FOUND    no U-Boot
**/
EFI_STATUS
EFIAPI
ArmbianOnceProbe (
  VOID
  );

/**
  The eMMC's user data area.
**/
BOOLEAN
EFIAPI
ArmbianOnceFindEmmc (
  OUT ARMBIAN_ONCE_DISK  *Disk
  );

BOOLEAN
EFIAPI
ArmbianOnceIsOnEmmc (
  IN EFI_HANDLE  Handle
  );

/**
  Open Handle as a whole disk with media: not a partition, not an eMMC boot
  or general purpose hardware partition.
**/
BOOLEAN
EFIAPI
ArmbianOnceOpenDisk (
  IN  EFI_HANDLE         Handle,
  OUT ARMBIAN_ONCE_DISK  *Disk
  );

EFI_STATUS
EFIAPI
ArmbianOnceDiskRead (
  IN  ARMBIAN_ONCE_DISK  *Disk,
  IN  UINT64             Offset,
  IN  UINTN              Size,
  OUT VOID               *Buffer
  );

/**
  TRUE if Header starts an arm64 U-Boot FIT that is not this firmware's.
  Extent: how many bytes it spans, rounded up to a sector.
**/
BOOLEAN
EFIAPI
ArmbianOnceIsUBootFit (
  IN  VOID   *Header,
  IN  UINTN  Size,
  OUT UINTN  *Extent  OPTIONAL
  );

BOOLEAN
EFIAPI
ArmbianOnceIsUBootFitOnDisk (
  IN  ARMBIAN_ONCE_DISK  *Disk,
  IN  UINT64             Lba,
  OUT UINTN              *Extent  OPTIONAL
  );

BOOLEAN
EFIAPI
ArmbianOnceSplTakesRequests (
  IN ARMBIAN_ONCE_DISK  *Emmc
  );

#endif // ARMBIAN_ONCE_LIB_H_
