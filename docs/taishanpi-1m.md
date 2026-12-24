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

What each option does: [English](settings-guide.md),
[简体中文](settings-guide.zh-CN.md).

![Setup front page](images/taishanpi-1m-setup.png)
![RK356x Platform Configuration](images/taishanpi-1m-platform.png)
![Boot Manager](images/taishanpi-1m-boot-manager.png)
![About](images/taishanpi-1m-about.png)

## MaskROM

For writing the firmware from a computer. The USB-C port goes to the computer;
it powers the board too.

- **RECOVERY key** (firmware v2.3-tspi1m.5 or later): hold it, connect the
  USB-C cable, let go when the red LED stops blinking and stays on, after about
  one second. The key works without a working UEFI firmware, a screen or a
  keyboard, as long as the board loader on the eMMC starts.
- **F4** during the boot countdown, or **Reset to MaskROM** in the Boot Manager.
- When none of these work: short the `MSK` pad to `GND`, below the micro HDMI
  port, and connect the cable.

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

Windows hangs or shows nothing because of the graphics driver: set **RK356x
Platform Configuration > Windows graphics driver** to **Off** (firmware after
v2.3-tspi1m.4). Windows then shows the firmware's picture with its basic
display driver: one screen, one resolution, no 3D, and the screen goes black
but does not switch off. **Off, next start only** does it for one start.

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

## Two systems: the start list

With two or more systems the board asks at power-on which one to start, on the
screen and on the serial console: each Windows, and the Armbian that its own
U-Boot starts, with the drive it is on. Choose with a tap, the arrow keys and
Enter, or a number. After 3 seconds the default starts; any key or touch stops
the countdown. **Setup** is in the list too.

**Boot Settings** on the front page has the default system, the time, and
**Boot Style** to turn the list off. A choice in the list does not change the
default.

**Windows ..., no graphics driver, once** starts Windows without wddm-mali, this
time only.

## Armbian

Choose **Armbian (eMMC)** in the start list (or **Armbian (U-Boot)** in the Boot
Manager), or make it the **Default System** in **Boot Settings**: the firmware then starts Armbian with
Armbian's own U-Boot, so the overlays in `armbianEnv.txt` apply (the
expansion board's Ethernet, the 3.1in screen). Tested with Armbian edge
7.3.8 on the eMMC next to the firmware. Where the firmware finds Armbian's
U-Boot, and what not to run in Armbian: [ARMBIAN-ONCE.md](ARMBIAN-ONCE.md).
