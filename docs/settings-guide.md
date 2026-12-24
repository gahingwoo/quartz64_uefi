# Firmware settings: what each option does

English | [简体中文](settings-guide.zh-CN.md)

For the JLCLab (LCKFB) TaishanPi 1M. Not sure about an option? Leave the default: it is right for Windows and for Linux, except the two marked below for Windows.

## Open the menu

Restart the board and do one of these while the logo is on the screen:

| You have | Do this |
|---|---|
| A USB keyboard | Press Esc or F2 |
| The 3.1 inch touch screen | Tap with two fingers |
| Neither, but a serial adapter | Connect it to the debug port, 1500000 baud, 8N1, and press Esc in the terminal. The menu appears there, in Chinese with a UTF-8 terminal |

In the menu: arrow keys and Enter, Esc to go back. On a touch screen drag up or down to move, tap for Enter, two fingers for Esc. Hold two fingers for the on-screen keyboard.

To change the language, open **Select Language** on the first page.

## Save, and go back

- Save: F10, then Y. Restart the board: nearly every option works from the next start.
- Undo what you just changed: leave the page with Esc and answer N when it asks to save.
- Defaults for the open page: F9, then F10 to save.
- Defaults for everything: **Reset All Settings** on the first page, or F9 while the logo is on the screen. It asks first. It also forgets boot entries you added; systems and files stay.

## No picture after a change

1. Connect the other screen. With **Output** on **HDMI** the DSI screen stays dark; an HDMI monitor shows the menu again.
2. With a serial adapter: open the menu in the terminal as above, or press F9 there while the board waits for a key, and answer Yes.

If the board shows the menu but Windows or Linux no longer starts, use **Reset All Settings**.

## The options

For Windows change two things first: **System Table Selection** to **ACPI** (or **ACPI + Devicetree** if you also start Linux), and **Limit for Max (MHz)** to 1416 if the board has no heatsink. Maskrom Studio sets both when it installs Windows.

Names and defaults in these tables come from the menu's source, and CI checks them. Your firmware may be older and lack some options.

<!-- menu:options -->

### Front page

| Option | What it does | When to use it |
|---|---|---|
| **Select Language**<br>选择语言 | The language of the menus, English or 简体中文. | Any time; it does not change the system you start. |
| **Boot Settings**<br>启动设置 | Which system starts, and whether you are asked (below). | You have two systems. |
| **Boot Manager**<br>启动管理器 | Lists everything the board can start and starts the one you choose, once. | To start a USB stick, a card or the other system once. |
| **Device Manager**<br>设备管理器 | Network, security and tool pages (below). | See the tables below. |
| **Boot Maintenance Manager**<br>启动维护管理器 | The boot order and console settings (below). | See the table below. |
| **Continue**<br>继续 | Leaves the menu and starts the system. | When you are done. |
| **Reset**<br>重启 | Restarts the board. | After you saved a setting. |
| **Shut Down**<br>关机 | Turns the board off. | Before you pull the plug. |
| **Reset All Settings**<br>重置所有设置 | Puts every setting back to its default and forgets boot entries and Secure Boot keys. Systems and files stay. | The board does not start as it did and you do not know which setting it was. |

### Boot Settings

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Boot Style**<br>开机方式 | **Quick start (system picker)** lists the systems at power-on when there are two or more. **Normal boot** starts the default without asking. | Quick start (system picker) | Set **Normal boot** if you never want the list. |
| **Default System**<br>默认系统 | The system that starts when you choose nothing. | the first system in the boot order | The wrong system starts by itself. |
| **OS Selection Timeout**<br>选择菜单等待时间 | How many seconds the list waits, 1 to 30. | 3 | You need more time to choose. |

### RK356x Platform Configuration

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **System Table Selection**<br>系统配置表模式 | How the hardware is described to the system: Windows needs **ACPI** or **ACPI + Devicetree**, Linux uses **Devicetree**. | Devicetree | Before you install Windows: **ACPI**, or **ACPI + Devicetree** if you also start Linux. |
| **Modern Standby**<br>现代待机 | Tells Windows that the board can idle with the screen off, so Windows offers Modern Standby. | Enabled | **Disabled** if the board does not come back after Windows was idle. |
| **Windows graphics driver**<br>Windows 使用显卡驱动 | Whether Windows uses the graphics driver (wddm-mali) or its own basic display driver. Not for a system started with the device tree. | On | Windows hangs or shows nothing because of the graphics driver: **Off**, start Windows, update or remove the driver, then **On**. **Off, next start only** goes back to **On** by itself. While it is off there is one screen, one resolution and no 3D, and the screen does not switch off. |
| **CPU Clock**<br>CPU 频率 | The CPU clock the firmware sets. Windows keeps it, Linux sets its own. | Max | For Windows leave it at **Max** and set **Limit for Max (MHz)** below. |
| **Limit for Max (MHz)**<br>选最高时的频率 (MHz) | The highest clock that **Max** uses. Low, Default and Custom are not affected. | No limit | For Windows on a board without a heatsink: 1416. At a higher clock it can get too hot and restart. |
| **CPU Clock Rate (MHz)**<br>CPU 频率 (MHz) | The clock used by **Custom**. | 816 | You want one fixed clock. |
| **Boot Timeout (seconds)**<br>启动等待时间（秒） | How long the start screen waits for a key. 0 does not wait, 65535 waits for ever. | 5 | You miss the moment to enter the menu, or want a faster start. With 0 you can hardly enter the menu. |

### RK356x Platform Configuration > Device Tree

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Force UEFI GOP Display**<br>强制使用 UEFI GOP 显示 | Linux keeps the firmware's picture and does not drive the screen itself. **Auto (DSI screen)** does so only with the DSI screen. | Auto (DSI screen) | Set **Disabled** when your Linux has a driver for the DSI screen. Set **Enabled** when Linux goes black on HDMI. |
| **Touch Screen in the OS**<br>操作系统中的触摸屏 | Tells Linux about the touch panel of the DSI screen. | Auto | Set **Off** when your own overlay already does it. |
| **Support DTB Override & Overlays**<br>支持替换 DTB 和 overlay | Loads a device tree and overlays from the disk instead of the built-in one. | Disabled | You need an overlay, or a device tree of your own, for Linux. |
| **Firmware Fix-ups**<br>固件修正 | Applies the firmware's corrections to the device tree you load. Shown only with the option above. | Enabled | Disable it if your device tree must stay exactly as it is. |
| **Preferred Base DTB Path**, **Preferred Overlays Path**<br>首选基础 DTB 路径、首选 overlay 路径 | The folder or file to look for first. Shown only with the option two rows up. | empty | Your files are not in `\dtb` or `\dtb\overlays`. |

### RK356x Platform Configuration > Display

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Output**<br>输出 | Which screen the firmware uses. It drives one at a time. | Auto (DSI, then HDMI) | The DSI screen is attached but you want the menu on HDMI: **HDMI**. The DSI screen then stays dark. |
| **DSI Screen Brightness**<br>DSI 屏幕亮度 | The brightness of the DSI screen at start, 1 to 254. | 128 | The screen is too bright or too dark before the system starts. |
| **Screen Mode**<br>屏幕方向 | How boot menus such as GRUB and Ventoy appear on the DSI screen. The firmware's menu does not change. | Landscape (turned) | You hold the board upright and want those menus upright: **Portrait (native)**. |

### RK356x Platform Configuration > 40-pin header

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **40-pin UART (experimental)**<br>40针 UART（实验性） | Pins 8 and 10 of the 40-pin header become a serial port in Windows. | Disabled | Your Windows program needs that port. It needs ACPI and the rk3xuart driver. |
| **40-pin GPIO/I2C/SPI for apps (experimental)**<br>40针 GPIO/I2C/SPI 供应用使用（实验性） | Windows programs can use the GPIO, I2C and SPI pins of the 40-pin header. | Disabled | Your Windows program needs those pins. It needs ACPI. |
| **40-pin PWM (experimental)**<br>40针 PWM（实验性） | Pins 12, 32, 33 and 35 of the 40-pin header become PWM outputs in Windows. | Disabled | Your Windows program needs PWM. It needs ACPI and the rkpwm driver. |

### Boot Maintenance Manager

| Option | What it does | When to use it |
|---|---|---|
| **Advanced Boot Options**<br>高级启动选项 | Add, delete and reorder boot entries. | The wrong system starts by itself: put yours first. |
| **Boot From File**<br>从文件启动 | Starts one EFI file from a disk, once. | A system is on the disk but not in **Boot Manager**. |
| **Set Boot Next Value**<br>设置下次启动项 | The entry for the next start only. | You want another system once, after a restart. |
| **Set Time Out Value**<br>设置超时时间 | How long the logo waits for a key. The default is 5 seconds. | The same setting as **Boot Timeout (seconds)**. |
| **Boot Discovery Policy**<br>启动设备发现策略 | Which devices the firmware looks for at start. The default is **Connect All Devices**. | Leave it. With less, a system or a USB keyboard may not be found. |
| **Driver Options**<br>驱动程序选项 | Loads extra EFI drivers at start. | Leave it. |
| **Console Options**<br>控制台选项 | Where the menu is shown and which keyboards it reads. | Leave it: a wrong value leaves you without a menu. |

### Device Manager > Network Stack Configuration

| Option | What it does | Default | When to change it |
|---|---|---|---|
| **Network Stack**<br>网络协议栈 | The network inside the firmware. The network of Windows and Linux is not affected. | on | Disable it for a faster start if you never start from the network. |
| **IPv4 Stack**<br>IPv4 协议栈 | IPv4 for starting from the network. | on | Leave it. |
| **IPv6 Stack**<br>IPv6 协议栈 | IPv6 for starting from the network. | off | Your boot server uses IPv6. |
| **PXE Boot**<br>PXE 启动 | Starting from a PXE server in your network. | on | Disable it if the board waits for the network before it starts. |
| **HTTP Boot**<br>HTTP 启动 | Starting from a web address. | off | You have an HTTP boot server. |

### Device Manager, other pages

| Option | What it does | When to use it |
|---|---|---|
| **RAM Disk Configuration**<br>RAM 盘配置 | Makes a disk in memory; it is gone after a restart. | For tests only. |
| **Network Device List**<br>网络设备列表 | Addresses, VLAN and HTTP boot address of each network port. | You start from the network and need a fixed address. |
| **TLS Auth Configuration**<br>TLS 认证配置 | Certificates for starting from an https address. | You start over https. |

<!-- /menu:options -->

## More

- [TaishanPi 1M](taishanpi-1m.md): install, Windows, Armbian
- [Armbian (U-Boot)](ARMBIAN-ONCE.md)
