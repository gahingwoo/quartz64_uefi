/** @file
 *
 *  A MIPI DSI panel, as DisplayDxe sees it.
 *
 *  DisplayDxe drives the DSI host, its D-PHY and the VOP2 video port; the
 *  board says whether a panel is there and how to bring it up. Boards
 *  without a panel use DsiPanelLibNull.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef DSI_PANEL_LIB_H__
#define DSI_PANEL_LIB_H__

#include <Uefi.h>

/* include/drm/drm_mipi_dsi.h */
#define MIPI_DSI_MODE_VIDEO                 BIT0
#define MIPI_DSI_MODE_VIDEO_BURST           BIT1
#define MIPI_DSI_MODE_VIDEO_SYNC_PULSE      BIT2
#define MIPI_DSI_MODE_NO_EOT_PACKET         BIT9
#define MIPI_DSI_CLOCK_NON_CONTINUOUS       BIT10
#define MIPI_DSI_MODE_LPM                   BIT11

typedef struct {
  UINT32    PixelClockKHz;
  UINT32    HActive;
  UINT32    HFrontPorch;
  UINT32    HSync;
  UINT32    HBackPorch;
  UINT32    VActive;
  UINT32    VFrontPorch;
  UINT32    VSync;
  UINT32    VBackPorch;
  BOOLEAN   HSyncActiveLow;
  BOOLEAN   VSyncActiveLow;

  UINT8     DsiIndex;       /* DSI0 or DSI1 (with its D-PHY) */
  UINT8     VideoPort;      /* VOP2 video port feeding it */
  UINT32    Lanes;
  UINT32    ModeFlags;      /* MIPI_DSI_* */
  UINT32    Bpp;            /* 24: RGB888, the only format supported */

  /*
   * Rate to set VPLL to, in Hz. DCLK_VOP1/2 only divide their parent, so
   * the pixel clock must be VpllRate / n. 0 leaves VPLL alone.
   */
  UINT32    VpllRate;

  /* 0, 90 or 270: how the firmware draws on the panel */
  UINT16    Rotation;
} DSI_PANEL_INFO;

/*
 * The screen's touch controller, as the OS's device tree describes it. GPIOs
 * are bank and pin (GPIO_PIN_PA0 = 0 ... GPIO_PIN_PD7 = 31); sizes are the
 * panel's native, unturned ones, the framebuffer Linux gets.
 */
#define DSI_PANEL_TOUCH_NO_GPIO  0xFF

typedef struct {
  UINT8          I2cBus;
  UINT8          Address;
  UINT32         I2cHz;            /* clock-frequency of the bus; 0 leaves it */
  CONST CHAR8    *Compatible;
  UINT8          IrqBank;
  UINT8          IrqPin;
  UINT32         IrqType;          /* IRQ_TYPE_*, dt-bindings */
  BOOLEAN        IrqPullUp;
  UINT8          ResetBank;        /* DSI_PANEL_TOUCH_NO_GPIO: none */
  UINT8          ResetPin;
  BOOLEAN        ResetActiveLow;
  UINT32         SizeX;
  UINT32         SizeY;
  BOOLEAN        InvertedX;
  BOOLEAN        InvertedY;
  BOOLEAN        SwappedXY;
} DSI_PANEL_TOUCH_INFO;

/**
  Send one DCS command (first byte is the command) in low power mode.
**/
typedef
EFI_STATUS
(EFIAPI *DSI_PANEL_DCS_WRITE)(
  IN VOID         *Context,
  IN CONST UINT8  *Data,
  IN UINTN        Length
  );

/**
  Is a panel attached?

  @retval EFI_SUCCESS    Info describes it.
  @retval EFI_NOT_FOUND  No panel.
**/
EFI_STATUS
EFIAPI
DsiPanelDetect (
  OUT DSI_PANEL_INFO  *Info
  );

/**
  Power, reset and initialize the panel. Called with the DSI host up, in
  command mode, the link in LP-11.
**/
EFI_STATUS
EFIAPI
DsiPanelPrepare (
  IN DSI_PANEL_DCS_WRITE  Write,
  IN VOID                 *Context
  );

/**
  Turn the backlight on. Called once video is flowing.
**/
VOID
EFIAPI
DsiPanelEnable (
  VOID
  );

/**
  The touch controller of the panel DsiPanelDetect found, for the OS.

  @retval EFI_SUCCESS    Info describes it.
  @retval EFI_NOT_FOUND  The panel has none, or there is no panel lib.
**/
EFI_STATUS
EFIAPI
DsiPanelGetTouchInfo (
  OUT DSI_PANEL_TOUCH_INFO  *Info
  );

#endif /* DSI_PANEL_LIB_H__ */
