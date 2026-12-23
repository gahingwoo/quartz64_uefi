/** @file
 *
 *  The OTG port (XHC0) as a USB device: the platform side of edk2-extras'
 *  USB disk mode (ExtrasPkg/Include/Protocol/UsbDevicePort.h).
 *
 *  On the TaishanPi 1M this is the USB-C port, which also powers the board.
 *  It has no Type-C controller and no VBUS switch, and on RK3566 no USB 3, so
 *  there is little to do: take the controller from the host stack, wake the
 *  USB 2 PHY's OTG side, reset the core.  Whether a PC is plugged in cannot
 *  be told from a charger, so the port always says yes.
 *
 *  Nothing here runs until the mode is started from the menu, and the mode
 *  ends with a reset.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Library/OtpLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/PciIo.h>
#include <Protocol/UsbDevicePort.h>
#include <Protocol/UsbDiskAuto.h>

#include "UsbHcd.h"

//
// USB2PHY0 GRF: CON0 is the OTG port's (CON1 the other port's), and bits 8:0
// at 0 leave suspend to the controller (mainline phy-rockchip-inno-usb2.c,
// rk3568_phy_cfgs, phy_sus).  High 16 bits: write enable.
//
#define PHY_CON0        0x0000
#define PHY_CON0_AWAKE  0x01FF0000
#define PHY_STATUS      0x00C0           // bit 9 bvalid, bit 10 avalid

STATIC CHAR8                    mSerial[17];
STATIC NON_DISCOVERABLE_DEVICE  *mController;

STATIC
EFI_STATUS
EFIAPI
PortEnter (
  IN EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This
  )
{
  EFI_STATUS               Status;
  EFI_HANDLE               *Handles;
  EFI_HANDLE               Controller;
  UINTN                    Count;
  UINTN                    Index;
  NON_DISCOVERABLE_DEVICE  *Device;
  EFI_PCI_IO_PROTOCOL      *PciIo;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEdkiiNonDiscoverableDeviceProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Controller = NULL;
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gEdkiiNonDiscoverableDeviceProtocolGuid, (VOID **)&Device);
    if (!EFI_ERROR (Status) && (Device->Resources != NULL) &&
        (Device->Resources->AddrRangeMin == This->Dwc3Base) && (Device->Initialize != NULL))
    {
      Controller  = Handles[Index];
      mController = Device;
      break;
    }
  }

  FreePool (Handles);
  if (Controller == NULL) {
    return EFI_NOT_FOUND;
  }

  //
  // Exclusive: DxeCore stops XhciDxe on this controller, with everything
  // plugged into it, and keeps every driver from starting on it again.
  //
  Status = gBS->OpenProtocol (
                  Controller,
                  &gEfiPciIoProtocolGuid,
                  (VOID **)&PciIo,
                  gImageHandle,
                  Controller,
                  EFI_OPEN_PROTOCOL_BY_DRIVER | EFI_OPEN_PROTOCOL_EXCLUSIVE
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "UsbDevicePort: the host stack keeps the port: %r\n", Status));
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
PortGetState (
  IN  EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This,
  OUT EXTRAS_USB_DEVICE_PORT_STATE     *State
  )
{
  State->Attached    = TRUE;
  State->Orientation = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
PortConnect (
  IN     EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This,
  IN OUT BOOLEAN                          *SuperSpeed
  )
{
  EFI_STATUS  Status;
  UINTN       Grf;

  *SuperSpeed = FALSE;
  Grf         = (UINTN)FixedPcdGet64 (PcdUsbPhyGrfBaseAddr);
  MmioWrite32 (Grf + PHY_CON0, PHY_CON0_AWAKE);
  MicroSecondDelay (2000);

  //
  // The core reset and its PHY settings, as for the host role
  // (InitializeXhciController); the xHC itself is not started.
  //
  Status = mController->Initialize (mController);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MicroSecondDelay (100 * 1000);         // the PHY after the core's reset pulse
  DEBUG ((DEBUG_INFO, "UsbDevicePort: OTG port for device mode, PHY status 0x%08x\n", MmioRead32 (Grf + PHY_STATUS)));
  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
PortDisconnect (
  IN EXTRAS_USB_DEVICE_PORT_PROTOCOL  *This
  )
{
}

STATIC EXTRAS_USB_DEVICE_PORT_PROTOCOL  mPort = {
  EXTRAS_USB_DEVICE_PORT_REVISION,
  0,                                     // PcdUsb3BaseAddr
  FALSE,
  ExtrasUsbConnectorTypeC,
  NULL,
  mSerial,
  PortEnter,
  PortGetState,
  PortConnect,
  PortDisconnect
};

//
// For an installer: edk2-extras docs/USB-DISK-AUTO.md.
//
STATIC CONST EXTRAS_USB_DISK_REGION  mRegions[] = {
  { 34 * 512,     0x2000 * 512 },        // the place, idblock; then the Armbian slot
  { 0x5000 * 512, 0x77FF * 512 }         // FIT with the variable store; then the Armbian request
};
STATIC EXTRAS_USB_DISK_PLATFORM_PROTOCOL  mPlatform = {
  EXTRAS_USB_DISK_PLATFORM_REVISION,
  0,                                     // PcdUsbDiskBoardId
  NULL,
  ARRAY_SIZE (mRegions),
  mRegions,
  &gRockchipResetTypeMaskromGuid,
  NULL
};

VOID
UsbDevicePortInstall (
  VOID
  )
{
  EFI_HANDLE  Handle;
  UINT64      Serial;
  UINT64      Hash;
  UINTN       Index;

  if (!FixedPcdGetBool (PcdUsbDiskMode) || (FixedPcdGet8 (PcdXhc0Status) == 0)) {
    return;
  }

  mPort.Dwc3Base = (UINTN)FixedPcdGet64 (PcdUsb3BaseAddr);

  //
  // A serial number that is this board's own and stays the same, so that a
  // PC tells two boards apart: the FNV-1a hash of the SoC's.
  //
  Serial = OtpGetSerial ();
  Hash   = 0xCBF29CE484222325ULL;
  for (Index = 0; Index < sizeof (Serial); Index++) {
    Hash = MultU64x64 (Hash ^ ((UINT8 *)&Serial)[Index], 0x100000001B3ULL);
  }

  AsciiSPrint (mSerial, sizeof (mSerial), "%016lX", Hash);

  Handle = NULL;
  gBS->InstallMultipleProtocolInterfaces (&Handle, &gExtrasUsbDevicePortProtocolGuid, &mPort, NULL);

  if (FixedPcdGet32 (PcdUsbDiskBoardId) != 0x35660001) {
    return;                              // no ID, nothing for an installer
  }

  mPlatform.BoardId   = FixedPcdGet32 (PcdUsbDiskBoardId);
  mPlatform.BoardName = "TaishanPi 1M";
  gBS->InstallMultipleProtocolInterfaces (&Handle, &gExtrasUsbDiskPlatformProtocolGuid, &mPlatform, NULL);
}
