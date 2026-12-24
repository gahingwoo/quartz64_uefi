/** @file
 *
 *  Stands in for the TaishanPi 1M in QEMU, below the boot manager:
 *
 *    - a screen of any size, on QEMU's ramfb: the size the display driver
 *      gives the console (800x480 on the 3.1 inch screen, or the monitor's),
 *      from fw_cfg "opt/qemutest/screen";
 *    - the eMMC controller: the first "mmio" disk of a test, by its address
 *      only (ArmbianOnceIsOnEmmc);
 *    - the SD card: the second "mmio" disk, with a device path like MshcDxe's.
 *
 *  The eMMC part is edk2-rk3576's.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <PiDxe.h>
#include <IndustryStandard/Virtio.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/FrameBufferBltLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/QemuFwCfgLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/VirtioDevice.h>

//
// The screen.
//

#pragma pack (1)
typedef struct {
  UINT64    Address;
  UINT32    FourCc;
  UINT32    Flags;
  UINT32    Width;
  UINT32    Height;
  UINT32    Stride;
} RAMFB_CONFIG;

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} SCREEN_DEVICE_PATH;
#pragma pack ()

#define RAMFB_XRGB8888  0x34325258

STATIC SCREEN_DEVICE_PATH  mScreenPath = {
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
    { 0x51d4c5a0, 0x3e0d, 0x4d0b, { 0x9c, 0x2a, 0x7e, 0x41, 0x0b, 0x6f, 0x18, 0xd3 } }
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

STATIC EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  mInfo;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE     mMode = { 1, 0, &mInfo, sizeof (mInfo), 0, 0 };
STATIC FRAME_BUFFER_CONFIGURE                *mConfigure;

STATIC
EFI_STATUS
EFIAPI
ScreenQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  )
{
  if (ModeNumber != 0) {
    return EFI_INVALID_PARAMETER;
  }

  *Info = AllocateCopyPool (sizeof (mInfo), &mInfo);
  if (*Info == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  *SizeOfInfo = sizeof (mInfo);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
ScreenSetMode (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *This,
  IN UINT32                        ModeNumber
  )
{
  if (ModeNumber != 0) {
    return EFI_UNSUPPORTED;
  }

  ZeroMem ((VOID *)(UINTN)mMode.FrameBufferBase, mMode.FrameBufferSize);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
ScreenBlt (
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL       *This,
  IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL      *BltBuffer  OPTIONAL,
  IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION  BltOperation,
  IN UINTN                              SourceX,
  IN UINTN                              SourceY,
  IN UINTN                              DestinationX,
  IN UINTN                              DestinationY,
  IN UINTN                              Width,
  IN UINTN                              Height,
  IN UINTN                              Delta  OPTIONAL
  )
{
  return FrameBufferBlt (mConfigure, BltBuffer, BltOperation, SourceX, SourceY, DestinationX, DestinationY, Width, Height, Delta);
}

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL  mScreen = {
  ScreenQueryMode,
  ScreenSetMode,
  ScreenBlt,
  &mMode
};

STATIC
EFI_STATUS
ScreenInstall (
  VOID
  )
{
  EFI_STATUS            Status;
  FIRMWARE_CONFIG_ITEM  Item;
  UINTN                 Size;
  UINT32                Screen[2];
  RAMFB_CONFIG          Config;
  VOID                  *Buffer;
  EFI_HANDLE            Handle;

  Status = QemuFwCfgFindFile ("opt/qemutest/screen", &Item, &Size);
  if (EFI_ERROR (Status) || (Size != sizeof (Screen))) {
    return EFI_NOT_FOUND;
  }

  QemuFwCfgSelectItem (Item);
  QemuFwCfgReadBytes (sizeof (Screen), Screen);

  Status = QemuFwCfgFindFile ("etc/ramfb", &Item, &Size);
  if (EFI_ERROR (Status) || (Size != sizeof (Config))) {
    return EFI_NOT_FOUND;
  }

  mInfo.HorizontalResolution = Screen[0];
  mInfo.VerticalResolution   = Screen[1];
  mInfo.PixelsPerScanLine    = Screen[0];
  mInfo.PixelFormat          = PixelBlueGreenRedReserved8BitPerColor;
  mMode.FrameBufferSize      = (UINTN)Screen[0] * Screen[1] * sizeof (UINT32);
  Buffer                     = AllocateRuntimePages (EFI_SIZE_TO_PAGES (mMode.FrameBufferSize));
  if (Buffer == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  ZeroMem (Buffer, mMode.FrameBufferSize);
  mMode.FrameBufferBase = (UINTN)Buffer;

  Size   = 0;
  Status = FrameBufferBltConfigure (Buffer, &mInfo, mConfigure, &Size);
  if (Status == RETURN_BUFFER_TOO_SMALL) {
    mConfigure = AllocatePool (Size);
    if (mConfigure == NULL) {
      return EFI_OUT_OF_RESOURCES;
    }

    Status = FrameBufferBltConfigure (Buffer, &mInfo, mConfigure, &Size);
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  Config.Address = SwapBytes64 (mMode.FrameBufferBase);
  Config.FourCc  = SwapBytes32 (RAMFB_XRGB8888);
  Config.Flags   = 0;
  Config.Width   = SwapBytes32 (Screen[0]);
  Config.Height  = SwapBytes32 (Screen[1]);
  Config.Stride  = SwapBytes32 (Screen[0] * sizeof (UINT32));
  QemuFwCfgSelectItem (Item);
  QemuFwCfgWriteBytes (sizeof (Config), &Config);

  Handle = NULL;
  return gBS->InstallMultipleProtocolInterfaces (
                &Handle,
                &gEfiDevicePathProtocolGuid,
                &mScreenPath,
                &gEfiGraphicsOutputProtocolGuid,
                &mScreen,
                NULL
                );
}

//
// The eMMC controller.
//

STATIC EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR  mEmmcResource[2] = {
  {
    .Desc         = ACPI_ADDRESS_SPACE_DESCRIPTOR,
    .Len          = sizeof (EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR) - 3,
    .ResType      = ACPI_ADDRESS_SPACE_TYPE_MEM,
    .AddrRangeMin = FixedPcdGet32 (PcdEmmcDxeBaseAddress)
  },
  {
    .Desc = ACPI_END_TAG_DESCRIPTOR
  }
};

//
// Of no type a driver knows: only the address is looked at.
//
STATIC EFI_GUID  mEmmcType = {
  0x0b6b2d0f, 0x5a57, 0x4f1e, { 0x8d, 0x0a, 0x1f, 0x6e, 0x3b, 0x92, 0x7c, 0x55 }
};

STATIC NON_DISCOVERABLE_DEVICE  mEmmc = {
  .Type      = &mEmmcType,
  .Resources = mEmmcResource
};

//
// The SD card.
//

#pragma pack (1)
typedef struct {
  MEMMAP_DEVICE_PATH          MemMap;
  EFI_DEVICE_PATH_PROTOCOL    End;
} CARD_DEVICE_PATH;

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_PHYSICAL_ADDRESS        PhysBase;
  EFI_DEVICE_PATH_PROTOCOL    End;
} VIRTIO_TRANSPORT_PATH;                 // VirtioFdtDxe
#pragma pack ()

STATIC CARD_DEVICE_PATH  mCardPath = {
  {
    { HARDWARE_DEVICE_PATH, HW_MEMMAP_DP, { sizeof (MEMMAP_DEVICE_PATH), 0 } },
    EfiMemoryMappedIO,
    FixedPcdGet32 (PcdMshcDxeBaseAddress),
    FixedPcdGet32 (PcdMshcDxeBaseAddress)
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

//
// QEMU gives its virtio-mmio slots out from the last one down.
//
#define FIRST_VIRTIO_DISK  0x0A003E00

/**
  A virtio disk on the platform bus is on the eMMC controller, or the card.
**/
STATIC
VOID
EFIAPI
OnVirtioDevice (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  VOID                      *Registration;
  UINTN                     Size;
  EFI_HANDLE                Handle;
  VIRTIO_DEVICE_PROTOCOL    *Virtio;
  EFI_DEVICE_PATH_PROTOCOL  *DevicePath;
  VOID                      *Known;

  Registration = *(VOID **)Context;
  while (TRUE) {
    Size = sizeof (Handle);
    if (EFI_ERROR (gBS->LocateHandle (ByRegisterNotify, NULL, Registration, &Size, &Handle))) {
      return;
    }

    if (  EFI_ERROR (gBS->HandleProtocol (Handle, &gVirtioDeviceProtocolGuid, (VOID **)&Virtio))
       || (Virtio->SubSystemDeviceId != VIRTIO_SUBSYSTEM_BLOCK_DEVICE)
       || EFI_ERROR (gBS->HandleProtocol (Handle, &gEfiDevicePathProtocolGuid, (VOID **)&DevicePath))
       || (DevicePath->Type != HARDWARE_DEVICE_PATH)
       || (DevicePath->SubType != HW_VENDOR_DP)
       || !EFI_ERROR (gBS->HandleProtocol (Handle, &gEdkiiNonDiscoverableDeviceProtocolGuid, &Known)))
    {
      continue;
    }

    if (ReadUnaligned64 (&((VIRTIO_TRANSPORT_PATH *)DevicePath)->PhysBase) != FIRST_VIRTIO_DISK) {
      gBS->ReinstallProtocolInterface (Handle, &gEfiDevicePathProtocolGuid, DevicePath, &mCardPath);
      DEBUG ((DEBUG_INFO, "QEMUTEST: a disk that is the SD card\n"));
      continue;
    }

    gBS->InstallProtocolInterface (&Handle, &gEdkiiNonDiscoverableDeviceProtocolGuid, EFI_NATIVE_INTERFACE, &mEmmc);
    DEBUG ((DEBUG_INFO, "QEMUTEST: a disk on the eMMC controller\n"));
  }
}

EFI_STATUS
EFIAPI
QemuBoardEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS   Status;
  STATIC VOID  *Registration;

  EfiCreateProtocolNotifyEvent (&gVirtioDeviceProtocolGuid, TPL_CALLBACK, OnVirtioDevice, &Registration, &Registration);

  Status = ScreenInstall ();
  DEBUG ((
    DEBUG_INFO,
    "QEMUTEST: screen %ux%u: %r\n",
    mInfo.HorizontalResolution,
    mInfo.VerticalResolution,
    Status
    ));
  return EFI_SUCCESS;
}
