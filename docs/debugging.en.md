# Debugging & Remote GDB Guide

PrimU2 ships with three complementary debugging facilities: a **Remote GDB Stub**, an **ImGui Visual Debug Workbench**, and **FaultHandler Crash Diagnostics**.

---

## 1. Remote GDB Stub (RSP)

Implemented in [GdbStub.h](../PrimU/GdbStub.h) and [GdbStub.cpp](../PrimU/GdbStub.cpp).

### Enabling & Port Configuration

- Enabled by default in [executor.cpp](../PrimU/executor.cpp) via `#define ENABLE_GDB_STUB`, listening on **`0.0.0.0:2345`**.
- You can override the port at runtime using the `PRIMU_GDB_PORT` environment variable (e.g., `set PRIMU_GDB_PORT=3333`).
- When active, Thread 0 blocks at entry (`WaitForDebugger()`) until a GDB client connects, then halts in all-stop mode.

### Supported RSP Features

- **Registers**: Read/write ARM core registers `r0`–`r12`, `sp`, `lr`, `pc`, `cpsr` (`g` / `G` / `p` / `P`, with `target.xml`).
- **Memory**: Direct virtual memory read/write via `MemoryManager::GetRealAddr()` (`m` / `M` / `X`).
- **Breakpoints & Execution Control**:
  - Software/hardware breakpoints (`Z0` / `Z1` / `z0` / `z1`) backed by Unicorn `UC_HOOK_CODE`, automatically stripping the Thumb bit and propagating to newly spawned threads.
  - Continue (`c` / `vCont;c`), single-step (`s` / `vCont;s`), and `Ctrl+C` (`0x03`) interrupt.
- **Multi-threading**: `qfThreadInfo` / `qsThreadInfo`, `qC`, and `Hg<tid>` thread selection.

### Connecting

```bash
arm-none-eabi-gdb prime_data/A/programs/misc/armfir.elf
(gdb) target remote 127.0.0.1:2345
(gdb) b *0x30001000
(gdb) c
```

---

## 2. ImGui Debug Workbench

At startup, PrimU2 opens a dockable SDL2 + SDLRenderer2 debug window (implemented in [LCD.cpp](../PrimU/LCD.cpp) and [svclogwin.h](../PrimU/svclogwin.h)) containing:

| Window | Description |
|---|---|
| **Key** | Interactive calculator panel (overlays `Prime_compact.bmp` if present in the working directory, or falls back to labeled buttons), live 320×240 LCD with mouse touch input, USB event buttons (`USB Gadget` / `USB Device` / `USB Ejection`), `Toggle Timer` switch, and live heap allocation counter |
| **SVC Log** | Rolling 1024-entry SVC call trace resolving service names from `syscalls_sdk.json`, showing thread ID, arguments, and timestamps |
| **Block Log** | Basic-block execution tracer with Hex/Decimal formatting, filter box, and clipboard export |
| **Editor** | Live virtual memory hex editor (`imgui_memory_editor`, defaulting to `0x20000000`) |
| **Component Tree / Properties / Search** | **Desktop Component Explorer** ([PrimeObj.h](../PrimU/PrimeObj.h)) inspecting the guest `CComponent` UI tree at `0x30D58570`: type highlighting, VTable & C++ RTTI base-class inspection, jump-to-hex-editor, live node removal, and raw memory view |

---

## 3. Crash & Stack Trace Diagnostics (`FaultHandler`)

Implemented in [FaultHandler.h](../PrimU/FaultHandler.h) and [FaultHandler.cpp](../PrimU/FaultHandler.cpp).

On any unmapped or protected memory access (`UC_HOOK_MEM_INVALID`, excluding the `0xDEADC0DE` custom-call return sentinel), the console prints:

1. Faulting address, access type (`read` / `written` / `executed`), and thread ID.
2. Full ARM register dump (`R0`–`R12`, `SP`, `LR`, `PC`).
3. **Capstone** disassembly of ±32 bytes around `PC` (auto-detecting ARM vs. Thumb mode).
4. Frame-pointer (`R11`) stack backtrace and a 32-word dump at `SP`.
