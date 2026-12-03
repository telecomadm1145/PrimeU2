# Architecture & Internals

This document covers **PrimU2**'s core architecture, memory layout, threading model, interrupt & timer subsystems, SVC dispatch, virtual filesystem, and virtual devices.

---

## 1. High-Level Overview

PrimU2 uses a **High-Level Emulation (HLE)** architecture:

- **CPU Emulation**: Powered by [Unicorn Engine](https://github.com/unicorn-engine/unicorn) (ARM / Thumb).
- **1:1 Threading Model**: Each guest thread gets its own `uc_engine` instance driven by a native `std::thread`, while sharing host memory blocks managed by `MemoryManager`.
- **SVC Interception**: Guest `SVC` instructions trigger `UC_HOOK_INTR`, which `SvcDispatcher` routes via the service table in `Services.cpp`.
- **Peripheral Abstraction**: Emulates the LCD framebuffer, S3C2416X PWM timer MMIO, an S3C2440-style interrupt controller, and virtual device `DeviceIoControl` handlers.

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
│         │             │(Dedicated ISR)│     │ (TCP :2345)  │         │
│         │             └───────────────┘     └──────────────┘         │
│         ▼                                                            │
│  ┌────────────────────────────────────────────────────────┐          │
│  │                    SVC Service Table                   │          │
│  │  svc_thread │ svc_filesystem │ svc_system │ HpInterOp  │          │
│  └──────┬──────┴────────┬───────┴─────┬──────┴─────┬──────┘          │
│         ▼               ▼             ▼            ▼                 │
│  ┌────────────┐  ┌────────────┐ ┌───────────┐ ┌──────────┐           │
│  │Win32 Sync  │  │VFileSystem │ │MemoryMgr  │ │Named Pipe│           │
│  │Primitives  │  │(prime_data)│ │(Shared)   │ │(\\.\pipe\primu)      │
│  └────────────┘  └────────────┘ └───────────┘ └──────────┘           │
└──────────────────────────────────────────────────────────────────────┘
```

---

## 2. Memory Map

`MemoryManager` ([MemoryManager.h](../PrimU/MemoryManager.h) / [MemoryManager.cpp](../PrimU/MemoryManager.cpp)) maintains static regions and a pre-mapped dynamic heap, synchronized across every thread's `uc_engine`:

| Virtual Address Range | Size | Allocation | Purpose |
|---|---|---|---|
| `0x00000000` | `0x10` | `StaticAlloc` | Low-memory reserved page (`Executor::InitMemory`) |
| ELF segments / PE image | Image-dependent (`16 MB` per ELF `PT_LOAD` segment) | `StaticAlloc` | `armfir.elf` or PE32 code & data segments |
| `0x20000000` – `0x30000000` | `0x10000000` (256 MB) | Pre-mapped dynamic heap | Sub-allocations for `lmalloc`/`lcalloc`/`lrealloc`, thread stacks, and internal objects (16-byte aligned, canary cookies, free-block coalescing) |
| `0x30000000` | Size of `PRIME_OS.ROM` | `StaticAlloc` | HP Prime OS ROM image (`Executable::Load`) |
| `0x31FFF000` | `0x1000` | `StaticAlloc` | Kernel data reserved page (`Executor::InitMemory`) |
| `0x4C800000` – `0x4E000000` | `0x01800000` | `StaticAlloc` | LCD controller registers (`LCD_REGISTER`) |
| `0x51000000` – `0x51000044` | `0x44` | `StaticAlloc` | S3C2416X PWM Timer MMIO registers |
| `0x57000000` – `0x57000100` | `0x100` | `StaticAlloc` | RTC registers (`RTC_REGISTER`) |

> [!NOTE]
> While `common.h` declares `MEM_STACK = 0x10000000` and `MEM_STACK_SIZE = 0x400000`, each `Thread` actually allocates its stack dynamically from the `0x20000000` heap via `sMemoryManager->DyanmicAlloc`.

---

## 3. Multi-threading & Synchronization

### 1:1 Threading Model (`Thread` / `ThreadManager`)

- Implemented in [Thread.cpp](../PrimU/Thread.cpp) and [ThreadHandler.cpp](../PrimU/ThreadHandler.cpp).
- Each guest thread creates a dedicated `uc_engine` (`UC_ARCH_ARM, UC_MODE_THUMB`) and maps all blocks from `MemoryManager` via `uc_mem_map_ptr`.
- `Executor::RegisterHooksForEngine()` installs `SvcDispatcher`, `FaultHandler`, and `TimerController` hooks on every engine; `GdbStub::RegisterThread()` registers the thread for debugging.
- `ExecuteCustomCode()` allows the host to invoke guest callbacks (such as ISRs and USB IN callbacks), setting `LR = 0xDEADC0DE` to detect function return via fault hook.

### Sync Primitives (`svc_thread.cpp`)

Backed by the abstract `ISyncFactory` ([SyncPrimitives.h](../PrimU/SyncPrimitives.h)) and Win32 implementation ([Win32SyncPrimitives.h](../PrimU/Win32SyncPrimitives.h)):

- **Threads**: `OSCreateThread`, `OSTerminateThread`, `OSSetThreadPriority`, `OSGetThreadPriority`, `OSSuspendThread`, `OSResumeThread`, `OSWakeUpThread`, `OSExitThread`, `OSSleep`
- **Semaphores**: `OSCreateSemaphore`, `OSWaitForSemaphore`, `OSReleaseSemaphore`, `OSCloseSemaphore`
- **Events**: `OSCreateEvent`, `OSWaitForEvent`, `OSSetEvent`, `OSResetEvent`, `OSCloseEvent`
- **Critical Sections**: `OSInitCriticalSection`, `OSEnterCriticalSection`, `OSLeaveCriticalSection`, `OSDeleteCriticalSection`
- **Message Queues**: `OSCreateMsgQue`, `OSPostMsgQue`, `OSSendMsgQue`, `OSPeekMsgQue`, `OSGetMsgQue`, `OSCloseMsgQue`

---

## 4. Interrupt Controller & Timers

### `InterruptController`

- Implemented in [InterruptController.h](../PrimU/InterruptController.h) / [InterruptController.cpp](../PrimU/InterruptController.cpp).
- Models an S3C2440/S3C2416-style interrupt controller with an IRQ → guest ISR table and a thread-safe pending IRQ queue.
- Owns a dedicated dispatch thread (`_dispatchThread`) and virtual ISR thread (`_isrThread`). Any host thread can call `RaiseIRQ(irq)`, which invokes the registered guest ISR with `R0 = irq`.
- Exposed SVCs: `InterruptInitialize`, `InterruptDone`, `InterruptDisable`, `InterruptMask`.

### `TimerController`

- Implemented in [TimerController.h](../PrimU/TimerController.h) / [TimerController.cpp](../PrimU/TimerController.cpp).
- Hooks MMIO writes to the S3C2416X PWM Timer `TCON` register (`0x51000000 + 0x08`).
- Computes timer periods from `TCFG0`, `TCFG1`, and `TCNTB0`–`TCNTB4` (clamped to a minimum of 1 ms) and spawns timer threads for Timer 0–4 that fire `IRQ 10`–`14`.

---

## 5. SVC Dispatch & Marshaling

- `SvcDispatcher` ([SvcDispatcher.cpp](../PrimU/SvcDispatcher.cpp)) attaches `UC_HOOK_INTR`.
- On `SVC`, it extracts the 20-bit service ID (`0x10000`–`0x102E5`, defined in [interrupts.h](../PrimU/interrupts.h)), pushes an entry to `g_svcCallLog`, invokes the handler registered in [Services.cpp](../PrimU/Services.cpp), writes the return value to `R0`, and restores `SP += 8` and `PC = LR`.
- [Marshal.h](../PrimU/Marshal.h) provides `AutoBind` templates for type-safe extraction of ARM register (`R0`–`R3`) and stack arguments.

---

## 6. Virtual Filesystem & Devices

### Virtual Filesystem (`svc_common.cpp` / `svc_filesystem.cpp`)

- `VMPath` translates guest drive paths (`A:\...`, `C:\...`, etc.) to `prime_data\<Drive>\...` under the working directory.
- Supports both ANSI and Unicode (UTF-16) APIs: standard file I/O (`__wfopen`, `_fclose`, `_fread`, `_fwrite`, `__fseek`, `__ftell`, `_filesize`), loader subfile APIs (`_OpenFile`, `_OpenSubFile`, `_ReadFile`, `_FseekFile`, `_FileSize`, `_CloseFile`), directory/file management (`_amkdir` / `_wmkdir`, `_wrmdir`, `_achdir` / `_wchdir`, `_aremove` / `_wremove`), DOS wildcard search (`_afindfirst` / `_afindnext` / `_wfindfirst` / `_wfindnext` / `_findclose`), path split/merge (`_afnsplit` / `_afnmerge`), and INI config (`_GetPrivateProfileString` / `_WritePrivateProfileString`).

### Virtual Devices (`svc_system.cpp`)

Implemented via `CreateFile` / `DeviceIoControl` / `CloseHandle`:

| Device Suffix | Behavior |
|---|---|
| `BAT` | Returns simulated battery level (`4`), non-charging status, and ADC value (`1000`) |
| `ARCH` | Hardware type query (returns `0`) |
| `FACTORY` | Factory/FRP partition mount, read, write, and erase, persisted to `frp_data.bin` |
| `USB` | USB Slave (Device) IOCTLs (status query, Bulk Out via `usb_out_cb`, IN callback via `usb_in_cb`) |
| `USBHOST` | USB Host (OHCI) IOCTLs (root hub enable/disable, data send/receive, status/address/speed queries) |
| `INDICATOR` | Stub returning `1` |
