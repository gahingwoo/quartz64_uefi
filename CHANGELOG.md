#### Unreleased (TaishanPi 1M)

* 3.1in screen: boot loaders get a normal 800x480 graphics mode (GRUB and Ventoy menus in graphics, not text). Display > Screen Mode: Landscape (default) or Portrait (480x800, not turned).
* Linux started through UEFI keeps a picture on the 3.1in screen: Device Tree > Force UEFI GOP Display is Auto (on with the DSI screen) by default. The console is portrait; add `fbcon=rotate:3` to turn it like the firmware's.
* On-screen keyboard: Ctrl and Alt keys (Ctrl+U, Ctrl+D and the F keys for Ventoy without a USB keyboard). Hold two fingers on the screen for 0.7 s to open or close it.
* Not board-tested.

#### v2.3-tspi1m.1

First image for the JLCLab (LCKFB) TaishanPi 1M (RK3566), file `TAISHANPI-1M_EFI.img.gz`. Write it to the eMMC or an SD card from sector 0, or use EDK2 Webflash or Maskrom Studio.

* 3.1in DSI screen (C42388916) in the firmware: picture, GP7101 backlight and touch (FT5x06 protocol), with the on-screen keyboard.
* Simplified Chinese UI, board logo, USB mouse, and a Boot Manager entry that resets the board into MaskROM.
* Tested on the board: setup screen on the 3.1in screen, touch, Chinese UI, logo, reset to MaskROM.
* Not tested yet: the on-screen keyboard in use, shutdown, starting Linux through UEFI.
* Known limit: Linux started through this firmware has no picture on the 3.1in screen until the panel is in mainline Linux. HDMI has not been tried.

#### v2.3

* Add support for built-in ethernet in ACPI mode on Linux distributions with CONFIG_DWMAC_DWC_QOS_ETH (eg. Fedora 44, Ubuntu 26.04 LTS).
