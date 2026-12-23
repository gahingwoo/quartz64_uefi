# Armbian (U-Boot) on the TaishanPi 1M

The boot manager entry **Armbian (U-Boot)** makes the next boot run Armbian's
own U-Boot, which boots Armbian through its `boot.scr` with Armbian's kernel,
device tree and the overlays in `armbianEnv.txt`. Any boot after that is this
firmware again. The entry is there only while a connected drive has an Armbian
(`boot.scr` or `extlinux.conf` in `/` or `/boot`, or an ext or btrfs partition
the firmware cannot open). Ported from edk2-rk3576 (docs/ARMBIAN-CHAINLOAD.md there,
board-tested on the TaishanPi 3M). Not tested on a 1M yet.

## How

1. `ArmbianOnce.efi` checks that the SPL at eMMC sector 64 carries the tag
   `ArmbianOnce/1`, puts Armbian's U-Boot FIT into the eMMC slot, writes a
   request record to eMMC sector 30719 and restarts. The record is on the
   eMMC, as on the RK3576 boards, where nothing on the chip survives a reset.
2. The SPL (mainline U-Boot v2026.10, `lckfb-tspi-rk3566_defconfig`, the
   patches in `uboot/v2026.10`, `uboot/v2026.10/tspi1m/spl.config`) erases
   the request, reads the sector back, and loads the FIT in the slot instead
   of the firmware FIT. It sets `/config/bootcmd` in that U-Boot's device
   tree to a command that loads and runs the first `boot.scr` it finds in
   `/` or `/boot/` of partitions 1 to 4 of `mmc 0` (the eMMC there), then
   falls back to `setenv bootmeths script extlinux; bootflow scan -lb`. When
   that finds nothing either, it restarts into this firmware after 5 seconds.
   Plain `bootflow scan` finds nothing on the UEFI layout: Armbian's U-Boot
   2025.04 counts the GPT ESP as bootable and then scans only bootable
   partitions, never the root partition. Neither path starts an EFI loader.

## Default boot

"Armbian (U-Boot)" is an active boot option, added at the end of the boot
order, so it can be moved in Change Boot Order. **Platform Configuration >
Default Boot = Armbian (U-Boot)** keeps it first: when the boot timeout runs
out the board boots Armbian through its own U-Boot, and a `reboot` from
Armbian lands in Armbian again (through this firmware and its countdown,
where Esc still opens the menu). Back to **UEFI Boot Order**, it goes back to
the end once.

If the SPL takes a request but cannot load the U-Boot in the slot, it boots
the firmware and leaves the record `ARMBFAIL` at sector 30719
(uboot/v2026.10/0003). ArmbianOnce then clears it, says so, and returns, so
the next boot option starts instead of another reset. A U-Boot that loads
but hangs needs a power cycle; the countdown after it still takes Esc.

This replaces the rkbin SPL (`rk356x_spl_v1.14.bin`) of the 1M image with
`scripts/build-spl.sh`'s. The DDR init blob is the same. That SPL does not
start the OP-TEE in the firmware FIT (it does not know the os name
"op-tee"); nothing on the 1M uses OP-TEE.

## eMMC layout (512-byte sectors)

| Sectors | What |
|---|---|
| 0..63 | the OS's partition table (not written by the firmware) |
| 64.. | idbloader: DDR init + SPL |
| 8192..16383 | slot: a copy of Armbian's U-Boot FIT (`u-boot.itb`, about 1.2 MiB) |
| 20480.. | firmware FIT (UEFI variables at 26368..26623) |
| 30719 | request record, erased by the SPL (or its failure record) |
| 30720.. | free, or the OS (Armbian's ESP starts at 32768) |

The slot and the request sector are zero in the firmware image, so flashing
the image clears both. The record is the one of edk2-rk3576 (target 2, slot
sector 0x2000).

## Where the slot is filled from

On every use, the first of:

1. sector 0x4000 of an SD card or USB disk with an Armbian image,
2. the newest `\armbian\u-boot-rockchip.bin` (on the ESP) or
   `/usr/lib/linux-u-boot-*/u-boot-rockchip.bin` on any volume the firmware
   reads (FAT; there is no ext4 driver), the FIT at byte
   `(0x4000 - 64) * 512` of it,
3. whatever is in the slot already (written before with `rkdeveloptool`).

Armbian for this board: package `linux-u-boot-lckfb-taishanpi-edge` from
apt.armbian.com (mainline U-Boot 2025.04), file
`/usr/lib/linux-u-boot-edge-lckfb-taishanpi/u-boot-rockchip.bin`.

## Armbian installed for UEFI

An Armbian image built for UEFI boots through GRUB and has no `/boot/uInitrd`
and no `/boot/dtb`, which `boot.scr` loads. Once, as root:

```sh
k=7.3.8-edge-rockchip64
cp -a /usr/lib/linux-image-$k /boot/dtb-$k && ln -sfn dtb-$k /boot/dtb
mkimage -A arm64 -O linux -T ramdisk -C gzip -n uInitrd \
    -d /boot/initrd.img-$k /boot/uInitrd-$k && ln -sfn uInitrd-$k /boot/uInitrd
```

Repeat after a kernel upgrade. Overlays go in `armbianEnv.txt` as usual,
for example `overlays=exp39-4g-hub` for the expansion board's Ethernet.

## Do not

Do not set `FORCE_UBOOT_UPDATE=yes` or let `armbian-install` write the
bootloader: Armbian's `u-boot-rockchip.bin` would replace the SPL from sector
64 on, and the board would boot only Armbian's U-Boot until the firmware is
flashed again.

## Build

`make sdcard BOARDS=TAISHANPI-1M` runs `scripts/build-spl.sh`, which needs
U-Boot v2026.10 (`UBOOT_DIR=` an existing clone, or it clones one into
`third_party/u-boot`).
