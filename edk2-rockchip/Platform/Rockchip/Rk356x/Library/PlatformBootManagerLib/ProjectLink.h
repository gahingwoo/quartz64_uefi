/** @file
 *
 *  Where this firmware comes from, as the start list shows it beside the
 *  logo: in two lines of text, and as a QR code for a phone.
 *
 *  The code holds https://github.com/gahingwoo/quartz64_uefi
 *  (version 3, level M).  To make it again for another address:
 *
 *    qrencode -8 -l M -m 0 -t ASCIIi <address>
 *
 *  Two characters are a module, and a blank one is dark.  Here a row is a
 *  number, the leftmost module in its highest bit (PROJECT_QR_SIZE - 1).
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef PROJECT_LINK_H_
#define PROJECT_LINK_H_

#define PROJECT_LINK       L"github.com/gahingwoo/"
#define PROJECT_LINK_MORE  L"quartz64_uefi"
#define PROJECT_QR_SIZE    29

STATIC CONST UINT32  mProjectQr[PROJECT_QR_SIZE] = {
  0x1FC83E7F, 0x1057EA41, 0x174D615D, 0x174EF45D, 0x1750BE5D, 0x104A6741,
  0x1FD5557F, 0x000FCA00, 0x1541A912, 0x01A7D949, 0x0FCF18D7, 0x11A7FD32,
  0x04EA89CB, 0x02219DC9, 0x08E6185B, 0x0393CDCA, 0x13CD8B6B, 0x078690CD,
  0x165088B3, 0x0E81AFFA, 0x15719BF0, 0x00131317, 0x1FCE4B5B, 0x1041FD1B,
  0x17594DF0, 0x174C9137, 0x17530A39, 0x10442F92, 0x1FD3CBB3,
};

#endif
