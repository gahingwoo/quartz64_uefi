# JLCLab (LCKFB) TaishanPi 1M

RK3566, 2 GB RAM, 16 GB eMMC, 3.1in DSI screen (480x800, portrait).

## Install

Download `TAISHANPI-1M_EFI.img.gz` from the
[releases](https://github.com/gahingwoo/quartz64_uefi/releases) and write it
to the eMMC with [EDK2 Webflash](https://flash.gahingwoo.com) or
[Maskrom Studio](https://github.com/gahingwoo/maskrom-studio), or to an SD
card from sector 0. The board boots the eMMC first. Writing to the eMMC over
USB needs a Linux or macOS computer for now.

## Setup

The 3.1in screen shows the firmware in landscape, in English or Simplified
Chinese. Touch works: tap to select, drag to move the cursor, a two-finger
hold opens the on-screen keyboard.

What each option does: [English](settings-guide.md),
[简体中文](settings-guide.zh-CN.md).

![Setup front page](images/taishanpi-1m-setup.png)
![RK356x Platform Configuration](images/taishanpi-1m-platform.png)
![Boot Manager](images/taishanpi-1m-boot-manager.png)
![About](images/taishanpi-1m-about.png)

## Windows 11

23H2 (22631) and 24H2 install from the
[woa-rockchip](https://github.com/gahingwoo/woa-rockchip/blob/main/docs/boards/tspi1m-windows.md)
deploy stick. Touch, backlight, Ethernet, Wi-Fi, speaker, power key and the
USB-A port work, and the GPU with wddm-mali. In setup, first set **System Table
Selection** to **ACPI** (Windows does not start with the default,
**Devicetree**) and **CPU Clock** to 1416 MHz (Windows has no frequency
scaling here).

![Windows 11 on the TaishanPi 1M screen](images/taishanpi-1m-windows.png)

The Mali-G52 runs under Windows with the
[wddm-mali](https://github.com/gahingwoo/wddm-mali) driver (D3D feature
level 10.1). Turn the desktop to landscape in Display settings. The 3.1in
screen and HDMI work as two displays (firmware v2.3-tspi1m.4 or later). Use
[woa-rockchip](https://github.com/gahingwoo/woa-rockchip/releases/latest) 0.8.1
or later: it fixes security problems in the GPU driver of 0.7.0 and 0.8.0.

Windows hangs or shows nothing because of the graphics driver: set **RK356x
Platform Configuration > Windows graphics driver** to **Off** (firmware after
v2.3-tspi1m.4). Windows then shows the firmware's picture with its basic
display driver: one screen, one resolution, no 3D, and the screen goes black
but does not switch off. **Off, next start only** does it for one start.

![Task Manager with the Mali-G52](images/taishanpi-1m-windows-gpu.png)

## Armbian

Choose **Armbian (U-Boot)** in the Boot Manager, or set **RK356x
Platform Configuration > Default Boot** to it: the firmware then starts Armbian with
Armbian's own U-Boot, so the overlays in `armbianEnv.txt` apply (the
expansion board's Ethernet, the 3.1in screen). Tested with Armbian edge
7.3.8 on the eMMC next to the firmware. Where the firmware finds Armbian's
U-Boot, and what not to run in Armbian: [ARMBIAN-ONCE.md](ARMBIAN-ONCE.md).
