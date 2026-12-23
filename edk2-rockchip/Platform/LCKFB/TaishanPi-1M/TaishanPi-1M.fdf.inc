#
# Copyright (c) 2021, Jared McNeill <jmcneill@invisible.ca>
# Copyright (c) 2023, Dang Huynh <danct12@disroot.org>
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
#

#
# Board specific initialization
#
INF Platform/LCKFB/TaishanPi-1M/Drivers/BoardInitDxe/BoardInitDxe.inf

#
# DSI screen touch, as keys and a pointer, and the on-screen keyboard
#
INF Platform/LCKFB/TaishanPi-1M/Drivers/TouchKeysDxe/TouchKeysDxe.inf
!if $(OSK_ENABLE) == TRUE
INF ExtrasPkg/Drivers/OnScreenKeyboardDxe/OnScreenKeyboardDxe.inf
!endif

#
# USB disk mode: the eMMC or an SD card as a USB disk for a PC
#
!if $(USB_DISK_ENABLE) == TRUE
INF ExtrasPkg/Drivers/UsbDiskModeDxe/UsbDiskModeDxe.inf
!endif

#
# Glyphs for the Simplified Chinese setup UI
#
!if $(ZH_HANS_ENABLE) == TRUE
INF ExtrasPkg/Drivers/ZhHansFontDxe/ZhHansFontDxe.inf
!endif

#
# Screenshots (Ctrl+Alt+F12, F12 on serial, the keyboard's camera key)
#
INF Silicon/Rockchip/Rk356x/Drivers/ScreenshotDxe/ScreenshotDxe.inf

#
# USB mice: with one, the on-screen keyboard and a cursor appear, and a
# click selects menu entries (patches/0013-0015)
#
INF MdeModulePkg/Bus/Usb/UsbMouseDxe/UsbMouseDxe.inf
INF MdeModulePkg/Bus/Usb/UsbMouseAbsolutePointerDxe/UsbMouseAbsolutePointerDxe.inf

#
# Devicetree support
#
INF Platform/Rockchip/Rk356x/Drivers/FdtDxe/FdtDxe.inf

#
# ACPI Support
#
INF MdeModulePkg/Universal/Acpi/AcpiTableDxe/AcpiTableDxe.inf
INF MdeModulePkg/Universal/Acpi/BootGraphicsResourceTableDxe/BootGraphicsResourceTableDxe.inf
INF Platform/Rockchip/Rk356x/Drivers/PlatformAcpiDxe/PlatformAcpiDxe.inf
INF RuleOverride = ACPITABLE Platform/Rockchip/Rk356x/AcpiTables/$(PLATFORM_NAME).inf

#
# SMBIOS Support
#
INF Platform/Rockchip/Rk356x/Drivers/PlatformSmbiosDxe/PlatformSmbiosDxe.inf
INF MdeModulePkg/Universal/SmbiosDxe/SmbiosDxe.inf

#
# JLCLab logo (splash screen), as on the TaishanPi 3M
#
INF Platform/LCKFB/TaishanPi-1M/Drivers/LogoDxe/LogoDxe.inf

#
# Address 0 reads as zeros at boot time. It is TF-A's reserved memory, and
# Ventoy's ISO file system drivers read through a NULL pointer when they
# mount a volume; see NullPageDxe.c.
#
INF Silicon/Rockchip/Rk356x/Drivers/NullPageDxe/NullPageDxe.inf

#
# UDF: the file system of Windows install ISOs and of UDF DVDs. PartitionDxe
# already finds UDF volumes (next to El Torito); without this driver nothing
# mounts them, so on a Ventoy disk only Ventoy's own udf_aa64.efi could.
#
INF MdeModulePkg/Universal/Disk/UdfDxe/UdfDxe.inf

#
# "Armbian (U-Boot)": boot Armbian's own U-Boot once (docs/ARMBIAN-ONCE.md)
#
INF Silicon/Rockchip/Rk356x/Applications/ArmbianOnce/ArmbianOnce.inf
