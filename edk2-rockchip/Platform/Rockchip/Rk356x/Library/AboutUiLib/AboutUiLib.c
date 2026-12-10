/** @file
 *
 *  The "About" page: what firmware this is, what board it runs on, what it
 *  found, and where it comes from.
 *
 *  From edk2-rk3576 (Silicon/Rockchip/RK3576/Library/AboutUiLib), for the
 *  RK356x boards: one CPU cluster, read through the SCMI clock protocol as
 *  ConfigDxe does; the display line is the GOP's resolution, as this
 *  platform has no CRTC protocol; no network time source.
 *
 *  A NULL library of UiApp, like DeviceManagerUiLib: its formset has the
 *  front page class, so UiApp lists it next to Device Manager, Boot Manager
 *  and Boot Maintenance Manager.  It runs when the setup UI starts, after the
 *  consoles are connected, so everything can be read then.
 *
 *  Every line is one HII string, label plus value, set per language: the
 *  label comes from AboutUiLibStrings.uni in that language, the value is
 *  read here.  A value that cannot be read keeps the line's default text from
 *  the .uni file, which says "unknown".
 *
 *  The clock line is the one value that moves: it is filled in again when
 *  the page opens and every second while it is open (the FORM_OPEN and
 *  RETRIEVE callbacks of its question, refresh interval 1, in
 *  AboutUiLibVfr.vfr), from gRT->GetTime().
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <IndustryStandard/SmBios.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HiiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/ArmScmiClockProtocol.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/HiiConfigAccess.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/Smbios.h>

#include "AboutFormSetGuid.h"

extern UINT8  AboutUiLibVfrBin[];
extern UINT8  AboutUiLibStrings[];

#define ABOUT_TEXT_LENGTH  256

//
// The SCMI clock of the CPU cores (ConfigDxe's CLOCK_ID_CLK_SCMI_CPU).
//
#define ABOUT_SCMI_CLOCK_CPU  0

STATIC EFI_HII_HANDLE  mAboutHiiHandle;

/**
  Set LineId, in every language of the package list, to LabelId in that
  language followed by a value: Value if given, then ValueId in that
  language if given (not 0).
**/
STATIC
VOID
AboutSetLine (
  IN EFI_STRING_ID  LineId,
  IN EFI_STRING_ID  LabelId,
  IN CONST CHAR16   *Value OPTIONAL,
  IN EFI_STRING_ID  ValueId
  )
{
  CHAR8   *Languages;
  CHAR8   *Lang;
  CHAR8   *Next;
  CHAR16  *Label;
  CHAR16  *Translated;
  CHAR16  Text[ABOUT_TEXT_LENGTH];

  Languages = HiiGetSupportedLanguages (mAboutHiiHandle);
  if (Languages == NULL) {
    return;
  }

  for (Lang = Languages; *Lang != '\0'; Lang = Next) {
    for (Next = Lang; (*Next != '\0') && (*Next != ';'); Next++) {
    }

    if (*Next == ';') {
      *Next++ = '\0';
    }

    Label = HiiGetString (mAboutHiiHandle, LabelId, Lang);
    if (Label == NULL) {
      continue;
    }

    Translated = NULL;
    if (ValueId != 0) {
      Translated = HiiGetString (mAboutHiiHandle, ValueId, Lang);
    }

    if ((Value != NULL) || (Translated != NULL)) {
      UnicodeSPrint (
        Text,
        sizeof (Text),
        L"%s%s%s",
        Label,
        (Value != NULL) ? Value : L"",
        (Translated != NULL) ? Translated : L""
        );
      HiiSetString (mAboutHiiHandle, LineId, Text, Lang);
    }

    if (Translated != NULL) {
      FreePool (Translated);
    }

    FreePool (Label);
  }

  FreePool (Languages);
}

/**
  Installed memory in MiB, added up from the SMBIOS type 19 records the way
  UiApp's front page does it.

  @return The size, or 0 if there is no SMBIOS or no type 19 record.
**/
STATIC
UINT64
AboutMemoryMiB (
  VOID
  )
{
  EFI_SMBIOS_PROTOCOL      *Smbios;
  EFI_SMBIOS_HANDLE        Handle;
  EFI_SMBIOS_TYPE          Type;
  EFI_SMBIOS_TABLE_HEADER  *Record;
  SMBIOS_TABLE_TYPE19      *Type19;
  UINT64                   KiB;

  if (EFI_ERROR (gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios))) {
    return 0;
  }

  KiB    = 0;
  Handle = SMBIOS_HANDLE_PI_RESERVED;
  Type   = SMBIOS_TYPE_MEMORY_ARRAY_MAPPED_ADDRESS;
  while (!EFI_ERROR (Smbios->GetNext (Smbios, &Handle, &Type, &Record, NULL))) {
    Type19 = (SMBIOS_TABLE_TYPE19 *)Record;
    if (Type19->StartingAddress != 0xFFFFFFFF) {
      KiB += (UINT64)Type19->EndingAddress - Type19->StartingAddress + 1;
    } else {
      KiB += RShiftU64 (Type19->ExtendedEndingAddress - Type19->ExtendedStartingAddress + 1, 10);
    }
  }

  return RShiftU64 (KiB, 10);
}

/**
  Is there a touch screen that types keys?  The test PlatformBm.c uses: a
  device that is both a text input and an absolute pointer, other than the
  console splitter's own handle.
**/
STATIC
BOOLEAN
AboutHasTouchKeys (
  VOID
  )
{
  EFI_HANDLE  *Handles;
  UINTN       Count;
  UINTN       Index;
  VOID        *Interface;
  BOOLEAN     Present;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiAbsolutePointerProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }

  Present = FALSE;
  for (Index = 0; Index < Count; Index++) {
    if ((Handles[Index] != gST->ConsoleInHandle) &&
        !EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInProtocolGuid, &Interface)))
    {
      Present = TRUE;
      break;
    }
  }

  FreePool (Handles);
  return Present;
}

/**
  Write the resolution of the console's GOP to Text.

  @retval TRUE   There is a GOP.
  @retval FALSE  No GOP.
**/
STATIC
BOOLEAN
AboutDisplay (
  OUT CHAR16  *Text,
  IN  UINTN   TextSize
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;

  if (EFI_ERROR (gBS->HandleProtocol (gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop)) &&
      EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)))
  {
    return FALSE;
  }

  UnicodeSPrint (
    Text,
    TextSize,
    L"%ux%u",
    Gop->Mode->Info->HorizontalResolution,
    Gop->Mode->Info->VerticalResolution
    );
  return TRUE;
}

/**
  Read the current CPU clock over SCMI.
**/
STATIC
EFI_STATUS
AboutCpuRate (
  OUT UINT64  *Hz
  )
{
  EFI_STATUS           Status;
  SCMI_CLOCK_PROTOCOL  *Clock;

  Status = gBS->LocateProtocol (&gArmScmiClockProtocolGuid, NULL, (VOID **)&Clock);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return Clock->RateGet (Clock, ABOUT_SCMI_CLOCK_CPU, Hz);
}

/**
  The date this file was compiled, from __DATE__ ("Mmm dd yyyy", the day
  padded with a space when it has one digit).

  @param[out] Year   The year.
  @param[out] Month  The month, 1 to 12; 0 if the name is not recognised.
  @param[out] Day    The day of the month.
**/
STATIC
VOID
AboutBuildDate (
  OUT UINT16  *Year,
  OUT UINT8   *Month,
  OUT UINT8   *Day
  )
{
  STATIC CONST CHAR8  MonthNames[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  CONST CHAR8         *Date;
  UINTN               Index;

  Date   = __DATE__;
  *Month = 0;
  for (Index = 0; Index < 12; Index++) {
    if (CompareMem (Date, &MonthNames[Index * 3], 3) == 0) {
      *Month = (UINT8)(Index + 1);
      break;
    }
  }

  *Day = (UINT8)(Date[5] - '0');
  if (Date[4] != ' ') {
    *Day = (UINT8)(*Day + (Date[4] - '0') * 10);
  }

  *Year = 0;
  for (Index = 7; Index < 11; Index++) {
    *Year = (UINT16)(*Year * 10 + (Date[Index] - '0'));
  }
}

/**
  The year this file was compiled.
**/
STATIC
UINT16
AboutBuildYear (
  VOID
  )
{
  UINT16  Year;
  UINT8   Month;
  UINT8   Day;

  AboutBuildDate (&Year, &Month, &Day);
  return Year;
}

/**
  Fill in the clock line: the time gRT->GetTime() gives now.

  "not set" when GetTime() fails, when the year is 2000 or before (an 8563
  RTC that was never set reads 2000, an epoch of 0 reads 1970) or before
  the year this was built.
**/
STATIC
VOID
AboutFillClock (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_TIME    Time;
  CHAR16      Value[ABOUT_TEXT_LENGTH];
  INT16       Zone;

  ZeroMem (&Time, sizeof (Time));
  Status = gRT->GetTime (&Time, NULL);
  if (EFI_ERROR (Status) || (Time.Year <= 2000) || (Time.Year < AboutBuildYear ())) {
    AboutSetLine (STRING_TOKEN (STR_ABOUT_CLOCK), STRING_TOKEN (STR_ABOUT_CLOCK_LABEL), NULL, STRING_TOKEN (STR_ABOUT_CLOCK_NOT_SET));
    return;
  }

  UnicodeSPrint (
    Value,
    sizeof (Value),
    L"%04u-%02u-%02u %02u:%02u:%02u",
    Time.Year,
    Time.Month,
    Time.Day,
    Time.Hour,
    Time.Minute,
    Time.Second
    );

  //
  // A time zone, if anyone set one, is minutes to add to local time to get
  // UTC.
  //
  if (Time.TimeZone != EFI_UNSPECIFIED_TIMEZONE) {
    Zone = (INT16)-Time.TimeZone;
    UnicodeSPrint (
      Value + StrLen (Value),
      sizeof (Value) - StrSize (Value) + sizeof (CHAR16),
      L" UTC%c%02u:%02u",
      (Zone < 0) ? L'-' : L'+',
      (UINT32)((Zone < 0) ? -Zone : Zone) / 60,
      (UINT32)((Zone < 0) ? -Zone : Zone) % 60
      );
  }

  AboutSetLine (STRING_TOKEN (STR_ABOUT_CLOCK), STRING_TOKEN (STR_ABOUT_CLOCK_LABEL), Value, 0);
}

/**
  Fill in every value line.
**/
STATIC
VOID
AboutFillValues (
  VOID
  )
{
  CHAR16  Value[ABOUT_TEXT_LENGTH];
  UINT64  CpuHz;
  UINT64  MemoryMiB;
  UINT16  BuildYear;
  UINT8   BuildMonth;
  UINT8   BuildDay;

  AboutSetLine (
    STRING_TOKEN (STR_ABOUT_VERSION),
    STRING_TOKEN (STR_ABOUT_VERSION_LABEL),
    (CONST CHAR16 *)PcdGetPtr (PcdFirmwareVersionString),
    0
    );

  //
  // When this file was compiled.  Written as yyyy-mm-dd, the same in every language,
  // not as __DATE__'s English month name.
  //
  AboutBuildDate (&BuildYear, &BuildMonth, &BuildDay);
  UnicodeSPrint (Value, sizeof (Value), L"%04u-%02u-%02u %a", (UINT32)BuildYear, (UINT32)BuildMonth, (UINT32)BuildDay, __TIME__);
  AboutSetLine (STRING_TOKEN (STR_ABOUT_BUILD), STRING_TOKEN (STR_ABOUT_BUILD_LABEL), Value, 0);

  AboutFillClock ();

  UnicodeSPrint (Value, sizeof (Value), L"%a", (CHAR8 *)PcdGetPtr (PcdPlatformName));
  AboutSetLine (STRING_TOKEN (STR_ABOUT_BOARD), STRING_TOKEN (STR_ABOUT_BOARD_LABEL), Value, 0);

  UnicodeSPrint (Value, sizeof (Value), L"%a", (CHAR8 *)PcdGetPtr (PcdPlatformVendorName));
  AboutSetLine (STRING_TOKEN (STR_ABOUT_VENDOR), STRING_TOKEN (STR_ABOUT_VENDOR_LABEL), Value, 0);

  UnicodeSPrint (Value, sizeof (Value), L"%a", (CHAR8 *)PcdGetPtr (PcdCpuName));
  AboutSetLine (STRING_TOKEN (STR_ABOUT_SOC), STRING_TOKEN (STR_ABOUT_SOC_LABEL), Value, 0);

  if (!EFI_ERROR (AboutCpuRate (&CpuHz))) {
    UnicodeSPrint (Value, sizeof (Value), L"%lu MHz", DivU64x32 (CpuHz, 1000000));
    AboutSetLine (STRING_TOKEN (STR_ABOUT_CPU_CLOCK), STRING_TOKEN (STR_ABOUT_CPU_CLOCK_LABEL), Value, 0);
  }

  MemoryMiB = AboutMemoryMiB ();
  if (MemoryMiB != 0) {
    UnicodeSPrint (Value, sizeof (Value), L"%lu MB", MemoryMiB);
    AboutSetLine (STRING_TOKEN (STR_ABOUT_MEMORY), STRING_TOKEN (STR_ABOUT_MEMORY_LABEL), Value, 0);
  }

  if (AboutDisplay (Value, sizeof (Value))) {
    AboutSetLine (STRING_TOKEN (STR_ABOUT_DISPLAY), STRING_TOKEN (STR_ABOUT_DISPLAY_LABEL), Value, 0);
  }

  AboutSetLine (
    STRING_TOKEN (STR_ABOUT_TOUCH),
    STRING_TOKEN (STR_ABOUT_TOUCH_LABEL),
    NULL,
    AboutHasTouchKeys () ? STRING_TOKEN (STR_ABOUT_FOUND) : STRING_TOKEN (STR_ABOUT_NOT_FOUND)
    );
}

typedef struct {
  VENDOR_DEVICE_PATH          VendorDevicePath;
  EFI_DEVICE_PATH_PROTOCOL    End;
} ABOUT_VENDOR_DEVICE_PATH;

STATIC ABOUT_VENDOR_DEVICE_PATH  mAboutDevicePath = {
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8)
      }
    },
    RK356X_ABOUT_FORMSET_GUID
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 }
  }
};

STATIC EFI_GUID    mAboutFormSetGuid = RK356X_ABOUT_FORMSET_GUID;
STATIC EFI_HANDLE  mAboutDriverHandle;

//
// The page has no storage: the browser calls ExtractConfig and RouteConfig
// only for a formset with a varstore, and Callback only for the clock line.
//
STATIC
EFI_STATUS
EFIAPI
AboutExtractConfig (
  IN  CONST EFI_HII_CONFIG_ACCESS_PROTOCOL  *This,
  IN  CONST EFI_STRING                      Request,
  OUT EFI_STRING                            *Progress,
  OUT EFI_STRING                            *Results
  )
{
  if ((Progress == NULL) || (Results == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  *Progress = Request;
  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
EFIAPI
AboutRouteConfig (
  IN  CONST EFI_HII_CONFIG_ACCESS_PROTOCOL  *This,
  IN  CONST EFI_STRING                      Configuration,
  OUT EFI_STRING                            *Progress
  )
{
  if ((Configuration == NULL) || (Progress == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  *Progress = Configuration;
  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
EFIAPI
AboutCallback (
  IN  CONST EFI_HII_CONFIG_ACCESS_PROTOCOL  *This,
  IN  EFI_BROWSER_ACTION                    Action,
  IN  EFI_QUESTION_ID                       QuestionId,
  IN  UINT8                                 Type,
  IN  EFI_IFR_TYPE_VALUE                    *Value,
  OUT EFI_BROWSER_ACTION_REQUEST            *ActionRequest
  )
{
  if (((Action == EFI_BROWSER_ACTION_FORM_OPEN) || (Action == EFI_BROWSER_ACTION_RETRIEVE)) &&
      (QuestionId == RK356X_ABOUT_KEY_CLOCK))
  {
    AboutFillClock ();
    return EFI_SUCCESS;
  }

  return EFI_UNSUPPORTED;
}

STATIC EFI_HII_CONFIG_ACCESS_PROTOCOL  mAboutConfigAccess = {
  AboutExtractConfig,
  AboutRouteConfig,
  AboutCallback
};

EFI_STATUS
EFIAPI
AboutUiLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  mAboutDriverHandle = NULL;
  Status             = gBS->InstallMultipleProtocolInterfaces (
                              &mAboutDriverHandle,
                              &gEfiDevicePathProtocolGuid,
                              &mAboutDevicePath,
                              &gEfiHiiConfigAccessProtocolGuid,
                              &mAboutConfigAccess,
                              NULL
                              );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "AboutUiLib: no About page: %r\n", Status));
    return EFI_SUCCESS;
  }

  mAboutHiiHandle = HiiAddPackages (
                      &mAboutFormSetGuid,
                      mAboutDriverHandle,
                      AboutUiLibVfrBin,
                      AboutUiLibStrings,
                      NULL
                      );
  if (mAboutHiiHandle == NULL) {
    DEBUG ((DEBUG_WARN, "AboutUiLib: no About page: HiiAddPackages failed\n"));
    return EFI_SUCCESS;
  }

  AboutFillValues ();
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
AboutUiLibDestructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  if (mAboutHiiHandle != NULL) {
    HiiRemovePackages (mAboutHiiHandle);
    mAboutHiiHandle = NULL;
  }

  if (mAboutDriverHandle != NULL) {
    gBS->UninstallMultipleProtocolInterfaces (
           mAboutDriverHandle,
           &gEfiDevicePathProtocolGuid,
           &mAboutDevicePath,
           &gEfiHiiConfigAccessProtocolGuid,
           &mAboutConfigAccess,
           NULL
           );
    mAboutDriverHandle = NULL;
  }

  return EFI_SUCCESS;
}
