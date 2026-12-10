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

#endif /* _VOP2_H_ */
