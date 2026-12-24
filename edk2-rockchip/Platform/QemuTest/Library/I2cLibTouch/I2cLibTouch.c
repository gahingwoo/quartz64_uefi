/** @file
 *
 *  I2cLib for TouchKeysDxe in QEMU: the 3.1 inch screen's touch controller
 *  (FT5x06 registers), whose touches come from the test through the mailbox.
 *  There only when the test asks for it (QEMU_BOARD_TOUCH).
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/I2cLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/QemuTestMailbox.h>

#define QEMU_BOARD_TOUCH  BIT7   // of "opt/qemutest/flags"

#define FT_REG_TD_STATUS  0x02
#define FT_EVENT_CONTACT  0x80
#define PANEL_MAX_X       479

EFI_STATUS
I2cSetBusFrequency (
  IN EFI_PHYSICAL_ADDRESS  I2cBase,
  IN UINT32                Hz
  )
{
  return EFI_SUCCESS;
}

EFI_STATUS
I2cRead (
  IN EFI_PHYSICAL_ADDRESS  I2cBase,
  IN UINT8                 Address,
  IN UINT8                 *Register,
  IN UINT8                 RegisterLength,
  OUT UINT8                *Value,
  IN UINT8                 ValueLength
  )
{
  STATIC QEMU_TEST_MAILBOX  *Mailbox;
  UINT32                    X;

  if (  (Mailbox == NULL)
     && EFI_ERROR (gBS->LocateProtocol (&gQemuTestMailboxProtocolGuid, NULL, (VOID **)&Mailbox)))
  {
    return EFI_TIMEOUT;
  }

  if ((Mailbox->Flags & QEMU_BOARD_TOUCH) == 0) {
    return EFI_TIMEOUT;
  }

  ZeroMem (Value, ValueLength);
  if ((*Register == FT_REG_TD_STATUS) && (ValueLength >= 5) && (Mailbox->Fingers != 0)) {
    X        = PANEL_MAX_X - MIN (Mailbox->X, PANEL_MAX_X);     // it runs right to left
    Value[0] = (UINT8)Mailbox->Fingers;
    Value[1] = (UINT8)(FT_EVENT_CONTACT | (X >> 8));
    Value[2] = (UINT8)X;
    Value[3] = (UINT8)(Mailbox->Y >> 8);
    Value[4] = (UINT8)Mailbox->Y;
    Mailbox->Reports++;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
I2cWrite (
  IN EFI_PHYSICAL_ADDRESS  I2cBase,
  IN UINT8                 Address,
  IN UINT8                 *Register,
  IN UINT8                 RegisterLength,
  IN UINT8                 *Value,
  IN UINT8                 ValueLength
  )
{
  return EFI_SUCCESS;
}
