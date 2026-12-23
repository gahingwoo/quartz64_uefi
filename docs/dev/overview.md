# Overview

```
 BootROM        in the chip, never changes; MaskROM is its USB mode
   v
 SPL            sets up the RAM                    edk2-rockchip-non-osi/rkbin
   |            (TaishanPi 1M: our own U-Boot SPL  uboot/, scripts/build-spl.sh)
   v
 BL31           Arm's secure firmware              edk2-rockchip-non-osi/rkbin
   v
 EDK2           menus, drivers, boot manager       edk2-rockchip, on top of edk2
   |
   +-- hands Windows ACPI tables     Rk356x/AcpiTables/<board>
   +-- hands Linux a device tree     dtb/, FdtDxe
   v
 Windows, Linux, BSD, ESXi
```

| Folder | What it is |
| --- | --- |
| `edk2-rockchip/Platform/<vendor>` | one folder per board: what differs between boards |
| `edk2-rockchip/Platform/Rockchip/Rk356x` | shared by all boards: ACPI, setup menu, boot manager |
| `edk2-rockchip/Silicon/Rockchip/Rk356x` | drivers for the chip's blocks: screen, eMMC, SD, SATA, pins, clocks |
| `patches` | our changes to EDK2 itself, applied at every build |
| `edk2`, `edk2-extras` | submodules. `patches/apply.sh` may reset `edk2`, so edits in there are lost; [edk2-extras](https://github.com/gahingwoo/edk2-extras) has the on-screen keyboard and the Chinese font |
| `uboot` | patches for the TaishanPi 1M's SPL |

## How a board is put together

`build.sh` knows the name after `BOARDS=` and builds that board's `.dsc`. The
`.dsc` lists its drivers and sets defaults (the `Pcd` lines), and includes
`Rk356x.dsc.inc` for all that is shared. `Rk356x.fdf` says what goes into the
image. `make sdcard` puts SPL and firmware into one disk image: SPL from sector
64, firmware from sector 20480.

## Where to start reading

1. `edk2-rockchip/Platform/LCKFB/TaishanPi-1M/TaishanPi-1M.dsc`, or your
   board's.
2. `edk2-rockchip/Platform/LCKFB/TaishanPi-1M/Drivers/BoardInitDxe/`: pins and
   power of one board, in plain C.
3. `edk2-rockchip/Platform/Rockchip/Rk356x/Drivers/ConfigDxe/`: the setup
   menu, from the question to the register.
