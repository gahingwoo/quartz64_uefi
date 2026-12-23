/** @file
 *
 *  The 40-pin header's optional ACPI tables (Pin40.c).
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef PLATFORM_ACPI_PIN40_H
#define PLATFORM_ACPI_PIN40_H

#include <Uefi.h>
#include <IndustryStandard/Acpi.h>

/*
 * Whether to install Table. TRUE for every table that is not one of the
 * header's; those follow their setup options. The RhProxy table is edited
 * to match the other two options.
 */
BOOLEAN
Pin40CheckTable (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Table
  );

/* Pins and clocks for the options that are on. Nothing with all off. */
VOID
Pin40Init (
  VOID
  );

#endif /* PLATFORM_ACPI_PIN40_H */
