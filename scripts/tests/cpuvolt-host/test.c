/** @file
  The CPU voltage code (Tsc4525CpuVoltageLib, compiled unchanged with the
  TaishanPi 1M's PCDs) against a made-up TCS4525, on the host.

  Every start voltage the chip can have, to every clock of the table: the chip
  must end at the voltage of the table and never above 1.15 V. With a mask of
  6 bits, as once, going from 1150 mV to the voltage of 1200 MHz gave 1225 mV.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <stdio.h>
#include "CpuVoltageLib.c"

/* TCS4525: 7 bits of selector, 600 mV and 6.25 mV a step; bit 7 is on/off. */
#define CHIP_MASK  0x7f
#define CHIP_UV(Reg)  (600000 + ((Reg) & CHIP_MASK) * 6250)
#define MAX_UV        1150000

static UINT8  mReg[256];
static UINTN  mStalled;

EFI_STATUS I2cRead (EFI_PHYSICAL_ADDRESS Base, UINT8 Addr, UINT8 *Reg, UINT8 RegLen, UINT8 *Buf, UINT8 Len) {
  *Buf = mReg[*Reg];
  return EFI_SUCCESS;
}
EFI_STATUS I2cWrite (EFI_PHYSICAL_ADDRESS Base, UINT8 Addr, UINT8 *Reg, UINT8 RegLen, UINT8 *Buf, UINT8 Len) {
  mReg[*Reg] = *Buf;
  return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI Stall (UINTN Us) { mStalled = Us; return EFI_SUCCESS; }
static EFI_BOOT_SERVICES  mBs = { .Stall = Stall };
EFI_BOOT_SERVICES         *gBS = &mBs;

int main (void) {
  int  Bad = 0, Cases = 0;

  for (UINTN i = 0; mCpuVoltageOpp[i].Hz; i++) {
    for (UINT32 Start = 0; Start <= CHIP_MASK; Start++) {
      mReg[VSEL_REG] = VSEL_BUCK_EN | Start;
      EFI_STATUS  Status = CpuVoltageSet (mCpuVoltageOpp[i].Hz);
      UINT32      Uv     = CHIP_UV (mReg[VSEL_REG]);
      Cases++;
      if (Status != EFI_SUCCESS || Uv != mCpuVoltageOpp[i].UVol || Uv > MAX_UV || !(mReg[VSEL_REG] & VSEL_BUCK_EN)) {
        if (Bad++ < 5) {
          printf ("FAIL %lu MHz from %u uV: the chip gives %u uV, wanted %lu uV\n", (unsigned long)(mCpuVoltageOpp[i].Hz / 1000000),
                  CHIP_UV (Start), Uv, (unsigned long)mCpuVoltageOpp[i].UVol);
        }
      }
    }
  }
  if (CpuVoltageSet (3000000000ULL) != EFI_UNSUPPORTED) {
    printf ("FAIL a clock above the table is not refused\n");
    Bad++;
  }
  printf ("%d cases, %d wrong\n", Cases, Bad);
  return Bad != 0;
}
