# @file
#
#  Copyright (c) 2011 - 2020, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2021, Intel Corporation. All rights reserved.
#  Copyright (c) 2017 - 2021, Andrei Warkentin <andrey.warkentin@gmail.com>
#  Copyright (C) 2021, Jared McNeill <jmcneill@invisible.ca>
#  Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
#
##

[Defines]
  PLATFORM_NAME                  = TaishanPi-1M
  PLATFORM_GUID                  = E024FE65-553C-4799-BEA6-7DCCD2F3357F
  PLATFORM_VERSION               = 1.0
  DSC_SPECIFICATION              = 0x0001001A
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE|NOOPT
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/Rockchip/Rk356x/Rk356x.fdf
  BOARD_DXE_FV_COMPONENTS        = Platform/LCKFB/TaishanPi-1M/TaishanPi-1M.fdf.inc

  #
  # Defines for default states.  These can be changed on the command line.
  # -D FLAG=VALUE
  #
  DEFINE DEBUG_PRINT_ERROR_LEVEL = 0x8000004F

  #
  # Board-independent extras from edk2-extras (ExtrasPkg, a submodule on
  # PACKAGES_PATH): the on-screen keyboard and the glyphs for the
  # Simplified Chinese setup UI
  #
!ifndef OSK_ENABLE
  DEFINE OSK_ENABLE              = TRUE
!endif
  # and Device Manager > USB Disk Mode, which shows the eMMC or an SD card to
  # a PC as a USB disk over the USB-C port. Off in releases until it has a USB
  # ID of its own (1209:ED2D is asked for in
  # https://github.com/pidcodes/pidcodes.github.com/pull/1490): its test ID,
  # 1209:0001, must not be given to others. USB_DISK=1 make sdcard turns it on.
!ifndef USB_DISK_ENABLE
  DEFINE USB_DISK_ENABLE         = FALSE
!endif
!ifndef ZH_HANS_ENABLE
  DEFINE ZH_HANS_ENABLE          = TRUE
!endif

!include MdePkg/MdeLibs.dsc.inc
!include ../../Rockchip/Rk356x/Rk356x.dsc.inc

[LibraryClasses.common]
  #
  # The 3.1 inch MIPI DSI screen on DSI1, found through its touch controller
  #
  DsiPanelLib|Platform/LCKFB/TaishanPi-1M/Library/DsiPanelLib/TaishanPi1mDsiPanelLib.inf

[Components.common]
  Platform/LCKFB/TaishanPi-1M/Drivers/BoardInitDxe/BoardInitDxe.inf
  Platform/LCKFB/TaishanPi-1M/Drivers/TouchKeysDxe/TouchKeysDxe.inf
!if $(OSK_ENABLE) == TRUE
  ExtrasPkg/Drivers/OnScreenKeyboardDxe/OnScreenKeyboardDxe.inf
!endif
!if $(ZH_HANS_ENABLE) == TRUE
  ExtrasPkg/Drivers/ZhHansFontDxe/ZhHansFontDxe.inf
!endif
!if $(USB_DISK_ENABLE) == TRUE
  ExtrasPkg/Drivers/UsbDiskModeDxe/UsbDiskModeDxe.inf {
    <PcdsFixedAtBuild>
      # The USB controller's buffers below 4 GiB.
      gEmbeddedTokenSpaceGuid.PcdDmaDeviceOffset|0x00000000
      gEmbeddedTokenSpaceGuid.PcdDmaDeviceLimit|0xffffffff
  }
!endif
  Silicon/Rockchip/Rk356x/Drivers/ScreenshotDxe/ScreenshotDxe.inf
  MdeModulePkg/Bus/Usb/UsbMouseDxe/UsbMouseDxe.inf
  MdeModulePkg/Bus/Usb/UsbMouseAbsolutePointerDxe/UsbMouseAbsolutePointerDxe.inf
  Platform/LCKFB/TaishanPi-1M/Drivers/LogoDxe/LogoDxe.inf

  # UDF: Windows install ISOs and UDF DVDs (PartitionDxe finds the volumes)
  MdeModulePkg/Universal/Disk/UdfDxe/UdfDxe.inf

  # "Armbian (U-Boot)": boot Armbian's own U-Boot once (docs/ARMBIAN-ONCE.md)
  Silicon/Rockchip/Rk356x/Applications/ArmbianOnce/ArmbianOnce.inf

  # NULL reads return zeros at boot time (Ventoy's ISO drivers read address 0)
  Silicon/Rockchip/Rk356x/Drivers/NullPageDxe/NullPageDxe.inf

[PcdsFeatureFlag.common]
  #
  # ACPI mode: power the Mali-G52 and set its clock for Windows (GPU0,
  # RKCP6402; PlatformAcpiDxe/Gpu.c). vdd_gpu is RK809 DCDC_REG2 on I2C0.
  #
  gRk356xTokenSpaceGuid.PcdGpuAcpiPowerOn|TRUE

  #
  # The start list, and Boot Settings with the default system
  #
  gRk356xTokenSpaceGuid.PcdSystemPickerEnable|TRUE

[PcdsFixedAtBuild.common]
  #
  # Platform identification
  #
  gRk356xTokenSpaceGuid.PcdPlatformName|"LCKFB TaishanPi 1M"
  gRk356xTokenSpaceGuid.PcdCpuName|"Rockchip RK3566 (Cortex-A55)"
  gRk356xTokenSpaceGuid.PcdPlatformVendorName|"LCKFB"
  gRk356xTokenSpaceGuid.PcdFamilyName|"TaishanPi"
  gRk356xTokenSpaceGuid.PcdProductUrl|"https://wiki.lckfb.com/zh-hans/tspi-rk3566/"
  gRk356xTokenSpaceGuid.PcdMemoryVendorName|"Unknown"

  #
  # The board's DTB (dtb/rk3566-lckfb-tspi.dtb): the file name a DTB
  # override directory on the boot disk is searched for
  #
  gRk356xTokenSpaceGuid.PcdDeviceTreeName|"rk3566-lckfb-tspi"

  #
  # Debug console: UART2 (m0) at 1500000, the speed the vendor loader,
  # U-Boot and the mainline DT (stdout-path = "serial2:1500000n8") all use.
  # 24 MHz / (16 * 1500000) = 1, an exact divisor. Both PCDs are needed:
  # BaseSerialPortLib16550 (SEC/PEI/DEBUG output) programs the divisor
  # from PcdSerialBaudRate, SerialDxe and FdtDxe use PcdUartDefaultBaudRate.
  #
  gEfiMdeModulePkgTokenSpaceGuid.PcdSerialBaudRate|1500000
  gEfiMdePkgTokenSpaceGuid.PcdUartDefaultBaudRate|1500000

  #
  # USB support: OTG port (USB2 only on RK3566), host port (USB3 on
  # MULTI-PHY1) and the two EHCI/OHCI pairs
  #
  gRk356xTokenSpaceGuid.PcdOhc0Status|0xF
  gRk356xTokenSpaceGuid.PcdOhc1Status|0xF
  gRk356xTokenSpaceGuid.PcdEhc0Status|0xF
  gRk356xTokenSpaceGuid.PcdEhc1Status|0xF
  gRk356xTokenSpaceGuid.PcdXhc0Status|0xF
  gRk356xTokenSpaceGuid.PcdXhc1Status|0xF
!if $(USB_DISK_ENABLE) == TRUE
  gRk356xTokenSpaceGuid.PcdUsbDiskMode|TRUE
  gRk356xTokenSpaceGuid.PcdUsbDiskBoardId|0x35660001
!endif

  #
  # PCI: the board has no PCIe slot. The reset GPIO is left unset so
  # Rk356xPciHostBridgeLib does not touch the controller. The window is
  # still described because the shared ACPI tables reference it.
  #
  gEfiMdePkgTokenSpaceGuid.PcdPciExpressBaseAddress|0x0000000300000000
  gArmTokenSpaceGuid.PcdPciBusMin|0
  gArmTokenSpaceGuid.PcdPciBusMax|1
  gArmTokenSpaceGuid.PcdPciMmio32Base|0xF4000000
  gArmTokenSpaceGuid.PcdPciMmio32Size|0x02000000
  gArmTokenSpaceGuid.PcdPciMmio64Base|0x0000000310000000
  gArmTokenSpaceGuid.PcdPciMmio64Size|0x000000002FFF0000
  gArmTokenSpaceGuid.PcdPciIoBase|0x0000
  gArmTokenSpaceGuid.PcdPciIoSize|0x10000
  gEmbeddedTokenSpaceGuid.PcdPrePiCpuIoSize|34
  gEfiMdePkgTokenSpaceGuid.PcdPciIoTranslation|0x000000033FFF0000

  #
  # vdd_cpu is a TCS4525 on I2C0 at 0x1c (the Rk356x.dec defaults: VSEL0,
  # 600 mV + 6.25 mV steps). Its voltage field is 7 bits wide, not the 6 of
  # the FAN53555; mainline fan53555.c gives it 128 steps.
  #
  gRk356xTokenSpaceGuid.PcdCpuVoltageVselMask|0x7F

  #
  # "Limit for Max" in setup, off by default: without a heatsink the board can
  # reach 110 C under load at the SoC's highest rate, and restarts.
  #
  gRk356xTokenSpaceGuid.PcdCpuClockLimitEnabled|TRUE

  #
  # Shut Down switches the RK809 (I2C0 0x20) off itself, as Linux does,
  # before trying PSCI SYSTEM_OFF
  #
  gRk356xTokenSpaceGuid.PcdRk8xxPowerOffI2cAddr|0x20

  #
  # SD card (sdmmc0): vcc3v3_sd is RK809 SWITCH_REG2, there is no PWREN GPIO
  #
  gRk356xTokenSpaceGuid.PcdMshcDxePwrEnUsed|FALSE

  #
  # SDMMC0_DET is wired to the slot's card switch: the mainline tree's
  # &sdmmc0 has neither cd-gpios nor broken-cd, only &sdmmc0_det in its
  # pinctrl (GPIO0_A4 function 1, pull-up), so dw_mmc reads CDETECT.
  # An empty slot is then not probed at all.
  #
  gRk356xTokenSpaceGuid.PcdMshcDxeCardDetect|TRUE

  #
  # Hardware thermal shutdown: the CPU runs up to 1.99 GHz with no fan.
  # 110 C on CPU or GPU resets the SoC through the CRU (not the mainline
  # tree's TSHUT pin to the PMIC: no pin setup to get wrong).
  #
  gRk356xTokenSpaceGuid.PcdTsadcTshutTemp|110000

  #
  # "Armbian (U-Boot)" in the boot manager. The mainline SPL that takes the
  # request (scripts/build-spl.sh) grows the device tree it loads by 8 KiB
  # (fdt_shrink_to_minimum), past the 64 KiB reserved for it by default.
  #
  gRk356xTokenSpaceGuid.PcdArmbianOnceEnable|TRUE
  gRk356xTokenSpaceGuid.PcdFdtSize|0x20000

  #
  # Platform Configuration > 40-pin header: UART, GPIO/I2C/SPI and PWM for
  # Windows applications (PlatformAcpiDxe/Pin40.c), all off by default.
  #
  gRk356xTokenSpaceGuid.PcdPin40Supported|TRUE

  #
  # The DSI screen is a 480 x 800 portrait panel; the firmware's console
  # needs at least 640 x 475, so the picture is turned on its side.
  # 270: the top of the picture is at the panel's left edge (as on the
  # TaishanPi 3M's screen); 90 if it comes out upside down.
  #
  gRk356xTokenSpaceGuid.PcdDsiPanelRotation|270

  #
  # Platform Configuration > Display: the output and the 3.1 inch screen's
  # brightness (its GP7101, see DsiPanelLib)
  #
  gRk356xTokenSpaceGuid.PcdDisplayPageEnabled|1

  #
  # Ethernet: GMAC1 (RGMII, M1 pins) for the port on the bottom expansion
  # board; BoardInitDxe sets it up, GmacPlatformDxe hands it to UEFI's
  # network stack, the DSDT describes it as MAC1 (TaishanPi-1M/Gmac1.asl).
  #
  gRk356xTokenSpaceGuid.PcdMac1Status|0xF

  #
  # Network Stack Configuration defaults, those of the RK3576 boards:
  # IPv6 and HTTP boot off. The board has no Ethernet port of its own,
  # only the expansion board's.
  #
  gRk356xTokenSpaceGuid.PcdNetworkStackEnabledDefault|TRUE
  gRk356xTokenSpaceGuid.PcdNetworkStackIpv4EnabledDefault|TRUE
  gRk356xTokenSpaceGuid.PcdNetworkStackIpv6EnabledDefault|FALSE
  gRk356xTokenSpaceGuid.PcdNetworkStackPxeBootEnabledDefault|TRUE
  gRk356xTokenSpaceGuid.PcdNetworkStackHttpBootEnabledDefault|FALSE

  #
  # Setup defaults that differ from Rk356x.dsc.inc, for the first start and
  # for F9.
  #
  # System Table Selection: Devicetree (2), for Linux. Windows needs ACPI
  # or ACPI + Devicetree, set by hand before it is installed.
  #
  gRk356xTokenSpaceGuid.PcdSystemTableModeDefault|2
  #
  # Force UEFI GOP Display: Auto, on when the 3.1 inch DSI screen is in
  # use, so that Linux started through UEFI keeps a picture on it
  #
  gRk356xTokenSpaceGuid.PcdFdtForceGopDefault|2
  #
  # Touch screen in the OS: Auto, the 3.1 inch screen's touch controller
  # is added to the device tree when the screen is in use
  #
  gRk356xTokenSpaceGuid.PcdFdtDsiTouchDefault|1

!if $(ZH_HANS_ENABLE) == TRUE
  #
  # Setup UI languages: English and Simplified Chinese, chosen with
  # "Select Language" on the front page. The two lists are in the same
  # order: the variable driver keeps Lang in step with PlatformLang by
  # position.
  #
  gEfiMdePkgTokenSpaceGuid.PcdUefiVariableDefaultPlatformLangCodes|"en-US;zh-Hans"
  gEfiMdePkgTokenSpaceGuid.PcdUefiVariableDefaultLangCodes|"engzho"
!endif

[PcdsDynamicHii.common.DEFAULT]
  gRk356xTokenSpaceGuid.PcdCpuClockLimit|L"CpuClockLimit"|gConfigDxeFormSetGuid|0x0|0
