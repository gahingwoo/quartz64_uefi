/** @file
 *
 *  Touches on the TaishanPi 1M's 3.1 inch MIPI DSI screen as key strokes.
 *
 *  Ported from the TaishanPi 3M's TouchKeysDxe (edk2-rk3576); the gestures,
 *  the key queue and the on-screen keyboard hand-off are unchanged, the
 *  controller access and the coordinates are this screen's.
 *
 *  The firmware's menus only take keys: the stock form browser and boot
 *  manager do not look at pointer devices.  So this is a keyboard, not a
 *  pointer.  A finger on the screen does what the four arrows, Enter and Esc
 *  do:
 *
 *    drag               an arrow key for every STEP pixels moved, in the
 *                       direction of the drag as the picture is turned
 *    tap                Enter
 *    long press         Esc
 *    two fingers        Esc
 *    two fingers held   open or close the on-screen keyboard (0.7 s); its
 *                       Ctrl, Alt, F1-F12, Esc and Tab keys are what GRUB
 *                       and Ventoy need without a USB keyboard, and the
 *                       gesture works where the keyboard's toggle key is
 *                       drawn over
 *
 *  It is a console input device like any other, so an OS loader that reads
 *  keys from the firmware (GRUB, the Windows boot manager) gets them too.
 *
 *  The on-screen keyboard (OnScreenKeyboardDxe) gets every touch report
 *  first.  A touch that starts on the keyboard or on its toggle key is the
 *  keyboard's, and makes no gesture here; every other touch is a gesture,
 *  exactly as without the keyboard.
 *
 *  The controller is a CST128-A on I2C1 at 0x38 whose firmware speaks the
 *  FocalTech FT5x06 register layout (mainline edt-ft5x06 drives it): the
 *  number of fingers at 0x02, then six bytes per finger from 0x03 (event
 *  and X high, X low, id and Y high, Y low, ...).  It only works with I2C1
 *  at 400 kHz.  It is polled.  Coordinates are the panel's native ones,
 *  480 x 800, with X running right to left (touchscreen-inverted-x in the
 *  overlay), which is undone here.  BoardInitDxe resets the controller and
 *  pulls its interrupt line up.
 *
 *  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Guid/ConsoleInDevice.h>
#include <Guid/EventGroup.h>
#include <IndustryStandard/Rk356x.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/I2cLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/DevicePath.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/RockchipOnScreenKeyboard.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextInEx.h>

/* Vendor device path of the handle the input protocols go on */
#define TOUCH_KEYS_DEVICE_GUID \
  { 0x5e8b2d14, 0x3c61, 0x4a9f, { 0xb7, 0x02, 0x6d, 0x1e, 0x94, 0x3a, 0xc8, 0x57 } }

#define TOUCH_I2C_BUS      1
#define TOUCH_I2C_ADDRESS  0x38
#define TOUCH_I2C_HZ       400000
#define FT_REG_TD_STATUS   0x02
#define FT_REG_CHIP_ID     0xA3
#define FT_EVENT_UP        1
#define FT_EVENT_RESERVED  3

#define POLL_100NS         (20 * 10000)      // 20 ms
#define STEP_PIXELS        70                // one arrow key per this much drag
#define TAP_SLOP_PIXELS    25                // movement still counted as a tap
#define LONG_PRESS_POLLS   35                // 0.7 s
#define KEY_QUEUE_SIZE     16
#define MAX_NOTIFY         64                // every hotkey and the Shell register here

typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} TOUCH_DEVICE_PATH;

typedef struct {
  BOOLEAN                    Used;
  EFI_KEY_DATA               Key;
  EFI_KEY_NOTIFY_FUNCTION    Function;
} TOUCH_NOTIFY;

STATIC TOUCH_DEVICE_PATH  mDevicePath = {
  {
    { HARDWARE_DEVICE_PATH,                                                                                                                                             HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 }
    },
    TOUCH_KEYS_DEVICE_GUID
  },
  { END_DEVICE_PATH_TYPE,                                                                                                                                               END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 }
  }
};

STATIC EFI_HANDLE               mHandle;
STATIC EFI_EVENT                mPollEvent;
STATIC EFI_EVENT                mWaitEvent;
STATIC UINT16                   mRotation;          // what the picture is turned by when it is turned
STATIC UINT16                   mTouchRotation;     // what it is turned by during the current touch
STATIC BOOLEAN                  mStopped;           // ExitBootServices

STATIC ROCKCHIP_ON_SCREEN_KEYBOARD_PROTOCOL  *mOsk;
STATIC BOOLEAN                               mOskOwned;  // the current touch is the keyboard's

STATIC EFI_INPUT_KEY  mQueue[KEY_QUEUE_SIZE];
STATIC UINTN          mQueueHead;
STATIC UINTN          mQueueCount;
STATIC TOUCH_NOTIFY   mNotify[MAX_NOTIFY];

// gesture state
STATIC BOOLEAN  mDown;
STATIC BOOLEAN  mMoved;
STATIC BOOLEAN  mTwoFingers;
STATIC INT32    mStartX, mStartY;
STATIC INT32    mAnchorX, mAnchorY;
STATIC UINTN    mDownPolls;
STATIC BOOLEAN  mHoldFired;     // the two-finger hold already toggled the keyboard

//
// The same touches as an absolute pointer, for whatever
// wants a pointer later.  The coordinates are those of the picture: when
// the GOP is rotated the point is rotated with it and the two maxima are
// swapped, so that a pointer always lines up with what Blt draws.
// CurrentZ carries the number of fingers down.
//
STATIC EFI_ABSOLUTE_POINTER_MODE   mAbsMode = { 0, 0, 0, 479, 799, 10, 0 };
STATIC UINT32                      mNativeMaxX = 479;
STATIC UINT32                      mNativeMaxY = 799;
STATIC EFI_ABSOLUTE_POINTER_STATE  mAbsState;
STATIC BOOLEAN                     mAbsChanged;
STATIC EFI_EVENT                   mAbsEvent;

STATIC
UINT16
TouchCurrentRotation (
  VOID
  );

/**
  Read Length bytes from register Register of the controller.
**/
STATIC
EFI_STATUS
TouchRead (
  IN  UINT8   Register,
  OUT UINT8   *Buffer,
  IN  UINT8   Length
  )
{
  return I2cRead (I2C_BASE (TOUCH_I2C_BUS), TOUCH_I2C_ADDRESS, &Register, 1, Buffer, Length);
}

STATIC
VOID
TouchQueueKey (
  IN UINT16  ScanCode,
  IN CHAR16  UnicodeChar
  )
{
  EFI_KEY_DATA  KeyData;
  UINTN         Index;

  if (mQueueCount < KEY_QUEUE_SIZE) {
    Index                        = (mQueueHead + mQueueCount) % KEY_QUEUE_SIZE;
    mQueue[Index].ScanCode       = ScanCode;
    mQueue[Index].UnicodeChar    = UnicodeChar;
    mQueueCount++;
  }

  //
  // Hot keys (Esc during the boot countdown and the like) are not read from
  // the queue; whoever wants one registers for it.
  //
  ZeroMem (&KeyData, sizeof (KeyData));
  KeyData.Key.ScanCode    = ScanCode;
  KeyData.Key.UnicodeChar = UnicodeChar;

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (mNotify[Index].Used &&
        (mNotify[Index].Key.Key.ScanCode == ScanCode) &&
        (mNotify[Index].Key.Key.UnicodeChar == UnicodeChar) &&
        ((mNotify[Index].Key.KeyState.KeyShiftState & ~EFI_SHIFT_STATE_VALID) == 0))
    {
      mNotify[Index].Function (&KeyData);
    }
  }

  gBS->SignalEvent (mWaitEvent);
}

/**
  A drag of (Dx, Dy) in the panel's native coordinates, as seen on the
  picture the firmware draws.  Same mapping as LcdGraphicsOutputDxe's rotated
  Blt: 270 puts the picture's top at the panel's left edge, 90 at its right.
**/
STATIC
VOID
TouchToPicture (
  IN  INT32  Dx,
  IN  INT32  Dy,
  OUT INT32  *PictureDx,
  OUT INT32  *PictureDy
  )
{
  switch (mTouchRotation) {
    case 270:
      *PictureDx = -Dy;
      *PictureDy = Dx;
      break;
    case 90:
      *PictureDx = Dy;
      *PictureDy = -Dx;
      break;
    default:
      *PictureDx = Dx;
      *PictureDy = Dy;
      break;
  }
}

STATIC
VOID
EFIAPI
TouchPoll (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT8  Report[5];
  UINTN  Fingers;
  INT32  X, Y, Dx, Dy;
  BOOLEAN  First;

  if (mStopped) {
    return;
  }

  //
  // Between touches, follow the picture: the rotation goes off and on with
  // the images that are started, and the pointer's range goes with it.
  //
  if (!mDown) {
    mTouchRotation = TouchCurrentRotation ();
    if (mTouchRotation != 0) {
      mAbsMode.AbsoluteMaxX = mNativeMaxY;
      mAbsMode.AbsoluteMaxY = mNativeMaxX;
    } else {
      mAbsMode.AbsoluteMaxX = mNativeMaxX;
      mAbsMode.AbsoluteMaxY = mNativeMaxY;
    }
  }

  //
  // TD_STATUS and the first finger: event/X high, X low, id/Y high, Y low.
  //
  if (EFI_ERROR (TouchRead (FT_REG_TD_STATUS, Report, sizeof (Report)))) {
    return;
  }

  Fingers = Report[0] & 0x0F;
  if (Fingers > 5) {
    Fingers = 0;                          // 0x0F: no valid report
  }

  if ((Fingers > 0) &&
      (((Report[1] >> 6) == FT_EVENT_UP) || ((Report[1] >> 6) == FT_EVENT_RESERVED)))
  {
    Fingers = 0;
  }

  if (Fingers > 0) {
    X = ((Report[1] & 0x0F) << 8) | Report[2];
    Y = ((Report[3] & 0x0F) << 8) | Report[4];
    if (X > (INT32)mNativeMaxX) {
      X = mNativeMaxX;
    }

    if (Y > (INT32)mNativeMaxY) {
      Y = mNativeMaxY;
    }

    X = (INT32)mNativeMaxX - X;           // the screen's X runs right to left

    //
    // The inverse of LcdRotatedPixel(): at 270 the picture's top edge is
    // the panel's left edge, at 90 it is the panel's right edge.
    //
    switch (mTouchRotation) {
      case 270:
        mAbsState.CurrentX    = (UINT64)((INT32)mNativeMaxY - Y);
        mAbsState.CurrentY    = (UINT64)X;
        break;
      case 90:
        mAbsState.CurrentX    = (UINT64)Y;
        mAbsState.CurrentY    = (UINT64)((INT32)mNativeMaxX - X);
        break;
      default:
        mAbsState.CurrentX    = (UINT64)X;
        mAbsState.CurrentY    = (UINT64)Y;
        break;
    }

    mAbsState.CurrentZ      = Fingers;
    mAbsState.ActiveButtons = EFI_ABSP_TouchActive;
    mAbsChanged             = TRUE;
    gBS->SignalEvent (mAbsEvent);

    First = !mDown;
    if (!mDown) {
      mDown       = TRUE;
      mMoved      = FALSE;
      mTwoFingers = FALSE;
      mStartX     = mAnchorX = X;
      mStartY     = mAnchorY = Y;
      mDownPolls  = 0;
      mOskOwned   = FALSE;
      mHoldFired  = FALSE;
    }

    mDownPolls++;
    if (Fingers >= 2) {
      mTwoFingers = TRUE;
    }

    //
    // The keyboard decides on the first report of a touch whether it is
    // its own; it keeps that answer to the end of the touch.
    //
    if (mOsk != NULL) {
      if (mOsk->Touch (mOsk, TRUE, mAbsState.CurrentX, mAbsState.CurrentY, mAbsMode.AbsoluteMaxX, mAbsMode.AbsoluteMaxY, Fingers) && First) {
        mOskOwned = TRUE;
      }
    }

    if (mOskOwned) {
      return;
    }

    //
    // Two fingers held long enough: open or close the keyboard now, while
    // the fingers are still down, rather than on release.
    //
    if (mTwoFingers && !mHoldFired && (mDownPolls >= LONG_PRESS_POLLS) && (mOsk != NULL)) {
      mHoldFired = TRUE;
      mOsk->Toggle (mOsk);
      return;
    }

    if (mHoldFired) {
      return;
    }

    TouchToPicture (X - mAnchorX, Y - mAnchorY, &Dx, &Dy);

    if (!mTwoFingers) {
      if ((ABS (Dy) >= STEP_PIXELS) && (ABS (Dy) >= ABS (Dx))) {
        TouchQueueKey ((Dy > 0) ? SCAN_DOWN : SCAN_UP, 0);
        mMoved   = TRUE;
        mAnchorX = X;
        mAnchorY = Y;
      } else if ((ABS (Dx) >= STEP_PIXELS) && (ABS (Dx) > ABS (Dy))) {
        TouchQueueKey ((Dx > 0) ? SCAN_RIGHT : SCAN_LEFT, 0);
        mMoved   = TRUE;
        mAnchorX = X;
        mAnchorY = Y;
      }
    }
  } else if (mDown) {
    // released
    mDown = FALSE;

    mAbsState.CurrentZ      = 0;
    mAbsState.ActiveButtons = 0;
    mAbsChanged             = TRUE;
    gBS->SignalEvent (mAbsEvent);

    if (mOsk != NULL) {
      mOsk->Touch (mOsk, FALSE, 0, 0, mAbsMode.AbsoluteMaxX, mAbsMode.AbsoluteMaxY, 0);
    }

    if (mOskOwned) {
      mOskOwned = FALSE;
    } else if (mHoldFired) {
      mHoldFired = FALSE;
    } else if (mTwoFingers) {
      TouchQueueKey (SCAN_ESC, 0);
    } else if (!mMoved) {
      if (mDownPolls >= LONG_PRESS_POLLS) {
        TouchQueueKey (SCAN_ESC, 0);
      } else {
        TouchQueueKey (SCAN_NULL, CHAR_CARRIAGE_RETURN);
      }
    }
  }
}

//
// Simple Text Input (and Ex)
//

STATIC
EFI_STATUS
EFIAPI
TouchReset (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         ExtendedVerification
  )
{
  mQueueHead  = 0;
  mQueueCount = 0;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TouchReadKeyStroke (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_TPL  Tpl;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  if (mQueueCount == 0) {
    gBS->RestoreTPL (Tpl);
    return EFI_NOT_READY;
  }

  *Key       = mQueue[mQueueHead];
  mQueueHead = (mQueueHead + 1) % KEY_QUEUE_SIZE;
  mQueueCount--;
  gBS->RestoreTPL (Tpl);

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
TouchWaitForKey (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mQueueCount > 0) {
    gBS->SignalEvent (Event);
  }
}

STATIC
EFI_STATUS
EFIAPI
TouchResetEx (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN BOOLEAN                            ExtendedVerification
  )
{
  return TouchReset (NULL, ExtendedVerification);
}

STATIC
EFI_STATUS
EFIAPI
TouchReadKeyStrokeEx (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  OUT EFI_KEY_DATA                       *KeyData
  )
{
  if (KeyData == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (KeyData, sizeof (*KeyData));
  return TouchReadKeyStroke (NULL, &KeyData->Key);
}

STATIC
EFI_STATUS
EFIAPI
TouchSetState (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN EFI_KEY_TOGGLE_STATE               *KeyToggleState
  )
{
  return EFI_UNSUPPORTED;
}

STATIC
EFI_STATUS
EFIAPI
TouchRegisterKeyNotify (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN  EFI_KEY_DATA                       *KeyData,
  IN  EFI_KEY_NOTIFY_FUNCTION            KeyNotificationFunction,
  OUT VOID                               **NotifyHandle
  )
{
  UINTN  Index;

  if ((KeyData == NULL) || (KeyNotificationFunction == NULL) || (NotifyHandle == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (!mNotify[Index].Used) {
      mNotify[Index].Used     = TRUE;
      mNotify[Index].Key      = *KeyData;
      mNotify[Index].Function = KeyNotificationFunction;
      *NotifyHandle           = &mNotify[Index];
      return EFI_SUCCESS;
    }
  }

  return EFI_OUT_OF_RESOURCES;
}

STATIC
EFI_STATUS
EFIAPI
TouchUnregisterKeyNotify (
  IN EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  IN VOID                               *NotificationHandle
  )
{
  UINTN  Index;

  for (Index = 0; Index < MAX_NOTIFY; Index++) {
    if (NotificationHandle == &mNotify[Index]) {
      mNotify[Index].Used = FALSE;
      return EFI_SUCCESS;
    }
  }

  return EFI_INVALID_PARAMETER;
}

STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL  mTextIn = {
  TouchReset,
  TouchReadKeyStroke,
  NULL
};

STATIC EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  mTextInEx = {
  TouchResetEx,
  TouchReadKeyStrokeEx,
  NULL,
  TouchSetState,
  TouchRegisterKeyNotify,
  TouchUnregisterKeyNotify
};

//
// Absolute Pointer
//

STATIC
EFI_STATUS
EFIAPI
TouchAbsReset (
  IN EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  IN BOOLEAN                        ExtendedVerification
  )
{
  mAbsChanged = FALSE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
TouchAbsGetState (
  IN  EFI_ABSOLUTE_POINTER_PROTOCOL  *This,
  OUT EFI_ABSOLUTE_POINTER_STATE     *State
  )
{
  EFI_TPL  Tpl;

  if (State == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Tpl = gBS->RaiseTPL (TPL_NOTIFY);
  if (!mAbsChanged) {
    gBS->RestoreTPL (Tpl);
    return EFI_NOT_READY;
  }

  *State      = mAbsState;
  mAbsChanged = FALSE;
  gBS->RestoreTPL (Tpl);

  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
TouchAbsWait (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mAbsChanged) {
    gBS->SignalEvent (Event);
  }
}

STATIC EFI_ABSOLUTE_POINTER_PROTOCOL  mAbsPointer = {
  TouchAbsReset,
  TouchAbsGetState,
  NULL,
  &mAbsMode
};

/**
  Is the firmware's picture turned right now?  DisplayDxe turns it by
  PcdDsiPanelRotation; a turned GOP reports the panel's two dimensions
  swapped.  Asked at the start of every touch.
**/
STATIC
UINT16
TouchCurrentRotation (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;

  if ((mRotation == 0) ||
      EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)) ||
      (Gop->Mode == NULL) || (Gop->Mode->Info == NULL))
  {
    return mRotation;
  }

  return (Gop->Mode->Info->HorizontalResolution == mNativeMaxY + 1) ? mRotation : 0;
}

/**
  The OS takes over: no more I2C traffic, no more keys.
**/
STATIC
VOID
EFIAPI
TouchExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  mStopped = TRUE;
  if (mPollEvent != NULL) {
    gBS->SetTimer (mPollEvent, TimerCancel, 0);
  }
}

STATIC
VOID
EFIAPI
TouchEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS  Status;
  UINT8       Id = 0;
  EFI_EVENT   ExitEvent;

  gBS->CloseEvent (Event);

  I2cSetBusFrequency (I2C_BASE (TOUCH_I2C_BUS), TOUCH_I2C_HZ);

  Status = TouchRead (FT_REG_CHIP_ID, &Id, 1);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "TouchKeys: no controller at I2C%u 0x%02x (%r)\n", TOUCH_I2C_BUS, TOUCH_I2C_ADDRESS, Status));
    return;
  }

  mRotation = FixedPcdGet16 (PcdDsiPanelRotation);
  if ((mRotation != 90) && (mRotation != 270)) {
    mRotation = 0;
  }

  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, TouchWaitForKey, NULL, &mWaitEvent);
  if (EFI_ERROR (Status)) {
    return;
  }

  mTextIn.WaitForKey     = mWaitEvent;
  mTextInEx.WaitForKeyEx = mWaitEvent;

  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, TouchAbsWait, NULL, &mAbsEvent);
  if (EFI_ERROR (Status)) {
    return;
  }

  mAbsPointer.WaitForInput = mAbsEvent;

  //
  // Tell the on-screen keyboard about this screen before the pointer is
  // installed, so that it never reads the pointer itself.
  //
  if (EFI_ERROR (gBS->LocateProtocol (&gRockchipOnScreenKeyboardProtocolGuid, NULL, (VOID **)&mOsk)) ||
      EFI_ERROR (mOsk->AddTouchScreen (mOsk, &mAbsPointer)))
  {
    mOsk = NULL;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mHandle,
                  &gEfiDevicePathProtocolGuid,
                  &mDevicePath,
                  &gEfiSimpleTextInProtocolGuid,
                  &mTextIn,
                  &gEfiSimpleTextInputExProtocolGuid,
                  &mTextInEx,
                  &gEfiAbsolutePointerProtocolGuid,
                  &mAbsPointer,
                  &gEfiConsoleInDeviceGuid,
                  NULL,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "TouchKeys: could not install the input protocols: %r\n", Status));
    return;
  }

  // Let the console splitter take it now; BDS connects it again later.
  gBS->ConnectController (mHandle, NULL, NULL, TRUE);

  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, TouchPoll, NULL, &mPollEvent);
  if (!EFI_ERROR (Status)) {
    Status = gBS->SetTimer (mPollEvent, TimerPeriodic, POLL_100NS);
  }

  if (!EFI_ERROR (Status)) {
    gBS->CreateEventEx (
           EVT_NOTIFY_SIGNAL,
           TPL_NOTIFY,
           TouchExitBootServices,
           NULL,
           &gEfiEventExitBootServicesGuid,
           &ExitEvent
           );
  }

  DEBUG ((
    DEBUG_INFO,
    "TouchKeys: FT5x06-compatible 0x%02x on I2C%u, picture rotation %u, polling %r, on-screen keyboard %a\n",
    Id,
    TOUCH_I2C_BUS,
    mRotation,
    Status,
    (mOsk != NULL) ? "yes" : "no"
    ));
}

EFI_STATUS
EFIAPI
TouchKeysEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT  Event;

  //
  // The I2C bus driver may be dispatched after this one; look for the
  // controller when every driver has had its turn.
  //
  return gBS->CreateEventEx (
                EVT_NOTIFY_SIGNAL,
                TPL_CALLBACK,
                TouchEndOfDxe,
                ImageHandle,
                &gEfiEndOfDxeEventGroupGuid,
                &Event
                );
}
