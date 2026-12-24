## @file
#  The TaishanPi 1M's boot manager in QEMU's "virt" machine: the start list
#  with the setup page behind it, Armbian's U-Boot, and the patches to EDK2.
#  For scripts/tests/qemu-boot; never for a board.
#
#  QemuTestPkg and ExtrasPkg are in edk2-extras.
#
#  Copyright (c) 2026, Jiaxing Hu <gahing@gahingwoo.com>
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  PLATFORM_NAME                  = QemuTest
  PLATFORM_GUID                  = 3e8f0a52-7d1c-4b69-8c25-f6a1d90b47e3
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/QemuTest
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE|NOOPT
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/QemuTest/QemuTest.fdf

!include ArmVirtPkg/ArmVirtQemu.dsc
!include QemuTestPkg/QemuTest.dsc.inc

[Defines]
  PLATFORM_NAME                  = QemuTest
  PLATFORM_GUID                  = 3e8f0a52-7d1c-4b69-8c25-f6a1d90b47e3
  OUTPUT_DIRECTORY               = Build/QemuTest
  FLASH_DEFINITION               = Platform/QemuTest/QemuTest.fdf

[LibraryClasses.common]
  AcpiLib|EmbeddedPkg/Library/AcpiLib/AcpiLib.inf
  ArmbianOnceLib|Silicon/Rockchip/Rk356x/Library/ArmbianOnceLib/ArmbianOnceLib.inf
  I2cLib|Platform/QemuTest/Library/I2cLibTouch/I2cLibTouch.inf
  BootEntryLib|ExtrasPkg/Library/BootEntryLib/BootEntryLib.inf
  PlatformBootManagerLib|Platform/Rockchip/Rk356x/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf
  SystemListLib|ExtrasPkg/Library/SystemListLib/SystemListLib.inf
  SystemPickerLib|ExtrasPkg/Library/SystemPickerLib/SystemPickerLib.inf

#
# The values are those of TaishanPi-1M.dsc.
#
[PcdsFeatureFlag.common]
  gRk356xTokenSpaceGuid.PcdGpuAcpiPowerOn|TRUE
  gRk356xTokenSpaceGuid.PcdSystemPickerEnable|TRUE

[PcdsFixedAtBuild.common]
  gRk356xTokenSpaceGuid.PcdPlatformName|"QEMU test"
  gRk356xTokenSpaceGuid.PcdArmbianOnceEnable|TRUE
  gRk356xTokenSpaceGuid.PcdDsiPanelRotation|270
  # No such register in this machine: no overheat notice
  gRk356xTokenSpaceGuid.PcdTsadcTshutTemp|0

[PcdsDynamicDefault.common]
  gRk356xTokenSpaceGuid.PcdAcpiGpuHideOnce|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|0

[PcdsDynamicHii.common.DEFAULT]
  gEfiMdeModulePkgTokenSpaceGuid.PcdBootDiscoveryPolicy|L"BootDiscoveryPolicy"|gBootDiscoveryPolicyMgrFormsetGuid|0x0|2
  gRk356xTokenSpaceGuid.PcdSystemTableMode|L"SystemTableMode"|gConfigDxeFormSetGuid|0x0|1
  gRk356xTokenSpaceGuid.PcdAcpiGpu|L"AcpiGpu"|gConfigDxeFormSetGuid|0x0|1

[Components.common]
  Platform/QemuTest/Drivers/QemuBoardDxe/QemuBoardDxe.inf
  ExtrasPkg/Drivers/OnScreenKeyboardDxe/OnScreenKeyboardDxe.inf
  ExtrasPkg/Drivers/ZhHansFontDxe/ZhHansFontDxe.inf
  Platform/LCKFB/TaishanPi-1M/Drivers/TouchKeysDxe/TouchKeysDxe.inf

  # What connects the disks before the start list looks at them
  MdeModulePkg/Universal/BootManagerPolicyDxe/BootManagerPolicyDxe.inf

  Silicon/Rockchip/Rk356x/Applications/ArmbianOnce/ArmbianOnce.inf
  Silicon/Rockchip/Rk356x/Applications/FullReset/FullReset.inf
  Silicon/Rockchip/Rk356x/Applications/MaskromReset/MaskromReset.inf

  #
  # A component listed again replaces the one of ArmVirtQemu.dsc.
  #
  # QemuBoardDxe has ramfb: with no fw_cfg this driver finds no screen.
  OvmfPkg/QemuRamfbDxe/QemuRamfbDxe.inf {
    <LibraryClasses>
      QemuFwCfgLib|OvmfPkg/Library/QemuFwCfgLib/QemuFwCfgLibNull.inf
  }
  MdeModulePkg/Application/UiApp/UiApp.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/DeviceManagerUiLib/DeviceManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootManagerUiLib/BootManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootMaintenanceManagerUiLib/BootMaintenanceManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootDiscoveryPolicyUiLib/BootDiscoveryPolicyUiLib.inf
  }
