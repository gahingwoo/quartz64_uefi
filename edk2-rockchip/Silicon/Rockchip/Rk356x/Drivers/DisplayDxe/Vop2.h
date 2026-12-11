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

/**
  Stop the scan-out Vop2SetMode started on video port Port: Esmart0 off and
  the port in standby, waiting (at most 50 ms) for the end of the frame.

  For an OS whose own display driver takes the VOP over: until its first
  modeset the window would keep fetching the firmware's framebuffer, and
  the driver turns the VOP IOMMU on underneath that DMA.

  @retval TRUE   The port reported that the standby took effect.
  @retval FALSE  It did not within the bound.
**/
BOOLEAN
Vop2Stop (
  IN UINT32                   Port
  );

#endif /* _VOP2_H_ */
