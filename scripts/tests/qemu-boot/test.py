#!/usr/bin/env python3
"""
The TaishanPi 1M's boot manager, booted in QEMU (Platform/QemuTest).

Run through run.sh, which finds qemuboot.py.  What the start list does on
every board is tested in edk2-rk3576 (scripts/tests/qemu-boot) too; here is
what is the 1M's own: its screens, an eMMC that Armbian's U-Boot looks at
first, and settings of a firmware before the start list.

SPDX-License-Identifier: BSD-2-Clause-Patent
"""
import re
import struct
import sys
import uuid

import qemuboot
from qemuboot import (DOWN, ENTER, ESC, LINUX, NV_BS, UP, Disk, Partition, add_case, bcd, case, choose, file_node,
                      hd_node, load_option, to_setup, END)

SETTINGS = uuid.UUID("cd7cc258-31db-22e6-9f22-63b0b8eed6b5")         # gConfigDxeFormSetGuid
RK356X = uuid.UUID("44045e56-7056-4be6-88c0-490c6b90bfbb")                                       # gRk356xTokenSpaceGuid
BOOT_VARS = uuid.UUID("6b57d6bf-5d25-4798-863a-86b9d464a5ba")        # gPlatformWindowsBootVarGuid
BOOTMGFW = "\\EFI\\Microsoft\\Boot\\bootmgfw.efi"
PICKER = "Choose the system to start"
SHOWN = r"PlatformPickOs: %d systems, default (-?\d+)"
DRAWN = "(Esc|for) Setup|(Esc |\u8fdb\u5165)\u8bbe\u7f6e"                                # the last line of the list
PLACE = (r"PickerDrawLogo: (\d+)x(\d+) at (\d+),(\d+) on (\d+)x(\d+), text x(\d), (\d+) of (\d+) entries shown, "
         r"the first at (\d+),(\d+), (\d+) high\s")
FIRST = 32768                                                        # where the image of the board has its first partition
LISTED = r"PlatformSyncArmbianOnceOption: listed \(Success\)"

PANEL = (800, 480)                                                   # the 3.1 inch screen, turned by the display driver


def prepare(m, screen=(1920, 1080), language=None, systems=(), disks=(), devices=(), variables=(), picker_timeout=8,
            touch=False):
    """
    screen    what the console gets, or None
    touch     the 3.1 inch screen's touch controller is there (I2cLibTouch)
    systems   that many Windows, or their names, on an SD card and a USB disk
    variables (name, data) or (name, data, vendor GUID[, attributes])
    """
    if screen is not None:
        m.fw_cfg["opt/qemutest/screen"] = struct.pack("<II", *screen)
    m.fw_cfg["opt/qemutest/flags"] = struct.pack("<I", 0x80 if touch else 0)
    m.size = screen
    m.devices += ["ramfb", *devices]
    if isinstance(systems, int):
        systems = ["Windows %d" % (i + 1) for i in range(systems)]
    m.windows = [windows(m, name) for name in systems]
    half = (len(m.windows) + 1) // 2
    if m.windows:
        m.disks.append(Disk("sd", m.windows[:half]))
    if len(m.windows) > half:
        m.disks.append(Disk("usb", m.windows[half:]))
    m.disks += disks(m) if callable(disks) else disks
    m.vars.set("Timeout", struct.pack("<H", 2))
    m.vars.set("OsPickerTimeout", bytes([picker_timeout]), SETTINGS)
    if language is not None:
        m.vars.set("PlatformLang", language)
    for name, data, *guid in variables(m) if callable(variables) else variables:
        m.vars.set(name, data, *guid)


def windows(m, name):
    return Partition({
        "EFI/Microsoft/Boot/bootmgfw.efi": m.options.loader,
        "EFI/Microsoft/Boot/BCD": bcd(name),
        "EFI/BOOT/BOOTAA64.EFI": m.options.loader,
        "qemutest.txt": name.encode(),
    })


def need(right, fault):
    if not right:
        raise qemuboot.Failed(fault)


# ---- Armbian's U-Boot, on the eMMC and elsewhere ----

SLOT = 0x2000                                                        # ArmbianOnce.h
UBOOT = 0x4000
ARMBIAN = {"boot/boot.scr": b"boot script", "boot/armbianEnv.txt": b"verbosity=1"}
UNREAD = b"\0" * 1080 + b"\x53\xef"                                  # an ext4 file system the firmware cannot open


def uboot_fit():
    """The head of a FIT with an arm64 U-Boot in it."""
    names, tree = b"", b""

    def prop(name, value):
        nonlocal names, tree
        tree += struct.pack(">III", 3, len(value), len(names)) + value.ljust((len(value) + 3) & ~3, b"\0")
        names += name + b"\0"

    def begin(name):
        nonlocal tree
        tree += struct.pack(">I", 1) + (name + b"\0").ljust((len(name) + 4) & ~3, b"\0")

    begin(b"")
    begin(b"images")
    begin(b"uboot")
    prop(b"os", b"u-boot\0")
    prop(b"arch", b"arm64\0")
    prop(b"data-size", struct.pack(">I", 4096))
    prop(b"data-offset", struct.pack(">I", 0))
    tree += struct.pack(">IIII", 2, 2, 2, 9)
    head = 40 + 16
    return struct.pack(">10I", 0xD00DFEED, head + len(tree) + len(names), head, head + len(tree), 40, 17, 16, 0,
                       len(names), len(tree)) + b"\0" * 16 + tree + names


def emmc(*partitions, uboot=True):
    """The eMMC, with an SPL that takes requests, and a U-Boot in the slot."""
    areas = {100: b"ArmbianOnce/1"}
    if uboot:
        areas[SLOT] = uboot_fit()
    return Disk("mmio", partitions, areas=areas, first=FIRST)


def card(partitions, **more):
    """The SD card, whose device path does not say so.  After the eMMC."""
    return Disk("mmio", partitions, **more)


def linux(files=ARMBIAN, **more):
    return Partition(files, kind=LINUX, **more)


def with_windows(*partitions, others=(), **options):
    return lambda m: [emmc(windows(m, "Windows 11"), *partitions, **options), *others]


EXTLINUX = {"extlinux/extlinux.conf": b"label debian"}

# name: what the list says, and the disks
WHERE = {
    "emmc": (r"Armbian \(eMMC\)", with_windows(linux())),
    # its boot command looks at the eMMC before the SD card
    "emmc-and-sd": (r"Armbian \(eMMC\)", with_windows(linux(), others=[card([linux()])])),
    "emmc-label": (r"Armbian \(eMMC\)", with_windows(linux(UNREAD + b"\0" * 62 + b"armbi_root"),
                                                     others=[card([linux()])])),
    "sd": (r"Armbian \(SD card\)", with_windows(others=[card([linux()])])),
    "usb": (r"Armbian \(USB\)", with_windows(others=[Disk("usb", [linux()])])),
    # partition 5 of the eMMC is not looked at, so U-Boot's own order starts the card
    "emmc-partition-5": (r"Armbian \(SD card\)", with_windows(
        *[Partition({"a.txt": b"a"}, mib=2) for _ in range(3)], linux(), others=[card([linux()])])),
    # no boot.scr: U-Boot's own order, the card first
    "emmc-extlinux": (r"Armbian \(SD card\)", with_windows(linux(EXTLINUX), others=[card([linux()])])),
    "other-linux": (r"Linux \(USB\)", with_windows(others=[Disk("usb", [linux(EXTLINUX)])])),
    # a Linux on the eMMC that cannot be read comes before the card: no guess
    "unsure": (r"Armbian \(U-Boot\)", with_windows(linux(UNREAD), others=[card([linux()])])),
}


def where(m, name):
    m.start()
    m.expect(SHOWN % 2)
    m.expect(r"\d\. " + name + "  via U-Boot" * ("U-Boot" not in name))
    m.expect(DRAWN)
    m.screenshot("list")


for place, (name, disks) in WHERE.items():
    add_case(lambda m, name=name: where(m, name), "armbian-where-" + place, disks=disks)


@case("armbian-start", disks=with_windows(linux()))
def armbian_start(m):
    """Chosen once: the request for the SPL, and the default stays."""
    m.start()
    m.expect(r"(\d)\. Armbian \(eMMC\)")
    m.send(re.findall(r"(\d)\. Armbian \(eMMC\)", m.text)[-1])
    m.expect("Using the U-Boot already in the eMMC slot")
    m.expect("Request written")
    m.expect(SHOWN % 2, timeout=60)                                  # no SPL here takes the request
    m.expect(r"> \d\. Windows 11\s+default")


@case("armbian-no-uboot", disks=with_windows(linux(), uboot=False))
def armbian_no_uboot(m):
    """An Armbian, and no U-Boot that could start it: not in the list."""
    m.start()
    m.expect("ArmbianOnceProbe: Armbian's U-Boot: none")
    m.expect(r"PlatformPickOs: not shown \(1 systems\)")
    m.expect("TESTLOADER: volume Windows 11")


@case("armbian-uboot-on-card", disks=lambda m: [
    emmc(windows(m, "Windows 11"), uboot=False), card([linux()], areas={UBOOT: uboot_fit()}, first=FIRST)])
def armbian_uboot_on_card(m):
    m.start()
    m.expect("ArmbianOnceProbe: Armbian's U-Boot: another disk")
    m.expect(r"\d\. Armbian \(SD card\)  via U-Boot")


@case("armbian-gone", disks=with_windows(), variables=[("DefaultBootOs", b"\5", SETTINGS)])
def armbian_gone(m):
    """Windows was written over Armbian; the default stayed Armbian."""
    m.start()
    m.expect(r"PlatformSyncArmbianOnceOption: not listed \(No Media\), and no system for it")
    m.expect("TESTLOADER: volume Windows 11")


@case("armbian-only", disks=lambda m: [emmc(linux())])
def armbian_only(m):
    m.start()
    m.expect(r"made active \(the only system\)")
    m.expect(r"PlatformPickOs: not shown \(1 systems\)")
    m.expect("Request written", timeout=80)


# ---- settings of a firmware before the start list ----

@case("old-default-armbian", disks=with_windows(linux()), picker_timeout=3,
      variables=[("DefaultBoot", b"\1", SETTINGS), ("ArmbianOnceFirst", b"\1", RK356X, NV_BS)])
def old_default_armbian(m):
    """"Default Boot = Armbian (U-Boot)" stays what it was, once."""
    m.start()
    m.expect("PlatformSystemsFind: Default Boot 1 of an older firmware taken over: Success")
    m.expect(LISTED + ", the default")
    m.expect(r'starting Boot[0-9A-F]+ "Armbian \(eMMC\)" \(the default\)')
    m.expect("Request written")
    m.expect(LISTED + ", the default", timeout=60, refuse="older firmware")


@case("old-default-uefi", disks=with_windows(linux()), picker_timeout=3, variables=[("DefaultBoot", b"\0", SETTINGS)])
def old_default_uefi(m):
    m.start()
    m.expect("PlatformSystemsFind: Default Boot 0 of an older firmware taken over: Success")
    m.expect(r'starting Boot[0-9A-F]+ "Windows 11" \(the default\)')
    m.expect("TESTLOADER: volume Windows 11")


# ---- the list itself, through this board's boot manager ----

@case("systems-1", systems=1)
def systems_1(m):
    m.start()
    m.expect(r"PlatformPickOs: not shown \(1 systems\)")
    m.expect("TESTLOADER: volume Windows 1")


@case("systems-2-default", systems=2, picker_timeout=3)
def systems_2_default(m):
    m.start()
    m.expect(r"Windows \d \(\w+\) starts in 1 s")
    m.expect(r'starting Boot[0-9A-F]+ "(Windows \d) \(\w+\)" \(the default\)')
    m.expect("TESTLOADER: done")


@case("systems-2-setup", systems=2)
def systems_2_setup(m):
    """The last entry is Setup; the default system chosen there is the default."""
    m.start()
    m.expect(DRAWN)
    m.send(UP, UP, ENTER)
    m.expect(qemuboot.FRONT_PAGE)
    choose(m, "Boot Settings", "The default system,")
    m.expect("Boot Style")
    m.expect("Default System")
    m.screenshot("boot-settings")


@case("gpu-off-once", systems=2)
def gpu_off_once(m):
    m.start()
    name = m.expect(r"1\. (Windows \d) \(\w+\)").group(1)
    m.expect(r"3\. " + name + r" \(\w+\)  no graphics driver, once")
    m.expect(DRAWN)
    m.send("3")
    m.expect("the GPU is hidden from Windows this start: 1")
    m.expect("TESTLOADER: volume " + name)


@case("gpu-off-devicetree", systems=2, variables=[("SystemTableMode", struct.pack("<I", 2), SETTINGS)])
def gpu_off_devicetree(m):
    """No ACPI, no GPU for Windows: no entry for it."""
    m.start()
    m.expect(SHOWN % 2)
    m.expect(r"3\. Setup", refuse="no graphics driver")


@case("replaced", systems=1)
def replaced(m):
    m.start()
    m.expect("TESTLOADER: volume Windows 1")
    m.quiet(1)
    m.qmp("system_reset")
    m.expect(r"PlatformPickOs: not shown \(1 systems\)", timeout=40)
    m.expect("TESTLOADER: volume Windows 1")


def at(x, y):
    """A point of the picture, 800x480, on the panel, 480x800, that is turned by 270."""
    return y, 799 - x


@case("touch", systems=3, screen=PANEL, picker_timeout=30, touch=True)
def touch(m):
    """A drag moves, a tap beside the list does nothing, a tap on an entry starts it."""
    m.start()
    place = m.expect(PLACE)
    m.expect("Two fingers for Setup")
    x, y, high = map(int, place.groups()[9:])
    m.touch(*at(400, 120), to=at(400, 210))
    m.expect(r"> 2\. ", timeout=10)
    m.touch(*at(20, 300))
    m.quiet(2)
    m.refuse("PlatformPickOs: starting")
    name = re.search(r"3\. (Windows \d) ", m.text).group(1)
    m.touch(*at(x + 100, y + 2 * high + high // 2))
    m.expect("TESTLOADER: volume " + name)


@case("touch-setup", systems=2, screen=PANEL, picker_timeout=30, touch=True, language=b"zh-Hans\0")
def touch_setup(m):
    """Two fingers open setup."""
    m.start()
    m.expect("\u53cc\u6307\u8fdb\u5165")
    m.screenshot("list")
    m.touch(*at(400, 240), fingers=2)
    m.expect(qemuboot.FRONT_PAGE)


# ---- how it looks: the screenshots are for a person to look at ----

def look(m):
    m.start()
    m.expect("texts in")
    place = [int(v) for v in m.expect(PLACE).groups()]
    m.expect(DRAWN)
    m.quiet(0.4)
    m.screenshot("counting")
    width, height, data = m.pixels()
    need((width, height) == m.size, "a screen of %dx%d" % (width, height))
    # Nothing runs into the edge of the screen: the bar of the list may, text not.
    edge = [i for y in range(0, height, 2) for i in (3 * (y * width + width - 1),) if min(data[i:i + 3]) > 200]
    need(not edge, "text at the right edge")
    need(place[7] >= min(place[8], 3), "only %d of %d entries on the screen" % (place[7], place[8]))
    m.send(DOWN)
    m.screenshot("stopped")


def nine(m):
    return [emmc(*[windows(m, "Windows 11 IoT Enterprise %d" % (i + 1)) for i in range(4)], linux()),
            card([windows(m, "Windows 10 %d" % (i + 1)) for i in range(4)])]


# Not 480x800: the console needs 640, so the firmware turns the picture; the list
# at that size is in edk2-extras' system-list-host.
for size in (PANEL, (640, 480), (800, 600), (1024, 600), (1280, 720), (1920, 1080)):
    for language, code in (("en", None), ("zh", b"zh-Hans\0")):
        for count, disks in ((2, with_windows(linux())), (9, nine)):
            add_case(look, "look-%dx%d-%s-%d" % (*size, language, count), screen=size, language=code, disks=disks,
                     picker_timeout=20)


@case("no-screen", screen=None, systems=2, language=b"zh-Hans\0")
def no_screen(m):
    """A serial console alone: in English."""
    m.start()
    m.expect(PICKER)
    m.send("2")
    m.expect("TESTLOADER: done")


@case("shell-and-setup", systems=2, screen=PANEL)
def shell_and_setup(m):
    m.start()
    to_setup(m)
    m.screenshot("setup")
    m.send(ESC)
    m.quiet(1)


if __name__ == "__main__":
    sys.exit(qemuboot.main(prepare))
