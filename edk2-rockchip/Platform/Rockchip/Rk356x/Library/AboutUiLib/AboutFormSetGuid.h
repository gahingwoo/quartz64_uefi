/** @file
 *
 *  The formset of the "About" page (AboutUiLib).
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK356X_ABOUT_FORMSET_GUID_H_
#define RK356X_ABOUT_FORMSET_GUID_H_

#define RK356X_ABOUT_FORMSET_GUID \
  { 0xcd58db1c, 0x69d8, 0x4921, { 0xbc, 0x27, 0x04, 0x40, 0x54, 0x59, 0xf6, 0x01 } }

#define RK356X_ABOUT_FORM_ID  0x0001

//
// The clock line, a read-only action whose callback refreshes it.
//
#define RK356X_ABOUT_KEY_CLOCK  0x1001

#endif // RK356X_ABOUT_FORMSET_GUID_H_
