# 架构与内部实现

本文档介绍 **PrimU2** 的核心架构、内存布局、线程调度、中断与定时器子系统、SVC 服务分发、虚拟文件系统及虚拟设备实现。

---

## 1. 总体架构

PrimU2 采用 **高层次模拟（HLE, High-Level Emulator）** 架构：

- **CPU 仿真**：基于 [Unicorn Engine](https://github.com/unicorn-engine/unicorn)（ARM / Thumb 模式）。
- **1:1 线程模型**：每个 guest 线程拥有独立的 `uc_engine` 实例与原生 `std::thread`，所有引擎共享 `MemoryManager` 管理的宿主机物理内存块。
- **系统调用拦截**：guest 执行 `SVC` 指令触发 `UC_HOOK_INTR`，由 `SvcDispatcher` 查表派发至 `Services` 注册的宿主机 C++ handler。
- **硬件外设抽象**：模拟 LCD 帧缓冲、S3C2416X 定时器 MMIO、S3C2440 风格中断控制器及虚拟设备 `DeviceIoControl`。

```
┌──────────────────────────────────────────────────────────────────────┐
│                             PrimU2 Host                              │
│                                                                      │
│  ┌──────────────┐   ┌────────────────────┐   ┌────────────────────┐  │
│  │ Executable / │──▶│  Executor / Thread │──▶│  SDL2 + ImGui UI   │  │
│  │ PE Loader    │   │  (Unicorn ARM/Thumb)│   │  + Win32 LCD Window│  │
│  └──────────────┘   └─────────┬──────────┘   └────────────────────┘  │
│                               │                                      │
│         ┌─────────────────────┼─────────────────────┐                │
│         ▼                     ▼                     ▼                │
│  ┌─────────────┐      ┌───────────────┐     ┌──────────────┐         │
│  │SvcDispatcher│      │TimerController│     │ FaultHandler │         │
│  │ (UC_HOOK_INTR)     │(0x51000000 MMIO)    │(MEM_INVALID) │         │
│  └──────┬──────┘      └───────┬───────┘     └──────────────┘         │
│         │                     ▼                                      │
│         │             ┌───────────────┐     ┌──────────────┐         │
│         │             │InterruptCtrl  │     │   GdbStub    │         │
│         │             │(ISR 专用线程)  │     │ (TCP :2345)  │         │
│         │             └───────────────┘     └──────────────┘         │
│         ▼                                                            │
│  ┌────────────────────────────────────────────────────────┐          │
│  │                    SVC Service Table                   │          │
│  │  svc_thread │ svc_filesystem │ svc_system │ HpInterOp  │          │
│  └──────┬──────┴────────┬───────┴─────┬──────┴─────┬──────┘          │
│         ▼               ▼             ▼            ▼                 │
│  ┌────────────┐  ┌────────────┐ ┌───────────┐ ┌──────────┐           │
│  │Win32 Sync  │  │VFileSystem │ │MemoryMgr  │ │Named Pipe│           │
│  │Primitives  │  │(prime_data)│ │(共享映射) │ │(\\.\pipe\primu)      │
│  └────────────┘  └────────────┘ └───────────┘ └──────────┘           │
└──────────────────────────────────────────────────────────────────────┘
```

---

## 2. 内存映射布局

`MemoryManager`（[MemoryManager.h](../PrimU/MemoryManager.h) / [MemoryManager.cpp](../PrimU/MemoryManager.cpp)）维护静态内存块集合与预映射动态堆，并将其同步映射到每个 `uc_engine` 实例：

| 虚拟地址范围 | 大小 | 分配方式 | 用途说明 |
|---|---|---|---|
| `0x00000000` | `0x10` | `StaticAlloc` | 低地址保留映射（`Executor::InitMemory`） |
| ELF 加载段 / PE 映像 | 视映像而定（ELF 每 `PT_LOAD` 段映射 `16 MB`） | `StaticAlloc` | `armfir.elf` 或 PE32 程序代码与数据段 |
| `0x20000000` – `0x30000000` | `0x10000000` (256 MB) | `MemoryManager` 预映射动态堆 | `lmalloc` / `lcalloc` / `lrealloc` / 线程栈 / 内部对象动态子分配（16 字节对齐 + 前后 canary cookie + 空闲块合并） |
| `0x30000000` | `PRIME_OS.ROM` 文件大小 | `StaticAlloc` | HP Prime OS ROM 映像（`Executable::Load`） |
| `0x31FFF000` | `0x1000` | `StaticAlloc` | 固件内核数据结构保留页（`Executor::InitMemory`） |
| `0x4C800000` – `0x4E000000` | `0x01800000` | `StaticAlloc` | LCD 控制器寄存器区域（`LCD_REGISTER`） |
| `0x51000000` – `0x51000044` | `0x44` | `StaticAlloc` | S3C2416X PWM Timer MMIO 寄存器区域 |
| `0x57000000` – `0x57000100` | `0x100` | `StaticAlloc` | RTC 寄存器区域（`RTC_REGISTER`） |

> [!NOTE]
> `common.h` 中同时定义了常量 `MEM_STACK = 0x10000000` 与 `MEM_STACK_SIZE = 0x400000`，而实际运行中每个 `Thread` 的栈是通过 `sMemoryManager->DyanmicAlloc` 从 `0x20000000` 起的动态堆中分配的。

---

## 3. 多线程与同步原语

### 1:1 线程模型（`Thread` / `ThreadManager`）

- 参见 [Thread.cpp](../PrimU/Thread.cpp)、[ThreadHandler.cpp](../PrimU/ThreadHandler.cpp)。
- 每个虚拟线程创建独立的 `uc_engine`（`UC_ARCH_ARM, UC_MODE_THUMB`），调用 `MapSharedMemoryToLocalEngine()` 将 `MemoryManager` 中的所有物理块通过 `uc_mem_map_ptr` 共享映射进该引擎。
- 通过 `Executor::RegisterHooksForEngine()` 为每个引擎注册 `SvcDispatcher`、`FaultHandler`、`TimerController` 钩子，并向 `GdbStub` 注册线程调试信息。
- `ExecuteCustomCode()` 支持从宿主机回调 guest 函数（如 ISR 与 USB IN 回调），将返回地址 `LR` 设为魔术值 `0xDEADC0DE` 以捕获函数返回。

### 同步原语（`svc_thread.cpp`）

基于抽象接口 `ISyncFactory`（[SyncPrimitives.h](../PrimU/SyncPrimitives.h)）与 Win32 实现（[Win32SyncPrimitives.h](../PrimU/Win32SyncPrimitives.h)），实现了以下系统服务：

- **线程控制**：`OSCreateThread`、`OSTerminateThread`、`OSSetThreadPriority`、`OSGetThreadPriority`、`OSSuspendThread`、`OSResumeThread`、`OSWakeUpThread`、`OSExitThread`、`OSSleep`
- **信号量**：`OSCreateSemaphore`、`OSWaitForSemaphore`、`OSReleaseSemaphore`、`OSCloseSemaphore`
- **事件**：`OSCreateEvent`、`OSWaitForEvent`、`OSSetEvent`、`OSResetEvent`、`OSCloseEvent`
- **临界区**：`OSInitCriticalSection`、`OSEnterCriticalSection`、`OSLeaveCriticalSection`、`OSDeleteCriticalSection`
- **消息队列**：`OSCreateMsgQue`、`OSPostMsgQue`、`OSSendMsgQue`、`OSPeekMsgQue`、`OSGetMsgQue`、`OSCloseMsgQue`

---

## 4. 中断控制器与定时器

### 中断控制器（`InterruptController`）

- 参见 [InterruptController.h](../PrimU/InterruptController.h)、[InterruptController.cpp](../PrimU/InterruptController.cpp)。
- 模拟 S3C2440/S3C2416 风格的中断控制器，内部维护 IRQ → guest ISR 映射表与线程安全的待处理 IRQ 队列。
- 运行一个专用的 `_dispatchThread` 和独占 `uc_engine` 的 `_isrThread`；宿主机任何线程调用 `RaiseIRQ(irq)` 后，分发线程以 `R0 = irq` 调用对应的 guest ISR。
- 配套 SVC：`InterruptInitialize`、`InterruptDone`、`InterruptDisable`、`InterruptMask`。

### PWM 定时器（`TimerController`）

- 参见 [TimerController.h](../PrimU/TimerController.h)、[TimerController.cpp](../PrimU/TimerController.cpp)。
- 监控 guest 对 `0x51000000` 处 S3C2416X PWM 定时器 `TCON`（`+0x08`）的 MMIO 写入。
- 根据 `TCFG0`（预分频）、`TCFG1`（MUX 分频 2/4/8/16）和 `TCNTB0`–`TCNTB4` 计算定时间隔（最小钳位 1 ms），为启用的 Timer 0–4 启动定时器线程并在到期时触发 `IRQ 10`–`14`。

---

## 5. SVC 服务分发与参数编组

- `SvcDispatcher`（[SvcDispatcher.cpp](../PrimU/SvcDispatcher.cpp)）注册 `UC_HOOK_INTR` 钩子。
- 捕获 `SVC` 指令后提取低 20 位服务号（范围 `0x10000`–`0x102E5`，定义于 [interrupts.h](../PrimU/interrupts.h)），记录到 `g_svcCallLog` 环形缓冲区，并在 [Services.cpp](../PrimU/Services.cpp) 注册的 `service_table` 中查找并执行 handler，随后将返回值写入 `R0`、恢复 `SP += 8` 与 `PC = LR`。
- [Marshal.h](../PrimU/Marshal.h) 提供 `AutoBind` 模板，自动从 ARM 寄存器 (`R0`–`R3`) 及栈参数区中提取类型安全的参数并绑定到 C++ 实现函数。

---

## 6. 虚拟文件系统与虚拟设备

### 虚拟文件系统（`svc_common.cpp` / `svc_filesystem.cpp`）

- `VMPath` 将虚拟机驱动器路径（如 `A:\...`、`C:\...`）映射到宿主机工作目录下的 `prime_data\<Drive>\...`。
- 支持 ANSI 与 Wide（UTF-16）接口：文件读写（`__wfopen`、`_fclose`、`_fread`、`_fwrite`、`__fseek`、`__ftell`、`_filesize`）、加载器子文件 API（`_OpenFile`、`_OpenSubFile`、`_ReadFile`、`_FseekFile`、`_FileSize`、`_CloseFile`）、目录与文件管理（`_amkdir` / `_wmkdir`、`_wrmdir`、`_achdir` / `_wchdir`、`_aremove` / `_wremove`）、DOS 通配符查找（`_afindfirst` / `_afindnext` / `_wfindfirst` / `_wfindnext` / `_findclose`）、路径拆分合并（`_afnsplit` / `_afnmerge`）以及 INI 配置读写（`_GetPrivateProfileString` / `_WritePrivateProfileString`）。

### 虚拟设备与 `DeviceIoControl`（`svc_system.cpp`）

通过 `CreateFile` / `DeviceIoControl` / `CloseHandle` 模拟以下虚拟设备：

| 设备路径后缀 | 功能实现 |
|---|---|
| `BAT` | 返回模拟电池电压/电量等级（等级 4，未充电状态，ADC 读数 `1000`） |
| `ARCH` | 硬件类型查询（返回 `0`） |
| `FACTORY` | 工厂/FRP 分区读写与擦除，数据持久化保存在工作目录下的 `frp_data.bin` |
| `USB` | USB Slave (Device) IOCTL（连接状态、Bulk Out 回调 `usb_out_cb`、IN 回调注册 `usb_in_cb`） |
| `USBHOST` | USB Host (OHCI) IOCTL（Root Hub 使能、数据收发回调、状态/地址/速度查询） |
| `INDICATOR` | 指示器占位返回 |
