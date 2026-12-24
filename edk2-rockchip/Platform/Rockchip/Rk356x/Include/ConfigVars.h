/** @file
 *
 *  Copyright (c) 2023, Jared McNeill <jmcneill@invisible.ca>
 *  Copyright (c) 2020, Andrei Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2020, ARM Limited. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef CONFIG_VARS_H
#define CONFIG_VARS_H

typedef struct {
#define SYSTEM_TABLE_MODE_ACPI 0
#define SYSTEM_TABLE_MODE_BOTH 1
#define SYSTEM_TABLE_MODE_DT   2
  UINT32 Mode;
} SYSTEM_TABLE_MODE_VARSTORE_DATA;

/*
 * "Windows graphics driver": whether an ACPI system sees the GPU. ONCE is off
 * for one start; it is set back to on when a system starts. The values are
 * the RK3588's and RK3576's.
 */
typedef struct {
#define ACPI_GPU_OFF   0
#define ACPI_GPU_ON    1
#define ACPI_GPU_ONCE  2
  UINT8 State;
} ACPI_GPU_VARSTORE_DATA;

typedef struct {
#define CPUCLOCK_LOW     0
#define CPUCLOCK_DEFAULT 1
#define CPUCLOCK_MAX     2
#define CPUCLOCK_CUSTOM  3
  UINT32 Clock;
} CPUCLOCK_VARSTORE_DATA;

typedef struct {
  UINT32 Clock;
} CUSTOM_CPUCLOCK_VARSTORE_DATA;

/*
 * The highest rate, in MHz, that CpuClock = CPUCLOCK_MAX uses. 0: the
 * highest the SoC offers.
 */
typedef struct {
  UINT32 Clock;
} CPUCLOCK_LIMIT_VARSTORE_DATA;

typedef struct {
#define MULTIPHY_MODE_SEL_USB3 0
#define MULTIPHY_MODE_SEL_PCIE 1
#define MULTIPHY_MODE_SEL_SATA 2
  UINT32 Mode;
} MULTIPHY_MODE_VARSTORE_DATA;

typedef struct {
  BOOLEAN Mode;
} FAN_VARSTORE_DATA;

/*
 * Device Tree page. FdtForceGop, FdtSupportOverrides and FdtOverrideFixup
 * are UINT8 variables (PcdFdtForceGop and friends); the two paths are
 * read by FdtDxe straight from their variables.
 */
typedef struct {
  UINT8 State;
} FDT_STATE_VARSTORE_DATA;

/*
 * FdtForceGop: 0 off, 1 on, 2 on when DisplayDxe drives the MIPI DSI
 * screen (it sets PcdDisplayScanoutBase then); the TaishanPi 1M's default.
 */
#define FDT_FORCE_GOP_OFF       0
#define FDT_FORCE_GOP_ON        1
#define FDT_FORCE_GOP_AUTO_DSI  2

/*
 * FdtDsiTouch: 0 off, 1 when DisplayDxe drives the MIPI DSI screen, add
 * its touch controller (DsiPanelGetTouchInfo) to the OS's device tree.
 */
#define FDT_DSI_TOUCH_OFF   0
#define FDT_DSI_TOUCH_AUTO  1

#define FDT_OVERRIDE_PATH_MAX_LEN   254
#define FDT_OVERRIDE_PATH_MAX_SIZE  255
typedef struct {
  CHAR16 Path[FDT_OVERRIDE_PATH_MAX_SIZE];
} FDT_OVERRIDE_PATH_VARSTORE_DATA;

/*
 * Display page: DisplayOutput (PcdDisplayOutput, read by DisplayDxe),
 * DsiPanelBrightness (PcdDsiPanelBrightness, read by DsiPanelLib) and
 * DsiScreenMode (PcdDsiScreenMode, read by DisplayDxe), UINT8.
 */
#define DISPLAY_OUTPUT_AUTO  0
#define DISPLAY_OUTPUT_HDMI  1

typedef struct {
  UINT8 Value;
} DISPLAY_VARSTORE_DATA;

/*
 * DefaultBoot (PcdDefaultBoot), UINT8, on boards with "Armbian (U-Boot)"
 * (PcdArmbianOnceEnable): 0 the UEFI boot order as it is, 1 "Armbian
 * (U-Boot)" first in it, so it starts when the boot timeout runs out.
 */
#define DEFAULT_BOOT_UEFI     0
#define DEFAULT_BOOT_ARMBIAN  1

typedef struct {
  UINT8 Value;
} DEFAULT_BOOT_VARSTORE_DATA;

/*
 * 40-pin header page: Pin40Uart, Pin40RhProxy and Pin40Pwm (PcdPin40*,
 * read by PlatformAcpiDxe), UINT8, 0 off, 1 on.
 */
typedef struct {
  UINT8 State;
} PIN40_VARSTORE_DATA;

#define DSI_PANEL_BRIGHTNESS_MIN  1
#define DSI_PANEL_BRIGHTNESS_MAX  254

/*
 * DsiScreenMode (PcdDsiScreenMode, read by DisplayDxe), UINT8: what boot
 * loaders get on a portrait DSI screen the firmware turns on its side.
 */
#define DSI_SCREEN_MODE_LANDSCAPE  0
#define DSI_SCREEN_MODE_PORTRAIT   1

/*
 * The UEFI global variable Timeout (PcdPlatformBootTimeOut): seconds the
 * front page waits before the first boot option; 0xFFFF waits for a key.
 */
typedef struct {
  UINT16 Seconds;
} BOOT_TIMEOUT_VARSTORE_DATA;

#endif /* CONFIG_VARS_H */