/** @file
*  RK356x Arm Mali-G52 2EE (Bifrost, job manager), for the Windows driver
*  (gahingwoo/wddm-mali-g52, branch rk3566). In ACPI mode PlatformAcpiDxe
*  (Gpu.c) powers PD_GPU and sets the GPU clock on boards that set
*  PcdGpuAcpiPowerOn.
*
*  From rk356x-base.dtsi: gpu@fde60000, reg size 0x4000, interrupts
*  GIC_SPI 40 "job", 41 "mmu", 39 "gpu" = GSIV 72, 73, 71; clocks
*  SCMI_CLK_GPU (set by TF-A through SCMI) and CLK_GPU; power domain
*  RK3568_PD_GPU. The resources are in the order the RK3576 table uses
*  (job, MMU, GPU).
*
*  The HID is RKCP6402, not the RK3576's RKCP7402: maliwddm writes the
*  RK3576's VOP2, HDMI and CRU at fixed physical addresses (0x27xxxxxx),
*  which on the RK3566 are DRAM. Its RK356x path reads the SoC from this
*  HID and runs none of the RK3576 code here. No PRP0001: an
*  ACPI Linux has no clocks or power domains to give panfrost.
*
*  Display (maliwddm's RK3566 path, branch rk3566-display): the driver
*  maps the RK3568 VOP2 (0xFE040000, its IOMMU at +0x3E00/+0x3F00),
*  dw-hdmi (0xFE0A0000), CRU, PMUCRU and SYS_GRF at their mainline
*  addresses by this HID, as the RK3576 driver does by its own; nothing
*  more is needed here. On a DSI boot DisplayDxe leaves HDMI's clocks,
*  pins and HPD sensing on (DwHdmiPrepareForOs) and VP0 free.
*
*  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
*
*  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

Device (GPU0) {
    Name (_HID, "RKCP6402")
    Name (_UID, 0)
    Name (_CCA, 0)
    Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0xFDE60000, 0x4000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 72 }  // job
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 73 }  // MMU
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 71 }  // GPU
    })
    Method (_STA) { Return (0xF) }
}
