/** @file
 *
 *  Power up the RK356x Mali-G52 2EE in ACPI mode, so an OS driver that has
 *  no clock or power-domain framework (Windows, wddm-mali-g52's RK3566
 *  port, GPU0 = RKCP6402 in Gpu.asl) finds it ready. The RK3576 firmware
 *  does the same in RK3576Dxe/Gpu.c.
 *
 *  Everything is mainline Linux's:
 *    PD_GPU            pm-domains.c, rk3568_pmu and
 *                      DOMAIN_RK3568("gpu", BIT(0), BIT(1), false, false):
 *                      PWR 0xa0 bit 0, STATUS 0x98 bit 0, REQ 0x50 bit 1,
 *                      ACK 0x60 bit 1, IDLE 0x68 bit 1; the order of
 *                      rockchip_pd_power(): clocks on, power on, then leave
 *                      bus idle
 *    clocks            clk-rk3568.c: clk_gpu_src CLKGATE_CON(2) bit 0,
 *                      clk_gpu CLKGATE_CON(2) bit 3 (rk356x-base.dtsi
 *                      gpu "bus" clock); CLKSEL_CON(6) is read only there
 *    GPU core clock    SCMI clock 1 (SCMI_CLK_GPU, rk356x-base.dtsi), owned
 *                      by TF-A, as Linux sets it
 *    rate              rk3566.dtsi gpu_opp_table: the highest operating
 *                      point whose lowest opp-microvolt vdd_gpu already
 *                      meets, at most 600 MHz
 *    vdd_gpu           RK809 DCDC_REG2 (rk3566-lckfb-tspi.dts), read only:
 *                      rk808-regulator.c, ON_VSEL 0xbe mask 0x7f, 0.5 V +
 *                      12.5 mV per step up to 1.5 V; enable 0xb1 bit 1
 *
 *  Nothing writes the regulator. A board whose vdd_gpu is not RK809 or
 *  RK817 DCDC2 on I2C0 at 0x20 must not set PcdGpuAcpiPowerOn.
 *
 *  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Library/DebugLib.h>
#include <Library/I2cLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/ArmScmiClockProtocol.h>

#include <IndustryStandard/Rk356x.h>

#include "Gpu.h"

#define PMU_GPU_PWR             (PMU_BASE + 0x00A0)   /* bit 0: PD_GPU off; write mask in [31:16] */
#define PMU_GPU_STATUS          (PMU_BASE + 0x0098)   /* bit 0: PD_GPU off */
#define PMU_GPU_REQ             (PMU_BASE + 0x0050)   /* bit 1: GPU bus idle request */
#define PMU_GPU_ACK             (PMU_BASE + 0x0060)
#define PMU_GPU_IDLE            (PMU_BASE + 0x0068)
#define PMU_GPU_PWR_BIT         BIT0
#define PMU_GPU_BUS_BIT         BIT1

#define CRU_CLKGATE_CON2        (CRU_BASE + 0x0300 + 2 * 4)
#define CRU_GPU_GATES           (BIT0 | BIT3)         /* clk_gpu_src, clk_gpu */
#define CRU_CLKSEL_CON6         (CRU_BASE + 0x0100 + 6 * 4)

#define GPU_BASE                0xFDE60000UL
#define GPU_ID                  (GPU_BASE + 0x0000)
#define GPU_SHADER_PRESENT_LO   (GPU_BASE + 0x0100)
#define GPU_L2_PRESENT_LO       (GPU_BASE + 0x0120)

#define SCMI_CLK_GPU            1

#define PMIC_I2C_ADDR           0x20
#define PMIC_CHIP_NAME          0xed
#define PMIC_POWER_EN0          0xb1                  /* DCDC1..4, enable bits [3:0] */
#define PMIC_BUCK2_ON_VSEL      0xbe
#define PMIC_BUCK_VSEL_MASK     0x7f

/* rk3566.dtsi gpu_opp_table: MHz, the lowest opp-microvolt. */
STATIC CONST struct {
  UINT32    Mhz;
  UINT32    MinUv;
} mGpuOpp[] = {
  { 200, 850000 }, { 300, 850000 }, { 400, 850000 },
  { 600, 900000 }, { 700, 950000 }, { 800, 1000000 },
};

#define GPU_MAX_MHZ  600

STATIC
BOOLEAN
PollBits (
  IN UINTN   Address,
  IN UINT32  Mask,
  IN UINT32  Want
  )
{
  UINTN  Retry;

  for (Retry = 0; Retry < 1000; Retry++) {
    if ((MmioRead32 (Address) & Mask) == Want) {
      return TRUE;
    }

    MicroSecondDelay (100);
  }

  return FALSE;
}

STATIC
EFI_STATUS
PmicRead (
  IN  UINT8  Register,
  OUT UINT8  *Value
  )
{
  return I2cRead (I2C0_BASE, PMIC_I2C_ADDR, &Register, sizeof (Register), Value, sizeof (*Value));
}

/*
 * vdd_gpu in microvolts, 0 when it cannot be read, or when DCDC2 is off.
 */
STATIC
UINT32
GpuRailUv (
  VOID
  )
{
  UINT8  Name;
  UINT8  Enable;
  UINT8  Sel;

  if (EFI_ERROR (PmicRead (PMIC_CHIP_NAME, &Name)) ||
      EFI_ERROR (PmicRead (PMIC_POWER_EN0, &Enable)) ||
      EFI_ERROR (PmicRead (PMIC_BUCK2_ON_VSEL, &Sel)))
  {
    DEBUG ((DEBUG_WARN, "GPU: RK809 not readable on I2C0\n"));
    return 0;
  }

  /* The chip name's high byte: 0x80 for an RK809, 0x81 for an RK817. */
  if ((Name != 0x80) && (Name != 0x81)) {
    DEBUG ((DEBUG_WARN, "GPU: PMIC chip name 0x%02x, not an RK809/RK817\n", Name));
    return 0;
  }

  if ((Enable & BIT1) == 0) {
    DEBUG ((DEBUG_ERROR, "GPU: vdd_gpu (DCDC2) is off (POWER_EN0=0x%02x)\n", Enable));
    return 0;
  }

  Sel &= PMIC_BUCK_VSEL_MASK;
  if (Sel <= 80) {
    return 500000 + Sel * 12500;
  }

  return 1600000 + (Sel - 81) * 100000;
}

STATIC
UINT32
GpuPickMhz (
  IN UINT32  RailUv
  )
{
  UINT32  Mhz;
  UINTN   Index;

  Mhz = mGpuOpp[0].Mhz;
  for (Index = 0; Index < ARRAY_SIZE (mGpuOpp); Index++) {
    if ((mGpuOpp[Index].MinUv <= RailUv) && (mGpuOpp[Index].Mhz <= GPU_MAX_MHZ)) {
      Mhz = mGpuOpp[Index].Mhz;
    }
  }

  return Mhz;
}

STATIC
VOID
GpuSetClock (
  IN UINT32  RailUv
  )
{
  EFI_STATUS           Status;
  SCMI_CLOCK_PROTOCOL  *Clock;
  EFI_GUID             ClockGuid = ARM_SCMI_CLOCK_PROTOCOL_GUID;
  UINT64               Rate;
  UINT32               Mhz;

  Status = gBS->LocateProtocol (&ClockGuid, NULL, (VOID **)&Clock);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GPU: no SCMI clock protocol (%r), clock left as it is\n", Status));
    return;
  }

  Rate = 0;
  Status = Clock->RateGet (Clock, SCMI_CLK_GPU, &Rate);
  DEBUG ((DEBUG_INFO, "GPU: SCMI clock %u was %lu Hz (%r), CLKSEL_CON6=0x%08x\n",
          SCMI_CLK_GPU, Rate, Status, MmioRead32 (CRU_CLKSEL_CON6)));

  Mhz = GpuPickMhz (RailUv);
  Status = Clock->RateSet (Clock, SCMI_CLK_GPU, (UINT64)Mhz * 1000000);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GPU: SCMI rate set to %u MHz failed: %r\n", Mhz, Status));
    return;
  }

  Rate = 0;
  Status = Clock->RateGet (Clock, SCMI_CLK_GPU, &Rate);
  DEBUG ((DEBUG_INFO, "GPU: SCMI clock %u now %lu Hz (%r), asked %u MHz for vdd_gpu %u uV\n",
          SCMI_CLK_GPU, Rate, Status, Mhz, RailUv));
}

VOID
Rk356xGpuPowerOn (
  VOID
  )
{
  UINT32  RailUv;

  RailUv = GpuRailUv ();
  DEBUG ((DEBUG_INFO, "GPU: vdd_gpu %u uV\n", RailUv));
  if (RailUv == 0) {
    /*
     * Without the supply the bus never leaves idle, and a GPU access after
     * that is an SError (as on the RK3576). An unreadable PMIC is treated
     * the same: the domain is left as it is and Windows finds no GPU.
     */
    return;
  }

  MmioWrite32 (CRU_CLKGATE_CON2, (CRU_GPU_GATES << 16) | 0);

  if ((MmioRead32 (PMU_GPU_STATUS) & PMU_GPU_PWR_BIT) != 0) {
    MmioWrite32 (PMU_GPU_PWR, (PMU_GPU_PWR_BIT << 16) | 0);
    if (!PollBits (PMU_GPU_STATUS, PMU_GPU_PWR_BIT, 0)) {
      DEBUG ((DEBUG_ERROR, "GPU: PD_GPU did not power up (STATUS=0x%08x)\n", MmioRead32 (PMU_GPU_STATUS)));
      return;
    }
  }

  MmioWrite32 (PMU_GPU_REQ, (PMU_GPU_BUS_BIT << 16) | 0);
  if (!PollBits (PMU_GPU_ACK, PMU_GPU_BUS_BIT, 0) || !PollBits (PMU_GPU_IDLE, PMU_GPU_BUS_BIT, 0)) {
    DEBUG ((DEBUG_ERROR, "GPU: bus did not leave idle (ACK=0x%08x IDLE=0x%08x)\n",
            MmioRead32 (PMU_GPU_ACK), MmioRead32 (PMU_GPU_IDLE)));
    return;
  }

  GpuSetClock (RailUv);

  /* Safe to touch the GPU only now. */
  DEBUG ((DEBUG_ERROR, "GPU: powered, GPU_ID=0x%08x SHADER_PRESENT=0x%x L2_PRESENT=0x%x\n",
          MmioRead32 (GPU_ID), MmioRead32 (GPU_SHADER_PRESENT_LO), MmioRead32 (GPU_L2_PRESENT_LO)));
}
