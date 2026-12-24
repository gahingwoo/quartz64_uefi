#### Next

* TaishanPi 1M: with two or more systems the firmware lists them at power-on, for 3 seconds: each Windows, and the Armbian its own U-Boot starts, with the drive it is on. Choose with a tap, the arrow keys, a number or a mouse. English and Simplified Chinese.
* "Boot Settings" on the front page: the default system, the time of the list, and Boot Style to turn it off. It replaces "Default Boot" in Platform Configuration; that setting is taken over.
* The boot order: each Windows has an entry with its name, the network comes last, and entries of a system that was replaced go.
* "Armbian (U-Boot)" is listed only when there is a U-Boot and an Armbian for it.
* "Windows graphics driver" in Platform Configuration, and "no graphics driver, once" in the list, for a Windows that hangs because of the graphics driver.

#### v2.3-tspi1m.5

* TaishanPi 1M, MaskROM with the RECOVERY key: hold it while the board gets power, let go when the red LED stays on. The SPL looks at the key before anything else, so a broken UEFI firmware does not matter.
* CPU Clock: "Limit for Max (MHz)" in Platform Configuration. The default is no limit, as before. 1416 is for Windows on a board without a heatsink; Maskrom Studio sets it when it installs Windows.
* "Modern Standby" in Platform Configuration: Disabled takes the sleep state away from Windows. The default is Enabled, as before.
* TaishanPi 1M: Platform Configuration > 40-pin header, three experimental options for Windows applications, off by default: UART3, GPIO/I2C2/I2C3/SPI3, and PWM8/9/14/15. They need drivers that woa-rockchip 0.8.1 does not have for this board yet.
* F9 (load defaults) sets what a new board starts with. On the TaishanPi 1M it no longer changes System Table Selection to ACPI, which left Linux without a device tree. For Windows, set ACPI again after F9.
* Clearer help texts, a settings guide in English and Chinese, and the name of the "Armbian (U-Boot)" option is right again.
* The boot progress bar ends at the right edge of the screen. The on-screen keyboard's button is in the corner on every screen.
* eMMC: a transfer that fails is recovered and tried again, instead of failing every command after it.
* USB 1.1 (keyboards and mice straight on a USB 2.0 port): start and stop as the standard asks, replies shorter than asked for, safe handling of failed or cancelled transfers.
* Ethernet: a sent frame no longer waits until the next one is queued, and packets sent to the board's own address arrive after a reset.
* USB and eMMC: missing memory barriers around DMA buffers. Found by reading the code; no failure is known.
* The release has FEATURES.json: what the TaishanPi 1M image supports and its settings, read from the build.

#### v2.3-tspi1m.4

* Windows: HDMI next to the 3.1in screen. With the DSI screen as the firmware's screen, the firmware now leaves the HDMI controller ready for the OS (clocks, DDC, hot-plug sensing; nothing is driven on the connector), so the GPU driver of woa-rockchip 0.7.0 drives both displays.
* Tested on the board (2026-12-13, this change on the v2.3-tspi1m.2 base): Windows 11 on the DSI screen and a 1920x1080 HDMI monitor at once, with hot-plug.
* Not tested: this build as a whole (the change together with the mainline SPL of v2.3-tspi1m.3).

#### v2.3-tspi1m.3

* "Armbian (U-Boot)": boots Armbian with Armbian's own U-Boot, so Armbian's device tree and the overlays in `armbianEnv.txt` apply. Choose it once in the Boot Manager, or make it the default in Platform Configuration > Default boot. The firmware takes Armbian's U-Boot from an SD card or USB disk (sector 0x4000), from `\armbian\u-boot-rockchip.bin` on any FAT volume, or from the copy it keeps in the eMMC (sectors 8192 to 16383). See `docs/ARMBIAN-ONCE.md`.
* The SPL is now mainline U-Boot v2026.10 (it replaces the rkbin SPL); DDR init and the firmware are unchanged. It does not start OP-TEE.
* Tested on the board: normal boot to the firmware and to Armbian through GRUB; "Armbian (U-Boot)" once and as the default, with Armbian edge 7.3.8 on the eMMC: Armbian's U-Boot starts, the expansion board's Ethernet and the 3.1in screen work, and a restart from Armbian goes through the firmware again.
* Not tested: Windows with the new SPL.
* Do not let Armbian write its own boot loader (`armbian-install`, `FORCE_UBOOT_UPDATE=yes`): it overwrites this firmware.

#### v2.3-tspi1m.2

* 3.1in screen: boot loaders get a normal 800x480 graphics mode (GRUB and Ventoy menus in graphics, not text). Display > Screen Mode: Landscape (default) or Portrait (480x800, not turned).
* Linux started through UEFI keeps a picture on the 3.1in screen: Device Tree > Force UEFI GOP Display is Auto (on with the DSI screen) by default. The console is portrait; add `fbcon=rotate:3` to turn it like the firmware's.
* On-screen keyboard: Ctrl and Alt keys (Ctrl+U, Ctrl+D and the F keys for Ventoy without a USB keyboard). Hold two fingers on the screen for 0.7 s to open or close it.
* clk_i2c runs at 200 MHz, as the ACPI tables say (Windows touch).

#### v2.3-tspi1m.1

First image for the JLCLab (LCKFB) TaishanPi 1M (RK3566), file `TAISHANPI-1M_EFI.img.gz`. Write it to the eMMC or an SD card from sector 0, or use EDK2 Webflash or Maskrom Studio.

* 3.1in DSI screen (C42388916) in the firmware: picture, GP7101 backlight and touch (FT5x06 protocol), with the on-screen keyboard.
* Simplified Chinese UI, board logo, USB mouse, and a Boot Manager entry that resets the board into MaskROM.
* Tested on the board: setup screen on the 3.1in screen, touch, Chinese UI, logo, reset to MaskROM.
* Not tested yet: the on-screen keyboard in use, shutdown, starting Linux through UEFI.
* Known limit: Linux started through this firmware has no picture on the 3.1in screen until the panel is in mainline Linux. HDMI has not been tried.

#### v2.3

* Add support for built-in ethernet in ACPI mode on Linux distributions with CONFIG_DWMAC_DWC_QOS_ETH (eg. Fedora 44, Ubuntu 26.04 LTS).
