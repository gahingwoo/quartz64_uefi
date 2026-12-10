/** @file
 *
 *  No MIPI DSI panel.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Library/DsiPanelLib.h>

EFI_STATUS
EFIAPI
DsiPanelDetect (
  OUT DSI_PANEL_INFO  *Info
  )
{
  return EFI_NOT_FOUND;
}

EFI_STATUS
EFIAPI
DsiPanelPrepare (
  IN DSI_PANEL_DCS_WRITE  Write,
  IN VOID                 *Context
  )
{
  return EFI_UNSUPPORTED;
}

VOID
EFIAPI
DsiPanelEnable (
  VOID
  )
{
}

EFI_STATUS
EFIAPI
DsiPanelGetTouchInfo (
  OUT DSI_PANEL_TOUCH_INFO  *Info
  )
{
  return EFI_NOT_FOUND;
}
