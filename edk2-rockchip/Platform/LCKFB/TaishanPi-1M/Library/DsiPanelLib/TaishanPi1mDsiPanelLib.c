/** @file
 *
 *  The LCKFB 3.1 inch 480x800 MIPI DSI screen (LCSC C42388916, ST7701-class
 *  controller, CST128-A touch) on the TaishanPi 1M's DSI1 connector.
 *
 *  Every value is the one that gives a clean picture under mainline Linux on
 *  this board (Armbian overlay lckfb-tspi-1m-dsi-c42388916.dtso, panel driver
 *  rocknix,generic-dsi):
 *
 *    two lanes, RGB888, flags 0xc03 (video, burst, non-continuous clock, LPM)
 *    480x800, hfp 50 hsync 10 hbp 60, vfp 20 vsync 2 vbp 34, both syncs
 *    active low (the generic panel driver always sets NHSYNC | NVSYNC)
 *    pixel clock 31.25 MHz = VPLL 500 MHz / 16: DCLK_VOP1 only divides VPLL,
 *    and with VPLL left alone the picture came out shifted and wrapped
 *    DSI1, video port 1 (HDMI keeps video port 0 in Linux)
 *    reset GPIO3_C1 active low, backlight enable on GPIO0_C4
 *    delays prepare 20, reset 200, init 120, enable 100, ready 20 ms
 *
 *  The panel cannot be asked whether it is there; its touch controller can.
 *  The CST128-A answers at 0x38 on I2C1, at 400 kHz only. BoardInitDxe has
 *  reset it long before this runs.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DsiPanelLib.h>
#include <Library/GpioLib.h>
#include <Library/I2cLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <IndustryStandard/Rk356x.h>

#define TOUCH_I2C_BUS           1
#define TOUCH_I2C_ADDRESS       0x38
#define TOUCH_I2C_HZ            400000
#define FT_REG_CHIP_ID          0xA3

#define PANEL_RESET_BANK        3
#define PANEL_RESET_PIN         GPIO_PIN_PC1
#define BACKLIGHT_BANK          0
#define BACKLIGHT_PIN           GPIO_PIN_PC4

/*
 * Brightness comes from a GP7101 I2C-to-PWM chip on the screen, on the
 * touch controller's bus. [0x03, duty] sets it in 8-bit mode. On this
 * screen the duty is inverted: a larger duty is darker and 0xff turns the
 * backlight off (measured under Linux, where the mainline and Armbian
 * device trees mark it pwm-inverted). PcdDsiPanelBrightness (Platform
 * Configuration > Display, 1..254, 128 by default) is larger-is-brighter,
 * so the duty written is 0xff minus it, which stays in 1..254.
 */
#define GP7101_I2C_ADDRESS      0x58
#define GP7101_REG_PWM8         0x03
#define GP7101_BRIGHTNESS_MIN   0x01
#define GP7101_BRIGHTNESS_MAX   0xFE

/*
 * The overlay's "I seq=... wait=..." lines, in order: payload length, wait
 * in ms afterwards (the overlay's waits are hex), payload (DCS command
 * first). Each goes out as mipi_dsi_dcs_write_buffer () would send it.
 */
STATIC CONST UINT8  mInitSequence[] = {
  1, 120, 0x01,
  1, 120, 0x11,
  6, 10, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x11,
  2, 10, 0xD1, 0x11,
  2, 10, 0x55, 0xB0,
  6, 10, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x10,
  3, 10, 0xC0, 0x63, 0x00,
  3, 10, 0xC1, 0x09, 0x02,
  3, 10, 0xC2, 0x37, 0x08,
  2, 10, 0xC7, 0x00,
  2, 10, 0xCC, 0x38,
  17, 10, 0xB0, 0x00, 0x11, 0x19, 0x0C, 0x10, 0x06, 0x07, 0x0A, 0x09, 0x22, 0x04, 0x10, 0x0E, 0x28, 0x30, 0x1C,
  17, 110, 0xB1, 0x00, 0x12, 0x19, 0x0D, 0x10, 0x04, 0x06, 0x07, 0x08, 0x23, 0x04, 0x12, 0x11, 0x28, 0x30, 0x1C,
  6, 10, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x11,
  2, 10, 0xB0, 0x4D,
  2, 10, 0xB1, 0x60,
  2, 10, 0xB2, 0x07,
  2, 110, 0xB3, 0x80,
  2, 10, 0xB5, 0x47,
  2, 10, 0xB7, 0x8A,
  2, 10, 0xB8, 0x21,
  2, 10, 0xC1, 0x78,
  2, 10, 0xC2, 0x78,
  2, 10, 0xD0, 0x88,
  4, 10, 0xE0, 0x00, 0x00, 0x02,
  12, 10, 0xE1, 0x01, 0xA0, 0x03, 0xA0, 0x02, 0xA0, 0x04, 0xA0, 0x00, 0x44, 0x44,
  13, 10, 0xE2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  5, 10, 0xE3, 0x00, 0x00, 0x33, 0x33,
  3, 10, 0xE4, 0x44, 0x44,
  17, 10, 0xE5, 0x01, 0x26, 0xA0, 0xA0, 0x03, 0x28, 0xA0, 0xA0, 0x05, 0x2A, 0xA0, 0xA0, 0x07, 0x2C, 0xA0, 0xA0,
  5, 10, 0xE6, 0x00, 0x00, 0x33, 0x33,
  3, 10, 0xE7, 0x44, 0x44,
  17, 10, 0xE8, 0x02, 0x26, 0xA0, 0xA0, 0x04, 0x28, 0xA0, 0xA0, 0x06, 0x2A, 0xA0, 0xA0, 0x08, 0x2C, 0xA0, 0xA0,
  8, 10, 0xEB, 0x00, 0x01, 0xE4, 0xE4, 0x44, 0x00, 0x40,
  17, 10, 0xED, 0xFF, 0xF7, 0x65, 0x4F, 0x0B, 0xA1, 0xCF, 0xFF, 0xFF, 0xFC, 0x1A, 0xB0, 0xF4, 0x56, 0x7F, 0xFF,
  2, 10, 0xEE, 0x42,
  6, 10, 0xFF, 0x77, 0x01, 0x00, 0x00, 0x00,
  2, 10, 0x36, 0x00,
  2, 10, 0x3A, 0x55,
  1, 120, 0x11,
  1, 20, 0x29,
};

STATIC
VOID
MilliSleep (
  IN UINTN  Ms
  )
{
  MicroSecondDelay (Ms * 1000);
}

EFI_STATUS
EFIAPI
DsiPanelDetect (
  OUT DSI_PANEL_INFO  *Info
  )
{
  EFI_STATUS  Status;
  UINT8       Reg;
  UINT8       Id;
  UINTN       Try;
  EFI_TPL     Tpl;

  /* I2C1: GPIO0_B3 SCL, GPIO0_B4 SDA, function 1 */
  GpioPinSetFunction (0, GPIO_PIN_PB3, 1);
  GpioPinSetFunction (0, GPIO_PIN_PB4, 1);
  I2cSetBusFrequency (I2C_BASE (TOUCH_I2C_BUS), TOUCH_I2C_HZ);

  /*
   * After its reset the controller first shows its bootloader at 0x1a; give
   * it up to half a second to come up at 0x38.
   */
  Status = EFI_NOT_FOUND;
  for (Try = 0; Try < 10; Try++) {
    Reg    = FT_REG_CHIP_ID;
    Id     = 0;
    /* TouchKeysDxe polls the same bus from a TPL_CALLBACK timer */
    Tpl    = gBS->RaiseTPL (TPL_NOTIFY);
    Status = I2cRead (I2C_BASE (TOUCH_I2C_BUS), TOUCH_I2C_ADDRESS, &Reg, 1, &Id, 1);
    gBS->RestoreTPL (Tpl);
    if (!EFI_ERROR (Status)) {
      break;
    }

    MilliSleep (50);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "TSPI 1M DSI: no touch controller at I2C1 0x%02x (%r): no screen\n",
            TOUCH_I2C_ADDRESS, Status));
    return EFI_NOT_FOUND;
  }

  DEBUG ((DEBUG_INFO, "TSPI 1M DSI: touch controller at I2C1 0x%02x, chip id 0x%02x: screen attached\n",
          TOUCH_I2C_ADDRESS, Id));

  ZeroMem (Info, sizeof (*Info));
  Info->PixelClockKHz  = 31250;
  Info->HActive        = 480;
  Info->HFrontPorch    = 50;
  Info->HSync          = 10;
  Info->HBackPorch     = 60;
  Info->VActive        = 800;
  Info->VFrontPorch    = 20;
  Info->VSync          = 2;
  Info->VBackPorch     = 34;
  Info->HSyncActiveLow = TRUE;
  Info->VSyncActiveLow = TRUE;
  Info->DsiIndex       = 1;
  Info->VideoPort      = 1;
  Info->Lanes          = 2;
  Info->ModeFlags      = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST |
                         MIPI_DSI_CLOCK_NON_CONTINUOUS | MIPI_DSI_MODE_LPM;
  Info->Bpp            = 24;
  Info->VpllRate       = 500000000;
  Info->Rotation       = FixedPcdGet16 (PcdDsiPanelRotation);

  return EFI_SUCCESS;
}

/*
 * generic_panel_prepare (): supplies (vcc_3v3, always on), prepare delay,
 * reset pulse, init delay, init sequence, display on, exit sleep, enable
 * and ready delays.
 */
EFI_STATUS
EFIAPI
DsiPanelPrepare (
  IN DSI_PANEL_DCS_WRITE  Write,
  IN VOID                 *Context
  )
{
  EFI_STATUS   Status;
  UINTN        Index;
  UINTN        Length;
  UINTN        Count;
  STATIC CONST UINT8  DisplayOn[] = { 0x29 };
  STATIC CONST UINT8  ExitSleep[] = { 0x11 };

  GpioPinSetFunction (PANEL_RESET_BANK, PANEL_RESET_PIN, 0);
  GpioPinSetPull (PANEL_RESET_BANK, PANEL_RESET_PIN, GPIO_PIN_PULL_NONE);
  GpioPinWrite (PANEL_RESET_BANK, PANEL_RESET_PIN, TRUE);
  GpioPinSetDirection (PANEL_RESET_BANK, PANEL_RESET_PIN, GPIO_PIN_OUTPUT);
  MilliSleep (20);

  GpioPinWrite (PANEL_RESET_BANK, PANEL_RESET_PIN, FALSE);   /* reset asserted */
  MilliSleep (200);
  GpioPinWrite (PANEL_RESET_BANK, PANEL_RESET_PIN, TRUE);
  MilliSleep (120);

  Count = 0;
  for (Index = 0; Index < sizeof (mInitSequence); Index += 2 + Length) {
    Length = mInitSequence[Index];
    Status = Write (Context, &mInitSequence[Index + 2], Length);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "TSPI 1M DSI: init command %u (0x%02x): %r\n",
              Count, mInitSequence[Index + 2], Status));
      return Status;
    }

    MilliSleep (mInitSequence[Index + 1]);
    Count++;
  }

  Status = Write (Context, DisplayOn, sizeof (DisplayOn));
  if (!EFI_ERROR (Status)) {
    Status = Write (Context, ExitSleep, sizeof (ExitSleep));
  }

  MilliSleep (100 + 20);

  DEBUG ((DEBUG_INFO, "TSPI 1M DSI: %u init commands sent, display on: %r\n", Count, Status));
  return Status;
}

/*
 * Measured on the board: PWM5 (GPIO0_C4) does not change the brightness;
 * the GP7101 at 0x58 on I2C1 does. Set it to the configured level, then
 * keep GPIO0_C4 high as before: whether that pin gates the backlight
 * power is unknown.
 */
VOID
EFIAPI
DsiPanelEnable (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT8       Reg;
  UINT8       Value;
  EFI_TPL     Tpl;

  Reg   = GP7101_REG_PWM8;
  Value = PcdGet8 (PcdDsiPanelBrightness);
  Value = MIN (MAX (Value, GP7101_BRIGHTNESS_MIN), GP7101_BRIGHTNESS_MAX);
  Value = (UINT8)(0xFF - Value);
  /* TouchKeysDxe polls the same bus from a TPL_CALLBACK timer */
  Tpl    = gBS->RaiseTPL (TPL_NOTIFY);
  Status = I2cWrite (I2C_BASE (TOUCH_I2C_BUS), GP7101_I2C_ADDRESS, &Reg, 1, &Value, 1);
  gBS->RestoreTPL (Tpl);
  DEBUG ((DEBUG_INFO, "TSPI 1M DSI: GP7101 backlight at I2C1 0x%02x duty 0x%02x (brightness %u): %r\n",
          GP7101_I2C_ADDRESS, Value, (UINTN)(0xFF - Value), Status));

  GpioPinSetFunction (BACKLIGHT_BANK, BACKLIGHT_PIN, 0);
  GpioPinWrite (BACKLIGHT_BANK, BACKLIGHT_PIN, TRUE);
  GpioPinSetDirection (BACKLIGHT_BANK, BACKLIGHT_PIN, GPIO_PIN_OUTPUT);
}

/*
 * The CST128-A for Linux, as the Armbian overlay lckfb-tspi-1m-dsi-c42388916
 * describes it (board-tested there): FocalTech FT5x06 protocol, interrupt
 * GPIO1_A0 falling edge with a pull-up, reset GPIO1_A1 active low, I2C1 at
 * 400 kHz (at 100 kHz the bus hangs). Native 480x800 with X mirrored: taps
 * at the top left and bottom right of the portrait screen read back there.
 */
EFI_STATUS
EFIAPI
DsiPanelGetTouchInfo (
  OUT DSI_PANEL_TOUCH_INFO  *Info
  )
{
  ZeroMem (Info, sizeof (*Info));
  Info->I2cBus         = TOUCH_I2C_BUS;
  Info->Address        = TOUCH_I2C_ADDRESS;
  Info->I2cHz          = TOUCH_I2C_HZ;
  Info->Compatible     = "edt,edt-ft5406";
  Info->IrqBank        = 1;
  Info->IrqPin         = GPIO_PIN_PA0;
  Info->IrqType        = 2;           /* IRQ_TYPE_EDGE_FALLING */
  Info->IrqPullUp      = TRUE;
  Info->ResetBank      = 1;
  Info->ResetPin       = GPIO_PIN_PA1;
  Info->ResetActiveLow = TRUE;
  Info->SizeX          = 480;
  Info->SizeY          = 800;
  Info->InvertedX      = TRUE;

  return EFI_SUCCESS;
}
