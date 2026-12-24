# Boot tests in QEMU

`Platform/QemuTest` is an image for QEMU's `virt` machine with the TaishanPi 1M's boot manager: the start list, Boot Settings, Armbian's U-Boot, the Chinese font and the patches to EDK2. `QemuBoardDxe` stands in for the hardware below them: a screen of any size and the eMMC controller of a disk.

`test.py` boots it once per test and drives it over the serial console and QEMU's monitor: on which drive the Armbian is that U-Boot starts, settings of an older firmware, the graphics driver switch, a touch on an entry, no screen, and the list at the board's screen sizes in English and Chinese (`look-*`, for a person to look at). Any assert or exception fails a test. The CI job is `qemu-boot`; its artifact has the console text and the screenshots.

```sh
scripts/tests/qemu-boot/run.sh                 # build, then all tests
scripts/tests/qemu-boot/run.sh build
scripts/tests/qemu-boot/run.sh test look-      # only these (the start of the name is enough)
```

It needs what a firmware build needs, and `qemu-system-arm`, `dosfstools` and `mtools`. The code that starts QEMU is QemuTestPkg of [edk2-extras](https://github.com/gahingwoo/edk2-extras). Results are in `Build/qemu-boot/<test>/`.

Not covered: everything of a real board: the VOP2 with its turned picture, HDMI, DSI, USB and storage controllers, clocks, ACPI tables and timing.
