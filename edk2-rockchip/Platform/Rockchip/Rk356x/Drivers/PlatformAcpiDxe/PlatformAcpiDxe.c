/** @file
 *
 *  ACPI support for the Quartz64 platform
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2017,2021 Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2016, Linaro, Ltd. All rights reserved.
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/AcpiLib.h>
#include <Library/PcdLib.h>
#include <ConfigVars.h>

#include <IndustryStandard/Acpi63.h>
#include <IndustryStandard/WatchdogActionTable.h>

#include "AcpiHideDevice.h"
#include "Gpu.h"
#include "Pin40.h"
#include "Watchdog.h"

STATIC CONST EFI_GUID mAcpiTableFile = {
  0x0FBE0D20, 0x3528, 0x4F07, { 0x83, 0x8B, 0x9A, 0x71, 0x1C, 0x62, 0x65, 0x4f }
};

/*
 * Called for each table in the board's ACPI table file before it is
 * installed. The WDAT: the watchdog block prepared and the table's scratch
 * addresses filled in (Watchdog.c); it is dropped if that fails. Boards whose
 * table file has no WDAT never get here with one. The FADT: without the S0
 * idle flag when Modern Standby is off in setup; AcpiTableDxe makes the
 * checksum. The 40-pin header's SSDTs follow their setup options (Pin40.c).
 *
 * The DSDT, with "Windows graphics driver" off: GPU0 hidden. Windows then
 * keeps the firmware's picture with its basic display driver: the framebuffer
 * is EfiRuntimeServicesData, and DisplayDxe stops the VOP2 for Linux with a
 * device tree only. The table's checksum is made when it is installed.
 */
STATIC
BOOLEAN
EFIAPI
PlatformAcpiCheckTable (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *AcpiHeader
  )
{
  if (AcpiHeader->Signature == EFI_ACPI_3_0_WATCHDOG_ACTION_TABLE_SIGNATURE) {
    return WatchdogPrepareWdat (AcpiHeader);
  }

  if ((AcpiHeader->Signature == EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE) &&
      (AcpiHeader->Length >= sizeof (EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE)) &&
      (PcdGet8 (PcdModernStandby) == 0)) {
    ((EFI_ACPI_6_0_FIXED_ACPI_DESCRIPTION_TABLE *)AcpiHeader)->Flags &=
      ~(UINT32)EFI_ACPI_6_0_LOW_POWER_S0_IDLE_CAPABLE;
  }

  if (FeaturePcdGet (PcdGpuAcpiPowerOn) &&
      (AcpiHeader->Signature == EFI_ACPI_6_3_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE) &&
      ((PcdGet8 (PcdAcpiGpu) == ACPI_GPU_OFF) || (PcdGet8 (PcdAcpiGpu) == ACPI_GPU_ONCE)))
  {
    DEBUG ((DEBUG_INFO, "Windows graphics driver off: GPU0 %a\n",
            AcpiHideDevice ((UINT8 *)AcpiHeader, AcpiHeader->Length, "GPU0") ? "hidden" : "not found"));
  }

  return Pin40CheckTable (AcpiHeader);
}

/*
 * At the end of DXE, when the PMIC's I2C pins are set up (BoardInitDxe)
 * and the SCMI clock protocol is there: the GPU for an OS that cannot
 * power it itself (Gpu.c).
 */
STATIC
VOID
EFIAPI
GpuEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);
  Rk356xGpuPowerOn ();
}

/*
 * A system starts: "Off, next start only" has been used.
 */
STATIC
VOID
EFIAPI
GpuReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->CloseEvent (Event);
  if (PcdGet8 (PcdAcpiGpu) == ACPI_GPU_ONCE) {
    PcdSet8S (PcdAcpiGpu, ACPI_GPU_ON);
  }
}

EFI_STATUS
EFIAPI
PlatformAcpiDriverEntryPoint (
  IN EFI_HANDLE         ImageHandle,
  IN EFI_SYSTEM_TABLE   *SystemTable
  )
{
  EFI_EVENT  Event;

  switch (PcdGet32 (PcdSystemTableMode)) {
  case SYSTEM_TABLE_MODE_BOTH:
  case SYSTEM_TABLE_MODE_ACPI:
    break;
  default:
    DEBUG ((DEBUG_ERROR, "Not installing ACPI tables (user config)\n"));
    return EFI_SUCCESS;
  }

  /* ACPI only: in Device Tree mode Linux powers the GPU itself. */
  if (FeaturePcdGet (PcdGpuAcpiPowerOn)) {
    gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, GpuEndOfDxe, NULL,
                        &gEfiEndOfDxeEventGroupGuid, &Event);
    gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, GpuReadyToBoot, NULL,
                        &gEfiEventReadyToBootGuid, &Event);
  }

  Pin40Init ();

  return LocateAndInstallAcpiFromFvConditional (&mAcpiTableFile, PlatformAcpiCheckTable);
}