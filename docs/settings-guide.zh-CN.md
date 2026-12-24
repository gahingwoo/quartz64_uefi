# 固件设置：每个选项是做什么的

[English](settings-guide.md) | 简体中文

适用于 JLCLab (LCKFB) TaishanPi 1M。拿不准就保留默认值，除了下面为 Windows 说明的两项，默认值对 Windows 和 Linux 都合适。

## 进入菜单

重启本板，在屏幕上有标志时：

| 你有 | 这样做 |
|---|---|
| USB 键盘 | 按 Esc 或 F2 |
| 3.1 寸触摸屏 | 双指轻点 |
| 都没有，但有串口线 | 接到调试串口，1500000 波特率、8N1，在终端里按 Esc。菜单会显示在终端里，中文需要 UTF-8 终端 |

在菜单里：方向键移动，Enter 选择，Esc 返回。触摸屏上下拖动是移动，轻点是 Enter，双指是 Esc。双指按住打开屏幕键盘。

换语言：首页的**选择语言**（英文界面里是 Select Language）。

## 保存和恢复

- 保存：按 F10，再按 Y。然后重启，几乎所有选项都在下次启动时生效。
- 撤销刚才的修改：按 Esc 离开页面，问是否保存时按 N。
- 当前页面恢复默认值：按 F9，再按 F10 保存。
- 全部恢复默认值：首页的**重置所有设置**，或在屏幕上有标志时按 F9。会先问你。自己加的启动项也会清除，系统和文件不动。

## 改完以后没有画面

1. 接上另一个屏幕。**输出**设为 **HDMI** 时 DSI 屏幕不亮，接 HDMI 显示器就能看到菜单。
2. 有串口线：按上面的方法在终端里打开菜单，或在本板等待按键时按 F9，选“是”。

能看到菜单，但 Windows 或 Linux 不能启动：用**重置所有设置**。

## 全部选项

用 Windows 之前先改两项：**系统配置表模式**改成 **ACPI**（还要用 Linux 时改成 **ACPI + 设备树**）；没有散热片时把**选最高时的频率 (MHz)**改成 1416。用 Maskrom Studio 安装 Windows 时它会自动设置这两项。

表里的名称和默认值来自菜单的源代码，CI 会核对。你的固件可能较旧，没有其中一些选项。

<!-- menu:options -->

### 首页

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **选择语言**<br>Select Language | 菜单的语言，English 或简体中文。 | 随时可以改，不影响启动的系统。 |
| **启动设置**<br>Boot Settings | 启动哪个系统、开机时是否询问（见下面）。 | 装了两个系统时。 |
| **启动管理器**<br>Boot Manager | 列出本板能启动的全部项目，选哪个就启动哪个，只这一次。 | 想从 U 盘、存储卡或另一个系统启动一次时。 |
| **设备管理器**<br>Device Manager | 网络、安全和工具页面（见下面）。 | 见下面的表。 |
| **启动维护管理器**<br>Boot Maintenance Manager | 启动顺序和控制台设置（见下面）。 | 见下面的表。 |
| **继续**<br>Continue | 离开菜单，启动系统。 | 设置完以后。 |
| **重启**<br>Reset | 重启本板。 | 保存设置以后。 |
| **关机**<br>Shut Down | 关闭本板。 | 拔电源之前。 |
| **重置所有设置**<br>Reset All Settings | 把全部设置恢复成默认值，并清除启动项和安全启动密钥。系统和文件不动。 | 本板启动不正常，又不知道是哪个设置引起的。 |

### 启动设置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **开机方式**<br>Boot Style | **快速启动（选择系统）**：有两个或更多系统时开机列出来让你选。**常规启动**：不询问，直接启动默认系统。 | 快速启动（选择系统） | 不想看到列表时改成**常规启动**。 |
| **默认系统**<br>Default System | 不选择时启动的系统。 | 启动顺序里的第一个系统 | 自动启动的不是你要的系统时。 |
| **选择菜单等待时间**<br>OS Selection Timeout | 列表等待的秒数，1 到 30。 | 3 | 来不及选择时。 |

### RK356x 平台配置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **系统配置表模式**<br>System Table Selection | 用哪种方式向系统描述硬件：Windows 需要 **ACPI** 或 **ACPI + 设备树**，Linux 使用**设备树**。 | 设备树 | 安装 Windows 之前改成 **ACPI**；还要用 Linux 时改成 **ACPI + 设备树**。 |
| **现代待机**<br>Modern Standby | 告诉 Windows 这块板子可以关屏空闲，Windows 因此使用现代待机。 | 启用 | Windows 空闲后板子没有恢复时，改成**禁用**。 |
| **Windows 使用显卡驱动**<br>Windows graphics driver | Windows 使用显卡驱动（wddm-mali），还是自带的基本显示驱动。不影响用设备树启动的系统。 | 开启 | 因为显卡驱动，Windows 停止响应或没有画面时：选**关闭**，进 Windows 更新或卸载驱动，再选**开启**。**仅下次启动关闭**会自动恢复为**开启**。关闭期间只有一个屏幕、一种分辨率，没有 3D，屏幕不会自动关闭。 |
| **CPU 频率**<br>CPU Clock | 固件设定的 CPU 频率。Windows 一直用它，Linux 会自己设定。 | 最高 | 用 Windows 时保持**最高**，并设置下一项**选最高时的频率 (MHz)**。 |
| **选最高时的频率 (MHz)**<br>Limit for Max (MHz) | 选**最高**时使用的频率，对其他几项没有影响。 | 芯片最高频率 | 没有散热片的板子用 Windows 时选 1416。频率更高时可能过热重启。 |
| **CPU 频率 (MHz)**<br>CPU Clock Rate (MHz) | 选**自定义**时使用的频率。 | 816 | 想固定一个频率时。 |
| **启动等待时间（秒）**<br>Boot Timeout (seconds) | 启动画面等待按键的时间。0 不等待，65535 一直等待。 | 5 | 来不及进菜单，或想快一点启动时。设为 0 后很难再进入菜单。 |

### RK356x 平台配置 > 设备树

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **强制使用 UEFI GOP 显示**<br>Force UEFI GOP Display | Linux 沿用固件的画面，不自己控制屏幕。**自动（DSI 屏幕）**只在使用 DSI 屏幕时这样做。 | 自动（DSI 屏幕） | Linux 有 DSI 屏幕驱动时选**禁用**。用 HDMI 时 Linux 黑屏则选**启用**。 |
| **操作系统中的触摸屏**<br>Touch Screen in the OS | 把 DSI 屏幕的触摸控制器告诉 Linux。 | 自动 | 自己的 overlay 已经提供触摸时选**关闭**。 |
| **支持替换 DTB 和 overlay**<br>Support DTB Override & Overlays | 从磁盘加载设备树和 overlay，代替固件自带的。 | 禁用 | Linux 需要 overlay 或自己的设备树时。 |
| **固件修正**<br>Firmware Fix-ups | 对你加载的设备树也做固件的修正。启用上一项后才出现。 | 启用 | 要让自己的设备树保持原样时禁用。 |
| **首选基础 DTB 路径**、**首选 overlay 路径**<br>Preferred Base DTB Path, Preferred Overlays Path | 优先查找的目录或文件。启用上上项后才出现。 | 空 | 文件不在 `\dtb` 或 `\dtb\overlays` 里时。 |

### RK356x 平台配置 > 显示

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **输出**<br>Output | 固件使用哪个屏幕，同一时间只用一个。 | 自动（DSI，然后 HDMI） | 接着 DSI 屏幕但想在 HDMI 上看菜单时选 **HDMI**，DSI 屏幕不会亮。 |
| **DSI 屏幕亮度**<br>DSI Screen Brightness | 开机时 DSI 屏幕的亮度，1 到 254。 | 128 | 进系统前屏幕太亮或太暗时。 |
| **屏幕方向**<br>Screen Mode | GRUB、Ventoy 等启动菜单在 DSI 屏幕上的方向。固件菜单不变。 | 旋转 (800 x 480) | 竖着用板子、想让这些菜单也竖着时选**原始方向 (480 x 800)**。 |

### RK356x 平台配置 > 40针排针

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **40针 UART（实验性）**<br>40-pin UART (experimental) | 40 针排针的 8、10 脚在 Windows 中成为串口。 | 禁用 | Windows 程序要用这个串口时。需要 ACPI 和 rk3xuart 驱动。 |
| **40针 GPIO/I2C/SPI 供应用使用（实验性）**<br>40-pin GPIO/I2C/SPI for apps (experimental) | Windows 程序可以使用 40 针排针上的 GPIO、I2C 和 SPI。 | 禁用 | Windows 程序要用这些引脚时。需要 ACPI。 |
| **40针 PWM（实验性）**<br>40-pin PWM (experimental) | 40 针排针的 12、32、33、35 脚在 Windows 中成为 PWM 输出。 | 禁用 | Windows 程序要用 PWM 时。需要 ACPI 和 rkpwm 驱动。 |

### 启动维护管理器

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **高级启动选项**<br>Advanced Boot Options | 添加、删除启动项，调整顺序。 | 自动启动的不是你要的系统时，把它放到最前。 |
| **从文件启动**<br>Boot From File | 从磁盘启动一个 EFI 文件，只这一次。 | 磁盘上有系统，但**启动管理器**里没有时。 |
| **设置下次启动项**<br>Set Boot Next Value | 只用于下一次启动的启动项。 | 重启后想进一次另一个系统时。 |
| **设置超时时间**<br>Set Time Out Value | 开机标志等待按键的时间，默认 5 秒。 | 和**启动等待时间（秒）**是同一个设置。 |
| **启动设备发现策略**<br>Boot Discovery Policy | 启动时查找哪些设备，默认是**连接所有设备**。 | 不要改。选得少了，可能找不到系统或 USB 键盘。 |
| **驱动程序选项**<br>Driver Options | 启动时加载额外的 EFI 驱动程序。 | 不要改。 |
| **控制台选项**<br>Console Options | 菜单显示在哪里、从哪些键盘读取。 | 不要改：设错了就看不到菜单。 |

### 设备管理器 > 网络协议栈配置

| 选项 | 作用 | 默认 | 什么时候改 |
|---|---|---|---|
| **网络协议栈**<br>Network Stack | 固件自己的网络功能。不影响 Windows 和 Linux 的网络。 | 勾选 | 从不用网络启动、想快一点启动时关闭。 |
| **IPv4 协议栈**<br>IPv4 Stack | 用 IPv4 从网络启动。 | 勾选 | 不要改。 |
| **IPv6 协议栈**<br>IPv6 Stack | 用 IPv6 从网络启动。 | 不勾选 | 启动服务器使用 IPv6 时。 |
| **PXE 启动**<br>PXE Boot | 从网络里的 PXE 服务器启动。 | 勾选 | 启动前总要等网络时关闭。 |
| **HTTP 启动**<br>HTTP Boot | 从网址启动。 | 不勾选 | 有 HTTP 启动服务器时。 |

### 设备管理器，其他页面

| 选项 | 作用 | 什么时候用 |
|---|---|---|
| **RAM 盘配置**<br>RAM Disk Configuration | 在内存里建一个磁盘，重启后消失。 | 只用于测试。 |
| **网络设备列表**<br>Network Device List | 每个网口的地址、VLAN 和 HTTP 启动地址。 | 从网络启动并需要固定地址时。 |
| **TLS 认证配置**<br>TLS Auth Configuration | 从 https 网址启动时使用的证书。 | 用 https 启动时。 |

<!-- /menu:options -->

## 更多

- [TaishanPi 1M](taishanpi-1m.md)（英文）：安装、Windows、Armbian
- [Armbian (U-Boot)](ARMBIAN-ONCE.md)（英文）
