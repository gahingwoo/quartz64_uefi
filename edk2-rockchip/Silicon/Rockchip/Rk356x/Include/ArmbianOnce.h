/** @file
 *
 *  The request record ArmbianOnce leaves on the eMMC for the SPL, and where
 *  things are on a TaishanPi 1M eMMC.
 *
 *  The SPL side is uboot/v2026.10/0001-rockchip-spl-boot-another-U-Boot-FIT-
 *  once-on-request.patch (arch/arm/mach-rockchip/spl-armbian-once.c) with
 *  uboot/v2026.10/tspi1m/spl.config.  The two must agree on everything in
 *  this file.  The record is the one of edk2-rk3576; the sectors differ.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef ARMBIAN_ONCE_H_
#define ARMBIAN_ONCE_H_

//
// eMMC user area, 512-byte sectors.  The firmware image covers 64..30719:
// the loader partition 64..20479 (idbloader at 64) and the firmware FIT
// from 20480 (CONFIG_SYS_MMCSD_RAW_MODE_U_BOOT_SECTOR=0x5000 in the SPL).
//
#define ARMBIAN_ONCE_IDB_LBA       64
#define ARMBIAN_ONCE_REQUEST_LBA   0x77FF   // 30719: last sector of the firmware image
#define ARMBIAN_ONCE_SLOT_LBA      0x2000   // 8192: free part of the loader partition
#define ARMBIAN_ONCE_SLOT_SECTORS  0x2000   // 4 MiB, to sector 16383

//
// Where Armbian's own images put their U-Boot FIT (u-boot-rockchip.bin is
// written at sector 64, and its FIT lands on this sector).
//
#define ARMBIAN_ONCE_UBOOT_FIT_LBA  0x4000

#define ARMBIAN_ONCE_MAGIC    "ARMBONCE"
#define ARMBIAN_ONCE_VERSION  1

//
// Left at the request sector by the SPL (uboot/v2026.10/0003) when it took
// a request but could not load the U-Boot it asked for.
//
#define ARMBIAN_ONCE_FAIL_MAGIC  "ARMBFAIL"

#define ARMBIAN_ONCE_TARGET_EMMC_SLOT  2    // the copy at ARMBIAN_ONCE_SLOT_LBA

//
// The SPL prints this string, so it is in every SPL that can do it.
//
#define ARMBIAN_ONCE_SPL_TAG  "ArmbianOnce/1"

#pragma pack(1)
typedef struct {
  CHAR8     Magic[8];
  UINT32    Version;
  UINT32    Target;
  UINT32    SlotSector;     // ARMBIAN_ONCE_SLOT_LBA for TARGET_EMMC_SLOT
  UINT32    Reserved;
  UINT8     Pad[484];
  UINT32    Crc32;          // CRC-32 (IEEE) of the 508 bytes before it
} ARMBIAN_ONCE_REQUEST;
#pragma pack()

#endif // ARMBIAN_ONCE_H_
