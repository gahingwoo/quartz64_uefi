# SPDX-License-Identifier: BSD-2-Clause-Patent
# "Windows graphics driver" off (AcpiHideDevice.h) on every board's DSDT.
# `make run`.  Needs iasl.
CFLAGS ?= -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer
CFLAGS += -std=gnu11 -Wall -Wextra -Werror
DRV = ../../../edk2-rockchip/Platform/Rockchip/Rk356x/Drivers/PlatformAcpiDxe

run: gpu-switch-host
	python3 -B test.py GPU0

gpu-switch-host: test.c $(DRV)/AcpiHideDevice.h
	$(CC) $(CFLAGS) -I$(DRV) -o $@ test.c

clean:
	rm -f gpu-switch-host
