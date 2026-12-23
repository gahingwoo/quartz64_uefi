# USB disk mode on the TaishanPi 1M

Device Manager > USB Disk Mode shows the eMMC or an SD card to a PC as a USB
disk, for writing or copying an OS image with any tool, over the USB-C port
at USB 2 speed. An installer on the PC can also ask for it
([edk2-extras](https://github.com/gahingwoo/edk2-extras/blob/usb-disk-auto/docs/USB-DISK-AUTO.md)).

**Not in the released firmware:** the mode waits for a USB ID of its own. Build
it for your own board with `USB_DISK=1 make sdcard BOARDS=TAISHANPI-1M`. Not run
on a board yet.

The same port powers the board. Connect it to the PC before you switch on,
and do not unplug it while the mode runs: the board goes off. A weak PC port
may not power the board; then use the external power connector, and read
LCKFB's warning about using both at once first. Eject the disk on the PC when
you are done; the board restarts. Writing to the eMMC can erase everything on
it, the firmware included.
