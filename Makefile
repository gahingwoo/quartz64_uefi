BOARDS ?= QUARTZ64 SOQUARTZ ROC-RK3566-PC ROC-RK3568-PC ORANGEPI3B PINETAB2 ZERO-3W ODROID-M1S TAISHANPI-1M
TARGET ?= RELEASE

.PHONY: all
all: uefi

.PHONY: uefi
uefi:
	@./build.sh $(TARGET) "$(BOARDS)"

.PHONY: sdcard
sdcard: uefi
	rm -f sdcard.img
	fallocate -l 16M sdcard.img
	parted -s sdcard.img mklabel gpt
	parted -s sdcard.img unit s mkpart loader 64s 20479s
	parted -s sdcard.img unit s mkpart uboot 20480s 15MiB

	for board in $(BOARDS); do							\
		cp sdcard.img $${board}_EFI.img;				\
		idb=idblock.bin;								\
		[ "$${board}" = "TAISHANPI-1M" ] && idb=idblock-1500000.bin;	\
		dd if=$$idb of=$${board}_EFI.img 				\
		    seek=64 conv=notrunc;						\
		dd if=$${board}_EFI.itb of=$${board}_EFI.img	\
		    seek=20480 conv=notrunc;					\
	done
	# Only with USB disk mode (USB_DISK=1): the card that tells an installer
	# on a PC about it, edk2-extras docs/USB-DISK-AUTO.md
	if [ "$${USB_DISK:-}" = 1 ] && [ -f TAISHANPI-1M_EFI.img ]; then python3 edk2-extras/scripts/usb-disk-auto.py stamp --board tspi1m TAISHANPI-1M_EFI.img; fi
	rm -f sdcard.img

.PHONY: release
release: sdcard
	rm -f *_EFI.img.gz
	gzip *_EFI.img

.PHONY: clean
clean:
	rm -rf Build
	rm -f bl31_*.bin
	rm -f idblock*.bin
	rm -f *.itb
	rm -f .uefitools_done
	rm -f *_EFI.img *_EFI.img.gz

.PHONY: clobber
clobber:
	git clean -xf
	cd edk2 && git clean -xf
