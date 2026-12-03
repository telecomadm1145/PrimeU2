# `PRIME_OS.ROM` 内核完整反编译与子系统分析

> 基于 HP Prime 官方固件 `20250915`（`PRIME_OS.ROM`，1 MB，基址 `0x30000000`）及 Disk A 系统目录（`SDKLIB.DLL`、`KRNLLIB.DLL`、`COREDLL.DLL`、`MD5DLL.DLL`、`armfir.elf`）的静态反编译与控制流/数据流分析。本文档不包含任何专有二进制，仅记录结构与 ABI 分析结论以指导 PrimU2 的 HLE 实现。

---

## 1. 固件与二进制全局结构

| 组件 | 位置 / 基址 | 大小 | 角色说明 |
| :--- | :--- | :--- | :--- |
| `PRIME_OS.ROM` | `0x30000000` | `0x100000`（有效代码/数据约 `560 KB`，`0x30088CA5` 后主要为 `0xFF` 填充） | Besta RTOS (`BXC.OS.1.0`) 内核 + 硬件驱动 + 存储栈 + GDI + Loader |
| 内核 `.data` / `.bss` | `0x30086CBC` → `0x300C0000..0x300E69C8` | `.data` `0x5078` + `.bss` `0x21950` | 启动函数 `0x300001B0` 解压复制 `.data` 到 `0x300C0000` 并清零 `.bss` |
| SRAM 异常向量镜像 | `0x30081AC4` → `0x00000000` | `0xE4` 字节 | `0x30000184` 复制到零地址并经 `0x31FFFF04..0x31FFFF1C` 间接跳转 |
| 模式栈区 | `0x31F70000..0x31F80000` | SVC / Undef / Abort / IRQ / FIQ | `0x30000158` 初始化：`SVC=0x31F70000`，`Undef=0x31F74000`，`Abort=0x31F78000`，`IRQ=0x31F7C000`，`FIQ=0x31F80000` |
| 内核堆区 | `lmalloc` 管理器（`0x300032BC`） | `0x1C00000`（`28 MB`） | 管理对象 `0x300C0108`，支持 `lmalloc` / `lcalloc` / `lrealloc` / `_lfree` / `GetFreeMemory` |
| `SDKLIB.DLL` | Disk A `\WINDOW\SYSTEM\` | `30,208` B（742 导出） | SWI `0x10000`–`0x102E5` 桩库，供应用与固件调用 |
| `KRNLLIB.DLL` | Disk A `\WINDOW\SYSTEM\` | `5,632` B（104 导出） | SWI `0x20000`–`0x20067` 内核扩展服务桩库 |
| `COREDLL.DLL` | Disk A `\WINDOW\SYSTEM\` | `558,592` B（1,787 导出） | WinCE/ARM C++ 标准库与运行库 |
| `MD5DLL.DLL` | Disk A `\WINDOW\SYSTEM\` | `6,144` B（3 导出） | `MD5Init` / `MD5Update` / `MD5Final` |
| `armfir.elf` | Disk A `\programs\misc\` | `ER_RO @ 0x30600000`（`0x7579F0`） | HP Prime 主计算器应用，静态链接 `SDKLIB` 桩并通过 `BL` 调用 **78** 个唯一 SVC |

---

## 2. 启动流程（Boot Chain）

1. **Reset Vector (`0x30000020` → `0x300000D0`)**：
   - 关闭看门狗（`0x53000000 = 0`）、屏蔽 INTC（`0x4A000008 = -1`, `0x4A000048 = -1`）与 EINT（`0x560000A4 = -1`）。
   - 调用 `0x30000158` 设置 5 种 ARM 特权模式栈，随后进入 `0x3007F338`。
2. **早期 C/RAM 与 MMU 初始化 (`0x3007F338` → `0x3001A670`)**：
   - `0x30000184` 拷贝异常向量表到 `0x00000000`；`0x300001B0` 解压内核 `.data` 至 `0x300C0000` 并清零 `.bss`。
   - `0x3001A670`：`0x300032BC` 初始化 `28 MB` 内核堆；`0x30000CBC` 建立 ARM926EJ-S MMU L1/L2 页表并启用 MMU/Cache；`0x3001A7B0` 计算只读代码区 CRC（`"Code Security : os code ro area..."`）；`0x30037510` 初始化设备/驱动/电源/字体框架。
3. **RTOS 调度启动 (`0x30036F50` → `0x30003110` `OSStart`)**：
   - `0x30003110` 创建根 OS 线程 `0x30036E7C`（栈大小 `0x40000` = 256 KB，优先级 `0x20`）并启动多任务调度器（`0x30001D18`）。
4. **根 OS 线程 (`0x30036E7C`)**：
   - 顺序初始化 NAND/Flash（`0x300103CC`）、字体与 GDI（`0x30031374`）、键盘/GPIO/时钟/ADC、挂载 FAT/YAFFS2 磁盘（`0x3003EF84` / `0x3006B390`）。
   - 检测诊断按键时运行 `\\.\DIAGNOSE.ROM`（`0x3007547C`）；常规启动进入 `0x30075BBC`，读取 `A:\FIRSTRUN.INI`（`FirstRunApp` / `RUNING SETTING`）并加载执行目标程序（`armfir.elf`）。

---

## 3. 直接编入内核的 12 个核心子系统

`PRIME_OS.ROM` 不是微内核，而是将大量驱动与子系统直接静态编译进内核映像中（其中若干模块如 YAFFS2 甚至完全不暴露直接对应的 SWI）：

| # | 地址范围 | 子系统 | 关键实现与嵌入特征 |
| :-: | :--- | :--- | :--- |
| 1 | `0x30000000..0x30000F9C` | 启动 / 异常 / MMU / 中断分发 | Reset/Undef/SWI/Prefetch/DataAbort/IRQ/FIQ；`0x300006A4` IRQ、`0x300042A8` FIQ、`0x3007E41C` SWI、`0x30000CBC` MMU |
| 2 | `0x30001000..0x30003A98` | **Besta RTOS (`BXC.OS.1.0`) & 堆** | 线程 TCB、优先级调度、信号量、事件、临界区、消息队列、`OSSetLastError/GetLastError`、`lmalloc/lcalloc/lrealloc/_lfree`、`GetFreeMemory` |
| 3 | `0x30003AA0..0x3000D500` | 电源 / 时钟 / 键盘 / 电池 / LCD 硬件 | `SysPowerOff`、FIQ 电源状态机、UART 调试、PWM 背光与对比度、RTC、电池 ADC、按键扫描 |
| 4 | `0x3000D500..0x30012F00` | **NAND Flash + RS/RR ECC 驱动** | S3C2416/2450 NAND 控制器（4-bit/8-bit RS ECC）、NBFS 分区表、`vnl_read_sector`、`nand_*` |
| 5 | `0x30012F00..0x3001A400` | **USB Host (OHCI) + USB Slave/MSC/HID** | `OHCI` 枚举/传输、`UOSTVbusThread`、HID 设备支持、`USBMassStorageRun` |
| 6 | `0x3001A400..0x3001D400` | 代码安全 / 延时 / 编码与繁简转换 | `Delay`（×10 ms）、`CheckCRC`、GBK/Big5/Shift-JIS/Korean/Thai/UTF-8 (`_MultiByteToWideChar` / `_WideCharToMultiByte` / `Conv*ToUnicode`)、`Tradional2Simple` |
| 7 | `0x3001D400..0x30036000` | **Win32 设备 I/O + 2D GDI + 字体引擎** | `CreateFile/ReadFile/WriteFile/DeviceIoControl`、VirtualLCD/DC 对象、32bpp（`0xFFRRGGBB`）绘图原语、`Printf/WriteString`、光标、图标 |
| 8 | `0x30036000..0x3003B600` | **事件队列 + INI + Root OS 线程** | 触摸/按键事件循环、`SetSystemVariable`（90 项回调表 `0x30084770`）、`GetPrivateProfile*`、`mount_file_disk`、`\\.\DIAGNOSE.ROM` |
| 9 | `0x3003B600..0x30058000` | **FAT12/16/32 + BestaFS + C Stdio + POSIX I/O** | `_afopen/_wfopen/_fread/_fwrite/_afindfirst/_wfindfirst`、`__open/__read/__write/__lseek/__truncate`、完整内置 FAT12/16/32 簇与 BPB 实现（`0x30040000..0x30054000`） |
| 10 | `0x30058000..0x30073C00` | **YAFFS2 + 磨损均衡 (`YAFFS-RWL`) + FTL** | 完整编译 `..\kernel\storage\yaffs2\*.c`、`/yaffs2/vfat/vfat%03i.vdk` 虚拟 FAT 磁盘、FTL 扇区接口（`FTL_*`）、RAM Disk、TAD 城市信息 |
| 11 | `0x30073C00..0x3007B860` | **应用 / ELF / PE 动态加载器** | `LoadProgramA/W`、`ExecuteProgram`、`RunApplicationA/W`、`elf`（重定位/动态库加载）、PE (`_LoadLibraryA/W`, `_GetProcAddress`, `_GetModuleHandleA`)、`\\.\ARMFIR.ROM` |
| 12 | `0x3007B860..0x30088CA5` | ARM 运行库、SWI 分发表、内置点阵字模与 `.data` | `0x3007F45C`（SDKLIB 表）、`0x3007FFF4`（KRNLLIB 表）、`0x30081AC4` Vectors、`0x30083800` 字模表、`0x30086CBC` `.data` |

### 内核直接访问的 S3C2416/2450 硬件 MMIO 外设

| 基址 | 外设模块 | 用途 |
| :--- | :--- | :--- |
| `0x48000000` | SSMC / 静态内存控制器 | 早期内存与休眠控制 |
| `0x49000000` / `0x49800000` | USB UDC / USB Host (OHCI) | USB 从设备与 OHCI 主控制器 |
| `0x4A000000` | INTC 中断控制器 | 屏蔽、Pending (`0x4A000014`/`0x54`)、清除 |
| `0x4C000000` | SYSCON 时钟与电源管理 | 变频、休眠、关机 |
| `0x4C800000` | TFT LCD 控制器 | 刷新与开关控制 |
| `0x4E000000` | NAND Flash 控制器 | Flash 命令/地址/数据与硬件 ECC |
| `0x50000000` / `0x4000` / `0x8000` | UART 0/1/2 | 调试串口输出 |
| `0x51000000` | PWM 定时器 | OS tick (`Timer1`) 与蜂鸣器/背光 |
| `0x53000000` | Watchdog Timer | 启动禁能与系统复位 |
| `0x54000000` | IIC / I2C 总线 | PMU / 外部器件通信 |
| `0x55000000` | IIS / I2S 音频 | 音频外设控制 |
| `0x56000000` | GPIO & EINT (`GPA..GPJ`) | 键盘矩阵扫描、按键 EINT、USB 插入检测 |
| `0x57000000` | RTC | 系统日期与时间读取/设置 |
| `0x58000000` | ADC / 触摸屏控制器 | 电阻触摸坐标与电池电压采样 |

---

## 4. 双 SWI 分发表机制

`PRIME_OS.ROM` 中的主 SWI 入口（`0x3007E41C`）根据指令立即数高位同时分发两张系统表（共 846 项）：

```text
0x3007E420: ldr r0, [lr, #-4]
0x3007E424: bic r0, r0, #0xff000000
0x3007E428: tst r0, #0x10000   --> 查表 0x3007F45C (SDKLIB: 0x10000..0x102E5, 共 742 项)
0x3007E430: tst r0, #0x20000   --> 查表 0x3007FFF4 (KRNLLIB: 0x20000..0x20067, 共 104 项)
```

| 服务表 | ROM 地址 | 数量 | 内核中真实实现 | 内核中空桩 (`bx lr` / `mov r0, #C; bx lr`) | PrimU2 当前状态 |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **SDKLIB (`0x10000..0x102E5`)** | `0x3007F45C` | 742 | 321 | 421 | 已实现 **313** 项（覆盖内核非空桩 **296 / 321 = 92.2%**，`0` 个空占位） |
| **KRNLLIB (`0x20000..0x20067`)** | `0x3007FFF4` | 104 | 42 | 62 | 已全量接入 **104 / 104（100.0%）**（实函数 **42 / 42** + ROM 兼容桩 62 项，详见 [svc_krnl.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/svc_krnl.cpp)） |

> 合计：`SDKLIB` + `KRNLLIB` 共 **846** 项，PrimU2 已分发 **417** 项；其中原厂内核非空桩共 **363** 项，已实现 **338 / 363（93.1%）**。

---

## 5. 从 `PRIME_OS.ROM` 反编译确认的关键 ABI 细节

1. **SVC 5+ 栈参数偏移**：SDKLIB 桩函数在进入 `swi` 前执行 `push {r0}; push {lr}`，因此栈上第 5 个及后续参数位于 `[sp + 8 + (N - 4) * 4]`（已在 [Marshal.h](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/Marshal.h) 修复）。
2. **GDI 像素与矩形边界**：`SetPixel` (`0x3003019C`) 写入小端 32bpp `0xFF000000 | (color & 0x00FFFFFF)`（内存顺序 `B, G, R, 0xFF`）；`FillRect` / `ClearSetArea` / `GetImage` 的坐标 `[x0, y0, x1, y1]` 均为**闭区间**（包含 `x1` 与 `y1`）；`GetWindowSize` 返回值包含 `0x14` 字节的 `LCD_MAGIC` 头大小。
3. **字符集与宽窄转换**：`_MultiByteToWideChar` (`0x3001BA34`) 忽略第 6 参数 `cchWideChar`，以 `lpWideCharStr == NULL` 作为查询缓冲区字节数的信号；`ConvStrToUnicode` (`0x3001B800`) 支持 `charset & 0x8000`（原样 `wcscpy`）及 `1`=Big5、`4`=SJIS、`8`=Korean、`0x10`=Thai、`0x7FFF`=UTF-8、`0xFFFF`=GBK。
4. **文件与 POSIX I/O 语义**：
   - `_afgetattr`/`_wfgetattr` 仅接收 1 个参数（路径），直接返回 FAT 属性位掩码或 `-1`。
   - `_feof` 与 `__eof` 直接比较 `cur_pos >= file_size`，不依赖 C 库粘性 EOF 标志。
   - `_getdiskchar` 映射：`0 -> 'C'`、`1 -> 'A'`、`2 -> 'B'`、`>=3 -> 'A' + disk`。
   - `__lseeki64`（`0x3007AAA8`）与 `__truncate`（`0x3007AADC`）使用**非 8 字节对齐**的寄存器传参：`r0=fd, r1=lo32, r2=hi32 (, r3=origin)`，并将 64 位返回值写入 `(r0, r1)`。
5. **时间与延时**：`Delay(r0)`（`0x3001A4F8`）以 `10 ms` 为单位（内部乘以 10）。
6. **`armfir.elf` 运行期依赖**：`armfir.elf` 静态链接并直接 `BL` 调用 **78** 个 `SDKLIB` 服务，当前 **78 / 78（100.0%）** 均已在 [Services.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/Services.cpp) 实现，驱动文件与 `CreateFile`/`ReadFile`/`WriteFile`/`DeviceIoControl` 位于 [svc_devices.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/svc_devices.cpp)。
