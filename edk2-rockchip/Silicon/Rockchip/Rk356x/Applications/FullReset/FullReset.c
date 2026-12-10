/** @file
 *
 *  Reset All Settings.
 *
 *  Asks in a Yes/No popup, then deletes every UEFI variable and restarts.
 *  The board then starts as on its first boot: default setup settings and
 *  language, boot options found again, the boot order rebuilt.
 *
 *  edk2-rk3576 has the same application; there the erase is left to its
 *  variable store driver on the next boot, so that authenticated (Secure
 *  Boot) and locked variables go too. This firmware has no authenticated
 *  variables, so the variables are deleted here, through SetVariable ().
 *  One that refuses (a variable a driver has locked) is logged and kept.
 *  VarBlockServiceDxe writes the store to the boot medium on the reset.
 *
 *  Started from the front page (patches/0016) and by the F9 hotkey that
 *  PlatformBootManagerLib registers, which also works from a serial
 *  terminal while the boot countdown runs.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HiiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/HiiPopup.h>

extern UINT8  FullResetStrings[];

typedef struct {
  CHAR16      *Name;
  EFI_GUID    Guid;
} VARIABLE_ID;

/**
  Show Message with Yes and No, or with OK when AskYesNo is FALSE.

  @return TRUE if the user chose Yes.
**/
STATIC
BOOLEAN
FullResetPopup (
  IN EFI_HII_HANDLE  HiiHandle,
  IN EFI_STRING_ID   Message,
  IN BOOLEAN         AskYesNo
  )
{
  EFI_STATUS               Status;
  EFI_HII_POPUP_PROTOCOL   *HiiPopup;
  EFI_HII_POPUP_SELECTION  Selection;
  EFI_INPUT_KEY            Key;
  CHAR16                   *Text;
  CHAR16                   *Prompt;
  UINTN                    Index;

  //
  // Throw away keys typed before the question was on screen, so that an
  // Enter meant for the boot countdown does not answer it.
  //
  gST->ConIn->Reset (gST->ConIn, FALSE);

  Status = gBS->LocateProtocol (&gEfiHiiPopupProtocolGuid, NULL, (VOID **)&HiiPopup);
  if (!EFI_ERROR (Status)) {
    Selection = EfiHiiPopupSelectionNo;
    Status    = HiiPopup->CreatePopup (
                            HiiPopup,
                            EfiHiiPopupStyleWarning,
                            AskYesNo ? EfiHiiPopupTypeYesNo : EfiHiiPopupTypeOk,
                            HiiHandle,
                            Message,
                            &Selection
                            );
    if (!EFI_ERROR (Status)) {
      return AskYesNo && (Selection == EfiHiiPopupSelectionYes);
    }
  }

  //
  // No display engine: a plain text popup, which also reaches a serial
  // console.  Only 'y' confirms.
  //
  Text   = HiiGetString (HiiHandle, Message, NULL);
  Prompt = HiiGetString (HiiHandle, AskYesNo ? STRING_TOKEN (STR_FULL_RESET_PRESS_Y) : STRING_TOKEN (STR_FULL_RESET_PRESS_ANY), NULL);
  if ((Text != NULL) && (Prompt != NULL)) {
    Print (L"\n%s\n\n%s\n", Text, Prompt);
  }

  if (Text != NULL) {
    FreePool (Text);
  }

  if (Prompt != NULL) {
    FreePool (Prompt);
  }

  do {
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
  } while (Status == EFI_NOT_READY);

  return AskYesNo && !EFI_ERROR (Status) && ((Key.UnicodeChar | 0x20) == L'y');
}

/**
  Collect the names of all variables, then delete them.  The names are
  collected first because deleting a variable while walking the list with
  GetNextVariableName () makes the walk restart or skip.

  @param[out] Deleted  The number of variables deleted.
  @param[out] Kept     The number that could not be deleted.

  @retval EFI_SUCCESS           The list was walked; see Kept.
  @retval EFI_OUT_OF_RESOURCES  Out of memory before anything was deleted.
**/
STATIC
EFI_STATUS
FullResetDeleteAll (
  OUT UINTN  *Deleted,
  OUT UINTN  *Kept
  )
{
  EFI_STATUS   Status;
  VARIABLE_ID  *Ids;
  UINTN        Count;
  UINTN        Capacity;
  CHAR16       *Name;
  UINTN        NameBufferSize;
  UINTN        NameSize;
  EFI_GUID     Guid;
  UINTN        Index;
  VOID         *Grown;

  *Deleted = 0;
  *Kept    = 0;

  Ids            = NULL;
  Count          = 0;
  Capacity       = 0;
  NameBufferSize = 256 * sizeof (CHAR16);
  Name           = AllocateZeroPool (NameBufferSize);
  if (Name == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = EFI_SUCCESS;
  for ( ; ;) {
    NameSize = NameBufferSize;
    Status   = gRT->GetNextVariableName (&NameSize, Name, &Guid);
    if (Status == EFI_BUFFER_TOO_SMALL) {
      Grown = ReallocatePool (NameBufferSize, NameSize, Name);
      if (Grown == NULL) {
        Status = EFI_OUT_OF_RESOURCES;
        break;
      }

      Name           = Grown;
      NameBufferSize = NameSize;
      Status         = gRT->GetNextVariableName (&NameSize, Name, &Guid);
    }

    if (EFI_ERROR (Status)) {
      break;
    }

    if (Count == Capacity) {
      Grown = ReallocatePool (
                Capacity * sizeof (VARIABLE_ID),
                (Capacity + 64) * sizeof (VARIABLE_ID),
                Ids
                );
      if (Grown == NULL) {
        Status = EFI_OUT_OF_RESOURCES;
        break;
      }

      Ids       = Grown;
      Capacity += 64;
    }

    Ids[Count].Name = AllocateCopyPool (StrSize (Name), Name);
    if (Ids[Count].Name == NULL) {
      Status = EFI_OUT_OF_RESOURCES;
      break;
    }

    CopyGuid (&Ids[Count].Guid, &Guid);
    Count++;
  }

  FreePool (Name);

  if (Status != EFI_NOT_FOUND) {
    //
    // The walk did not reach the end: delete nothing rather than half.
    //
    DEBUG ((DEBUG_ERROR, "FullReset: listing the variables failed: %r\n", Status));
    for (Index = 0; Index < Count; Index++) {
      FreePool (Ids[Index].Name);
    }

    if (Ids != NULL) {
      FreePool (Ids);
    }

    return EFI_OUT_OF_RESOURCES;
  }

  for (Index = 0; Index < Count; Index++) {
    Status = gRT->SetVariable (Ids[Index].Name, &Ids[Index].Guid, 0, 0, NULL);
    if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) {
      DEBUG ((DEBUG_WARN, "FullReset: kept %g:%s: %r\n", &Ids[Index].Guid, Ids[Index].Name, Status));
      (*Kept)++;
    } else {
      (*Deleted)++;
    }

    FreePool (Ids[Index].Name);
  }

  if (Ids != NULL) {
    FreePool (Ids);
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS      Status;
  EFI_HII_HANDLE  HiiHandle;
  UINTN           Deleted;
  UINTN           Kept;

  HiiHandle = HiiAddPackages (&gEfiCallerIdGuid, ImageHandle, FullResetStrings, NULL);
  if (HiiHandle == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  if (!FullResetPopup (HiiHandle, STRING_TOKEN (STR_FULL_RESET_CONFIRM), TRUE)) {
    HiiRemovePackages (HiiHandle);
    return EFI_ABORTED;
  }

  Status = FullResetDeleteAll (&Deleted, &Kept);
  if (EFI_ERROR (Status)) {
    FullResetPopup (HiiHandle, STRING_TOKEN (STR_FULL_RESET_FAILED), FALSE);
    HiiRemovePackages (HiiHandle);
    return Status;
  }

  DEBUG ((DEBUG_INFO, "FullReset: %u variables deleted, %u kept; restarting\n", Deleted, Kept));

  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);

  return EFI_SUCCESS;
}
