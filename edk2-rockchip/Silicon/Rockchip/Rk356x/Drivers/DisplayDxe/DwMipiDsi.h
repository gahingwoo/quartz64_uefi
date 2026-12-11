/** @file
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef DW_MIPI_DSI_H__
#define DW_MIPI_DSI_H__

#include <Library/DsiPanelLib.h>

VOID
DsiSetupClocks (
  IN CONST DSI_PANEL_INFO  *Panel
  );

EFI_STATUS
DsiEnable (
  IN CONST DSI_PANEL_INFO  *Panel
  );

/**
  Log the DSI host's video timing and state and the pixel clock, with Tag.
**/
VOID
DsiLogState (
  IN CONST CHAR8           *Tag,
  IN CONST DSI_PANEL_INFO  *Panel
  );

#endif /* DW_MIPI_DSI_H__ */
