# SPDX-License-Identifier: BSD-2-Clause-Patent
# Tsc4525CpuVoltageLib against a made-up regulator. `make run`.
# The EDK2 headers come from ../fwcheck (EDK2_DIR to use a tree you have).
RK    = ../../../edk2-rockchip/Silicon/Rockchip
LIB   = $(RK)/Rk356x/Library/Tsc4525CpuVoltageLib
EDK2 := $(shell python3 -B ../fwcheck/acpi.py headers)
ARCH := $(if $(filter aarch64 arm64,$(shell uname -m)),AArch64,X64)
CFLAGS = -std=gnu11 -O1 -g -w -DMDEPKG_NDEBUG -fshort-wchar -fno-builtin \
	-include Uefi.h -include Library/PcdLib.h -include pcd.h \
	-I$(LIB) -I$(RK)/Rk356x/Include -I$(RK)/Include \
	-I$(EDK2)/MdePkg/Include -I$(EDK2)/MdePkg/Include/$(ARCH) \
	-I$(EDK2)/MdeModulePkg/Include -I$(EDK2)/EmbeddedPkg/Include

run: cpuvolt-host
	./cpuvolt-host

cpuvolt-host: test.c pcd.h $(LIB)/CpuVoltageLib.c
	$(CC) $(CFLAGS) -ffunction-sections -Wl,--gc-sections -o $@ test.c

pcd.h: ../fwcheck/config.toml ../../../edk2-rockchip/Platform/LCKFB/TaishanPi-1M/TaishanPi-1M.dsc
	python3 -B ../fwcheck/acpi.py pcds TaishanPi-1M > $@

clean:
	rm -f cpuvolt-host pcd.h
