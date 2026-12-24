/** @file
  The overheat notice: on the boot after the TSADC's hardware thermal
  shutdown (TSHUT, armed by TsadcDxe) reset the board, say so on the screen
  and on the serial console, with the temperature now, before booting on.

  Without it a board in an OS that overheats (Windows OOBE on a TaishanPi
  1M with no heatsink: 96-97 C at boot, 110 C soon after) only reboots
  over and over, and nobody can tell why.

  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Library/HiiLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/SerialPortLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Guid/MdeModuleHii.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>

#include <IndustryStandard/Rk356x.h>
#include <IndustryStandard/Rk356xTsadc.h>

#include "PlatformBm.h"

/*
 * CRU_GLB_RST_ST, what caused the last global reset: RK3568_GLB_RST_ST
 * 0xe0 in the vendor kernel's drivers/clk/rockchip/clk.h; the bits as in
 * U-Boot's arch/arm/include/asm/arch-rockchip/cru.h (get_reset_cause ()
 * in mach-rockchip/cpu-info.c reads them as "THERMAL"), the same as the
 * RK3576 TRM's CRU_GLBRST_ST [5:0].  0 after a power-on reset.
 *
 * TsadcDxe routes the shutdown to the CRU; CRU_GLB_RST_CON (0x103 on the
 * board) picks the first or the second global reset for it, so both
 * TSADC bits count.
 */
#define CRU_GLB_RST_ST          (CRU_BASE + 0x00E0)
#define  GLB_RST_ST_FST         BIT0
#define  GLB_RST_ST_SND         BIT1
#define  GLB_RST_ST_FST_TSADC   BIT2
#define  GLB_RST_ST_SND_TSADC   BIT3
#define  GLB_RST_ST_FST_WDT     BIT4
#define  GLB_RST_ST_SND_WDT     BIT5
#define  GLB_RST_ST_TSADC       (GLB_RST_ST_FST_TSADC | GLB_RST_ST_SND_TSADC)

#define OVERHEAT_COUNTDOWN_S    30

/* Above this the board is still too hot to go on with a heavy load */
#define OVERHEAT_STILL_HOT_MC   85000

/* Inner width of the box, in columns, at least */
#define OVERHEAT_MIN_WIDTH      48

/*
 * One-shot test: when this variable exists the notice is shown once (and
 * the variable deleted), whatever CRU_GLB_RST_ST says.  From the UEFI Shell:
 *
 *   setvar OverheatNoticeTest -guid 6c2b1f4e-8a43-4d0e-9a57-2f1e3b8d7c61 -nv -bs =01
 */
STATIC EFI_GUID  mOverheatNoticeTestGuid = {
  0x6c2b1f4e, 0x8a43, 0x4d0e, { 0x9a, 0x57, 0x2f, 0x1e, 0x3b, 0x8d, 0x7c, 0x61 }
};

typedef enum {
  HotLine1,
  HotLine2,
  HotTemps,
  HotLimit,
  HotStill,
  HotAdvice,
  HotKeys1,
  HotKeys2,
  HotKeysTouch,
  HotCount,
  HotLineMax
} HOT_LINE;

typedef struct {
  CHAR16     *Title;
  CHAR16     *Line[HotLineMax];
  BOOLEAN    StillHot;      // Line[HotStill] is shown
} HOT_TEXT;

/**
  Read CRU_GLB_RST_ST and clear it, so that the next boot shows the cause
  of the next reset and the notice comes up once.

  The register is RW.  On the RK3576 it is write-1-to-clear (TF-A's
  clear_glb_reset_status () writes 0xffff); the RK3568 TRM is not at hand.
  So the value read is written back (clears it if it is W1C, leaves it as
  it was if not), then 0 (clears it if it is plain RW, does nothing if it
  is W1C).  Nothing is written that could set a bit.

  @return The value read, before clearing.
**/
STATIC
UINT32
OverheatReadResetCause (
  VOID
  )
{
  UINT32  RstSt;
  UINT32  After1;
  UINT32  After2;

  RstSt  = MmioRead32 (CRU_GLB_RST_ST);
  After1 = RstSt;
  After2 = RstSt;
  if (RstSt != 0) {
    MmioWrite32 (CRU_GLB_RST_ST, RstSt);
    After1 = MmioRead32 (CRU_GLB_RST_ST);
    if (After1 != 0) {
      MmioWrite32 (CRU_GLB_RST_ST, 0);
      After2 = MmioRead32 (CRU_GLB_RST_ST);
    } else {
      After2 = 0;
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "PlatformBm: CRU_GLB_RST_ST 0x%x (%a%a%a%a%a%a%a), after write-back 0x%x, after 0 0x%x\n",
    RstSt,
    (RstSt == 0) ? "power-on" : "",
    ((RstSt & GLB_RST_ST_FST) != 0) ? " fst-reg" : "",
    ((RstSt & GLB_RST_ST_SND) != 0) ? " snd-reg" : "",
    ((RstSt & GLB_RST_ST_FST_TSADC) != 0) ? " fst-TSADC" : "",
    ((RstSt & GLB_RST_ST_SND_TSADC) != 0) ? " snd-TSADC" : "",
    ((RstSt & GLB_RST_ST_FST_WDT) != 0) ? " fst-wdt" : "",
    ((RstSt & GLB_RST_ST_SND_WDT) != 0) ? " snd-wdt" : "",
    After1,
    After2
    ));

  return RstSt;
}

/**
  Was the one-shot test asked for?  Deletes the request.
**/
STATIC
BOOLEAN
OverheatTestRequested (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT8       Data;
  UINTN       Size;

  Size   = sizeof (Data);
  Status = gRT->GetVariable (L"OverheatNoticeTest", &mOverheatNoticeTestGuid, NULL, &Size, &Data);
  if ((Status != EFI_SUCCESS) && (Status != EFI_BUFFER_TOO_SMALL)) {
    return FALSE;
  }

  gRT->SetVariable (L"OverheatNoticeTest", &mOverheatNoticeTestGuid, 0, 0, NULL);
  return TRUE;
}

/**
  The temperature of a TSADC channel now, as "97 C", or "--" without a
  valid sample (TsadcDxe left the TSADC sampling).

  @retval TRUE  Valid; *MilliC is set.
**/
STATIC
BOOLEAN
OverheatReadTemp (
  IN  UINT32  Chn,
  OUT INT32   *MilliC,
  OUT CHAR16  *Text,
  IN  UINTN   TextSize
  )
{
  if (!TsadcCodeToTemp (MmioRead32 (TSADC_DATA (Chn)) & TSADC_DATA_MASK, MilliC)) {
    StrCpyS (Text, TextSize / sizeof (CHAR16), L"--");
    return FALSE;
  }

  UnicodeSPrint (Text, TextSize, L"%d C", *MilliC / 1000);
  return TRUE;
}

/**
  A string of PlatformBmStrings.uni in Language (NULL: the platform
  language), formatted.  English literal if the HII copy is missing.
**/
STATIC
CHAR16 *
OverheatString (
  IN EFI_STRING_ID  Id,
  IN CONST CHAR8    *Language,
  ...
  )
{
  EFI_HII_HANDLE  HiiHandle;
  CHAR16          *Format;
  CHAR16          *Text;
  VA_LIST         Marker;

  HiiHandle = PlatformBmStrings ();
  Format    = NULL;
  if (HiiHandle != NULL) {
    Format = HiiGetString (HiiHandle, Id, Language);
    if ((Format == NULL) && (Language == NULL)) {
      Format = HiiGetString (HiiHandle, Id, "en-US");
    }
  }

  if (Format == NULL) {
    return AllocateCopyPool (sizeof (L"?"), L"?");
  }

  VA_START (Marker, Language);
  Text = AllocateZeroPool (256 * sizeof (CHAR16));
  if (Text != NULL) {
    UnicodeVSPrint (Text, 256 * sizeof (CHAR16), Format, Marker);
  }

  VA_END (Marker);
  FreePool (Format);
  return Text;
}

/**
  The columns a string takes: \wide runs count two per character, the
  \wide / \narrow markers none (as GraphicsConsoleDxe draws it).
**/
STATIC
UINTN
OverheatColumns (
  IN CONST CHAR16  *Str
  )
{
  UINTN    Columns;
  BOOLEAN  Wide;

  Columns = 0;
  Wide    = FALSE;
  for ( ; *Str != L'\0'; Str++) {
    if ((*Str == WIDE_CHAR) || (*Str == NARROW_CHAR)) {
      Wide = (BOOLEAN)(*Str == WIDE_CHAR);
    } else {
      Columns += Wide ? 2 : 1;
    }
  }

  return Columns;
}

STATIC
VOID
OverheatFreeText (
  IN OUT HOT_TEXT  *Text
  )
{
  UINTN  Index;

  if (Text->Title != NULL) {
    FreePool (Text->Title);
  }

  for (Index = 0; Index < HotLineMax; Index++) {
    if (Text->Line[Index] != NULL) {
      FreePool (Text->Line[Index]);
    }
  }

  ZeroMem (Text, sizeof (*Text));
}

/**
  Every line of the notice in one language.  Count is the countdown.
**/
STATIC
VOID
OverheatMakeText (
  IN  CONST CHAR8  *Language,
  IN  UINTN        Count,
  OUT HOT_TEXT     *Text
  )
{
  CHAR16  Cpu[16];
  CHAR16  Gpu[16];
  INT32   CpuMilliC;
  INT32   GpuMilliC;
  INT32   Limit;

  ZeroMem (Text, sizeof (*Text));
  if (OverheatReadTemp (0, &CpuMilliC, Cpu, sizeof (Cpu)) && (CpuMilliC >= OVERHEAT_STILL_HOT_MC)) {
    Text->StillHot = TRUE;
  }

  if (OverheatReadTemp (1, &GpuMilliC, Gpu, sizeof (Gpu)) && (GpuMilliC >= OVERHEAT_STILL_HOT_MC)) {
    Text->StillHot = TRUE;
  }

  Limit = (INT32)FixedPcdGet32 (PcdTsadcTshutTemp);

  Text->Title                = OverheatString (STRING_TOKEN (STR_HOT_TITLE), Language);
  Text->Line[HotLine1]       = OverheatString (STRING_TOKEN (STR_HOT_LINE1), Language);
  Text->Line[HotLine2]       = OverheatString (STRING_TOKEN (STR_HOT_LINE2), Language);
  Text->Line[HotTemps]       = OverheatString (STRING_TOKEN (STR_HOT_TEMPS), Language, Cpu, Gpu);
  Text->Line[HotLimit]       = (Limit != 0) ?
                               OverheatString (STRING_TOKEN (STR_HOT_LIMIT), Language, Limit / 1000) : NULL;
  Text->Line[HotStill]       = OverheatString (STRING_TOKEN (STR_HOT_STILL), Language, OVERHEAT_STILL_HOT_MC / 1000);
  Text->Line[HotAdvice]      = OverheatString (STRING_TOKEN (STR_HOT_ADVICE), Language);
  Text->Line[HotKeys1]       = OverheatString (STRING_TOKEN (STR_HOT_KEYS1), Language);
  Text->Line[HotKeys2]       = OverheatString (STRING_TOKEN (STR_HOT_KEYS2), Language);
  Text->Line[HotKeysTouch]   = PlatformHasTouchKeys () ?
                               OverheatString (STRING_TOKEN (STR_HOT_KEYS_TOUCH), Language) : NULL;
  Text->Line[HotCount]       = OverheatString (STRING_TOKEN (STR_HOT_COUNT), Language, (INT32)Count);
}

/**
  The text console on the screen: GraphicsConsoleDxe's, on the handle with
  the GOP.  NULL on a board without one (headless).
**/
STATIC
EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *
OverheatScreen (
  VOID
  )
{
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  VOID                             *Gop;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Out;

  Out = NULL;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextOutProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }

  for (Index = 0; Index < Count; Index++) {
    if ((Handles[Index] != gST->ConsoleOutHandle) &&
        !EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiGraphicsOutputProtocolGuid, &Gop)) &&
        !EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextOutProtocolGuid, (VOID **)&Out)))
    {
      break;
    }

    Out = NULL;
  }

  FreePool (Handles);
  return Out;
}

typedef struct {
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL    *Out;
  UINTN                              Left;     // first column of the box
  UINTN                              Top;      // first row
  UINTN                              Inner;    // columns between the borders
} HOT_BOX;

#define BOX_SIDE  2   // border columns each side (solid red, 16 px)

#define ATTR_BORDER  EFI_TEXT_ATTR (EFI_WHITE, EFI_RED)
#define ATTR_TEXT    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLACK)
#define ATTR_WARN    EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK)
#define ATTR_KEYS    EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK)

/**
  Spaces, Count of them, in the current attribute.
**/
STATIC
VOID
OverheatSpaces (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Out,
  IN UINTN                            Count
  )
{
  CHAR16  Blank[64];
  UINTN   Chunk;

  while (Count > 0) {
    Chunk = MIN (Count, ARRAY_SIZE (Blank) - 1);
    SetMem16 (Blank, Chunk * sizeof (CHAR16), L' ');
    Blank[Chunk] = L'\0';
    Out->OutputString (Out, Blank);
    Count -= Chunk;
  }
}

/**
  One row of the box: borders, Str (NULL: blank) in Attr, padded.
**/
STATIC
VOID
OverheatRow (
  IN HOT_BOX       *Box,
  IN UINTN         Row,
  IN CONST CHAR16  *Str,
  IN UINTN         Attr
  )
{
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Out;
  UINTN                            Used;

  Out = Box->Out;
  Out->SetCursorPosition (Out, Box->Left, Box->Top + Row);
  Out->SetAttribute (Out, ATTR_BORDER);
  OverheatSpaces (Out, BOX_SIDE);
  Out->SetAttribute (Out, Attr);
  OverheatSpaces (Out, 1);
  Used = 0;
  if (Str != NULL) {
    Out->OutputString (Out, (CHAR16 *)Str);
    Used = OverheatColumns (Str);
  }

  Out->SetAttribute (Out, Attr);
  OverheatSpaces (Out, (Box->Inner > Used) ? Box->Inner - Used + 1 : 1);
  Out->SetAttribute (Out, ATTR_BORDER);
  OverheatSpaces (Out, BOX_SIDE);
}

/**
  A solid red bar, with Str (NULL: none) centred in it.
**/
STATIC
VOID
OverheatBar (
  IN HOT_BOX       *Box,
  IN UINTN         Row,
  IN CONST CHAR16  *Str
  )
{
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Out;
  UINTN                            Total;
  UINTN                            Used;
  UINTN                            Before;

  Out   = Box->Out;
  Total = Box->Inner + 2 + 2 * BOX_SIDE;
  Used  = (Str != NULL) ? OverheatColumns (Str) : 0;
  if (Used > Total) {
    Used = Total;
  }

  Before = (Total - Used) / 2;
  Out->SetCursorPosition (Out, Box->Left, Box->Top + Row);
  Out->SetAttribute (Out, ATTR_BORDER);
  OverheatSpaces (Out, Before);
  if (Str != NULL) {
    Out->OutputString (Out, (CHAR16 *)Str);
  }

  Out->SetAttribute (Out, ATTR_BORDER);
  OverheatSpaces (Out, Total - Before - Used);
}

/*
 * The rows of the box, top to bottom; HotLineMax is a blank row.  Lines
 * that are NULL (no limit, no touch screen) are skipped; they stay so
 * while the box is up.  The still-hot row is always there, blank while
 * the board is below OVERHEAT_STILL_HOT_MC, so no row moves when it
 * cools down or heats up.
 */
STATIC CONST HOT_LINE  mBoxRows[] = {
  HotLineMax, HotLine1, HotLine2, HotLineMax, HotTemps, HotLimit, HotStill,
  HotAdvice, HotLineMax, HotKeys1, HotKeys2, HotKeysTouch, HotLineMax,
  HotCount, HotLineMax
};

/**
  Draw the box on the screen.  Full draws everything; otherwise only the
  rows that change (temperatures, countdown).
**/
STATIC
VOID
OverheatDrawBox (
  IN HOT_BOX   *Box,
  IN HOT_TEXT  *Text,
  IN BOOLEAN   Full
  )
{
  UINTN         Index;
  UINTN         Row;
  HOT_LINE      Line;
  UINTN         Attr;
  CONST CHAR16  *Str;

  if (Full) {
    OverheatBar (Box, 0, Text->Title);
  }

  Row = 1;
  for (Index = 0; Index < ARRAY_SIZE (mBoxRows); Index++) {
    Line = mBoxRows[Index];
    if ((Line != HotLineMax) && (Text->Line[Line] == NULL)) {
      continue;
    }

    switch (Line) {
      case HotStill:
        Attr = ATTR_WARN;
        break;
      case HotKeys1:
      case HotKeys2:
      case HotKeysTouch:
        Attr = ATTR_KEYS;
        break;
      default:
        Attr = ATTR_TEXT;
        break;
    }

    Str = (Line == HotLineMax) ? NULL : Text->Line[Line];
    if ((Line == HotStill) && !Text->StillHot) {
      Str = NULL;
    }

    if (Full || (Line == HotTemps) || (Line == HotStill) || (Line == HotCount)) {
      OverheatRow (Box, Row, Str, Attr);
    }

    Row++;
  }

  if (Full) {
    OverheatBar (Box, Row, NULL);
  }
}

/**
  Place the box in the middle of the screen, as wide as its longest line.

  @retval FALSE  The screen is too small for it.
**/
STATIC
BOOLEAN
OverheatPlaceBox (
  IN  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Out,
  IN  HOT_TEXT                         *Text,
  OUT HOT_BOX                          *Box
  )
{
  UINTN  Columns;
  UINTN  Rows;
  UINTN  Index;
  UINTN  Inner;
  UINTN  Height;

  if (EFI_ERROR (Out->QueryMode (Out, Out->Mode->Mode, &Columns, &Rows))) {
    return FALSE;
  }

  Inner = OVERHEAT_MIN_WIDTH;
  if (Text->Title != NULL) {
    Inner = MAX (Inner, OverheatColumns (Text->Title));
  }

  for (Index = 0; Index < HotLineMax; Index++) {
    if (Text->Line[Index] != NULL) {
      Inner = MAX (Inner, OverheatColumns (Text->Line[Index]));
    }
  }

  //
  // Two bars and the rows OverheatDrawBox () draws.
  //
  Height = 2;
  for (Index = 0; Index < ARRAY_SIZE (mBoxRows); Index++) {
    if ((mBoxRows[Index] == HotLineMax) || (Text->Line[mBoxRows[Index]] != NULL)) {
      Height++;
    }
  }
  if ((Inner + 2 + 2 * BOX_SIDE > Columns) || (Height > Rows)) {
    return FALSE;
  }

  Box->Out   = Out;
  Box->Inner = Inner;
  Box->Left  = (Columns - (Inner + 2 + 2 * BOX_SIDE)) / 2;
  Box->Top   = (Rows - Height) / 2;
  return TRUE;
}

/**
  ASCII for the serial port; anything else becomes '?'.
**/
STATIC
VOID
OverheatSerial (
  IN CONST CHAR16  *Str,
  IN BOOLEAN       NewLine
  )
{
  CHAR8  Line[160];
  UINTN  Index;

  for (Index = 0; (Str[Index] != L'\0') && (Index < sizeof (Line) - 3); Index++) {
    Line[Index] = (Str[Index] < 0x80) ? (CHAR8)Str[Index] : '?';
  }

  if (NewLine) {
    Line[Index++] = '\r';
    Line[Index++] = '\n';
  }

  SerialPortWrite ((UINT8 *)Line, Index);
}

STATIC
VOID
OverheatSerialText (
  IN HOT_TEXT  *Text,
  IN UINT32    RstSt,
  IN BOOLEAN   Test
  )
{
  CHAR8  Head[96];
  UINTN  Index;

  AsciiSPrint (
    Head,
    sizeof (Head),
    "\r\n********** CRU_GLB_RST_ST 0x%x%a **********\r\n",
    RstSt,
    Test ? ", OverheatNoticeTest" : ""
    );
  SerialPortWrite ((UINT8 *)Head, AsciiStrLen (Head));
  if (Text->Title != NULL) {
    OverheatSerial (Text->Title, TRUE);
  }

  for (Index = 0; Index < HotCount; Index++) {
    if ((Text->Line[Index] != NULL) && (Index != HotKeysTouch) &&
        ((Index != HotStill) || Text->StillHot))
    {
      OverheatSerial (Text->Line[Index], TRUE);
    }
  }
}

/**
  Show the notice if the last reset was the thermal shutdown, then return
  to boot on: after OVERHEAT_COUNTDOWN_S, or at once on Enter.  P powers
  the board off (ResetLib: the RK809), R reboots.  ESC/F2 return as well:
  the BDS hotkey for them, already triggered, then opens the Setup.
**/
VOID
PlatformShowOverheatNotice (
  VOID
  )
{
  UINT32                           RstSt;
  BOOLEAN                          Test;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *Screen;
  HOT_TEXT                         ScreenText;
  HOT_TEXT                         SerialText;
  HOT_BOX                          Box;
  BOOLEAN                          HaveBox;
  UINTN                            Remain;
  UINTN                            Tick;
  EFI_INPUT_KEY                    Key;

  if (FixedPcdGet32 (PcdTsadcTshutTemp) == 0) {
    return;                              // never armed on this board
  }

  RstSt = OverheatReadResetCause ();
  Test  = OverheatTestRequested ();
  if (((RstSt & GLB_RST_ST_TSADC) == 0) && !Test) {
    return;
  }

  DEBUG ((DEBUG_ERROR, "PlatformBm: the last reset was the thermal shutdown%a\n", Test ? " (test)" : ""));

  Screen  = OverheatScreen ();
  HaveBox = FALSE;
  ZeroMem (&ScreenText, sizeof (ScreenText));
  if (Screen != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    Screen->EnableCursor (Screen, FALSE);
    OverheatMakeText (NULL, OVERHEAT_COUNTDOWN_S, &ScreenText);
    HaveBox = OverheatPlaceBox (Screen, &ScreenText, &Box);
    if (HaveBox) {
      OverheatDrawBox (&Box, &ScreenText, TRUE);
    }
  }

  OverheatMakeText ("en-US", OVERHEAT_COUNTDOWN_S, &SerialText);
  OverheatSerialText (&SerialText, RstSt, Test);
  OverheatFreeText (&SerialText);

  for (Remain = OVERHEAT_COUNTDOWN_S; Remain > 0; Remain--) {
    if (HaveBox) {
      OverheatFreeText (&ScreenText);
      OverheatMakeText (NULL, Remain, &ScreenText);
      OverheatDrawBox (&Box, &ScreenText, FALSE);
    }

    OverheatMakeText ("en-US", Remain, &SerialText);
    if (SerialText.Line[HotCount] != NULL) {
      OverheatSerial (L"\r", FALSE);
      OverheatSerial (SerialText.Line[HotCount], FALSE);
      OverheatSerial (L"   ", FALSE);
    }
    OverheatFreeText (&SerialText);

    for (Tick = 0; Tick < 10; Tick++) {
      if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
        if ((Key.UnicodeChar == L'p') || (Key.UnicodeChar == L'P')) {
          OverheatSerial (L"\r\nOverheat notice: power off", TRUE);
          gRT->ResetSystem (EfiResetShutdown, EFI_SUCCESS, 0, NULL);
        }

        if ((Key.UnicodeChar == L'r') || (Key.UnicodeChar == L'R')) {
          OverheatSerial (L"\r\nOverheat notice: reboot", TRUE);
          gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        }

        if ((Key.ScanCode == SCAN_ESC) || (Key.ScanCode == SCAN_F2)) {
          OverheatSerial (L"\r\nOverheat notice: Setup", TRUE);
          goto Done;
        }

        if ((Key.UnicodeChar == CHAR_CARRIAGE_RETURN) || (Key.UnicodeChar == L' ')) {
          OverheatSerial (L"\r\nOverheat notice: continue", TRUE);
          goto Done;
        }
      }

      gBS->Stall (100 * 1000);
    }
  }

  OverheatSerial (L"\r\nOverheat notice: no key, continuing", TRUE);

Done:
  OverheatFreeText (&ScreenText);
  gST->ConOut->SetAttribute (gST->ConOut, EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK));
  gST->ConOut->ClearScreen (gST->ConOut);
  if (Screen != NULL) {
    Screen->EnableCursor (Screen, TRUE);
  }
}
