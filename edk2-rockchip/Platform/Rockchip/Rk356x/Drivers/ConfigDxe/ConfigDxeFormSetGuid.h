/** @file
 *
 *  Copyright (c) 2018 Andrei Warkentin <andrey.warkentin@gmail.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef CONFIGDXE_FORM_SET_GUID_H
#define CONFIGDXE_FORM_SET_GUID_H

#define CONFIGDXE_FORM_SET_GUID \
  {0xCD7CC258, 0x31DB, 0x22E6, {0x9F, 0x22, 0x63, 0xB0, 0xB8, 0xEE, 0xD6, 0xB5}}

extern EFI_GUID gConfigDxeFormSetGuid;

/* Form IDs: 1 is the main page */
#define CONFIGDXE_FORM_ID_FDT      0x1001
#define CONFIGDXE_FORM_ID_DISPLAY  0x1002
#define CONFIGDXE_FORM_ID_PIN40    0x1003

#endif /* CONFIGDXE_FORM_SET_GUID_H */
