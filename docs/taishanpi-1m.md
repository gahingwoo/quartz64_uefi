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

## USB disk mode

Device Manager > USB Disk Mode shows the eMMC or an SD card to a PC as a USB
disk, for writing or copying an OS image with any tool, over the USB-C port
at USB 2 speed. **Not run on a board yet.**

The same port powers the board. Connect it to the PC before you switch on,
and do not unplug it while the mode runs: the board goes off. A weak PC port
may not power the board; then use the external power connector, and read
LCKFB's warning about using both at once first. Eject the disk on the PC when
you are done; the board restarts. Writing to the eMMC can erase everything on
it, the firmware included.

## Windows 11

23H2 (22631) and 24H2 install from the
[woa-rockchip](https://github.com/gahingwoo/woa-rockchip/blob/main/docs/boards/tspi1m-windows.md)
deploy stick. Touch, backlight, Ethernet, Wi-Fi, speaker, power key and the
USB-A port work, and the GPU with wddm-mali. In setup, first set **System Table
Selection** to **ACPI + Devicetree** (Windows does not start with the default,
**Devicetree**) and **Limit for Max (MHz)** under **CPU Clock** to 1416: Windows
has no frequency scaling here, and at 1992 MHz a board without a heatsink can get
too hot and restart. Maskrom Studio sets both when it installs Windows.

![Windows 11 on the TaishanPi 1M screen](images/taishanpi-1m-windows.png)

The Mali-G52 runs under Windows with the
[wddm-mali](https://github.com/gahingwoo/wddm-mali) driver (D3D feature
level 10.1). Turn the desktop to landscape in Display settings. The 3.1in
screen and HDMI work as two displays (firmware v2.3-tspi1m.4 or later). Use
[woa-rockchip](https://github.com/gahingwoo/woa-rockchip/releases/latest) 0.8.1
or later: it fixes security problems in the GPU driver of 0.7.0 and 0.8.0.

![Task Manager with the Mali-G52](images/taishanpi-1m-windows-gpu.png)

## 40-pin header under Windows

**Platform Configuration > 40-pin header** has three options for Windows
applications, all off by default and experimental. Turn on what you need,
save and restart. ACPI mode only; Linux is not affected.

| Option | Header pins |
|---|---|
| 40-pin UART | 8 (TX), 10 (RX): `UART3` |
| 40-pin GPIO/I2C/SPI for apps | I2C2 on 3 and 5, I2C3 on 27 and 28, SPI3 on 19, 21, 23 and 24, the other signal pins as GPIO |
| 40-pin PWM | 12, 32, 33, 35: PWM14, PWM15, PWM8, PWM9 |

The pins are 3.3 V. Drivers, pin numbers and examples:
[woa-rockchip docs/pin40.md](https://github.com/gahingwoo/woa-rockchip/blob/main/docs/pin40.md).

## Armbian

Choose **Armbian (U-Boot)** in the Boot Manager, or set **RK356x
Platform Configuration > Default Boot** to it: the firmware then starts Armbian with
Armbian's own U-Boot, so the overlays in `armbianEnv.txt` apply (the
expansion board's Ethernet, the 3.1in screen). Tested with Armbian edge
7.3.8 on the eMMC next to the firmware. Where the firmware finds Armbian's
U-Boot, and what not to run in Armbian: [ARMBIAN-ONCE.md](ARMBIAN-ONCE.md).
