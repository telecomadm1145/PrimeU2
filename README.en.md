# PrimU2

<p align="center">
  <b>HP Prime High-Level Emulator</b><br>
  <i>An HLE emulator for the HP Prime calculator, built on top of the Unicorn Engine</i>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-Windows-blue?style=flat-square" alt="Platform">
  <img src="https://img.shields.io/badge/arch-x86__64-orange?style=flat-square" alt="Architecture">
  <img src="https://img.shields.io/badge/license-GPL--v2-green?style=flat-square" alt="License">
  <img src="https://img.shields.io/badge/firmware-20250915-red?style=flat-square" alt="Firmware">
</p>

<p align="center">
  <a href="README.md">中文</a> | <b>English</b>
</p>

---

## Introduction

**PrimU2** is a High-Level Emulator (HLE) for the **HP Prime** graphing calculator (V1 / V2 / G1). Rather than emulating the entire hardware platform at gate/register level, PrimU2 intercepts firmware System Service Calls (SVCs) and implements them directly on the host, while abstracting key MMIO peripherals and device I/O.

Core CPU emulation is powered by [Unicorn Engine](https://github.com/unicorn-engine/unicorn). PrimU2 layers memory management, 1:1 multi-threading, interrupt & timer controllers, a virtual filesystem, LCD rendering, a remote GDB stub, and MCP-based automation on top.

> **Note:** PrimU2 is currently tested only against HP Prime firmware version **20250915**. Other versions are not officially supported.

---

## Documentation

| Document | Topics |
|---|---|
| [Architecture & Internals](docs/architecture.en.md) | System overview, virtual memory map, 1:1 threading, interrupt/timer controllers, SVC dispatch, VFS & virtual devices |
| [Kernel Decompilation & Subsystems](docs/kernel-analysis.en.md) | `PRIME_OS.ROM` memory map, boot sequence, 12 built-in subsystems, dual SWI tables (`SDKLIB` / `KRNLLIB`), and ABI findings |
| [Debugging & Remote GDB](docs/debugging.en.md) | Remote GDB Stub (`:2345`), ImGui debug workbench (SVC/Block/Memory/Component Tree), and FaultHandler |
| [Remote Control, MCP & Pipe Bridge](docs/remote-and-tools.en.md) | TCP CommandServer (`:4321`), `mcp_server.py` (8 MCP tools), and `HpInterOp` pipe bridge |

---

## Feature Status

### ✅ Implemented

| Module | Description |
|---|---|
| **ELF / OS ROM Loader** | Loads `PRIME_OS.ROM` at `0x30000000` and parses/loads ARM ELF (`armfir.elf`) or PE32 binaries |
| **PE DLL Loader** | Supports `LoadLibraryA` / `FreeLibrary` / `GetModuleFileNameA`, section mapping, imports/exports, and relocations |
| **Virtual Filesystem** | Maps guest drives to `.\prime_data\<Drive>`, supporting ANSI/Unicode paths and loader subfile APIs |
| **LCD & Workbench UI** | 320×240 Win32 LCD window + SDL2/ImGui dockable workbench with mouse touch & virtual keypad |
| **1:1 Multi-threading** | Dedicated Unicorn engine instance per guest thread sharing `MemoryManager` memory blocks |
| **Sync Primitives** | Events, Semaphores, Critical Sections, and Message Queues |
| **Memory Management** | Static mappings + pre-mapped dynamic heap (`0x20000000`, 256 MB region with canary cookies & coalescing) |
| **Interrupts & Timers** | `InterruptController` dedicated ISR thread + `TimerController` S3C2416X 5-channel PWM timers (`0x51000000`) |
| **SVC Service Table** | 700+ SVC IDs defined (`0x10000`–`0x102E5`) with core handlers for threads, FS, system, power, and device I/O |
| **Device I/O & USB Bridge** | `DeviceIoControl` for `BAT`, `ARCH`, `FACTORY` (persisted to `frp_data.bin`), `USB`, and `USBHOST` bridged via `\\.\pipe\primu` |
| **Remote GDB Stub** | Built-in GDB RSP server (default port `2345`) with registers, memory, breakpoints, stepping, and multi-thread inspection |
| **Debug Workbench & Faults** | ImGui tools (SVC log, memory editor, block log, Desktop Component RTTI explorer) + Capstone crash backtraces |
| **TCP / MCP Automation** | Built-in TCP CommandServer (`127.0.0.1:4321`) + [mcp_server.py](mcp_server.py) exposing 8 MCP tools |

### ❌ Not Yet Implemented / Limitations

| Module | Description |
|---|---|
| **GDI Drawing API** | Graphics primitives such as `DrawLine`, `FillRect`, `DrawCircle` |
| **Full USB OTG Stack** | Currently bridges packet transfers via IOCTLs and named pipes rather than full USB descriptor/enumeration emulation |
| **Accurate Battery Curve** | `BAT` device returns fixed simulated battery level and ADC readings |
| **Cross-platform Support** | Windows-only (relies on Win32 API, Winsock2, Named Pipes, and MSVC) |

---

## Dependencies & Building

### Requirements

- **OS:** Windows 10 / 11 (x64)
- **IDE / Compiler:** Visual Studio 2022 or later (`v143` toolset, C++23 `/std:c++23`)

### Third-Party Dependencies

| Library | Purpose | Bundling |
|---|---|---|
| [Unicorn Engine](https://github.com/unicorn-engine/unicorn) | ARM CPU emulation | Pre-built binaries (`include/unicorn`, `lib/`) |
| [Capstone](https://github.com/capstone-engine/capstone) | Disassembly engine (crash traces) | Pre-built binaries (`include/capstone`, `lib/`) |
| [ELFIO](https://github.com/serge1/ELFIO) | ELF file parsing | Header-only (`include/elfio`) |
| [Dear ImGui](https://github.com/ocornut/imgui) | Debug UI & hex memory editor | Source included directly in `PrimU/` |
| [SDL2](https://www.libsdl.org/) | ImGui rendering backend | Managed via NuGet (`PrimU/packages.config`, `2.32.8`) |

### Build Steps

1. Clone the repository:
   ```bash
   git clone https://github.com/telecomadm1145/PrimeU2.git
   cd PrimeU2
   ```
2. Open `PrimU.sln` in Visual Studio.
3. Ensure **NuGet Package Restore** is enabled so `sdl2.nuget` is downloaded automatically.
4. Select `Release | x64` and build the solution (`Ctrl+Shift+B`). The post-build event copies `lib/*.dll` to the output directory.

---

## Running

### 1. Prepare Firmware Files

Extract **Disk A** and **PRIME_OS.ROM** from the HP Prime **20250915** firmware update (see the [HP Prime Firmware Files Wiki](https://tiplanet.org/hpwiki/index.php?title=HP_Prime/Firmware_files)):

- `APPDISK.DAT` contains a FAT-16 filesystem starting at an 8 KB offset; extract it using 7-Zip or a similar tool to obtain Disk A.
- Place the following files in the working directory (where `PrimU.exe` is run):

```
<Working Directory>/
├── PrimU.exe
├── PRIME_OS.ROM                    ← OS ROM loaded at 0x30000000
├── syscalls_sdk.json               ← SVC ID ↔ name map (from PrimU/)
├── Prime_compact.bmp               ← (Optional) calculator skin for the ImGui keypad
├── unicorn.dll / capstone.dll / libwinpthread-1.dll / libgcc_s_seh-1.dll / SDL2.dll
└── prime_data/
    └── A/
        └── programs/
            └── misc/
                └── armfir.elf      ← Main firmware binary
```

### 2. Launch

```bash
PrimU.exe
```

PrimU2 loads `syscalls_sdk.json`, `PRIME_OS.ROM`, and `prime_data\A\programs\misc\armfir.elf`. When the GDB stub is enabled (default), Thread 0 waits on `0.0.0.0:2345` for a debugger connection; once resumed, the LCD window and ImGui workbench appear.

> To launch without waiting for a GDB client, comment out `#define ENABLE_GDB_STUB` in [PrimU/executor.cpp](PrimU/executor.cpp) and rebuild.

### 3. Keyboard Mapping

The Win32 LCD window maps PC keys to HP Prime buttons (defined in [PrimU/LCD.cpp](PrimU/LCD.cpp)):

| PC Key | HP Prime Button | PC Key | HP Prime Button |
|---|---|---|---|
| `Esc` | ESC | `Q / W / E / R / T` | Vars / Toolbox / Math / a b/c / x^y |
| `↑ ↓ ← →` | Arrow keys | `Y / U / I / O / P` | SIN / COS / TAN / LN / LOG |
| `Enter` | ENTER | `A / S / D / F / G` | x^2 / +/- / () / EEX / ON |
| `Backspace` | DEL | `H / J / K / L` | Symb / Menu / Plot / Num |
| `Space` / `Shift` | Space / Shift | `Z / X / C / V` | View / xtθn / CAS / Alpha |
| `0–9` (incl. Numpad) | Digits `0–9` | `B / N / M` | Home / Help / Apps |
| `,` `/` `*` `.` `-` `=` | `,` `/` `*` `.` `+` `-` | Mouse | Direct touch on LCD or ImGui virtual keypad |

---

## Project Structure

```
PrimeU2/
├── PrimU.sln                        # Visual Studio solution
├── mcp_server.py                    # Python MCP bridge server (connects to 127.0.0.1:4321)
├── event_handler.h                  # Reverse-engineering reference header
├── docs/                            # Detailed technical documentation
│   ├── architecture.md / .en.md     # Architecture, memory map, threading, INTC/timers, VFS
│   ├── kernel-analysis.md / .en.md  # Full PRIME_OS.ROM decompilation & subsystem analysis
│   ├── debugging.md / .en.md        # GDB Stub, ImGui workbench, FaultHandler
│   └── remote-and-tools.md / .en.md # TCP CommandServer, MCP, HpInterOp
├── PrimU/                           # Main C++ emulator project
│   ├── PrimU.cpp                    # Entry point
│   ├── executor.cpp/h               # Core executor (memory init, GDB/INTC/TCP startup)
│   ├── executable.cpp/h             # ELF / PRIME_OS.ROM / PE32 loader
│   ├── PELoader.cpp/h               # PE DLL loader & import/export resolution
│   ├── MemoryManager.cpp/h          # Virtual memory manager (static + dynamic heap)
│   ├── MemoryBlock.cpp/h, MemoryChunk.cpp/h
│   ├── Thread.cpp/h                 # 1:1 Guest thread abstraction (per-thread Unicorn engine)
│   ├── ThreadHandler.cpp/h          # Thread lifecycle manager
│   ├── SyncPrimitives.h, Win32SyncPrimitives.cpp/h
│   ├── InterruptController.cpp/h    # S3C2440-style INTC & dedicated ISR thread
│   ├── TimerController.cpp/h        # S3C2416X 5-channel PWM timer (0x51000000)
│   ├── SvcDispatcher.cpp/h          # UC_HOOK_INTR SVC dispatcher
│   ├── Services.cpp/h, handlers.h, Marshal.h, interrupts.h
│   ├── svc_common.cpp/h             # VMPath & VFileSystem infrastructure
│   ├── svc_devices.cpp              # Win32 device I/O, 16 built-in drivers & Master ID
│   ├── svc_filesystem.cpp           # File I/O, POSIX I/O, dirs, disks, INI, wildcard search
│   ├── svc_gdi.cpp                  # 2D GDI drawing, Virtual LCD, fonts/text & cursor/icons
│   ├── svc_krnl.cpp                 # KRNLLIB (0x20000..0x20067) extensions (FTL/NAND/TAD)
│   ├── svc_system.cpp               # SysVars, encoding, PE/modules, INTC/power, events, clipboard
│   ├── svc_thread.cpp               # Threading & sync primitive handlers
│   ├── FaultHandler.cpp/h           # Memory fault hook & Capstone stack trace
│   ├── GdbStub.cpp/h                # Remote GDB RSP server (port 2345)
│   ├── CommandServer.cpp/h          # TCP remote command server (port 4321)
│   ├── HpInterOp.cpp                # Named Pipe (\\.\pipe\primu) USB bridge
│   ├── LCD.cpp/h                    # Win32 LCD window & SDL2/ImGui debug UI
│   ├── PrimeObj.h                   # CComponent / RTTI inspection (Desktop explorer)
│   ├── svclogwin.h, log.h, logbuf.h, dbgout.cpp, vprintf.cpp/h
│   ├── imgui*.cpp/h, imconfig.h, imstb_*.h, imgui_memory_editor.h
│   ├── packages.config              # SDL2 NuGet configuration
│   └── syscalls_sdk.json            # SVC ID ↔ name mapping
├── include/                         # unicorn / elfio / capstone headers
├── lib/                             # Pre-built unicorn / capstone libs & runtime DLLs
└── LICENSE                          # GPL v2
```

---

## Related Projects

- [PrimeU](https://github.com/opcod3/PrimeU) — Original PrimeU project
- [qemuPrime](https://github.com/Gigi1237/qemuPrime) — QEMU-based HP Prime emulation
- [ripem](https://github.com/boricj/ripem) — HP Prime system replacement (unmaintained)
- [Linux-For-HPPrime-V2](https://github.com/Repeerc/Linux-For-HPPrime-V2) — Linux on HP Prime V2
- [prinux (G2)](https://github.com/zephray/prinux) — Linux on HP Prime G2
- [Project-Muteki](https://github.com/Project-Muteki) — Besta/Muteki platform reverse engineering and development

---

## License

This project is released under the **GNU General Public License v2 (GPL-2.0)**. See [LICENSE](LICENSE) for details.
