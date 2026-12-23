# What the firmware images contain

Most of the code is BSD-2-Clause-Patent, like EDK II. An image also holds
the parts below. The texts are in [LICENSES.txt](LICENSES.txt).

| Part | Source | Licence |
|---|---|---|
| EDK II | the `edk2` submodule, with `patches` | BSD-2-Clause-Patent; OpenSSL inside it is Apache-2.0 |
| U-Boot SPL of the TaishanPi 1M | mainline U-Boot v2026.10 with `uboot/v2026.10`, built by `scripts/build-spl.sh` | GPL-2.0-or-later |
| U-Boot SPL of the other boards | Rockchip's build in `edk2-rockchip-non-osi/rkbin`, `2017.09-g606f72bd97a-240527`, with the boot order changed by `scripts/spl-boot-order.py` | GPL-2.0-or-later. Its source is Rockchip's U-Boot, <https://github.com/rockchip-linux/u-boot> |
| DDR init blob, BL31, BL32 | Rockchip's builds in `edk2-rockchip-non-osi/rkbin` | rkbin's [LICENSE](edk2-rockchip-non-osi/rkbin/LICENSE). BL31 is based on Trusted Firmware-A (BSD-3-Clause), BL32 on OP-TEE (BSD-2-Clause) |
| Device trees | Linux, `dtb` | GPL-2.0-or-later OR MIT |
| On-screen keyboard, Debug Report, Chinese glyphs | the `edk2-extras` submodule | BSD-2-Clause-Patent; GNU Unifont glyphs OFL-1.1 OR GPL-2.0-or-later WITH Font-exception-2.0 |
| LodePNG | `ScreenshotDxe` | Zlib |
| PINE64 logo | `edk2-rockchip/Platform/Pine64/Drivers/LogoDxe` | [its terms](edk2-rockchip/Platform/Pine64/Drivers/LogoDxe/License.txt) |

The source of a release is the tag of the same name.
