# JLCLab (LCKFB) TaishanPi 1M

RK3566, 2 GB RAM, 16 GB eMMC, 3.1in DSI screen (480x800, portrait).

## Install

Download `TAISHANPI-1M_EFI.img.gz` from the
[releases](https://github.com/gahingwoo/quartz64_uefi/releases) and write it
to the eMMC with [EDK2 Webflash](https://flash.gahingwoo.com) or
[Maskrom Studio](https://github.com/gahingwoo/maskrom-studio), or to an SD
card from sector 0. The board boots the eMMC first.

## Setup

The 3.1in screen shows the firmware in landscape, in English or Simplified
Chinese. Touch works: tap to select, drag to move the cursor, a two-finger
hold opens the on-screen keyboard.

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
USB-A port work, and the GPU with wddm-mali. Set **CPU Clock** to 1416 MHz in setup first: Windows has no
frequency scaling here.

![Windows 11 on the TaishanPi 1M screen](images/taishanpi-1m-windows.png)

The Mali-G52 runs under Windows with the
[wddm-mali](https://github.com/gahingwoo/wddm-mali) driver (D3D feature
level 10.1). Turn the desktop to landscape in Display settings. The 3.1in
screen and HDMI work as two displays (woa-rockchip 0.7.0).

![Task Manager with the Mali-G52](images/taishanpi-1m-windows-gpu.png)

## Armbian

Choose **Armbian (U-Boot)** in the Boot Manager, or set **Platform
Configuration > Default boot** to it: the firmware then starts Armbian with
Armbian's own U-Boot, so the overlays in `armbianEnv.txt` apply (the
expansion board's Ethernet, the 3.1in screen). Tested with Armbian edge
7.3.8 on the eMMC next to the firmware. Where the firmware finds Armbian's
U-Boot, and what not to run in Armbian: [ARMBIAN-ONCE.md](ARMBIAN-ONCE.md).
