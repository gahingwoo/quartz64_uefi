/** @file
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2020, ARM Limited. All rights reserved.
 *  Copyright (c) 2017-2018, Andrei Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <PiDxe.h>
#include "DisplayDxe.h"
#include "DwHdmi.h"
#include "Vop2.h"
#include "DwMipiDsi.h"
#include <Library/CruLib.h>
#include <Library/DsiPanelLib.h>
#include <Library/FdtLib.h>
#include <IndustryStandard/Rk356x.h>
#include <ConfigVars.h>
#include <Guid/Acpi.h>
#include <Guid/Fdt.h>
#include <Guid/EventGroup.h>
#include <IndustryStandard/PeImage.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>

#define POS_TO_FB(posX, posY) ((UINT8*)                                 \
                               ((UINTN)This->Mode->FrameBufferBase +    \
                                (posY) * This->Mode->Info->PixelsPerScanLine * \
                                RK_BYTES_PER_PIXEL +                    \
                                (posX) * RK_BYTES_PER_PIXEL))

HDMI_DISPLAY_TIMING mPreferredTimings;

/*
 * A DSI panel, when the board has one attached, is the only output.
 *
 * A portrait panel (rotation 90/270, the TaishanPi 1M's 480 x 800 screen)
 * gets two GOP modes:
 *
 *   0  the picture turned on its side, 800 x 480, as a linear
 *      PixelBlueGreenRedReserved8BitPerColor framebuffer.  That buffer is
 *      not scanned out: it is a copy in ordinary memory (the shadow), which
 *      the firmware turns onto the panel's buffer.  Blt() turns the
 *      rectangle it drew at once; while an image that may write the
 *      framebuffer itself runs (one not loaded from the firmware volume:
 *      GRUB, Ventoy), a timer turns the bands of the shadow that changed.
 *      GraphicsConsole needs at least 80 x 25 cells (640 x 475), which the
 *      panel only gives turned on its side, so the firmware's menus always
 *      use this mode.
 *
 *   1  the panel's own 480 x 800 framebuffer, the one the VOP scans out,
 *      not turned.
 *
 * Which one an image that is started gets (see DisplayStartImage): a Linux
 * kernel (EFI stub) always gets mode 1, as it reads the mode before
 * ExitBootServices and then writes the framebuffer when nothing turns the
 * shadow any more; so does every image not from the firmware volume when
 * PcdDsiScreenMode is 1 (Portrait) or when ACPI tables are published
 * (Windows takes its framebuffer from the GOP).  Otherwise mode 0.
 *
 * GraphicsConsole cannot draw in mode 1, so while an image has it, text
 * written to ConOut reaches only the serial port.  An image that has
 * mode 1 only because of Portrait (not a Linux kernel, no ACPI) is
 * watched: the first text it writes to ConOut turns the screen back to
 * mode 0 and connects GraphicsConsole again before the text goes out.  A
 * boot loader that only draws (GRUB's gfxterm, Ventoy's menu) keeps the
 * panel's own 480 x 800; one that writes text (GRUB's EFI console, which
 * is all the Debian arm64 installer's GRUB uses) gets the turned picture
 * and its text, as with Landscape.
 *
 * No VOP2 window can do this in hardware: on RK3566/RK3568 only the
 * Cluster windows rotate by 90/270, and only AFBC buffers (mainline
 * rockchip_vop2_reg.c lists ROTATE_90/270 for Cluster0/1 only; the
 * rotation bits are in the AFBCD block, and the vendor driver rejects
 * "linear rotation" on a Cluster window).  Esmart and Smart windows only
 * mirror.  The firmware writes a linear XRGB buffer, so it is turned by
 * the CPU.
 */
#define DISPLAY_MODE_TURNED    0
#define DISPLAY_MODE_NATIVE    1
#define DSI_SCREEN_LANDSCAPE   0
#define DSI_SCREEN_PORTRAIT    1

#define ROTATE_TILE            16           // pixels square, 64 bytes a line
#define ROTATE_BAND_ROWS       16           // picture rows per change check
#define ROTATE_MAX_BANDS       64
#define ROTATE_PERIOD_100NS    (33 * 10000) // 30 Hz
#define ROTATE_FULL_EVERY      30           // ticks: everything once a second anyway

STATIC BOOLEAN        mUseDsi;
STATIC DSI_PANEL_INFO mDsiPanel;
STATIC UINT16         mRotation;         // 90 or 270 when mode 0 is the turned picture, else 0
STATIC UINT32         mNativeWidth;      // the panel's (or HDMI mode's) own dimensions
STATIC UINT32         mNativeHeight;
STATIC UINT8          mScreenMode;       // PcdDsiScreenMode
STATIC BOOLEAN        mHwReady;          // DSI: the VOP and the panel are running

STATIC EFI_PHYSICAL_ADDRESS mShadowBase;  // the turned picture, mode 0
STATIC UINTN                mShadowPages;
STATIC EFI_EVENT            mRotateTimer;
STATIC BOOLEAN              mRotateTimerOn;
STATIC UINTN                mRotateTicks;
STATIC UINT64               mBandSum[ROTATE_MAX_BANDS];
STATIC UINTN                mDirectDepth;  // images running that may write the framebuffer
STATIC BOOLEAN              mExited;       // ExitBootServices
STATIC BOOLEAN              mLinuxStarted; // the image being started is a Linux kernel
STATIC BOOLEAN              mRotateTimed;  // the cost has been logged
STATIC EFI_HANDLE           mController;
STATIC EFI_IMAGE_START      mOriginalStartImage;
STATIC EFI_EVENT            mExitBootServicesEvent;

/*
 * The text watch (see DisplayWatchText): ConOut's OutputString, wrapped
 * while an image that has mode 1 because of Portrait runs.
 */
STATIC EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *mWatchedConOut;
STATIC EFI_TEXT_STRING                  mOriginalOutputString;
STATIC BOOLEAN                          mTextWatch;

/*
 * Why an image that is started gets the panel's own mode
 */
typedef enum {
  DisplayNativeNo,       // it gets the turned picture
  DisplayNativeLinux,    // a Linux kernel's EFI stub
  DisplayNativeAcpi,     // ACPI tables: Windows may be booted
  DisplayNativePortrait  // Display > Screen Mode is Portrait
} DISPLAY_NATIVE_REASON;

/* Fallback to 720p when DDC fails */
STATIC HDMI_DISPLAY_TIMING mDefaultTimings = {
    .Vic = 4,
    .FrequencyKHz = 74250,
    .HDisplay = 1280, .HSyncStart = 1390, .HSyncEnd = 1430, .HTotal = 1650, .HSyncPol = TRUE,
    .VDisplay = 720,  .VSyncStart = 725,  .VSyncEnd = 730,  .VTotal = 750,  .VSyncPol = TRUE,
};


STATIC
EFI_STATUS
EFIAPI
DriverSupported (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath
  );

STATIC
EFI_STATUS
EFIAPI
DriverStart (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath
  );

STATIC
EFI_STATUS
EFIAPI
DriverStop (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN UINTN                       NumberOfChildren,
  IN EFI_HANDLE                  *ChildHandleBuffer
  );

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  );

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  IN  UINT32                       ModeNumber
  );

STATIC
EFI_STATUS
EFIAPI
DisplayBlt (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL            *This,
  IN  EFI_GRAPHICS_OUTPUT_BLT_PIXEL           *BltBuffer, OPTIONAL
  IN  EFI_GRAPHICS_OUTPUT_BLT_OPERATION       BltOperation,
  IN  UINTN                                   SourceX,
  IN  UINTN                                   SourceY,
  IN  UINTN                                   DestinationX,
  IN  UINTN                                   DestinationY,
  IN  UINTN                                   Width,
  IN  UINTN                                   Height,
  IN  UINTN                                   Delta         OPTIONAL
  );

EFI_DRIVER_BINDING_PROTOCOL mDriverBinding = {
  DriverSupported,
  DriverStart,
  DriverStop,
  0xa,
  NULL,
  NULL
};

typedef struct {
  VENDOR_DEVICE_PATH DisplayDevicePath;
  EFI_DEVICE_PATH EndDevicePath;
} DISPLAY_DEVICE_PATH;

typedef struct {
  UINT32 Width;
  UINT32 Height;
} GOP_MODE_DATA;

STATIC EFI_HANDLE mDevice;
STATIC EFI_CPU_ARCH_PROTOCOL *mCpu;
STATIC EFI_PHYSICAL_ADDRESS mFbBase;
STATIC UINTN mFbNumPages;

STATIC GOP_MODE_DATA mGopModeData[2];

STATIC DISPLAY_DEVICE_PATH mDisplayProtoDevicePath =
{
  {
    {
      HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
        (UINT8)(sizeof (VENDOR_DEVICE_PATH)),
        (UINT8)((sizeof (VENDOR_DEVICE_PATH)) >> 8),
      }
    },
    EFI_CALLER_ID_GUID,
  },
  {
    END_DEVICE_PATH_TYPE,
    END_ENTIRE_DEVICE_PATH_SUBTYPE,
    {
      sizeof (EFI_DEVICE_PATH_PROTOCOL),
      0
    }
  }
};

#define RK_BITS_PER_PIXEL               (32)
#define RK_BYTES_PER_PIXEL              (RK_BITS_PER_PIXEL / 8)

EFI_GRAPHICS_OUTPUT_PROTOCOL gDisplayProto = {
  DisplayQueryMode,
  DisplaySetMode,
  DisplayBlt,
  NULL
};

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL          *This,
  IN  UINT32                                ModeNumber,
  OUT UINTN                                 *SizeOfInfo,
  OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION  **Info
  )
{
  EFI_STATUS Status;
  GOP_MODE_DATA *Mode;

  if (Info == NULL || SizeOfInfo == NULL || ModeNumber >= This->Mode->MaxMode) {
    return EFI_INVALID_PARAMETER;
  }

  Status = gBS->AllocatePool (
                  EfiBootServicesData,
                  sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION),
                  (VOID**)Info
                );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Mode = &mGopModeData[ModeNumber];

  *SizeOfInfo = sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  (*Info)->Version = This->Mode->Info->Version;
  (*Info)->HorizontalResolution = Mode->Width;
  (*Info)->VerticalResolution = Mode->Height;
  (*Info)->PixelFormat = This->Mode->Info->PixelFormat;
  (*Info)->PixelInformation.RedMask = This->Mode->Info->PixelInformation.RedMask;
  (*Info)->PixelInformation.GreenMask = This->Mode->Info->PixelInformation.GreenMask;
  (*Info)->PixelInformation.BlueMask = This->Mode->Info->PixelInformation.BlueMask;
  (*Info)->PixelInformation.ReservedMask = This->Mode->Info->PixelInformation.ReservedMask;
  (*Info)->PixelsPerScanLine = Mode->Width;

  return EFI_SUCCESS;
}

STATIC
VOID
ClearScreen (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Fill;

  Fill.Red = 0x00;
  Fill.Green = 0x00;
  Fill.Blue = 0x00;
  This->Blt (This, &Fill, EfiBltVideoFill,
          0, 0, 0, 0, This->Mode->Info->HorizontalResolution,
          This->Mode->Info->VerticalResolution,
          This->Mode->Info->HorizontalResolution *
          sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
}

/**
  Is mode 0, the turned picture in the shadow, the current mode?
**/
STATIC
BOOLEAN
DisplayShadowActive (
  VOID
  )
{
  return (mRotation != 0) && (mShadowBase != 0) && (gDisplayProto.Mode != NULL) &&
         (gDisplayProto.Mode->Mode == DISPLAY_MODE_TURNED);
}

/**
  Turn a rectangle of the shadow (picture coordinates, 800 x 480 on the
  TaishanPi 1M) onto the panel's buffer.

  Tiles of 16 x 16: the 16 shadow lines of a tile stay in the L1 cache
  while its columns are read, and every column becomes 16 consecutive
  pixels, one 64-byte line, of the write-combined panel buffer.
  270: picture (X, Y) is native (Y, NativeHeight - 1 - X); 90: native
  (NativeWidth - 1 - Y, X).
**/
STATIC
VOID
DisplayRotateRect (
  IN UINTN  X0,
  IN UINTN  Y0,
  IN UINTN  Width,
  IN UINTN  Height
  )
{
  CONST UINT32  *Src;
  CONST UINT32  *S;
  UINT32        *Dst;
  UINT32        *D;
  UINTN         PicW;
  UINTN         X1, Y1;
  UINTN         Xb, Xe, Yb, Ye;
  UINTN         X, Y;

  if ((mShadowBase == 0) || (mFbBase == 0) || (Width == 0) || (Height == 0)) {
    return;
  }

  Src  = (CONST UINT32 *)(UINTN)mShadowBase;
  Dst  = (UINT32 *)(UINTN)mFbBase;
  PicW = mNativeHeight;
  X1   = MIN (X0 + Width, (UINTN)mNativeHeight);
  Y1   = MIN (Y0 + Height, (UINTN)mNativeWidth);

  for (Yb = Y0; Yb < Y1; Yb = Ye) {
    Ye = MIN ((Yb | (ROTATE_TILE - 1)) + 1, Y1);
    for (Xb = X0; Xb < X1; Xb = Xe) {
      Xe = MIN ((Xb | (ROTATE_TILE - 1)) + 1, X1);
      for (X = Xb; X < Xe; X++) {
        S = Src + Yb * PicW + X;
        if (mRotation == 270) {
          D = Dst + (mNativeHeight - 1 - X) * mNativeWidth + Yb;
          for (Y = Yb; Y < Ye; Y++) {
            *D++ = *S;
            S   += PicW;
          }
        } else {
          D = Dst + X * mNativeWidth + (mNativeWidth - 1 - Yb);
          for (Y = Yb; Y < Ye; Y++) {
            *D-- = *S;
            S   += PicW;
          }
        }
      }
    }
  }

  MemoryFence ();
}

/**
  A cheap fingerprint of one band of picture rows: Fletcher-style sums over
  64-bit words, which see a change of any pixel and of where it is.
**/
STATIC
UINT64
DisplayBandSum (
  IN UINTN  Band
  )
{
  CONST UINT64  *P;
  UINTN         Rows;
  UINTN         Count;
  UINTN         Index;
  UINT64        A, B;

  Rows  = MIN ((UINTN)ROTATE_BAND_ROWS, mNativeWidth - Band * ROTATE_BAND_ROWS);
  Count = (Rows * mNativeHeight) / 2;
  P     = (CONST UINT64 *)(UINTN)(mShadowBase + (UINT64)Band * ROTATE_BAND_ROWS * mNativeHeight * RK_BYTES_PER_PIXEL);
  A     = 0;
  B     = 0;
  for (Index = 0; Index < Count; Index++) {
    A += P[Index];
    B += A;
  }

  return A ^ (B * 0x9E3779B97F4A7C15ULL);
}

/**
  Turn the bands of the shadow that changed since the last look (all of
  them when Force), and remember what they are now.

  @return  how many bands were turned
**/
STATIC
UINTN
DisplayRotateChanged (
  IN BOOLEAN  Force
  )
{
  UINTN   Bands;
  UINTN   Band;
  UINTN   Rows;
  UINTN   Turned;
  UINT64  Sum;

  Bands  = MIN ((mNativeWidth + ROTATE_BAND_ROWS - 1) / ROTATE_BAND_ROWS, (UINTN)ROTATE_MAX_BANDS);
  Turned = 0;
  for (Band = 0; Band < Bands; Band++) {
    Sum = DisplayBandSum (Band);
    if (Force || (Sum != mBandSum[Band])) {
      Rows = MIN ((UINTN)ROTATE_BAND_ROWS, mNativeWidth - Band * ROTATE_BAND_ROWS);
      DisplayRotateRect (0, Band * ROTATE_BAND_ROWS, mNativeHeight, Rows);
      mBandSum[Band] = Sum;
      Turned++;
    }
  }

  return Turned;
}

/**
  Log once what turning the whole picture costs, and what looking for
  changes costs, measured on this board.
**/
STATIC
VOID
DisplayRotateMeasure (
  VOID
  )
{
  UINT64  Start;
  UINT64  RotateNs;
  UINT64  CheckNs;

  if (mRotateTimed || !DisplayShadowActive ()) {
    return;
  }

  mRotateTimed = TRUE;
  Start        = GetPerformanceCounter ();
  DisplayRotateRect (0, 0, mNativeHeight, mNativeWidth);
  RotateNs = GetTimeInNanoSecond (GetPerformanceCounter () - Start);

  Start = GetPerformanceCounter ();
  DisplayRotateChanged (FALSE);
  CheckNs = GetTimeInNanoSecond (GetPerformanceCounter () - Start);

  DEBUG ((
    DEBUG_INFO,
    "Display: turning the whole %ux%u picture takes %lu us, a look for changes %lu us\n",
    mNativeHeight,
    mNativeWidth,
    RotateNs / 1000,
    CheckNs / 1000
    ));
}

STATIC
VOID
EFIAPI
DisplayRotateTick (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mExited || !DisplayShadowActive ()) {
    return;
  }

  if (!mRotateTimed) {
    DisplayRotateMeasure ();
    return;
  }

  mRotateTicks++;
  DisplayRotateChanged ((mRotateTicks % ROTATE_FULL_EVERY) == 0);
}

/**
  The timer runs only while it has something to do: the turned picture is
  shown and an image that may write the framebuffer itself is running.
  The firmware's own drawing goes through Blt, which turns what it drew.
**/
STATIC
VOID
DisplayUpdateTimer (
  VOID
  )
{
  BOOLEAN  Want;

  if (mRotateTimer == NULL) {
    return;
  }

  Want = !mExited && DisplayShadowActive () && (mDirectDepth > 0);
  if (Want == mRotateTimerOn) {
    return;
  }

  if (Want) {
    // what is on the panel now is what is in the shadow
    DisplayRotateChanged (TRUE);
    gBS->SetTimer (mRotateTimer, TimerPeriodic, ROTATE_PERIOD_100NS);
  } else {
    gBS->SetTimer (mRotateTimer, TimerCancel, 0);
  }

  mRotateTimerOn = Want;
}

/**
  Log what the screen scans out next to what the GOP and the device tree
  say, and put Esmart0 back on the panel's own buffer (native size, stride
  of one native line, offset 0) if anything moved it.  A GOP mode change
  only changes the mode the GOP reports and its FrameBufferBase; the
  window and the panel's timing stay as DriverStart set them.
**/
STATIC
VOID
DisplayCheckScanout (
  IN CONST CHAR8  *Tag
  )
{
  UINT32  Port;

  if ((mFbBase == 0) || (gDisplayProto.Mode == NULL) || (gDisplayProto.Mode->Info == NULL)) {
    return;
  }

  if (mUseDsi && !mHwReady) {
    return;
  }

  Port = mUseDsi ? mDsiPanel.VideoPort : 0;
  DEBUG ((
    DEBUG_INFO,
    "Display %a: GOP mode %u %ux%u stride %u at 0x%lx; scanout %ux%u stride %u at 0x%lx; device tree scanout 0x%lx\n",
    Tag,
    gDisplayProto.Mode->Mode,
    gDisplayProto.Mode->Info->HorizontalResolution,
    gDisplayProto.Mode->Info->VerticalResolution,
    gDisplayProto.Mode->Info->PixelsPerScanLine * RK_BYTES_PER_PIXEL,
    gDisplayProto.Mode->FrameBufferBase,
    mNativeWidth,
    mNativeHeight,
    mNativeWidth * RK_BYTES_PER_PIXEL,
    mFbBase,
    PcdGet64 (PcdDisplayScanoutBase)
    ));

  if (mUseDsi && (PcdGet64 (PcdDisplayScanoutBase) != mFbBase)) {
    DEBUG ((DEBUG_ERROR, "Display %a: the device tree's scanout 0x%lx is not the VOP's 0x%lx\n",
            Tag, PcdGet64 (PcdDisplayScanoutBase), mFbBase));
  }

  Vop2CheckWindow (Tag, mFbBase, mNativeWidth, mNativeHeight, Port);
  if (mUseDsi) {
    DsiLogState (Tag, &mDsiPanel);
  }
}

/**
  Point the GOP at mode ModeNumber.  Clear: black, as SetMode() does; when
  not, the picture stays (going back to the turned picture puts the shadow
  on the panel again).
**/
STATIC
EFI_STATUS
DisplaySetModeInternal (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  IN  UINT32                       ModeNumber,
  IN  BOOLEAN                      Clear
  )
{
  UINTN NumPages;
  UINTN FbSize;
  EFI_STATUS Status;
  GOP_MODE_DATA *Mode;
  BOOLEAN Turned;

  if (ModeNumber >= This->Mode->MaxMode) {
    return EFI_UNSUPPORTED;
  }

  Mode   = &mGopModeData[ModeNumber];
  Turned = (mRotation != 0) && (ModeNumber == DISPLAY_MODE_TURNED);

  DEBUG ((DEBUG_INFO, "Setting mode %u from %u: %u x %u\n",
    ModeNumber, This->Mode->Mode, Mode->Width, Mode->Height));

  /*
   * The buffer the VOP scans out, in the panel's own orientation, the same
   * for every mode.
   */
  FbSize = mNativeWidth * mNativeHeight * RK_BYTES_PER_PIXEL;
  NumPages = EFI_SIZE_TO_PAGES (FbSize);
  if (mFbNumPages < NumPages) {
    if (mFbNumPages != 0) {
      gBS->FreePages (mFbBase, mFbNumPages);
      mFbNumPages = 0;
    }

    mFbBase = SIZE_4GB - 1;
    Status = gBS->AllocatePages (AllocateMaxAddress, EfiRuntimeServicesData,
                                NumPages, &mFbBase);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Could not allocate %u pages for mode %u: %r\n", NumPages, ModeNumber, Status));
      return EFI_DEVICE_ERROR;
    }
    mFbNumPages = NumPages;

#if 0
    /*
     * WT, because certain OS loaders access the frame buffer directly
     * and we don't want to see corruption due to missing WB cache
     * maintenance. Performance with WT is good.
     */
    Status = mCpu->SetMemoryAttributes (mCpu, mFbBase,
                     ALIGN_VALUE (FbSize, EFI_PAGE_SIZE),
                     EFI_MEMORY_WT);
#else
    Status = mCpu->SetMemoryAttributes (mCpu, mFbBase,
                     ALIGN_VALUE (FbSize, EFI_PAGE_SIZE),
                     EFI_MEMORY_WC);
#endif
    if (Status != EFI_SUCCESS) {
      DEBUG ((DEBUG_ERROR, "Couldn't set framebuffer attributes: %r\n", Status));
      return Status;
    }

    if (mUseDsi) {
      PcdSet64S (PcdDisplayScanoutBase, mFbBase);
      PcdSet32S (PcdDisplayScanoutWidth, mNativeWidth);
      PcdSet32S (PcdDisplayScanoutHeight, mNativeHeight);
    }
  }

  /*
   * The shadow of the turned picture: ordinary cached memory, which the
   * CPU reads back quickly when it turns it.  Runtime services data, like
   * the panel's buffer, so that an OS that still takes it for the
   * framebuffer only writes where nobody looks, never into its own memory.
   */
  if (Turned && (mShadowBase == 0)) {
    mShadowPages = EFI_SIZE_TO_PAGES (FbSize);
    mShadowBase  = SIZE_4GB - 1;
    Status = gBS->AllocatePages (AllocateMaxAddress, EfiRuntimeServicesData,
                                mShadowPages, &mShadowBase);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Display: no memory for the turned picture: %r\n", Status));
      mShadowBase = 0;
      return EFI_DEVICE_ERROR;
    }

    ZeroMem ((VOID *)(UINTN)mShadowBase, EFI_PAGES_TO_SIZE (mShadowPages));
  }

  DEBUG ((DEBUG_INFO, "Mode %u: %u x %u framebuffer is %u bytes at %p%a\n",
    ModeNumber, Mode->Width, Mode->Height, FbSize, Turned ? mShadowBase : mFbBase,
    Turned ? ", turned onto the panel's buffer" : ""));

  This->Mode->Mode = ModeNumber;
  This->Mode->Info->Version = 0;
  This->Mode->Info->HorizontalResolution = Mode->Width;
  This->Mode->Info->VerticalResolution = Mode->Height;
  /*
   * NOTE: Windows REQUIRES BGR in 32 or 24 bit format.
   */
  This->Mode->Info->PixelFormat = PixelBlueGreenRedReserved8BitPerColor;
  This->Mode->Info->PixelsPerScanLine = Mode->Width;
  This->Mode->SizeOfInfo = sizeof (*This->Mode->Info);
  This->Mode->FrameBufferBase = Turned ? mShadowBase : mFbBase;
  This->Mode->FrameBufferSize = Mode->Width * Mode->Height * RK_BYTES_PER_PIXEL;
  DEBUG((DEBUG_INFO, "Reported Mode->FrameBufferSize is %u\n", This->Mode->FrameBufferSize));

  if (Clear) {
    ClearScreen (This);
  } else if (Turned) {
    DisplayRotateChanged (TRUE);
  }

  if (mUseDsi) {
    /*
     * The panel and the VOP once; a mode change only changes what the GOP
     * shows of the one buffer.
     */
    if (!mHwReady) {
      DsiSetupClocks (&mDsiPanel);
      Vop2SetMode (mFbBase, &mPreferredTimings, mDsiPanel.VideoPort,
                   (mDsiPanel.DsiIndex == 0) ? Vop2OutputMipi0 : Vop2OutputMipi1);
      Status = DsiEnable (&mDsiPanel);
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_ERROR, "Display: DSI panel bring-up: %r\n", Status));
      }
      mHwReady = TRUE;
    }
  } else {
    Vop2SetMode (mFbBase, &mPreferredTimings, 0, Vop2OutputHdmi);

    /* Start HDMI TX */
    DwHdmiEnable (&mPreferredTimings);
  }

  DisplayUpdateTimer ();
  DisplayCheckScanout ((ModeNumber == DISPLAY_MODE_TURNED) ? "mode 0" : "mode 1");

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
  IN  UINT32                       ModeNumber
  )
{
  return DisplaySetModeInternal (This, ModeNumber, TRUE);
}

STATIC
EFI_STATUS
EFIAPI
DisplayBlt (
  IN  EFI_GRAPHICS_OUTPUT_PROTOCOL      *This,
  IN  EFI_GRAPHICS_OUTPUT_BLT_PIXEL     *BltBuffer, OPTIONAL
  IN  EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation,
  IN  UINTN                             SourceX,
  IN  UINTN                             SourceY,
  IN  UINTN                             DestinationX,
  IN  UINTN                             DestinationY,
  IN  UINTN                             Width,
  IN  UINTN                             Height,
  IN  UINTN                             Delta         OPTIONAL
  )
{
  UINT8 *VidBuf, *BltBuf, *VidBuf1;
  UINTN i;
  UINTN HRes, VRes;

  if ((UINTN)BltOperation >= EfiGraphicsOutputBltOperationMax) {
    return EFI_INVALID_PARAMETER;
  }

  if (Width == 0 || Height == 0) {
    return EFI_INVALID_PARAMETER;
  }

  HRes = This->Mode->Info->HorizontalResolution;
  VRes = This->Mode->Info->VerticalResolution;
  if (BltOperation == EfiBltVideoToBltBuffer || BltOperation == EfiBltVideoToVideo) {
    if (SourceX + Width > HRes || SourceY + Height > VRes) {
      return EFI_INVALID_PARAMETER;
    }
  }
  if (BltOperation != EfiBltVideoToBltBuffer) {
    if (DestinationX + Width > HRes || DestinationY + Height > VRes) {
      return EFI_INVALID_PARAMETER;
    }
  }

  switch (BltOperation) {
  case EfiBltVideoFill:
    BltBuf = (UINT8*)BltBuffer;

    for (i = 0; i < Height; i++) {
      VidBuf = POS_TO_FB (DestinationX, DestinationY + i);

      SetMem32 (VidBuf, Width * RK_BYTES_PER_PIXEL, *(UINT32*)BltBuf);
    }
    break;

  case EfiBltVideoToBltBuffer:
    if (Delta == 0) {
      Delta = Width * RK_BYTES_PER_PIXEL;
    }

    for (i = 0; i < Height; i++) {
      VidBuf = POS_TO_FB (SourceX, SourceY + i);

      BltBuf = (UINT8*)((UINTN)BltBuffer + (DestinationY + i) * Delta +
        DestinationX * RK_BYTES_PER_PIXEL);

      gBS->CopyMem ((VOID*)BltBuf, (VOID*)VidBuf, RK_BYTES_PER_PIXEL * Width);
    }
    break;

  case EfiBltBufferToVideo:
    if (Delta == 0) {
      Delta = Width * RK_BYTES_PER_PIXEL;
    }

    for (i = 0; i < Height; i++) {
      VidBuf = POS_TO_FB (DestinationX, DestinationY + i);
      BltBuf = (UINT8*)((UINTN)BltBuffer + (SourceY + i) * Delta +
        SourceX * RK_BYTES_PER_PIXEL);

      gBS->CopyMem ((VOID*)VidBuf, (VOID*)BltBuf, Width * RK_BYTES_PER_PIXEL);
    }
    break;

  case EfiBltVideoToVideo:
    /* Overlapping scrolls: copy from the far end when moving down */
    if (DestinationY > SourceY) {
      for (i = Height; i-- > 0;) {
        VidBuf = POS_TO_FB (SourceX, SourceY + i);
        VidBuf1 = POS_TO_FB (DestinationX, DestinationY + i);

        gBS->CopyMem ((VOID*)VidBuf1, (VOID*)VidBuf, Width * RK_BYTES_PER_PIXEL);
      }
    } else {
      for (i = 0; i < Height; i++) {
        VidBuf = POS_TO_FB (SourceX, SourceY + i);
        VidBuf1 = POS_TO_FB (DestinationX, DestinationY + i);

        gBS->CopyMem ((VOID*)VidBuf1, (VOID*)VidBuf, Width * RK_BYTES_PER_PIXEL);
      }
    }
    break;

  default:
    return EFI_INVALID_PARAMETER;
    break;
  }

  /*
   * The turned picture: what was drawn into the shadow goes onto the
   * panel now, whether or not the timer runs.
   */
  if ((BltOperation != EfiBltVideoToBltBuffer) && DisplayShadowActive ()) {
    DisplayRotateRect (DestinationX, DestinationY, Width, Height);
  }

  return EFI_SUCCESS;
}

/*
 * Images, and which mode they get
 */

/**
  The same test as OnScreenKeyboardDxe's: an image loaded from somewhere
  else than a firmware volume may write the framebuffer itself.
**/
STATIC
BOOLEAN
DisplayImageIsDirect (
  IN EFI_LOADED_IMAGE_PROTOCOL  *Image
  )
{
  VOID  *Fv;

  if (Image->ImageCodeType != EfiLoaderCode) {
    return FALSE;
  }

  return (Image->DeviceHandle == NULL) ||
         EFI_ERROR (gBS->HandleProtocol (Image->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, &Fv));
}

/**
  A PE image with a ".linux" section: a kernel wrapped in a stub that
  starts it itself, from the section, without StartImage: a unified
  kernel image (systemd-stub) or Ubuntu's stubble (25.10 and later, its
  arm64 vmlinuz).  The wrapper's own header has neither magic of
  DisplayImageIsLinux, and the kernel inside never passes through
  DisplayStartImage.

  The image is as loaded: the headers are at ImageBase, every offset is
  checked against ImageSize.
**/
STATIC
BOOLEAN
DisplayImageHasLinuxSection (
  IN EFI_LOADED_IMAGE_PROTOCOL  *Image
  )
{
  STATIC CONST UINT8        LinuxName[EFI_IMAGE_SIZEOF_SHORT_NAME] = { '.', 'l', 'i', 'n', 'u', 'x', 0, 0 };
  UINT8                     *Base;
  UINT64                    Size;
  UINT64                    PeOffset;
  UINT64                    Sections;
  UINTN                     Count;
  UINTN                     Index;
  EFI_IMAGE_FILE_HEADER     *File;
  EFI_IMAGE_SECTION_HEADER  *Section;

  Base = (UINT8 *)Image->ImageBase;
  Size = Image->ImageSize;
  if ((Base == NULL) || (Size < sizeof (EFI_IMAGE_DOS_HEADER)) ||
      (ReadUnaligned16 ((UINT16 *)Base) != EFI_IMAGE_DOS_SIGNATURE))
  {
    return FALSE;
  }

  PeOffset = ReadUnaligned32 (&((EFI_IMAGE_DOS_HEADER *)Base)->e_lfanew);
  if ((PeOffset + sizeof (UINT32) + sizeof (EFI_IMAGE_FILE_HEADER) > Size) ||
      (ReadUnaligned32 ((UINT32 *)(Base + PeOffset)) != EFI_IMAGE_NT_SIGNATURE))
  {
    return FALSE;
  }

  File     = (EFI_IMAGE_FILE_HEADER *)(Base + PeOffset + sizeof (UINT32));
  Count    = ReadUnaligned16 (&File->NumberOfSections);
  Sections = PeOffset + sizeof (UINT32) + sizeof (EFI_IMAGE_FILE_HEADER) +
             ReadUnaligned16 (&File->SizeOfOptionalHeader);
  if (Sections + (UINT64)Count * sizeof (EFI_IMAGE_SECTION_HEADER) > Size) {
    return FALSE;
  }

  Section = (EFI_IMAGE_SECTION_HEADER *)(Base + Sections);
  for (Index = 0; Index < Count; Index++) {
    if (CompareMem (Section[Index].Name, LinuxName, sizeof (LinuxName)) == 0) {
      return TRUE;
    }
  }

  return FALSE;
}

/**
  An arm64 Linux kernel with its EFI stub: the "ARM\x64" magic of the
  Image header at 0x38, or the "zimg" of an EFI zboot image at 4; or a
  stub that carries the kernel in a ".linux" section.
**/
STATIC
BOOLEAN
DisplayImageIsLinux (
  IN EFI_LOADED_IMAGE_PROTOCOL  *Image
  )
{
  UINT8  *Base;

  Base = (UINT8 *)Image->ImageBase;
  if ((Base == NULL) || (Image->ImageSize < 0x40)) {
    return FALSE;
  }

  return (ReadUnaligned32 ((UINT32 *)(Base + 0x38)) == 0x644D5241) ||
         (ReadUnaligned32 ((UINT32 *)(Base + 4)) == 0x676D697A) ||
         DisplayImageHasLinuxSection (Image);
}

/**
  The turned picture's mode cannot be passed on: nothing turns the shadow
  after ExitBootServices.  The panel's own buffer goes to OS loaders that
  read the GOP and then keep using it.
**/
STATIC
DISPLAY_NATIVE_REASON
DisplayImageWantsNative (
  IN EFI_LOADED_IMAGE_PROTOCOL  *Image
  )
{
  VOID  *Acpi;

  //
  // Not every image from a disk: GRUB and Ventoy are what the turned
  // picture is for (menus in landscape), and they draw through the GOP
  // until they start the kernel.  A loader that starts a kernel some
  // other way than LoadImage/StartImage and is not recognised here
  // hands it the turned mode, whose buffer is not scanned out after
  // ExitBootServices; under a device tree FdtDxe's simple-framebuffer
  // node still describes the panel's own buffer, which Linux uses
  // instead.
  //
  if (DisplayImageIsLinux (Image)) {
    return DisplayNativeLinux;
  }

  // ACPI tables: Windows can be booted, which takes the GOP's framebuffer
  if (!EFI_ERROR (EfiGetSystemConfigurationTable (&gEfiAcpi20TableGuid, &Acpi))) {
    return DisplayNativeAcpi;
  }

  if (mScreenMode == DSI_SCREEN_PORTRAIT) {
    return DisplayNativePortrait;
  }

  return DisplayNativeNo;
}

/**
  The drivers that draw on this GOP (GraphicsConsole) stop: they lay text
  out for the turned picture, which would land sideways and cut off in the
  panel's own mode.  Text goes to the serial console only until they are
  connected again.
**/
STATIC
VOID
DisplayDetachDrawers (
  VOID
  )
{
  EFI_OPEN_PROTOCOL_INFORMATION_ENTRY  *Info;
  UINTN                                Count;
  UINTN                                Index;

  if (EFI_ERROR (gBS->OpenProtocolInformation (mController, &gEfiGraphicsOutputProtocolGuid, &Info, &Count))) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    if ((Info[Index].Attributes & EFI_OPEN_PROTOCOL_BY_DRIVER) != 0) {
      gBS->DisconnectController (mController, Info[Index].AgentHandle, NULL);
    }
  }

  FreePool (Info);
}

STATIC
EFI_STATUS
EFIAPI
DisplayOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  );

/**
  Watch ConOut for text, or stop: OutputString is wrapped in the
  ConOut protocol (ConSplitter's) itself, as callers such as GRUB take
  the function from gST->ConOut each time.
**/
STATIC
VOID
DisplayWatchText (
  IN BOOLEAN  On
  )
{
  if (On == mTextWatch) {
    return;
  }

  if (On) {
    if ((gST->ConOut == NULL) || (gST->ConOut->OutputString == DisplayOutputString)) {
      return;
    }

    mWatchedConOut                = gST->ConOut;
    mOriginalOutputString         = mWatchedConOut->OutputString;
    mWatchedConOut->OutputString  = DisplayOutputString;
  } else if (mWatchedConOut->OutputString == DisplayOutputString) {
    mWatchedConOut->OutputString = mOriginalOutputString;
  }

  mTextWatch = On;
}

/**
  An image that has the panel's own mode because of Portrait writes text:
  back to the turned picture, with GraphicsConsole, so that it shows.
  ConSplitter sets the console's mode again when GraphicsConsole joins;
  the cursor and colours the image had set are put back.
**/
STATIC
VOID
DisplayTextBack (
  VOID
  )
{
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *ConOut;
  EFI_SIMPLE_TEXT_OUTPUT_MODE      Saved;

  ConOut = mWatchedConOut;
  CopyMem (&Saved, ConOut->Mode, sizeof (Saved));
  DisplayWatchText (FALSE);

  DEBUG ((DEBUG_INFO, "Display: the boot loader writes text, back to the turned %ux%u picture and the console\n",
          mNativeHeight, mNativeWidth));
  DisplaySetModeInternal (&gDisplayProto, DISPLAY_MODE_TURNED, TRUE);
  gBS->ConnectController (mController, NULL, NULL, TRUE);

  ConOut->SetAttribute (ConOut, (UINTN)Saved.Attribute);
  ConOut->SetCursorPosition (ConOut, (UINTN)Saved.CursorColumn, (UINTN)Saved.CursorRow);
  ConOut->EnableCursor (ConOut, Saved.CursorVisible);
}

STATIC
EFI_STATUS
EFIAPI
DisplayOutputString (
  IN EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL  *This,
  IN CHAR16                           *String
  )
{
  EFI_TEXT_STRING  Original;
  EFI_TPL          Tpl;

  Original = mOriginalOutputString;
  if (mTextWatch && !mExited && (String != NULL) && (String[0] != L'\0')) {
    // ConnectController wants TPL_APPLICATION; text at a raised TPL waits
    Tpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
    gBS->RestoreTPL (Tpl);
    if (Tpl == TPL_APPLICATION) {
      DisplayTextBack ();
    }
  }

  return Original (This, String);
}

STATIC
EFI_STATUS
EFIAPI
DisplayStartImage (
  IN  EFI_HANDLE  ImageHandle,
  OUT UINTN       *ExitDataSize,
  OUT CHAR16      **ExitData  OPTIONAL
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  DISPLAY_NATIVE_REASON      Reason;
  BOOLEAN                    Direct;
  BOOLEAN                    Switched;
  BOOLEAN                    WatchBefore;
  BOOLEAN                    WasLinux;

  Direct      = FALSE;
  Switched    = FALSE;
  WatchBefore = mTextWatch;
  WasLinux    = mLinuxStarted;
  if (!mExited && (gDisplayProto.Mode != NULL) &&
      !EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image)))
  {
    // For DisplayExitBootServices: the EFI stub calls it from in here
    mLinuxStarted = DisplayImageIsLinux (Image);

    Direct = DisplayImageIsDirect (Image);
    Reason = Direct ? DisplayImageWantsNative (Image) : DisplayNativeNo;
    if (Direct && DisplayShadowActive () && (Reason != DisplayNativeNo)) {
      DEBUG ((DEBUG_INFO, "Display: %a gets the panel's own %ux%u framebuffer at 0x%lx\n",
              (Reason == DisplayNativeLinux) ? "a Linux kernel" : "an OS loader",
              mNativeWidth, mNativeHeight, mFbBase));
      DisplayRotateChanged (TRUE);
      DisplayDetachDrawers ();
      DisplaySetModeInternal (&gDisplayProto, DISPLAY_MODE_NATIVE, FALSE);
      Switched = TRUE;
    }

    if (Direct) {
      /*
       * Only an image that has the panel's own mode because of Portrait
       * gets the console back for its text: a Linux kernel and an ACPI
       * OS loader keep the mode they read whatever they print.
       */
      DisplayWatchText ((Reason == DisplayNativePortrait) &&
                        (gDisplayProto.Mode->Mode == DISPLAY_MODE_NATIVE));
      mDirectDepth++;
      DisplayUpdateTimer ();
    }
  }

  Status = mOriginalStartImage (ImageHandle, ExitDataSize, ExitData);

  if (!mExited) {
    // it returned: whoever started it (GRUB, Ventoy, the boot manager) runs again
    mLinuxStarted = WasLinux;
  }

  if (Direct && !mExited) {
    mDirectDepth--;

    if (Switched) {
      // back to the turned picture, and the console with it
      DisplaySetModeInternal (&gDisplayProto, DISPLAY_MODE_TURNED, FALSE);
      gBS->ConnectController (mController, NULL, NULL, TRUE);
    } else if (WatchBefore && DisplayShadowActive ()) {
      // the image turned the picture back for its text; its caller had the panel's own mode
      DisplayDetachDrawers ();
      DisplaySetModeInternal (&gDisplayProto, DISPLAY_MODE_NATIVE, FALSE);
    }

    DisplayWatchText (WatchBefore);
    DisplayUpdateTimer ();
  }

  return Status;
}

/**
  Is a node of this compatible enabled in the device tree the OS gets?
  "okay", "ok" or no status at all means enabled.  With Base not 0, only
  the node whose first reg entry is at Base counts (#address-cells 2, as
  everywhere in the RK356x tree).
**/
STATIC
BOOLEAN
DisplayFdtHasEnabled (
  IN CONST VOID   *Fdt,
  IN CONST CHAR8  *Compatible,
  IN UINT64       Base
  )
{
  INT32         Node;
  CONST CHAR8   *Status;
  CONST UINT32  *Reg;
  INT32         Length;

  for (Node = FdtNodeOffsetByCompatible (Fdt, -1, Compatible);
       Node >= 0;
       Node = FdtNodeOffsetByCompatible (Fdt, Node, Compatible))
  {
    if (Base != 0) {
      Reg = FdtGetProp (Fdt, Node, "reg", &Length);
      if ((Reg == NULL) || (Length < 8) ||
          (LShiftU64 (Fdt32ToCpu (Reg[0]), 32) + Fdt32ToCpu (Reg[1]) != Base))
      {
        continue;
      }
    }

    Status = FdtGetProp (Fdt, Node, "status", &Length);
    if ((Status == NULL) ||
        (AsciiStrCmp (Status, "okay") == 0) ||
        (AsciiStrCmp (Status, "ok") == 0))
    {
      return TRUE;
    }
  }

  return FALSE;
}

/**
  Handing the screen over to Linux's own display driver.

  rockchip-drm does not read the hardware state at probe: it believes the
  video port is off.  Until its first modeset Esmart0 keeps fetching this
  firmware's framebuffer, and vop2_enable () turns the VOP IOMMU on
  underneath that DMA.  On the RK3576 TaishanPi 3M with HDMI, Armbian
  boots then logged "rk_iommu ...: Enable stall request timed out" and
  POST_BUF_EMPTY, until the RK3576 firmware stopped the port at
  ExitBootServices (5 clean boots out of 5); Francesco Pavone reported the
  same on RK3588.  The RK356x VOP2 and its IOMMU (vop_mmu) work the same
  way.  A U-Boot boot hands Linux a port in standby with no window, so that
  is what it gets here.

  Only when all of these hold:
   - a Linux kernel (EFI stub) is the image that exits boot services, as
     DisplayStartImage saw it; Windows, GRUB, Ventoy and other loaders are
     not, and keep the scan-out;
   - Force UEFI GOP Display is not in effect (On, or Auto with the DSI
     screen driven): then Linux keeps the firmware's framebuffer as a
     simple-framebuffer;
   - the device tree the kernel gets (the one installed now, which may be
     a loader's own) has the VOP enabled and the interface the port feeds:
     dw-hdmi for HDMI, the DSI host the panel is on for DSI.  Otherwise a
     kernel with efifb or simpledrm draws into this scan-out, and
     stopping it would leave the screen dark.
  No device tree (ACPI) means no handoff either.  The HDMI controller, the
  DSI host and the clocks are left as they are; Linux resets and
  reprograms them.
**/
STATIC
VOID
DisplayHandoffToLinux (
  VOID
  )
{
  VOID     *Fdt;
  UINT32   Port;
  UINT8    ForceGop;
  BOOLEAN  Driver;

  if ((mFbBase == 0) || (mUseDsi && !mHwReady)) {
    return;
  }

  ForceGop = PcdGet8 (PcdFdtForceGop);
  if ((ForceGop == FDT_FORCE_GOP_ON) ||
      ((ForceGop == FDT_FORCE_GOP_AUTO_DSI) && mUseDsi))
  {
    DEBUG ((DEBUG_INFO, "Display: handoff: Force UEFI GOP Display is in effect (%u), left scanning\n", ForceGop));
    return;
  }

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gFdtTableGuid, &Fdt)) ||
      (Fdt == NULL) || (FdtCheckHeader (Fdt) != 0))
  {
    DEBUG ((DEBUG_INFO, "Display: handoff: no device tree, left scanning\n"));
    return;
  }

  if (!DisplayFdtHasEnabled (Fdt, "rockchip,rk3566-vop", 0) &&
      !DisplayFdtHasEnabled (Fdt, "rockchip,rk3568-vop", 0))
  {
    DEBUG ((DEBUG_INFO, "Display: handoff: the VOP is disabled in the device tree, left scanning\n"));
    return;
  }

  if (mUseDsi) {
    Port   = mDsiPanel.VideoPort;
    Driver = DisplayFdtHasEnabled (Fdt, "rockchip,rk3568-mipi-dsi", DSI_BASE (mDsiPanel.DsiIndex));
  } else {
    Port   = 0;
    Driver = DisplayFdtHasEnabled (Fdt, "rockchip,rk3568-dw-hdmi", HDMI_BASE);
  }

  if (!Driver) {
    DEBUG ((DEBUG_INFO, "Display: handoff: no enabled %a node in the device tree, VP%u left scanning\n",
            mUseDsi ? "MIPI DSI" : "HDMI", Port));
    return;
  }

  DEBUG ((DEBUG_INFO, "Display: handoff to Linux's driver (%a): stopping VP%u\n",
          mUseDsi ? "MIPI DSI" : "HDMI", Port));
  Vop2Stop (Port);
}

/**
  The OS takes over: no more turning.  If the turned picture is still the
  mode, put the last of it on the panel; after this nothing in the
  firmware writes the panel's buffer.  The VOP's window and the DSI
  host's state go to the serial log, to compare with what the OS sees.
**/
STATIC
VOID
EFIAPI
DisplayExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mRotateTimer != NULL) {
    gBS->SetTimer (mRotateTimer, TimerCancel, 0);
  }

  if (DisplayShadowActive ()) {
    DisplayRotateRect (0, 0, mNativeHeight, mNativeWidth);
  }

  DisplayWatchText (FALSE);
  mRotateTimerOn = FALSE;
  mExited        = TRUE;

  DisplayCheckScanout ("ExitBootServices");

  if (mLinuxStarted) {
    DisplayHandoffToLinux ();
  }
}

/**
  A portrait panel: the timer that turns the picture.
**/
STATIC
VOID
DisplaySetupTurned (
  VOID
  )
{
  EFI_STATUS  Status;

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, DisplayRotateTick, NULL, &mRotateTimer);
  if (EFI_ERROR (Status)) {
    mRotateTimer = NULL;
  }
}

/**
  Every screen: the StartImage wrapper (the mode a loader gets, and which
  image is a Linux kernel).  Once only, as wrapping StartImage twice would
  make the wrapper call itself.
**/
STATIC
VOID
DisplayWrapStartImage (
  VOID
  )
{
  EFI_TPL  Tpl;

  if (mOriginalStartImage != NULL) {
    return;
  }

  //
  // gBS->StartImage, wrapped; the table carries a CRC, so that is redone.
  //
  Tpl                 = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  mOriginalStartImage = gBS->StartImage;
  gBS->StartImage     = DisplayStartImage;
  gBS->Hdr.CRC32      = 0;
  gBS->CalculateCrc32 (gBS, gBS->Hdr.HeaderSize, &gBS->Hdr.CRC32);
  gBS->RestoreTPL (Tpl);
}

/**
   Initialize the state information for the Display Dxe

   @param  ImageHandle   of the loaded driver
   @param  SystemTable   Pointer to the System Table

   @retval EFI_SUCCESS           Protocol registered
   @retval EFI_OUT_OF_RESOURCES  Cannot allocate protocol data structure
   @retval EFI_DEVICE_ERROR      Hardware problems

**/
EFI_STATUS
EFIAPI
DisplayDxeInitialize (
  IN EFI_HANDLE         ImageHandle,
  IN EFI_SYSTEM_TABLE   *SystemTable
  )
{
  EFI_STATUS Status;

  Status = gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL,
                  (VOID**)&mCpu);
  ASSERT_EFI_ERROR (Status);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
    &mDevice, &gEfiDevicePathProtocolGuid,
    &mDisplayProtoDevicePath, &gEfiCallerIdGuid,
    NULL, NULL);
  ASSERT_EFI_ERROR (Status);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EfiLibInstallDriverBindingComponentName2 (
             ImageHandle,
             SystemTable,
             &mDriverBinding,
             ImageHandle,
             &gComponentName,
             &gComponentName2
           );
  ASSERT_EFI_ERROR (Status);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
DriverSupported (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath
  )
{
  VOID *Temp;

  if (Controller != mDevice) {
    return EFI_UNSUPPORTED;
  }

  if (gBS->HandleProtocol (Controller, &gEfiGraphicsOutputProtocolGuid,
             (VOID**)&Temp) == EFI_SUCCESS) {
    return EFI_ALREADY_STARTED;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DriverStart (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN EFI_DEVICE_PATH_PROTOCOL    *RemainingDevicePath
  )
{
  EFI_STATUS Status;
  VOID *Dummy;

  Status = gBS->OpenProtocol (
                  Controller,
                  &gEfiCallerIdGuid,
                  (VOID**)&Dummy,
                  This->DriverBindingHandle,
                  Controller,
                  EFI_OPEN_PROTOCOL_BY_DRIVER
                );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mPreferredTimings = mDefaultTimings;
  mUseDsi = FALSE;
  mRotation = 0;
  mScreenMode = PcdGet8 (PcdDsiScreenMode);
  /*
   * PcdDisplayOutput (Platform Configuration > Display): 0 the DSI panel
   * when one is attached, else HDMI; 1 HDMI only, the panel not even
   * looked for.
   */
  if ((PcdGet8 (PcdDisplayOutput) != 1) && !EFI_ERROR (DsiPanelDetect (&mDsiPanel))) {
    mUseDsi = TRUE;
    ZeroMem (&mPreferredTimings, sizeof (mPreferredTimings));
    mPreferredTimings.FrequencyKHz = mDsiPanel.PixelClockKHz;
    mPreferredTimings.HDisplay     = mDsiPanel.HActive;
    mPreferredTimings.HSyncStart   = mDsiPanel.HActive + mDsiPanel.HFrontPorch;
    mPreferredTimings.HSyncEnd     = mPreferredTimings.HSyncStart + mDsiPanel.HSync;
    mPreferredTimings.HTotal       = mPreferredTimings.HSyncEnd + mDsiPanel.HBackPorch;
    mPreferredTimings.VDisplay     = mDsiPanel.VActive;
    mPreferredTimings.VSyncStart   = mDsiPanel.VActive + mDsiPanel.VFrontPorch;
    mPreferredTimings.VSyncEnd     = mPreferredTimings.VSyncStart + mDsiPanel.VSync;
    mPreferredTimings.VTotal       = mPreferredTimings.VSyncEnd + mDsiPanel.VBackPorch;
    mPreferredTimings.HSyncPol     = !mDsiPanel.HSyncActiveLow;
    mPreferredTimings.VSyncPol     = !mDsiPanel.VSyncActiveLow;
    if (mDsiPanel.Rotation == 90 || mDsiPanel.Rotation == 270) {
      mRotation = mDsiPanel.Rotation;
    }
    DEBUG ((DEBUG_INFO, "Display: DSI%u panel %ux%u, rotation %u, screen mode %a\n", mDsiPanel.DsiIndex,
            mDsiPanel.HActive, mDsiPanel.VActive, mRotation,
            (mScreenMode == DSI_SCREEN_PORTRAIT) ? "portrait" : "landscape"));
    /*
     * The panel is the firmware's screen; HDMI is the OS's to drive next
     * to it (VP0, the HPLL), so leave the controller ready for that.
     */
    DwHdmiPrepareForOs ();
  } else if (DwHdmiDetect (&mPreferredTimings) == FALSE) {
    DEBUG ((DEBUG_INFO, "No display detected\n"));
    Status = EFI_NOT_FOUND;
    goto Done;
  }
  
  DEBUG ((DEBUG_INFO, "Display: Detected %ux%u display\n",
          mPreferredTimings.HDisplay, mPreferredTimings.VDisplay));

  mNativeWidth  = mPreferredTimings.HDisplay;
  mNativeHeight = mPreferredTimings.VDisplay;
  if ((mRotation != 0) &&
      (((mNativeWidth + ROTATE_BAND_ROWS - 1) / ROTATE_BAND_ROWS > ROTATE_MAX_BANDS) ||
       ((mNativeWidth % 2) != 0) || ((mNativeHeight % 2) != 0)))
  {
    DEBUG ((DEBUG_ERROR, "Display: cannot turn a %ux%u panel, left as it is\n", mNativeWidth, mNativeHeight));
    mRotation = 0;
  }

  /*
   * Mode 0 is what GraphicsConsole and the firmware's menus use: the
   * turned picture on a portrait panel, else the native mode.  Mode 1, on
   * a portrait panel only, is its own framebuffer.
   */
  if (mRotation != 0) {
    mGopModeData[DISPLAY_MODE_TURNED].Width  = mNativeHeight;
    mGopModeData[DISPLAY_MODE_TURNED].Height = mNativeWidth;
    mGopModeData[DISPLAY_MODE_NATIVE].Width  = mNativeWidth;
    mGopModeData[DISPLAY_MODE_NATIVE].Height = mNativeHeight;
  } else {
    mGopModeData[0].Width  = mNativeWidth;
    mGopModeData[0].Height = mNativeHeight;
  }

  PcdSet32S (PcdVideoHorizontalResolution, mGopModeData[0].Width);
  PcdSet32S (PcdVideoVerticalResolution, mGopModeData[0].Height);

  gDisplayProto.Mode = AllocateZeroPool (sizeof (EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE));
  if (gDisplayProto.Mode == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  gDisplayProto.Mode->Info = AllocateZeroPool (sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION));
  if (gDisplayProto.Mode->Info == NULL) {
    Status = EFI_OUT_OF_RESOURCES;
    goto Done;
  }

  mController = Controller;

  // Both set the mode and initialize current mode information.
  gDisplayProto.Mode->MaxMode = (mRotation != 0) ? 2 : 1;
  Status = DisplaySetMode (&gDisplayProto, 0);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  if (mRotation != 0) {
    DisplaySetupTurned ();
    DisplayRotateMeasure ();
  }

  DisplayWrapStartImage ();

  // Every output: the turned picture's last frame, and the scanout logged
  if (mExitBootServicesEvent == NULL) {
    gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, DisplayExitBootServices, NULL,
                        &gEfiEventExitBootServicesGuid, &mExitBootServicesEvent);
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
    &Controller, &gEfiGraphicsOutputProtocolGuid,
    &gDisplayProto, NULL);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

Done:
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Could not start DisplayDxe: %r\n", Status));
    if (gDisplayProto.Mode->Info != NULL) {
      FreePool (gDisplayProto.Mode->Info);
      gDisplayProto.Mode->Info = NULL;
    }

    if (gDisplayProto.Mode != NULL) {
      FreePool (gDisplayProto.Mode);
      gDisplayProto.Mode = NULL;
    }

    gBS->CloseProtocol (
           Controller,
           &gEfiCallerIdGuid,
           This->DriverBindingHandle,
           Controller
         );
  }
  return Status;
}

STATIC
EFI_STATUS
EFIAPI
DriverStop (
  IN EFI_DRIVER_BINDING_PROTOCOL *This,
  IN EFI_HANDLE                  Controller,
  IN UINTN                       NumberOfChildren,
  IN EFI_HANDLE                  *ChildHandleBuffer
  )
{
  EFI_STATUS Status;

  ClearScreen (&gDisplayProto);

  Status = gBS->UninstallMultipleProtocolInterfaces (
    Controller, &gEfiGraphicsOutputProtocolGuid,
    &gDisplayProto, NULL);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  FreePool (gDisplayProto.Mode->Info);
  gDisplayProto.Mode->Info = NULL;
  FreePool (gDisplayProto.Mode);
  gDisplayProto.Mode = NULL;

  gBS->CloseProtocol (
         Controller,
         &gEfiCallerIdGuid,
         This->DriverBindingHandle,
         Controller
       );

  return Status;
}
