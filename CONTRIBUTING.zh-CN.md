# 参与进来

[English](CONTRIBUTING.md) | 简体中文

在普通电脑上几分钟就能编译这个固件；编坏了也不会毁掉板子，芯片随时可以通过 USB 重新写入。

本仓库是 [jaredmcneill/quartz64_uefi](https://github.com/jaredmcneill/quartz64_uefi) 的 fork。和嘉立创泰山派 1M（TaishanPi 1M）或中文菜单有关的改动放在这里。对所有 RK3566、RK3568 板子都有用的改动，两边都欢迎。

## 下载和编译

需要 Ubuntu 或 Debian（WSL 也可以），x86-64 或 ARM64 电脑，3 GB 磁盘。

```sh
sudo apt install git build-essential gcc-aarch64-linux-gnu acpica-tools \
    python3-pyelftools uuid-dev device-tree-compiler bison flex bc parted \
    libssl-dev libgnutls28-dev python3-setuptools python3-dev swig u-boot-tools
git clone https://github.com/gahingwoo/quartz64_uefi
cd quartz64_uefi
make sdcard BOARDS=TAISHANPI-1M     # 3 分钟，第一次会下载 EDK2
```

映像是 `TAISHANPI-1M_EFI.img`。其他板子的名字在 `Makefile` 第一行；不写 `BOARDS=` 就全部编译。

## 测试，不需要板子

```sh
scripts/tests/run.sh          # ACPI 表、平台文件、驱动逻辑
```

是有意改 ACPI 表的？测试会告诉你怎样接受这个改动，见[测试说明](scripts/tests/README.md)（英文）。

## 在板子上试

能从 SD 卡启动的板子，把映像写到卡上（balenaEtcher、`dd`），其他存储不用动。

泰山派 1M 先从 eMMC 启动。在板子上的 Linux 里运行下面的命令，只替换固件，分区保留，菜单里的设置会恢复默认：

```sh
lsblk     # 哪个是 eMMC？这里是 mmcblk0
sudo dd if=TAISHANPI-1M_EFI.img of=/dev/mmcblk0 bs=512 skip=64 seek=64 count=30656 conv=notrunc,fsync
```

**启动不了：**断电，短接 micro HDMI 口下面的 `GND` 和 `MSK` 焊盘，再用 USB-C 接电脑。板子就进入了芯片自带的 MaskROM，用 [Maskrom Studio](https://github.com/gahingwoo/maskrom-studio) 或 [flash.gahingwoo.com](https://flash.gahingwoo.com/) 写回正式版固件（选“保留分区”）。提问时最有用的是串口输出（泰山派 1M 的波特率是 1500000）。

## 提交 PR

`git commit -s`，推送，向默认分支 `tspi1m-v2` 开 PR，注意目标仓库要是 **gahingwoo/quartz64_uefi**。GitHub 对同一系列仓库只允许一个 fork：已经有了的话，把分支推到那里就行。一个 PR 只做一件事；带着问题的草稿也可以。写明有没有在板子上跑过、哪块板；“没有上板测试”也完全可以。代码或寄存器数值来自别处（Linux、U-Boot、手册）的，写上出处。新的源文件第一行写 `SPDX-License-Identifier`。

快速测试 2 分钟，全部板子一起编译约 15 分钟，GitHub 繁忙时要多等一会儿。编好的映像在那次运行里，可以直接刷。第一次提 PR 要等维护者点一下才开始检查。

`-s` 会加一行 Signed-off-by，意思是代码是你写的，或者你有权提交（[DCO](https://developercertificate.org/)）。忘了加？`git rebase --signoff origin/tspi1m-v2`。提交的作者始终是你。

## 代码在哪里

都在 `edk2-rockchip/` 下面：

| 想改什么 | 看哪里 |
| --- | --- |
| 只和一块板子有关 | `Platform/<vendor>/<board>/` |
| 菜单里的某个设置 | `Platform/Rockchip/Rk356x/Drivers/ConfigDxe/` |
| Windows 看到的硬件 | `Platform/Rockchip/Rk356x/AcpiTables/`，每块板子一个文件夹 |
| Linux 看到的硬件 | `Platform/Rockchip/Rk356x/Drivers/FdtDxe/`，以及最上层的 `dtb/` |
| 系统启动前的画面 | `Silicon/Rockchip/Rk356x/Drivers/DisplayDxe/` |
| 启动顺序 | `Platform/Rockchip/Rk356x/Library/PlatformBootManagerLib/` |

各部分怎样配合：[overview](docs/dev/overview.md)（英文）。
