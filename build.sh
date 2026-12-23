#!/usr/bin/env bash

set -e

cd "$(dirname $0)"

RKUEFIBUILDTYPE=${1}
shift
RKUEFIBOARDS=${1}
shift

export WORKSPACE="$PWD"
export PACKAGES_PATH=$PWD/edk2:$PWD/edk2-rockchip:$PWD/edk2-extras
export GCC_AARCH64_PREFIX=aarch64-linux-gnu-

TRUST_INI=RK3568TRUST.ini
MINIALL_INI=RK3568MINIALL.ini

RKBIN=edk2-rockchip-non-osi/rkbin
# FW_VERSION names a release before its tag is made, so that the files that
# ran on the board are the ones published.
FIRMWARE_VER="${FW_VERSION:-$(git describe --tags --always --dirty)}"
# USB_DISK=1: Device Manager > USB Disk Mode on the TaishanPi 1M, not for a
# release (USB_DISK_ENABLE in TaishanPi-1M.dsc).
USB_DISK_FLAGS=
[ "${USB_DISK:-}" != 1 ] || USB_DISK_FLAGS="-D USB_DISK_ENABLE=TRUE"

fetch_deps() {
	# The first time only the commits the build needs, not their history.
	# Not --recursive: OpenSSL's and libspdm's own submodules are their test
	# suites, about 1 GB that nothing here compiles.
	depth=
	[ -e edk2/.git ] || depth="--depth 1"
	git submodule update --init ${depth}
	git -C edk2 submodule update --init ${depth}
	./patches/apply.sh edk2
}

build_uefitools() {
	[ -r .uefitools_done ] && return
	echo " => Building UEFI tools"
	make -C edk2/BaseTools -j$(getconf _NPROCESSORS_ONLN) && touch .uefitools_done
}

build_uefi() {
	vendor=$1
	board=$2
	echo " => Building UEFI"
	build -n $(getconf _NPROCESSORS_ONLN) -b ${RKUEFIBUILDTYPE} -a AARCH64 -t GCC \
	    -D FIRMWARE_VER="${FIRMWARE_VER}" ${USB_DISK_FLAGS} \
	    -p Platform/${vendor}/${board}/${board}.dsc
}

build_idblock() {
	baud=${1:-115200}
	out=${2:-idblock.bin}
	order=${3:-}
	spl_bin=${4:-}
	echo " => Building ${out} (DDR init console at ${baud})"
	FLASHFILES="FlashHead.bin FlashData.bin FlashBoot.bin"
	rm -f ${out} rk35*_ddr_*.bin rk356x_usbplug*.bin UsbHead.bin ${FLASHFILES}

	# Default DDR image uses 1.5M baud. Patch it to match UEFI.
	cat `pwd`/${RKBIN}/tools/ddrbin_param.txt					 		\
		| sed "s/^uart baudrate=.*$/uart baudrate=${baud}/"  		\
		| sed 's/^dis_printf_training=.*$/dis_printf_training=1/' 	\
		> `pwd`/Build/ddrbin_param.txt
	echo " => Calling ddrbin_tool"
	./${RKBIN}/tools/ddrbin_tool.py rk356x `pwd`/Build/ddrbin_param.txt ${RKBIN}/${DDR}
	./${RKBIN}/tools/ddrbin_tool.py rk356x -g `pwd`/Build/ddrbin_param_dump.txt ${RKBIN}/${DDR}

	SPL=$(grep '^FlashBoot=' ${RKBIN}/RKBOOT/${MINIALL_INI} | cut -d = -f 2-)
	if [ "${order}" = "emmc-first" ]; then
		# The rkbin SPL tries the SD card first and starts any U-Boot
		# it finds there, even one built for another board.
		echo " => Making the SPL try the eMMC first"
		./scripts/spl-boot-order.py ${RKBIN}/${SPL}
	fi

	if [ -n "${spl_bin}" ]; then
		# A mainline U-Boot SPL (scripts/build-spl.sh) behind the same
		# DDR init blob, with that U-Boot's mkimage.
		echo " => Calling mkimage -T rksd with ${spl_bin}"
		./Build/spl-tspi1m/mkimage -n rk3568 -T rksd -d ${RKBIN}/${DDR}:${spl_bin} ${out}
	elif [ "$(uname -m)" = "x86_64" ]; then
		# Create idblock with Rockchip's boot_merger (x86-64 only)
		echo " => Calling boot_merger"
		(cd ${RKBIN} && ./tools/boot_merger RKBOOT/${MINIALL_INI})
		echo " => Calling boot_merger unpack"
		./${RKBIN}/tools/boot_merger unpack -i ${RKBIN}/rk356x_spl_loader_*.bin -o .
		cat ${FLASHFILES} > ${out}
	else
		# Other hosts: U-Boot's mkimage writes the same RK3568 IDB
		# (DDR init blob + SPL) that the BootROM loads.
		echo " => Calling mkimage -T rksd"
		mkimage -n rk3568 -T rksd -d ${RKBIN}/${DDR}:${RKBIN}/${SPL} ${out}
	fi
	git restore ${RKBIN}/${DDR} ${RKBIN}/${SPL}

	# Cleanup
	rm -f ${RKBIN}/rk356x_spl_loader_*.bin
	rm -f rk35*_ddr_*.bin rk356x_usbplug*.bin UsbHead.bin ${FLASHFILES}
}

build_fit() {
	board=$1
	type=$2
	board_upper=`echo $board | tr '[:lower:]' '[:upper:]'`
	echo " => Building FIT"
	./scripts/extractbl31.py ${RKBIN}/${BL31}
	cat uefi.its | sed "s,@BOARDTYPE@,${type},g" > ${board_upper}_EFI.its
	if [ "$(uname -m)" = "x86_64" ]; then
		./${RKBIN}/tools/mkimage -f ${board_upper}_EFI.its -E ${board_upper}_EFI.itb
		dd if=Build/${board}/${RKUEFIBUILDTYPE}_GCC/FV/RK356X_EFI.fd of=${board_upper}_EFI.itb bs=512 seek=$((1024 * 1024 / 512))
	else
		# U-Boot's mkimage will not accept an image node without data.
		# Point the UEFI node at the FD and place all external data from
		# 1 MiB on, each 512-byte aligned for the SPL block reads, so the
		# UEFI image (listed first) lands at 0x100000, where the rkbin
		# flow puts it with dd. No dd here: it would truncate the file.
		sed -i -e '/data-position = <0x00100000>;/d' \
		    -e "s#data-size = <0x200000>;#data = /incbin/(\"./Build/${board}/${RKUEFIBUILDTYPE}_GCC/FV/RK356X_EFI.fd\");#" \
		    ${board_upper}_EFI.its
		mkimage -f ${board_upper}_EFI.its -E -B 0x200 -p 0x100000 ${board_upper}_EFI.itb
	fi
	rm -f bl31_0x*.bin ${board_upper}_EFI.its
}

fetch_deps

BL31=$(grep '^PATH=.*_bl31_' ${RKBIN}/RKTRUST/${TRUST_INI} | cut -d = -f 2-)
DDR=$(grep '^Path1=.*_ddr_' ${RKBIN}/RKBOOT/${MINIALL_INI} | cut -d = -f 2-)

test -r ${RKBIN}/${BL31} || (echo "${RKBIN}/${BL31} not found"; false)
. edk2/edksetup.sh

build_uefitools

for board in ${RKUEFIBOARDS}; do
	case ${board} in
	QUARTZ64)
		build_uefi Pine64 Quartz64
		build_fit Quartz64 rk3566-quartz64-a
		;;
	SOQUARTZ)
		build_uefi Pine64 SOQuartz
		build_fit SOQuartz rk3566-soquartz-cm4
		;;
	ROC-RK3566-PC)
		build_uefi Firefly ROC-RK3566-PC
		build_fit ROC-RK3566-PC rk3566-roc-pc
		;;
	ROC-RK3568-PC)
		build_uefi Firefly ROC-RK3568-PC
		build_fit ROC-RK3568-PC rk3568-firefly-roc-pc
		;;
	ORANGEPI3B)
		build_uefi OrangePi OrangePi3B
		build_fit OrangePi3B rk3566-orangepi-3b
		;;
	PINETAB2)
		build_uefi Pine64 PineTab2
		build_fit PineTab2 rk3566-pinetab2
		;;
	ZERO-3W)
		build_uefi Radxa Zero-3W
		build_fit Zero-3W rk3566-radxa-zero-3w
		;;
	TAISHANPI-1M)
		build_uefi LCKFB TaishanPi-1M
		build_fit TaishanPi-1M rk3566-lckfb-tspi
		# Mainline U-Boot SPL with the "Armbian (U-Boot)" one-shot
		# boot (docs/ARMBIAN-ONCE.md) instead of the rkbin SPL
		./scripts/build-spl.sh
		NEED_IDBLOCK_1500000=1
		;;
	ODROID-M1S)
		build_uefi HardKernel Odroid-M1S
		build_fit Odroid-M1S rk3566-hardkernel-odroid-m1s
		;;
	*)
		echo "Unknown board ${board}"
		exit 1
		;;
	esac
done

build_idblock 115200 idblock.bin
if [ -n "${NEED_IDBLOCK_1500000}" ]; then
	build_idblock 1500000 idblock-1500000.bin "" Build/spl-tspi1m/u-boot-spl.bin
fi

echo
ls -l `pwd`/idblock*.bin `pwd`/*_EFI.itb
echo
