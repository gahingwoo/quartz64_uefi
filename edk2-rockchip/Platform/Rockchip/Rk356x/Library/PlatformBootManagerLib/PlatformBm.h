/** @file
  Head file for BDS Platform specific code

  Copyright (C) 2015-2016, Red Hat, Inc.
  Copyright (c) 2004 - 2008, Intel Corporation. All rights reserved.<BR>
  Copyright (c) 2016, Linaro Ltd. All rights reserved.<BR>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#pragma once

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HiiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

/**
  Use SystemTable Conout to stop video based Simple Text Out consoles from
  going to the video device. Put up LogoFile on every video device that is a
  console.

  @param[in]  LogoFile   File name of logo to display on the center of the
                         screen.

  @retval EFI_SUCCESS     ConsoleControl has been flipped to graphics and logo
                          displayed.
  @retval EFI_UNSUPPORTED Logo not found
**/
EFI_STATUS
EnableQuietBoot (
  IN  EFI_GUID  *LogoFile
  );

/**
  Use SystemTable Conout to turn on video based Simple Text Out consoles. The
  Simple Text Out screens will now be synced up with all non video output
  devices

  @retval EFI_SUCCESS     Devices are back in text mode and synced up.
**/
EFI_STATUS
DisableQuietBoot (
  VOID
  );

/**
  The HII handle of PlatformBmStrings.uni, NULL if it could not be added.
**/
EFI_HII_HANDLE
PlatformBmStrings (
  VOID
  );

/**
  Is there a touch screen that acts as a keyboard?
**/
BOOLEAN
PlatformHasTouchKeys (
  VOID
  );

/**
  On the boot after the TSADC's hardware thermal shutdown reset the board,
  say so, and wait OVERHEAT_COUNTDOWN_S or for a key (OverheatNotice.c).
**/
VOID
PlatformShowOverheatNotice (
  VOID
  );

/**
  What the start list (SystemPickerLib) has to know about this board
  (Systems.c).  In BeforeConsole.
**/
VOID
PlatformSystemsInit (
  VOID
  );

/**
  SystemPickerFindSystems, after "Default Boot" of an older firmware is taken
  over (Systems.c).  Once the disks are connected.
**/
VOID
PlatformSystemsFind (
  VOID
  );
