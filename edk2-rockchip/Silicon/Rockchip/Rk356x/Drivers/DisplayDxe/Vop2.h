/** @file
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef _VOP2_H_
#define _VOP2_H_

typedef enum {
  Vop2OutputHdmi,
  Vop2OutputMipi0,
  Vop2OutputMipi1,
} VOP2_OUTPUT;

/**
  Scan out a native-orientation XRGB8888 framebuffer of Timings->HDisplay x
  Timings->VDisplay through Esmart0 on video port Port to Output.

  For HDMI the pixel clock (HPLL) is set here; for the other outputs the
  caller has set DCLK_VOPn already.
**/
VOID
Vop2SetMode (
  IN EFI_PHYSICAL_ADDRESS     FrameBufferBase,
  IN HDMI_DISPLAY_TIMING      *Timings,
  IN UINT32                   Port,
  IN VOP2_OUTPUT              Output
  );

/**
  Log Esmart0's window and video port Port's timing as programmed.
**/
VOID
Vop2LogScanout (
  IN CONST CHAR8              *Tag,
  IN UINT32                   Port
  );

/**
  Check that Esmart0 scans out FrameBufferBase, Width x Height with a
  stride of Width pixels at offset 0; log it, and set the window again
  (window registers only) if it does not.

  @retval TRUE   The window was as expected.
  @retval FALSE  It was not, and has been set again.
**/
BOOLEAN
Vop2CheckWindow (
  IN CONST CHAR8              *Tag,
  IN EFI_PHYSICAL_ADDRESS     FrameBufferBase,
  IN UINT32                   Width,
  IN UINT32                   Height,
  IN UINT32                   Port
  );

#endif /* _VOP2_H_ */
