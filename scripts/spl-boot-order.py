#!/usr/bin/env python3
#
# Make the rkbin RK356x SPL try the eMMC before the SD card.
#
# The SPL (rk356x_spl_v1.14.bin) carries its device tree appended at its
# end. /chosen/u-boot,spl-boot-order there lists the SD card controller
# (/dwmmc@fe2b0000) first and the eMMC (/sdhci@fe310000) second, so any
# SD card with a U-Boot FIT at sector 0x4000, such as an image made for
# another board, is started instead of this firmware on the eMMC.
#
# This moves the eMMC entry to the front. The property holds the same
# strings in another order, so its length, the device tree size and the
# SPL size do not change. The SD card is still tried when the eMMC has
# no loadable FIT.
#
# Usage: spl-boot-order.py SPL_BIN [--check]
#
#   --check  only print the order; exit 1 if the eMMC is not first
#
# Copyright (c) 2026, gahingwoo <gahing@gahingwoo.com>
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

import struct
import sys

FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE, FDT_END_NODE, FDT_PROP, FDT_NOP, FDT_END = 1, 2, 3, 4, 9
PROP = b"u-boot,spl-boot-order"
EMMC = b"/sdhci@fe310000"


def find_fdt(data):
    # The device tree is appended: it ends where the file ends.
    off = data.rfind(struct.pack(">I", FDT_MAGIC))
    while off >= 0:
        if struct.unpack_from(">I", data, off + 4)[0] == len(data) - off:
            return off
        off = data.rfind(struct.pack(">I", FDT_MAGIC), 0, off)
    sys.exit("no device tree at the end of the SPL")


def find_prop(data, fdt):
    off_struct, off_strings = struct.unpack_from(">II", data, fdt + 8)
    p = fdt + off_struct
    path = []
    while True:
        tag = struct.unpack_from(">I", data, p)[0]
        p += 4
        if tag == FDT_BEGIN_NODE:
            end = data.index(b"\0", p)
            path.append(data[p:end])
            p = (end + 1 + 3) & ~3
        elif tag == FDT_END_NODE:
            path.pop()
        elif tag == FDT_PROP:
            length, nameoff = struct.unpack_from(">II", data, p)
            p += 8
            s = fdt + off_strings + nameoff
            name = data[s:data.index(b"\0", s)]
            if path == [b"", b"chosen"] and name == PROP:
                return p, length
            p = (p + length + 3) & ~3
        elif tag == FDT_NOP:
            pass
        elif tag == FDT_END:
            sys.exit("no /chosen/u-boot,spl-boot-order in the SPL device tree")
        else:
            sys.exit("bad device tree tag 0x%x" % tag)


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: spl-boot-order.py SPL_BIN [--check]")
    path = sys.argv[1]
    check = "--check" in sys.argv[2:]
    data = bytearray(open(path, "rb").read())
    fdt = find_fdt(data)
    off, length = find_prop(data, fdt)
    entries = bytes(data[off:off + length]).rstrip(b"\0").split(b"\0")
    print("%s: spl-boot-order %s" % (path, " ".join(e.decode() for e in entries)))
    if check:
        sys.exit(0 if entries[0] == EMMC else 1)
    if EMMC not in entries:
        sys.exit("%s is not in the boot order" % EMMC.decode())
    if entries[0] == EMMC:
        return
    entries.remove(EMMC)
    entries.insert(0, EMMC)
    new = b"\0".join(entries) + b"\0"
    assert len(new) == length
    data[off:off + length] = new
    open(path, "wb").write(data)
    print("%s: spl-boot-order %s" % (path, " ".join(e.decode() for e in entries)))


if __name__ == "__main__":
    main()
