# PrimU2

<p align="center">
  <b>HP Prime High-Level Emulator</b><br>
  <i>基于 Unicorn Engine 构建的 HP Prime 计算器 HLE 模拟器</i>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-Windows-blue?style=flat-square" alt="Platform">
  <img src="https://img.shields.io/badge/arch-x86__64-orange?style=flat-square" alt="Architecture">
  <img src="https://img.shields.io/badge/license-GPL--v2-green?style=flat-square" alt="License">
  <img src="https://img.shields.io/badge/firmware-20250915-red?style=flat-square" alt="Firmware">
</p>

<p align="center">
  <b>中文</b> | <a href="README.en.md">English</a>
</p>

---

## 简介

**PrimU2** 是一个面向 **HP Prime** 图形计算器（V1 / V2 / G1）的高层次模拟器（HLE, High-Level Emulator）。与全系统模拟不同，PrimU2 通过拦截固件的系统服务调用（SVC）并在宿主机上直接实现这些调用来运行计算器固件，同时对关键 MMIO 外设与设备 I/O 提供高层次抽象。

核心 CPU 仿真由 [Unicorn Engine](https://github.com/unicorn-engine/unicorn) 提供，PrimU2 在其上实现了内存管理、1:1 多线程调度、中断与定时器、虚拟文件系统、LCD 渲染、远程 GDB 调试及 MCP 自动化控制等功能。

> **注意：** PrimU2 目前仅针对 HP Prime 固件版本 **20250915** 进行测试，其他版本不受官方支持。

---

## 文档导航

| 文档 | 内容 |
|---|---|
| [架构与内部实现](docs/architecture.md) | 总体架构、虚拟内存布局、1:1 线程模型、中断/定时器、SVC 分发、VFS 与虚拟设备 |
| [内核反编译与子系统分析](docs/kernel-analysis.md) | `PRIME_OS.ROM` 内存映射、启动链、12 个内置子系统、双 SWI 表（`SDKLIB` / `KRNLLIB`）与 ABI 分析 |
| [调试与远程 GDB 指南](docs/debugging.md) | 远程 GDB Stub（`:2345`）、ImGui 调试工作台（SVC/Block/Memory/Component Tree）与 FaultHandler |
| [远程控制、MCP 与管道桥接](docs/remote-and-tools.md) | TCP CommandServer（`:4321`）、`mcp_server.py` 8 个 MCP 工具与 `HpInterOp` 管道桥接 |

---

## 特性状态

### ✅ 已实现

| 模块 | 说明 |
|---|---|
| **ELF / OS ROM 加载** | 加载 `PRIME_OS.ROM` 至 `0x30000000`，解析并加载 ARM ELF（`armfir.elf`）或 PE32 可执行文件 |
| **PE DLL 加载器** | 支持 `LoadLibraryA` / `FreeLibrary` / `GetModuleFileNameA` 等，处理节映射、导入/导出表与重定位 |
| **虚拟文件系统** | 将虚拟机磁盘操作映射到宿主机 `.\prime_data\<Drive>`，支持 ANSI / Unicode 路径与加载器子文件 API |
| **LCD 与面板 UI** | 320×240 LCD 独立 Win32 窗口 + SDL2/ImGui 停靠面板（支持鼠标触控与虚拟按键） |
| **1:1 多线程** | 每个 guest 线程拥有独立的 Unicorn 引擎实例并共享 `MemoryManager` 物理内存映射 |
| **同步原语** | Event、Semaphore、Critical Section 与 Message Queue 的创建 / 等待 / 投递 / 释放 |
| **内存管理** | 静态映射 + 预映射动态堆（`0x20000000`，256 MB 区域，带 canary cookie 检测与空闲块合并） |
| **中断与 PWM 定时器** | `InterruptController` 专用 ISR 分发线程 + `TimerController` S3C2416X 5 通道定时器（`0x51000000`） |
| **SVC 服务表** | 700+ 系统服务 ID 定义（`0x10000`–`0x102E5`），覆盖线程、文件、系统、电源、设备 I/O 等核心调用 |
| **设备 I/O 与 USB 桥接** | `DeviceIoControl` 支持 `BAT`、`ARCH`、`FACTORY`（持久化 `frp_data.bin`）、`USB`、`USBHOST`，经 `\\.\pipe\primu` 透明桥接 |
| **远程 GDB 调试** | 内置 GDB RSP Stub（默认端口 `2345`），支持寄存器、内存、断点、单步与多线程切换 |
| **可视化调试与崩溃诊断** | ImGui 调试工作台（SVC 日志、内存编辑器、基本块追踪、Desktop 组件 RTTI 浏览器）+ Capstone 异常栈回溯 |
| **TCP / MCP 自动化控制** | 内置 TCP CommandServer（`127.0.0.1:4321`）与 [mcp_server.py](mcp_server.py)（提供 8 个 MCP 工具） |

### ❌ 尚未实现 / 局限

| 模块 | 说明 |
|---|---|
| **GDI 绘图 API** | `DrawLine`、`FillRect`、`DrawCircle` 等图形原语 |
| **完整 USB OTG 枚举** | 当前主要通过 IOCTL 与命名管道桥接数据包，未模拟完整 USB 描述符/枚举协议栈 |
| **精确电池模拟** | `BAT` 设备返回固定模拟电量与 ADC 值 |
| **跨平台支持** | 当前仅支持 Windows（依赖 Win32 API、Winsock2、Named Pipe 与 MSVC） |

---

## 依赖与编译

### 环境要求

- **操作系统：** Windows 10 / 11（x64）
- **IDE / 编译器：** Visual Studio 2022 或更高版本（平台工具集 `v143`，C++23 `/std:c++23`）

### 第三方依赖

| 库 | 用途 | 集成方式 |
|---|---|---|
| [Unicorn Engine](https://github.com/unicorn-engine/unicorn) | ARM CPU 仿真 | 已包含预编译库（`include/unicorn`、`lib/`） |
| [Capstone](https://github.com/capstone-engine/capstone) | 反汇编引擎（异常堆栈诊断） | 已包含预编译库（`include/capstone`、`lib/`） |
| [ELFIO](https://github.com/serge1/ELFIO) | ELF 文件解析 | 已包含头文件（`include/elfio`） |
| [Dear ImGui](https://github.com/ocornut/imgui) | 调试 GUI 与内存编辑器 | 源码已包含在 `PrimU/` 中 |
| [SDL2](https://www.libsdl.org/) | ImGui 渲染后端 | 通过 NuGet 管理（`PrimU/packages.config`，`2.32.8`） |

### 编译步骤

1. 克隆仓库：
   ```bash
   git clone https://github.com/telecomadm1145/PrimeU2.git
   cd PrimeU2
   ```
2. 使用 Visual Studio 打开 `PrimU.sln`。
3. 首次生成前请确保启用 **NuGet 包还原**（自动下载 `sdl2.nuget`）。
4. 选择 `Release | x64` 配置并生成解决方案（`Ctrl+Shift+B`）。构建完成后 `PostBuildEvent` 会自动将 `lib/*.dll` 复制到输出目录。

---

## 运行

### 1. 准备固件文件

从 HP Prime 固件更新文件（版本 **20250915**）中提取 **Disk A** 及 **PRIME_OS.ROM**（参见 [HP Prime 固件文件说明](https://tiplanet.org/hpwiki/index.php?title=HP_Prime/Firmware_files)）：

- `APPDISK.DAT` 内部包含一个从 8 KB 偏移处开始的 FAT-16 文件系统，可使用 7-Zip 等工具提取得到 Disk A 内容。
- 将以下文件放置到运行目录（即 `PrimU.exe` 所在的工作目录）：

```
<工作目录>/
├── PrimU.exe
├── PRIME_OS.ROM                    ← 加载至 0x30000000 的 OS ROM
├── syscalls_sdk.json               ← SVC ID ↔ 名称映射表（位于 PrimU/）
├── Prime_compact.bmp               ← （可选）ImGui 虚拟按键面板真机皮肤图
├── unicorn.dll / capstone.dll / libwinpthread-1.dll / libgcc_s_seh-1.dll / SDL2.dll
└── prime_data/
    └── A/
        └── programs/
            └── misc/
                └── armfir.elf      ← 固件主程序
```

### 2. 启动模拟器

```bash
PrimU.exe
```

程序会自动加载 `syscalls_sdk.json`、`PRIME_OS.ROM` 和 `prime_data\A\programs\misc\armfir.elf`。如果启用了 GDB Stub（默认开启），主线程会在 `0.0.0.0:2345` 等待调试器连接；连接并继续执行后，LCD 窗口与 ImGui 调试工作台将显示计算器画面。

> 若不需要等待 GDB 连接即可运行，可在 [PrimU/executor.cpp](PrimU/executor.cpp) 中注释 `#define ENABLE_GDB_STUB` 后重新编译。

### 3. 键盘映射

Win32 LCD 窗口将 PC 键盘按键映射到 HP Prime 物理按键（详见 [PrimU/LCD.cpp](PrimU/LCD.cpp)）：

| PC 按键 | HP Prime 按键 | PC 按键 | HP Prime 按键 |
|---|---|---|---|
| `Esc` | ESC | `Q / W / E / R / T` | Vars / Toolbox / Math / a b/c / x^y |
| `↑ ↓ ← →` | 方向键 | `Y / U / I / O / P` | SIN / COS / TAN / LN / LOG |
| `Enter` | ENTER | `A / S / D / F / G` | x^2 / +/- / () / EEX / ON |
| `Backspace` | DEL | `H / J / K / L` | Symb / Menu / Plot / Num |
| `Space` / `Shift` | Space / Shift | `Z / X / C / V` | View / xtθn / CAS / Alpha |
| `0–9`（含小键盘） | 数字 `0–9` | `B / N / M` | Home / Help / Apps |
| `,` `/` `*` `.` `-` `=` | `,` `/` `*` `.` `+` `-` | 鼠标操作 | 直接点击/拖拽屏幕或 ImGui 虚拟按键 |

---

## 项目结构

```
PrimeU2/
├── PrimU.sln                        # Visual Studio 解决方案
├── mcp_server.py                    # Python MCP 服务端（连接 127.0.0.1:4321）
├── event_handler.h                  # 逆向分析参考头文件
├── docs/                            # 详细技术文档
│   ├── architecture.md / .en.md     # 架构、内存布局、线程、中断/定时器、VFS
│   ├── kernel-analysis.md / .en.md  # PRIME_OS.ROM 完整反编译与子系统分析
│   ├── debugging.md / .en.md        # GDB Stub、ImGui 调试面板、FaultHandler
│   └── remote-and-tools.md / .en.md # TCP CommandServer、MCP、HpInterOp
├── PrimU/                           # 主模拟器 C++ 工程
│   ├── PrimU.cpp                    # 程序入口
│   ├── executor.cpp/h               # 核心执行器（初始化内存、启动 GDB/INTC/TCP 服务）
│   ├── executable.cpp/h             # ELF / PRIME_OS.ROM / PE32 加载器
│   ├── PELoader.cpp/h               # PE DLL 映像加载与导入/导出解析
│   ├── MemoryManager.cpp/h          # 虚拟内存管理（静态映射 + 动态堆）
│   ├── MemoryBlock.cpp/h, MemoryChunk.cpp/h
│   ├── Thread.cpp/h                 # 1:1 Guest 线程抽象（每线程独立 Unicorn 实例）
│   ├── ThreadHandler.cpp/h          # 线程生命周期管理器
│   ├── SyncPrimitives.h, Win32SyncPrimitives.cpp/h
│   ├── InterruptController.cpp/h    # S3C2440 风格中断控制器与专用 ISR 线程
│   ├── TimerController.cpp/h        # S3C2416X 5 通道 PWM 定时器（0x51000000）
│   ├── SvcDispatcher.cpp/h          # UC_HOOK_INTR SVC 分发器
│   ├── Services.cpp/h, handlers.h, Marshal.h, interrupts.h
│   ├── svc_common.cpp/h             # VMPath 与 VFileSystem 基础设施
│   ├── svc_devices.cpp              # Win32 设备文件 I/O、16 个内置驱动与 Master 标识
│   ├── svc_filesystem.cpp           # 文件 I/O、POSIX I/O、目录、磁盘、INI、通配符查找
│   ├── svc_gdi.cpp                  # 2D GDI 绘图、虚拟 LCD、文字/字体渲染与光标/图标
│   ├── svc_krnl.cpp                 # KRNLLIB (0x20000..0x20067) 内核扩展服务（FTL/NAND/TAD）
│   ├── svc_system.cpp               # 系统变量、编码、PE/模块、中断/电源、事件、剪贴板
│   ├── svc_thread.cpp               # 线程与同步原语 handler
│   ├── FaultHandler.cpp/h           # 内存故障捕获与 Capstone 反汇编/调用栈回溯
│   ├── GdbStub.cpp/h                # 远程 GDB RSP 调试服务端（端口 2345）
│   ├── CommandServer.cpp/h          # TCP 远程命令服务端（端口 4321）
│   ├── HpInterOp.cpp                # Named Pipe (\\.\pipe\primu) USB 桥接
│   ├── LCD.cpp/h                    # Win32 LCD 窗口与 SDL2/ImGui 调试界面
│   ├── PrimeObj.h                   # CComponent / RTTI 解析（Desktop 组件浏览器）
│   ├── svclogwin.h, log.h, logbuf.h, dbgout.cpp, vprintf.cpp/h
│   ├── imgui*.cpp/h, imconfig.h, imstb_*.h, imgui_memory_editor.h
│   ├── packages.config              # SDL2 NuGet 依赖配置
│   └── syscalls_sdk.json            # SVC ID ↔ 名称映射表
├── include/                         # unicorn / elfio / capstone 头文件
├── lib/                             # 预编译 unicorn / capstone 库及运行期 DLL
└── LICENSE                          # GPL v2
```

---

## 相关项目

- [PrimeU](https://github.com/opcod3/PrimeU) — 原始 PrimeU 项目
- [qemuPrime](https://github.com/Gigi1237/qemuPrime) — 基于 QEMU 的 HP Prime 模拟
- [ripem](https://github.com/boricj/ripem) — HP Prime 系统替换（停止维护）
- [Linux-For-HPPrime-V2](https://github.com/Repeerc/Linux-For-HPPrime-V2) — 在 HP Prime V2 上运行 Linux
- [prinux (G2)](https://github.com/zephray/prinux) — HP Prime G2 上的 Linux
- [Project-Muteki](https://github.com/Project-Muteki) — Besta/Muteki 平台逆向工程与开发

---

## 许可证

本项目基于 **GNU General Public License v2 (GPL-2.0)** 发布，详见 [LICENSE](LICENSE) 文件。
