/** @file
 *
 *  RK356x non-secure watchdog (WDT_NS) as described by the WDAT
 *  (AcpiTables/Wdat.aslc) and prepared by PlatformAcpiDxe (Watchdog.c).
 *
 *  Ported from edk2-rk3576 Silicon/Rockchip/RK3576/Include/RK3576Wdat.h.
 *
 *  Register sources:
 *    WDT_NS          0xFE600000, "snps,dw-wdt" (rk356x-base.dtsi
 *                    watchdog@fe600000); the same DesignWare block as the
 *                    RK3576's, same registers.
 *    CRU gate/reset  PCLK_WDT_NS / TCLK_WDT_NS = CRU_GATE_CON26 bits 13/14
 *                    (clk-rk3568.c; tclk_wdt_ns is xin24m, no mux);
 *                    SRST_P_WDT_NS / SRST_T_WDT_NS = 421/422 =
 *                    CRU_SOFTRST_CON26 bits 5/6 (rk3568-cru.h).
 *    Reset routing   mainline TF-A plat/rockchip/rk3568 soc.c
 *                    rockchip_system_reset_init(): SYS_GRF 0x0508
 *                    (GRF_SOC_CON2) bit 4, and CRU 0x00DC (CRU_GLB_RST_CON)
 *                    bits 0, 1, 8, both write-masked. The board runs
 *                    Rockchip's rkbin BL31, not mainline TF-A, so the
 *                    firmware checks GRF_SOC_CON2 bit 4 and makes the same
 *                    two writes only if it finds it clear.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#ifndef RK356X_WDAT_H_
#define RK356X_WDAT_H_

#define RK356X_WDT_NS_BASE  0xFE600000

#define RK356X_WDT_CR    0x00
#define RK356X_WDT_TORR  0x04
#define RK356X_WDT_CCVR  0x08
#define RK356X_WDT_CRR   0x0C

#define RK356X_WDT_CR_EN        0x1
#define RK356X_WDT_CR_RMOD      0x2
#define RK356X_WDT_CR_PULSE_8   (0x2 << 2)    // the reset value of the field
#define RK356X_WDT_CR_RUN       (RK356X_WDT_CR_PULSE_8 | RK356X_WDT_CR_RMOD | RK356X_WDT_CR_EN)
#define RK356X_WDT_CRR_RESTART  0x76
#define RK356X_WDT_TOP          15            // 2^31 tclk cycles, 89.5 s at 24 MHz

#define RK356X_CRU_BASE              0xFDD20000
#define RK356X_CRU_GLB_RST_CON       (RK356X_CRU_BASE + 0x00DC)
#define RK356X_CRU_GLB_RST_ST        (RK356X_CRU_BASE + 0x00E0)
#define RK356X_CRU_GATE_CON26        (RK356X_CRU_BASE + 0x0368)
#define RK356X_CRU_SOFTRST_CON26     (RK356X_CRU_BASE + 0x0468)

#define RK356X_WDT_CLK_BITS          (0x3U << 13)
#define RK356X_WDT_SRST_ASSERT       ((0x3U << (5 + 16)) | (0x3U << 5))
#define RK356X_WDT_SRST_DEASSERT     (0x3U << (5 + 16))
#define RK356X_GLB_RST_CON_TFA       0x01030103U

#define RK356X_SYS_GRF_SOC_CON2      0xFDC60508
#define RK356X_SYS_GRF_WDTNS_GLB_EN  (1U << 4)

//
// Declared countdown: 1 s per count, 60..600 counts. See Wdat.aslc for why
// the hardware period is fixed at about 179 s regardless.
//
#define RK356X_WDAT_TIMER_PERIOD_MS  1000
#define RK356X_WDAT_MIN_COUNT        60
#define RK356X_WDAT_MAX_COUNT        600

//
// Scratch words. Wdat.aslc writes their addresses as
// RK356X_WDAT_SCRATCH_TAG + offset; PlatformAcpiDxe replaces the tag with
// the physical address of a page it reserves, before the table is
// installed.
//
#define RK356X_WDAT_SCRATCH_TAG        0xFFFF574400000000ULL   // "WD" marker
#define RK356X_WDAT_SCRATCH_TAG_MASK   0xFFFFFFFF00000000ULL
#define RK356X_WDAT_SCRATCH_STATUS     0x0   // bit 0: this boot was a watchdog reset (always 0 here)
#define RK356X_WDAT_SCRATCH_COUNTDOWN  0x4   // the count Windows set
#define RK356X_WDAT_SCRATCH_REBOOT     0x8   // always 1
#define RK356X_WDAT_SCRATCH_SIZE       0xC

#endif // RK356X_WDAT_H_
