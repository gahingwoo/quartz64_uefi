# How to help

English | [简体中文](CONTRIBUTING.zh-CN.md)

You can build this firmware on a normal PC in a few minutes, and a board
survives a bad build: the chip can always be written again over USB.

This is a fork of [jaredmcneill/quartz64_uefi](https://github.com/jaredmcneill/quartz64_uefi).
Something about the JLCLab (LCKFB) TaishanPi 1M or the Chinese menus belongs
here. A change that helps every RK3566 and RK3568 board is welcome in either
place.

## Get it and build it

You need Ubuntu or Debian (WSL works), an x86-64 or ARM64 computer and 3 GB of
disk.

```sh
sudo apt install git build-essential gcc-aarch64-linux-gnu acpica-tools \
    python3-pyelftools uuid-dev device-tree-compiler bison flex bc parted \
    libssl-dev libgnutls28-dev python3-setuptools python3-dev swig u-boot-tools
git clone https://github.com/gahingwoo/quartz64_uefi
cd quartz64_uefi
make sdcard BOARDS=TAISHANPI-1M     # 3 minutes; it fetches EDK2 the first time
```

The image is `TAISHANPI-1M_EFI.img`. The other boards are in the first line of
the `Makefile`; without `BOARDS=` it builds them all.

## Test it, without a board

```sh
scripts/tests/run.sh          # ACPI tables, platform files, driver logic
```

You changed an ACPI table on purpose? The test says how to accept that:
[tests](scripts/tests/README.md).

## Try it on a board

Boards that start from an SD card: write the image to a card (balenaEtcher,
`dd`) and leave the rest alone.

The TaishanPi 1M starts from its eMMC first. From a Linux running on the
board, this replaces the firmware there and keeps the partitions; the menu
settings go back to their defaults:

```sh
lsblk     # which one is the eMMC? here mmcblk0
sudo dd if=TAISHANPI-1M_EFI.img of=/dev/mmcblk0 bs=512 skip=64 seek=64 count=30656 conv=notrunc,fsync
```

**It does not start:** unplug it, join the pads `GND` and `MSK` below the micro
HDMI port, and connect USB-C to the computer. The board is now in MaskROM,
which is in the chip, and [Maskrom Studio](https://github.com/gahingwoo/maskrom-studio)
or [flash.gahingwoo.com](https://flash.gahingwoo.com/) writes the released
firmware back ("keep the partitions"). What the board says on its serial
console (1500000 baud on the TaishanPi 1M) is the best thing to put in a
question.

## Send a pull request

`git commit -s`, push, open it against `tspi1m-v2`, the default branch, and
look that the base says **gahingwoo/quartz64_uefi**. GitHub gives you one fork
for this whole family: if you have one already, push your branch there. One
topic each; a draft with a question is fine. Say whether it ran on a board,
and which; "not tested on a board" is a fine answer. Name the source of code
or register values from elsewhere (Linux, U-Boot, a manual). A new source file
starts with an `SPDX-License-Identifier` line.

The quick tests take 2 minutes, all boards together about 15. When GitHub is
busy it waits longer. The images are at the run, ready to flash. Your first
pull request waits for a maintainer to start the checks.

`-s` adds a Signed-off-by line: you wrote this or may pass it on
([DCO](https://developercertificate.org/)). Forgot it?
`git rebase --signoff origin/tspi1m-v2`. You stay the author of your commits.

## Where things are

Below `edk2-rockchip/`:

| You want to change | Look in |
| --- | --- |
| Something on one board only | `Platform/<vendor>/<board>/` |
| A setting in the menu | `Platform/Rockchip/Rk356x/Drivers/ConfigDxe/` |
| What Windows sees | `Platform/Rockchip/Rk356x/AcpiTables/`, one folder per board |
| What Linux sees | `Platform/Rockchip/Rk356x/Drivers/FdtDxe/`, and `dtb/` at the top |
| The picture before the system starts | `Silicon/Rockchip/Rk356x/Drivers/DisplayDxe/` |
| The boot order | `Platform/Rockchip/Rk356x/Library/PlatformBootManagerLib/` |

How the parts fit together: [overview](docs/dev/overview.md).
