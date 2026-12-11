/** @file
 *
 *  The hardware watchdog (WDT_NS) for an ACPI OS: prepares the block and
 *  fills in the WDAT (AcpiTables/Wdat.aslc) before it is installed.
 *
 *  Ported from edk2-rk3576 RK3576AcpiPlatformDxe/Watchdog.c. Only for
 *  boards whose ACPI tables include the WDAT; nothing here runs otherwise.
 *
 *  What the OS needs and nobody else does for it:
 *    - the block clocked (CRU_GATE_CON26 bits 13/14 open) and stopped: a
 *      pulse on its two resets, so it starts in the state the WDAT calls
 *      "enabled\stopped" whatever ran before;
 *    - its reset output allowed to reset the chip. Mainline TF-A sets that
 *      up (GRF_SOC_CON2 bit 4, CRU_GLB_RST_CON); this board runs Rockchip's
 *      rkbin BL31, so the bit is checked and, if clear, the same two writes
 *      TF-A makes are made here.
 *
 *  Whether the last reset was the watchdog's is not known on the RK356x
 *  (no documented status bit), so the WDAT reports "no" every boot; the
 *  raw CRU_GLB_RST_ST is logged for the board test.
 *
 *  The UEFI boot-services watchdog (gBS->SetWatchdogTimer) is
 *  WatchdogTimerDxe, a timer event; it never touches this block.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/WatchdogActionTable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Rk356xWdat.h>

#include "Watchdog.h"

STATIC volatile UINT32  *mWdatScratch;

STATIC
VOID
WatchdogPrepareHardware (
  VOID
  )
{
  UINT32  GrfCon2;
  UINT32  GlbRstCon;
  UINT32  GlbRstSt;

  GlbRstSt = MmioRead32 (RK356X_CRU_GLB_RST_ST);

  //
  // Clocks open, then the block through its reset: EN = 0, TORR = 0.
  //
  MmioWrite32 (RK356X_CRU_GATE_CON26, RK356X_WDT_CLK_BITS << 16);
  MmioWrite32 (RK356X_CRU_SOFTRST_CON26, RK356X_WDT_SRST_ASSERT);
  MmioWrite32 (RK356X_CRU_SOFTRST_CON26, RK356X_WDT_SRST_ASSERT);
  MmioWrite32 (RK356X_CRU_SOFTRST_CON26, RK356X_WDT_SRST_DEASSERT);

  GrfCon2   = MmioRead32 (RK356X_SYS_GRF_SOC_CON2);
  GlbRstCon = MmioRead32 (RK356X_CRU_GLB_RST_CON);
  if ((GrfCon2 & RK356X_SYS_GRF_WDTNS_GLB_EN) == 0) {
    MmioWrite32 (
      RK356X_SYS_GRF_SOC_CON2,
      (RK356X_SYS_GRF_WDTNS_GLB_EN << 16) | RK356X_SYS_GRF_WDTNS_GLB_EN
      );
    MmioWrite32 (RK356X_CRU_GLB_RST_CON, RK356X_GLB_RST_CON_TFA);
    DEBUG ((
      DEBUG_WARN,
      "AcpiPlatform: watchdog: GRF_SOC_CON2 had WDT_NS reset off (0x%04x, GLB_RST_CON 0x%04x), set as TF-A does\n",
      GrfCon2 & 0xFFFF,
      GlbRstCon & 0xFFFF
      ));
  }

  DEBUG ((
    DEBUG_ERROR,
    "AcpiPlatform: watchdog: WDT_NS ready, CR 0x%x TORR 0x%x; GRF_SOC_CON2 0x%04x, GLB_RST_CON 0x%04x, GLB_RST_ST 0x%04x\n",
    MmioRead32 (RK356X_WDT_NS_BASE + RK356X_WDT_CR),
    MmioRead32 (RK356X_WDT_NS_BASE + RK356X_WDT_TORR),
    MmioRead32 (RK356X_SYS_GRF_SOC_CON2) & 0xFFFF,
    MmioRead32 (RK356X_CRU_GLB_RST_CON) & 0xFFFF,
    GlbRstSt & 0xFFFF
    ));
}

BOOLEAN
WatchdogPrepareWdat (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *AcpiHeader
  )
{
  EFI_ACPI_WATCHDOG_ACTION_1_0_TABLE                              *Wdat;
  EFI_ACPI_WATCHDOG_ACTION_1_0_WATCHDOG_ACTION_INSTRUCTION_ENTRY  *Entry;
  EFI_PHYSICAL_ADDRESS                                            Page;
  EFI_STATUS                                                      Status;
  UINT32                                                          Index;
  UINT32                                                          Patched;

  Wdat = (EFI_ACPI_WATCHDOG_ACTION_1_0_TABLE *)AcpiHeader;
  if ((AcpiHeader->Length < sizeof (*Wdat)) ||
      (AcpiHeader->Length < sizeof (*Wdat) + Wdat->NumberWatchdogInstructionEntries * sizeof (*Entry)))
  {
    DEBUG ((DEBUG_ERROR, "AcpiPlatform: watchdog: WDAT malformed, not installed\n"));
    return FALSE;
  }

  if (mWdatScratch == NULL) {
    //
    // ACPI NVS: kept out of the OS's RAM and reported to it as firmware's,
    // so the OS can map it the way it maps the WDT registers.
    //
    Status = gBS->AllocatePages (AllocateAnyPages, EfiACPIMemoryNVS, 1, &Page);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "AcpiPlatform: watchdog: no page for the WDAT (%r), not installed\n", Status));
      return FALSE;
    }

    mWdatScratch = (volatile UINT32 *)(UINTN)Page;
    ZeroMem ((VOID *)mWdatScratch, EFI_PAGE_SIZE);
  }

  WatchdogPrepareHardware ();

  mWdatScratch[RK356X_WDAT_SCRATCH_STATUS / 4]    = 0;
  mWdatScratch[RK356X_WDAT_SCRATCH_COUNTDOWN / 4] = RK356X_WDAT_MAX_COUNT;
  mWdatScratch[RK356X_WDAT_SCRATCH_REBOOT / 4]    = 1;

  Entry   = (EFI_ACPI_WATCHDOG_ACTION_1_0_WATCHDOG_ACTION_INSTRUCTION_ENTRY *)(Wdat + 1);
  Patched = 0;
  for (Index = 0; Index < Wdat->NumberWatchdogInstructionEntries; Index++) {
    if ((Entry[Index].RegisterRegion.Address & RK356X_WDAT_SCRATCH_TAG_MASK) == RK356X_WDAT_SCRATCH_TAG) {
      Entry[Index].RegisterRegion.Address = (UINTN)mWdatScratch +
                                            (Entry[Index].RegisterRegion.Address & ~RK356X_WDAT_SCRATCH_TAG_MASK);
      Patched++;
    }
  }

  DEBUG ((
    DEBUG_ERROR,
    "AcpiPlatform: installing the WDAT (%u actions, scratch at 0x%lx, %u entries patched)\n",
    Wdat->NumberWatchdogInstructionEntries,
    (UINT64)(UINTN)mWdatScratch,
    Patched
    ));

  return TRUE;
}
