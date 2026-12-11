/** @file
 *
 *  Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include "DisplayDxe.h"
#include <IndustryStandard/Rk356x.h>
#include <IndustryStandard/Rk356xVop2.h>
#include <Library/CruLib.h>
#include "Vop2.h"
#include "DwHdmi.h"

STATIC BOOLEAN mVop2Initialized = FALSE;
STATIC HDMI_DISPLAY_TIMING *mCurrentTimings;

/*
 * RK3568 SYS_DSP_INFACE_EN / DSP_IF_POL fields (rockchip_drm_vop2.h)
 */
#define DSP_INFACE_EN_MIPI1_MUX_SHIFT   21
#define DSP_INFACE_EN_MIPI1_MUX_MASK    (0x3U << DSP_INFACE_EN_MIPI1_MUX_SHIFT)
#define DSP_INFACE_EN_MIPI1             BIT20
#define DSP_INFACE_EN_MIPI0_MUX_SHIFT   16
#define DSP_INFACE_EN_MIPI0_MUX_MASK    (0x3U << DSP_INFACE_EN_MIPI0_MUX_SHIFT)
#define DSP_INFACE_EN_MIPI0             BIT4
#define DSP_IF_POL_MIPI_PIN_POL_MASK    (0xFU << 16)

/*
 * OVL_PORT_SEL: each window's video port in bits 31:16 (2 bits each:
 * cluster0 17:16, cluster1 19:18, esmart0 25:24, esmart1 27:26,
 * smart0 29:28, smart1 31:30) and each port's last layer in 11:0
 * (8 = no layer). Every window on one port, all six layers to it:
 * what rk3568_vop2_setup_layer_mixer() ends up with for a single VP.
 */
STATIC
UINT32
Vop2PortSelAllTo (
  IN UINT32 Port
  )
{
  UINT32 Sel;
  UINT32 Mux;

  Sel = (Port << 16) | (Port << 18) | (Port << 24) | (Port << 26) | (Port << 28) | (Port << 30);
  Mux = (8U << 0) | (8U << 4) | (8U << 8);
  Mux &= ~(0xFU << (4 * Port));
  Mux |= 5U << (4 * Port);
  return Sel | Mux;
}

STATIC
VOID
Vop2DebugDumpFrame (
    const char *Name,
    UINTN Start,
    UINTN End
    )
{
    UINTN Reg;

    DEBUG ((DEBUG_INFO, " --- %a: ---\n", Name));
    for (Reg = Start; Reg < End; Reg += (4 * 8)) {
        DEBUG ((DEBUG_INFO, "   %08X: %08X %08X %08X %08X    %08X %08X %08X %08X\n",
                Reg,
                MmioRead32 (Reg +  0), MmioRead32 (Reg +  4), MmioRead32 (Reg +  8), MmioRead32 (Reg + 12),
                MmioRead32 (Reg + 16), MmioRead32 (Reg + 20), MmioRead32 (Reg + 24), MmioRead32 (Reg + 28)
                ));
    }
}

STATIC
VOID
Vop2DebugDump (
    VOID
    )
{
    Vop2DebugDumpFrame ("SYSREG ", VOP2_SYSREG_BASE, VOP2_SYSREG_BASE + 0x100);
    Vop2DebugDumpFrame ("OVERLAY", VOP2_OVERLAY_BASE, VOP2_OVERLAY_BASE + 0x100);
    Vop2DebugDumpFrame ("POST0",   VOP2_POSTn_BASE (0), VOP2_POSTn_BASE (0) + 0x100);
    Vop2DebugDumpFrame ("ESMART0", VOP2_ESMARTn_BASE (0), VOP2_ESMARTn_BASE (0) + 0x100);
}

STATIC
VOID
Vop2Initialize (
    VOID
    )
{
    DEBUG ((DEBUG_INFO, "Vop2Initialize() called\n"));

    MmioOr32 (VOP2_SYS_OTP_WIN_EN_IMD, VOP2_SYS_OTP_WIN_EN_IMD_OTP_EN);
    MmioOr32 (VOP2_OVERLAY_CTRL, VOP2_OVERLAY_CTRL_LAYER_SEL_REGDONE_IMD);
    MmioOr32 (VOP2_SYS_DSP_INFACE_POL, VOP2_SYS_DSP_INFACE_POL_REGDONE_IMD_EN);
#if 0
    MmioWrite32 (VOP2_LAYER_SEL, 0x00000002);   /* layer0_sel = esmart0 */
    MmioAndThenOr32 (VOP2_PORT_SEL, ~0xFFF, 0x80);    /* port_mux = 1 layer */
#else
    MmioWrite32 (VOP2_LAYER_SEL, 0x00107632);
    MmioAndThenOr32 (VOP2_PORT_SEL, ~0xFFF, 0x085);
#endif
    MmioWrite32 (VOP2_SYS_AUTO_GATING_CTRL_IMD, 0);
}

VOID
Vop2SetMode (
    IN EFI_PHYSICAL_ADDRESS     FrameBufferBase,
    IN HDMI_DISPLAY_TIMING      *Timings,
    IN UINT32                   Port,
    IN VOP2_OUTPUT              Output
    )
{
    UINT32 Val;
    UINT32 HSyncLen, HActSt, HActEnd;
    UINT32 VSyncLen, VActSt, VActEnd;
    UINTN Rate;

    mCurrentTimings = Timings;

    ASSERT (mCurrentTimings != NULL);
    ASSERT (Port <= 2);
    ASSERT (FrameBufferBase != 0 && FrameBufferBase < SIZE_4GB);

    if (!mVop2Initialized) {
        Vop2Initialize ();
        mVop2Initialized = TRUE;
    }

    if (Output == Vop2OutputHdmi) {
        CruSetHdmiClockRate (mCurrentTimings->FrequencyKHz * 1000);

        gBS->Stall (100000); // XXX wait for lock

        Rate = CruGetHdmiClockRate ();
        DEBUG ((DEBUG_INFO, "Vop2SetMode(): HPLL rate %u Hz\n", Rate));
    }

    if (Port != 0) {
        /* All windows and layers to this port, as for VP0 in Vop2Initialize () */
        MmioWrite32 (VOP2_LAYER_SEL, 0x00107632);
        MmioWrite32 (VOP2_PORT_SEL, Vop2PortSelAllTo (Port));
    }

    switch (Output) {
    case Vop2OutputHdmi:
        /* Enable HDMI interface */
        MmioOr32 (VOP2_SYS_DSP_INFACE_EN, VOP2_SYS_DSP_INFACE_EN_HDMI_OUT_EN);
        Val = MmioRead32 (VOP2_SYS_DSP_INFACE_POL);
        Val |= VOP2_SYS_DSP_INFACE_POL_REGDONE_IMD_EN;
        Val |= VOP2_SYS_DSP_INFACE_POL_HDMI_DCLK_POL;
        Val &= ~(VOP2_SYS_DSP_INFACE_POL_HDMI_VSYNC_POL|VOP2_SYS_DSP_INFACE_POL_HDMI_HSYNC_POL|VOP2_SYS_DSP_INFACE_POL_HDMI_DEN_POL);
        if (mCurrentTimings->VSyncPol) {
            Val |= VOP2_SYS_DSP_INFACE_POL_HDMI_VSYNC_POL;
        }
        if (mCurrentTimings->HSyncPol) {
            Val |= VOP2_SYS_DSP_INFACE_POL_HDMI_HSYNC_POL;
        }
        MmioWrite32 (VOP2_SYS_DSP_INFACE_POL, Val);
        break;

    case Vop2OutputMipi0:
    case Vop2OutputMipi1:
        /*
         * rk3568_set_intf_mux (): interface on, muxed to this port; pin
         * polarity from the mode flags (positive syncs set a bit, DCLK not
         * inverted for DSI).
         */
        Val = MmioRead32 (VOP2_SYS_DSP_INFACE_EN);
        if (Output == Vop2OutputMipi1) {
            Val &= ~DSP_INFACE_EN_MIPI1_MUX_MASK;
            Val |= DSP_INFACE_EN_MIPI1 | (Port << DSP_INFACE_EN_MIPI1_MUX_SHIFT);
        } else {
            Val &= ~DSP_INFACE_EN_MIPI0_MUX_MASK;
            Val |= DSP_INFACE_EN_MIPI0 | (Port << DSP_INFACE_EN_MIPI0_MUX_SHIFT);
        }
        MmioWrite32 (VOP2_SYS_DSP_INFACE_EN, Val);

        Val = MmioRead32 (VOP2_SYS_DSP_INFACE_POL);
        Val |= VOP2_SYS_DSP_INFACE_POL_REGDONE_IMD_EN;
        Val &= ~DSP_IF_POL_MIPI_PIN_POL_MASK;
        if (mCurrentTimings->HSyncPol) {
            Val |= BIT16;
        }
        if (mCurrentTimings->VSyncPol) {
            Val |= BIT17;
        }
        MmioWrite32 (VOP2_SYS_DSP_INFACE_POL, Val);

        MmioWrite32 (VOP2_POSTn_MIPI_CTRL (Port), 0);
        break;
    }

    /* Setup post-process timings */
    HSyncLen = mCurrentTimings->HSyncEnd - mCurrentTimings->HSyncStart;
    HActSt = mCurrentTimings->HTotal - mCurrentTimings->HSyncStart;
    HActEnd = HActSt + mCurrentTimings->HDisplay;
    VSyncLen = mCurrentTimings->VSyncEnd - mCurrentTimings->VSyncStart;
    VActSt = mCurrentTimings->VTotal - mCurrentTimings->VSyncStart;
    VActEnd = VActSt + mCurrentTimings->VDisplay;

    MmioWrite32 (VOP2_POSTn_DSP_BG (Port), 0x1FF);
    MmioWrite32 (VOP2_POSTn_PRE_SCAN_HTIMING (Port), ((42 + (mCurrentTimings->HDisplay >> 1) - 1) << 16) | HSyncLen);
    MmioWrite32 (VOP2_POSTn_DSP_HACT_INFO (Port), (HActSt << 16) | HActEnd);
    MmioWrite32 (VOP2_POSTn_DSP_VACT_INFO (Port), (VActSt << 16) | VActEnd);
    MmioWrite32 (VOP2_POSTn_SCL_FACTOR_YRGB (Port), 0x10001000);   /* No scaling */
    MmioWrite32 (VOP2_POSTn_DSP_HTOTAL_HS_END (Port), (mCurrentTimings->HTotal << 16) | HSyncLen);
    MmioWrite32 (VOP2_POSTn_DSP_HACT_ST_END (Port), (HActSt << 16) | HActEnd);
    MmioWrite32 (VOP2_POSTn_DSP_VTOTAL_VS_END (Port), (mCurrentTimings->VTotal << 16) | VSyncLen);
    MmioWrite32 (VOP2_POSTn_DSP_VACT_ST_END (Port), (VActSt << 16) | VActEnd);

    MmioAndThenOr32 (VOP2_DPn_BG_MIX_CTRL (Port),
                     ~VOP2_DPn_BG_MIX_CTRL_DP_BG_DLY_NUM_MASK,
                     42 << VOP2_DPn_BG_MIX_CTRL_DP_BG_DLY_NUM_SHIFT);

    /* Setup layer */
    MmioWrite32 (VOP2_ESMART_CTRL0 (0), BIT0);
    MmioWrite32 (VOP2_ESMART_REGION0_VIR (0), mCurrentTimings->HDisplay);
    MmioWrite32 (VOP2_ESMART_REGION0_MST_YRGB (0), (UINT32)FrameBufferBase);
    MmioWrite32 (VOP2_ESMART_REGION0_ACT_INFO (0), ((mCurrentTimings->VDisplay - 1) << 16) | (mCurrentTimings->HDisplay - 1));
    MmioWrite32 (VOP2_ESMART_REGION0_DSP_INFO (0), ((mCurrentTimings->VDisplay - 1) << 16) | (mCurrentTimings->HDisplay - 1));
    MmioWrite32 (VOP2_ESMART_REGION0_DSP_OFFSET (0), 0);
    MmioAndThenOr32 (VOP2_ESMART_REGION0_MST_CTL (0),
                     ~VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_MASK,
                     VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_ARGB8888 | VOP2_ESMART_REGION0_MST_CTL_MST_ENABLE);

    /* Set output mode and enable */
    Val = MmioRead32 (VOP2_POSTn_DSP_CTRL (Port));
    Val &= ~VOP2_POSTn_DSP_CTRL_DSP_OUT_MODE;
    if (Output == Vop2OutputHdmi) {
        Val |= VOP2_POSTn_DSP_CTRL_DSP_OUT_MODE_30BIT;
    } else {
        Val |= VOP2_POSTn_DSP_CTRL_DSP_OUT_MODE_24BIT;  /* ROCKCHIP_OUT_MODE_P888 */
    }
    Val &= ~VOP2_POSTn_DSP_CTRL_VOP_STANDBY_EN_IMD;
    MmioWrite32 (VOP2_POSTn_DSP_CTRL (Port), Val);

    /* XXX color bars */
    // MmioWrite32 (VOP2_POSTn_COLOR_CTRL (0), 1);

    /* Commit settings */
    MmioWrite32 (VOP2_SYS_REG_CFG_DONE,
                 VOP2_SYS_REG_CFG_DONE_SW_GLOBAL_REGDONE_EN |
                 (VOP2_SYS_REG_CFG_DONE_REG_LOAD_GLOBAL0_EN << Port));
 
    /* Dump registers */
    Vop2DebugDump ();
}

/**
  Log Esmart0's window and the timing of video port Port as the VOP has
  them, one line each, with Tag: what a picture that is shifted sideways
  on the screen is checked against.
**/
VOID
Vop2LogScanout (
    IN CONST CHAR8              *Tag,
    IN UINT32                   Port
    )
{
    DEBUG ((DEBUG_INFO,
            "VOP2 %a: Esmart0 CTRL0 0x%08x MST_CTL 0x%08x MST 0x%08x VIR 0x%08x ACT_INFO 0x%08x DSP_INFO 0x%08x DSP_ST 0x%08x SCL_CTRL 0x%08x\n",
            Tag,
            MmioRead32 (VOP2_ESMART_CTRL0 (0)),
            MmioRead32 (VOP2_ESMART_REGION0_MST_CTL (0)),
            MmioRead32 (VOP2_ESMART_REGION0_MST_YRGB (0)),
            MmioRead32 (VOP2_ESMART_REGION0_VIR (0)),
            MmioRead32 (VOP2_ESMART_REGION0_ACT_INFO (0)),
            MmioRead32 (VOP2_ESMART_REGION0_DSP_INFO (0)),
            MmioRead32 (VOP2_ESMART_REGION0_DSP_OFFSET (0)),
            MmioRead32 (VOP2_ESMART_REGION0_SCL_CTRL (0))
            ));
    DEBUG ((DEBUG_INFO,
            "VOP2 %a: VP%u DSP_CTRL 0x%08x HTOTAL_HS_END 0x%08x HACT_ST_END 0x%08x VTOTAL_VS_END 0x%08x VACT_ST_END 0x%08x PRE_SCAN 0x%08x BG_MIX 0x%08x PORT_SEL 0x%08x INTR_RAW 0x%08x\n",
            Tag,
            Port,
            MmioRead32 (VOP2_POSTn_DSP_CTRL (Port)),
            MmioRead32 (VOP2_POSTn_DSP_HTOTAL_HS_END (Port)),
            MmioRead32 (VOP2_POSTn_DSP_HACT_ST_END (Port)),
            MmioRead32 (VOP2_POSTn_DSP_VTOTAL_VS_END (Port)),
            MmioRead32 (VOP2_POSTn_DSP_VACT_ST_END (Port)),
            MmioRead32 (VOP2_POSTn_PRE_SCAN_HTIMING (Port)),
            MmioRead32 (VOP2_DPn_BG_MIX_CTRL (Port)),
            MmioRead32 (VOP2_PORT_SEL),
            MmioRead32 (VOP2_PORT0_INTR_RAW_STATUS + 0x10 * Port)
            ));
}

/**
  Is Esmart0 scanning out FrameBufferBase, Width x Height, Width pixels a
  line, from the top left of the port, unscaled?  If not, say so and set
  the window again: its own registers only, never the port's timing,
  which a GOP mode change has no reason to touch.

  @retval TRUE   The window was as expected.
  @retval FALSE  It was not, and has been set again.
**/
BOOLEAN
Vop2CheckWindow (
    IN CONST CHAR8              *Tag,
    IN EFI_PHYSICAL_ADDRESS     FrameBufferBase,
    IN UINT32                   Width,
    IN UINT32                   Height,
    IN UINT32                   Port
    )
{
    UINT32 Size;
    UINT32 MstCtl;

    Size   = ((Height - 1) << 16) | (Width - 1);
    MstCtl = MmioRead32 (VOP2_ESMART_REGION0_MST_CTL (0));

    Vop2LogScanout (Tag, Port);

    if ((MmioRead32 (VOP2_ESMART_REGION0_MST_YRGB (0)) == (UINT32)FrameBufferBase) &&
        (MmioRead32 (VOP2_ESMART_REGION0_VIR (0)) == Width) &&
        (MmioRead32 (VOP2_ESMART_REGION0_ACT_INFO (0)) == Size) &&
        (MmioRead32 (VOP2_ESMART_REGION0_DSP_INFO (0)) == Size) &&
        (MmioRead32 (VOP2_ESMART_REGION0_DSP_OFFSET (0)) == 0) &&
        ((MstCtl & VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_MASK) == VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_ARGB8888) &&
        ((MstCtl & VOP2_ESMART_REGION0_MST_CTL_MST_ENABLE) != 0))
    {
        DEBUG ((DEBUG_INFO, "VOP2 %a: window is %ux%u, stride %u bytes, at 0x%lx, offset 0: as expected\n",
                Tag, Width, Height, Width * 4, FrameBufferBase));
        return TRUE;
    }

    DEBUG ((DEBUG_ERROR, "VOP2 %a: window is NOT %ux%u stride %u at 0x%lx offset 0; set again\n",
            Tag, Width, Height, Width * 4, FrameBufferBase));

    MmioWrite32 (VOP2_ESMART_REGION0_VIR (0), Width);
    MmioWrite32 (VOP2_ESMART_REGION0_MST_YRGB (0), (UINT32)FrameBufferBase);
    MmioWrite32 (VOP2_ESMART_REGION0_ACT_INFO (0), Size);
    MmioWrite32 (VOP2_ESMART_REGION0_DSP_INFO (0), Size);
    MmioWrite32 (VOP2_ESMART_REGION0_DSP_OFFSET (0), 0);
    MmioAndThenOr32 (VOP2_ESMART_REGION0_MST_CTL (0),
                     ~VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_MASK,
                     VOP2_ESMART_REGION0_MST_CTL_DATA_FMT_ARGB8888 | VOP2_ESMART_REGION0_MST_CTL_MST_ENABLE);
    MmioWrite32 (VOP2_SYS_REG_CFG_DONE,
                 VOP2_SYS_REG_CFG_DONE_SW_GLOBAL_REGDONE_EN |
                 (VOP2_SYS_REG_CFG_DONE_REG_LOAD_GLOBAL0_EN << Port));

    Vop2LogScanout (Tag, Port);
    return FALSE;
}

/*
 * Video port interrupts (mainline rockchip_drm_vop2.h): RK3568_VP_INT_CLR
 * and RK3568_VP_INT_RAW_STATUS, 0x10 apart per port; VP_INT_DSP_HOLD_VALID
 * is raised when a standby the port was given has taken effect.
 */
#define VOP2_PORTn_INTR_CLR(n)          (VOP2_PORT0_INTR_CLR + (n) * 0x10)
#define VOP2_PORTn_INTR_RAW_STATUS(n)   (VOP2_PORT0_INTR_RAW_STATUS + (n) * 0x10)
#define VOP2_PORT_INTR_DSP_HOLD_VALID   BIT6
#define VOP2_DSP_HOLD_TIMEOUT_US        50000
#define VOP2_DSP_HOLD_POLL_US           100

BOOLEAN
Vop2Stop (
    IN UINT32 Port
    )
{
    UINT32 Waited;
    BOOLEAN Held;

    ASSERT (Port <= 2);

    Vop2LogScanout ("stop (before)", Port);

    /*
     * 1. Esmart0, the only window this driver uses, off.  Window
     *    registers are shadowed: the config done below latches it.
     */
    MmioAnd32 (VOP2_ESMART_REGION0_MST_CTL (0), ~VOP2_ESMART_REGION0_MST_CTL_MST_ENABLE);

    /*
     * 2. The port to standby, as vop2_crtc_atomic_disable () writes it:
     *    the whole register, STANDBY alone.  It takes effect at the end of
     *    the current frame, which DSP_HOLD_VALID reports in the raw status
     *    (no interrupt enable needed); cleared before and after.
     */
    MmioWrite32 (VOP2_PORTn_INTR_CLR (Port), (VOP2_PORT_INTR_DSP_HOLD_VALID << 16) | VOP2_PORT_INTR_DSP_HOLD_VALID);
    MmioWrite32 (VOP2_POSTn_DSP_CTRL (Port), VOP2_POSTn_DSP_CTRL_VOP_STANDBY_EN_IMD);
    MmioWrite32 (VOP2_SYS_REG_CFG_DONE,
                 VOP2_SYS_REG_CFG_DONE_SW_GLOBAL_REGDONE_EN |
                 (VOP2_SYS_REG_CFG_DONE_REG_LOAD_GLOBAL0_EN << Port));

    Held = FALSE;
    for (Waited = 0; Waited < VOP2_DSP_HOLD_TIMEOUT_US; Waited += VOP2_DSP_HOLD_POLL_US) {
        if ((MmioRead32 (VOP2_PORTn_INTR_RAW_STATUS (Port)) & VOP2_PORT_INTR_DSP_HOLD_VALID) != 0) {
            Held = TRUE;
            break;
        }
        MicroSecondDelay (VOP2_DSP_HOLD_POLL_US);
    }

    MmioWrite32 (VOP2_PORTn_INTR_CLR (Port), (VOP2_PORT_INTR_DSP_HOLD_VALID << 16) | VOP2_PORT_INTR_DSP_HOLD_VALID);

    DEBUG ((Held ? DEBUG_INFO : DEBUG_ERROR, "Vop2Stop(): VP%u standby %a after %u us\n",
            Port, Held ? "confirmed" : "NOT confirmed", Waited));
    Vop2LogScanout ("stop (after)", Port);

    return Held;
}
