#!/usr/bin/env bash
#
# Build the TaishanPi 1M SPL: mainline U-Boot's lckfb-tspi-rk3566_defconfig
# with the patches in uboot/v2026.10 (the "Armbian (U-Boot)" one-shot boot,
# docs/ARMBIAN-ONCE.md) and uboot/v2026.10/tspi1m/spl.config merged over it.
#
# Output: Build/spl-tspi1m/u-boot-spl.bin and the mkimage of that U-Boot,
# which build.sh puts behind the DDR init blob to make idblock-1500000.bin.
#
# U-Boot comes from UBOOT_DIR (a clone that has SPL_UBOOT_COMMIT), or is
# cloned once into third_party/u-boot.
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

SPL_UBOOT_TAG=v2026.10
SPL_UBOOT_COMMIT=5508406582f6f7120dce0c4b3059819a41788db2
SPL_PATCH_DIR="$ROOT/uboot/v2026.10"
SPL_CONFIG="$SPL_PATCH_DIR/tspi1m/spl.config"
SPL_DEFCONFIG=lckfb-tspi-rk3566_defconfig

UBOOT_URL="${UBOOT_URL:-https://github.com/u-boot/u-boot.git}"
UBOOT_DIR="${UBOOT_DIR:-$ROOT/third_party/u-boot}"
OUTDIR="$ROOT/Build/spl-tspi1m"

die() { echo "build-spl.sh: $*" >&2; exit 1; }

if ! git -C "$UBOOT_DIR" cat-file -e "$SPL_UBOOT_COMMIT^{commit}" 2>/dev/null; then
	if [ -d "$UBOOT_DIR/.git" ]; then
		git -C "$UBOOT_DIR" fetch --depth 1 origin "refs/tags/$SPL_UBOOT_TAG:refs/tags/$SPL_UBOOT_TAG"
	else
		rm -rf "$UBOOT_DIR"
		git clone --depth 1 --branch "$SPL_UBOOT_TAG" "$UBOOT_URL" "$UBOOT_DIR"
	fi
fi
git -C "$UBOOT_DIR" cat-file -e "$SPL_UBOOT_COMMIT^{commit}" \
	|| die "$UBOOT_DIR has no commit $SPL_UBOOT_COMMIT ($SPL_UBOOT_TAG moved?)"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/src" "$OUTDIR"
git -C "$UBOOT_DIR" archive "$SPL_UBOOT_COMMIT" | tar -x -C "$WORK/src"

for p in "$SPL_PATCH_DIR"/*.patch; do
	patch -p1 -d "$WORK/src" --forward --batch -s < "$p" || die "patch does not apply: $p"
	echo " => applied ${p#"$ROOT"/}"
done

MAKE_ARGS=(-C "$WORK/src" O="$WORK/build")
[ "$(uname -m)" = aarch64 ] || MAKE_ARGS+=(CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}")
LOG="$OUTDIR/build-spl.log"

{
	make "${MAKE_ARGS[@]}" "$SPL_DEFCONFIG"
	"$WORK/src/scripts/kconfig/merge_config.sh" -m -O "$WORK/build" "$WORK/build/.config" "$SPL_CONFIG"
	make "${MAKE_ARGS[@]}" olddefconfig
} > "$LOG" 2>&1 || { tail -n 40 "$LOG" >&2; die "configuring failed, see $LOG"; }

# merge_config.sh only warns when a value does not survive olddefconfig.
while IFS= read -r line; do
	case "$line" in ""|"# CONFIG_"*" is not set") ;; "#"*) continue ;; esac
	[ -n "$line" ] || continue
	grep -qxF -- "$line" "$WORK/build/.config" || die "spl.config: '$line' did not take (dependency?)"
done < "$SPL_CONFIG"

# Only the SPL and the host tools: no binman, so no BL31 or DDR blob here.
make "${MAKE_ARGS[@]}" -j"$(nproc)" spl/u-boot-spl.bin tools >> "$LOG" 2>&1 \
	|| { tail -n 40 "$LOG" >&2; die "build failed, see $LOG"; }

SPL="$WORK/build/spl/u-boot-spl.bin"
grep -qa 'ArmbianOnce/1' "$SPL" || die "the SPL has no ArmbianOnce/1 tag"
# The Recovery key: the way back to the boot ROM is in the SPL, and what calls
# it. Without ROCKCHIP_BROM_HELPER it would build and do nothing.
grep -qa 'RecoveryKey/1' "$SPL" || die "the SPL has no RecoveryKey/1 text"
for sym in rockchip_spl_dnl_key longjmp; do
	grep -qw "$sym" "$WORK/build/spl/u-boot-spl.sym" || die "$sym is not in the SPL"
done
cp "$SPL" "$OUTDIR/u-boot-spl.bin"
cp "$WORK/build/tools/mkimage" "$OUTDIR/mkimage"
cp "$WORK/build/.config" "$OUTDIR/spl.config"
echo " => $OUTDIR/u-boot-spl.bin ($(grep -ao 'U-Boot SPL [^ ]*' "$SPL" | head -1))"
