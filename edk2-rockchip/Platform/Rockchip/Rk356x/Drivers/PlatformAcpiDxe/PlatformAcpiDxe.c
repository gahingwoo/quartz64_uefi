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

#include <IndustryStandard/WatchdogActionTable.h>

#include "Gpu.h"
#include "Pin40.h"
#include "Watchdog.h"

STATIC CONST EFI_GUID mAcpiTableFile = {
  0x0FBE0D20, 0x3528, 0x4F07, { 0x83, 0x8B, 0x9A, 0x71, 0x1C, 0x62, 0x65, 0x4f }
};

/*
 * Called for each table in the board's ACPI table file before it is
 * installed. The WDAT needs work: the watchdog block prepared and the
 * table's scratch addresses filled in (Watchdog.c); it is dropped if that
 * fails. Boards whose table file has no WDAT never get here with one. The
 * 40-pin header's SSDTs follow their setup options (Pin40.c).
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
  }

  Pin40Init ();

  return LocateAndInstallAcpiFromFvConditional (&mAcpiTableFile, PlatformAcpiCheckTable);
}