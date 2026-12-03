# `PRIME_OS.ROM` Full Kernel Decompilation & Subsystem Analysis

> Based on static disassembly and control/data-flow analysis of official HP Prime firmware `20250915` (`PRIME_OS.ROM`, 1 MB, base `0x30000000`) and Disk A system binaries (`SDKLIB.DLL`, `KRNLLIB.DLL`, `COREDLL.DLL`, `MD5DLL.DLL`, `armfir.elf`). No proprietary firmware binaries are included in the repository; this document records structural and ABI findings for PrimU2's HLE implementation.

---

## 1. Global Image & Runtime Memory Layout

| Component | Location / Base | Size | Role |
| :--- | :--- | :--- | :--- |
| `PRIME_OS.ROM` | `0x30000000` | `0x100000` (~560 KB active up to `0x30088CA5`; `0xFF` padded beyond) | Monolithic Besta RTOS (`BXC.OS.1.0`) kernel + hardware drivers + filesystems + GDI + loaders |
| Kernel `.data` / `.bss` | `0x30086CBC` → `0x300C0000..0x300E69C8` | `.data` `0x5078` + `.bss` `0x21950` | Boot helper `0x300001B0` copies/decompresses `.data` to `0x300C0000` and zeroes `.bss` |
| SRAM Vector Mirror | `0x30081AC4` → `0x00000000` | `0xE4` bytes | Copied by `0x30000184` to `0x00000000`; dispatches indirectly via `0x31FFFF04..0x31FFFF1C` |
| Mode Stacks | `0x31F70000..0x31F80000` | SVC / Undef / Abort / IRQ / FIQ | Initialized at `0x30000158`: `SVC=0x31F70000`, `Undef=0x31F74000`, `Abort=0x31F78000`, `IRQ=0x31F7C000`, `FIQ=0x31F80000` |
| Kernel Heap | `lmalloc` (`0x300032BC`) | `0x1C00000` (`28 MB`) | Heap state at `0x300C0108`; backs `lmalloc`, `lcalloc`, `lrealloc`, `_lfree`, `GetFreeMemory` |
| `SDKLIB.DLL` | Disk A `\WINDOW\SYSTEM\` | `30,208` B (742 exports) | SWI `0x10000`–`0x102E5` stub library |
| `KRNLLIB.DLL` | Disk A `\WINDOW\SYSTEM\` | `5,632` B (104 exports) | SWI `0x20000`–`0x20067` extended kernel service stub library |
| `COREDLL.DLL` | Disk A `\WINDOW\SYSTEM\` | `558,592` B (1,787 exports) | WinCE/ARM C/C++ standard runtime |
| `MD5DLL.DLL` | Disk A `\WINDOW\SYSTEM\` | `6,144` B (3 exports) | `MD5Init`, `MD5Update`, `MD5Final` |
| `armfir.elf` | Disk A `\programs\misc\` | `ER_RO @ 0x30600000` (`0x7579F0`) | Main HP Prime calculator application; statically links `SDKLIB` stubs and directly `BL`-calls **78** unique SVCs |

---

## 2. Boot Sequence

1. **Reset Vector (`0x30000020` → `0x300000D0`)**:
   - Disables Watchdog (`0x53000000 = 0`), masks INTC (`0x4A000008 = -1`, `0x4A000048 = -1`) and EINT (`0x560000A4 = -1`).
   - Calls `0x30000158` to configure all 5 privileged mode stacks, then branches to `0x3007F338`.
2. **Early C/RAM & MMU Setup (`0x3007F338` → `0x3001A670`)**:
   - `0x30000184` copies exception vectors to `0x00000000`; `0x300001B0` initializes `.data` at `0x300C0000` and clears `.bss`.
   - `0x3001A670`: initializes the `28 MB` kernel heap (`0x300032BC`), builds ARM926EJ-S L1/L2 page tables and enables MMU/caches (`0x30000CBC`), computes code security CRC (`0x3001A7B0`), and runs driver/subsystem setup (`0x30037510`).
3. **RTOS Multitasking Start (`0x30036F50` → `0x30003110` `OSStart`)**:
   - `0x30003110` creates the Root OS Thread at `0x30036E7C` (`0x40000` = 256 KB stack, priority `0x20`) and starts Besta RTOS scheduling (`0x30001D18`).
4. **Root OS Thread (`0x30036E7C`)**:
   - Initializes NAND/Flash (`0x300103CC`), Fonts & GDI (`0x30031374`), Keypad/GPIO/RTC/ADC, and mounts FAT/YAFFS2 volumes (`0x3003EF84` / `0x3006B390`).
   - Checks diagnostic key combination to launch `\\.\DIAGNOSE.ROM` (`0x3007547C`); otherwise enters `0x30075BBC`, reads `A:\FIRSTRUN.INI` (`FirstRunApp` / `RUNING SETTING`), and launches `armfir.elf`.

---

## 3. Twelve Directly Compiled-In Kernel Subsystems

`PRIME_OS.ROM` compiles full drivers, filesystems, graphics, and loaders directly into the kernel image (several subsystems, such as YAFFS2 and FAT12/16/32, are embedded with no direct 1:1 SWI surface):

| # | ROM Address Range | Subsystem | Key Embedded Components |
| :-: | :--- | :--- | :--- |
| 1 | `0x30000000..0x30000F9C` | Boot / Exceptions / MMU / Dispatch | Vectors, L1/L2 page tables (`0x30000CBC`), IRQ (`0x300006A4`), FIQ (`0x300042A8`), SWI (`0x3007E41C`) |
| 2 | `0x30001000..0x30003A98` | **Besta RTOS (`BXC.OS.1.0`) & Heap** | TCBs, priority scheduler, semaphores, events, critical sections, msg queues, `LastError`, `lmalloc/lcalloc/lrealloc/_lfree`, `GetFreeMemory` |
| 3 | `0x30003AA0..0x3000D500` | Power / Clocks / Keypad / Battery / LCD HW | `SysPowerOff`, FIQ power state machine, UART debug, PWM backlight/contrast, RTC, Battery ADC, keypad GPIO |
| 4 | `0x3000D500..0x30012F00` | **NAND Flash + RS/RR Hardware ECC** | S3C2416/2450 NAND controller (4-bit/8-bit Reed-Solomon ECC), NBFS partition table, `vnl_read_sector`, `nand_*` |
| 5 | `0x30012F00..0x3001A400` | **USB Host (OHCI) + Slave / MSC / HID** | OHCI enumeration/transfers, `UOSTVbusThread`, HID support, `USBMassStorageRun` |
| 6 | `0x3001A400..0x3001D400` | Code Security / Delay / Charset & Encoding | `Delay` (×10 ms), `CheckCRC`, GBK/Big5/Shift-JIS/Korean/Thai/UTF-8 (`_MultiByteToWideChar`, `_WideCharToMultiByte`, `Conv*ToUnicode`), `Tradional2Simple` |
| 7 | `0x3001D400..0x30036000` | **Win32 Device I/O + 2D GDI + Font Engine** | `CreateFile/ReadFile/WriteFile/DeviceIoControl`, VirtualLCD/DC objects, 32bpp (`0xFFRRGGBB`) drawing primitives, `Printf/WriteString`, cursor, icons |
| 8 | `0x30036000..0x3003B600` | **Event Queue + INI + Root OS Thread** | Pen/Key event loop, `SetSystemVariable` (90-slot callback table at `0x30084770`), `GetPrivateProfile*`, `mount_file_disk`, `\\.\DIAGNOSE.ROM` |
| 9 | `0x3003B600..0x30058000` | **FAT12/16/32 + BestaFS + C Stdio + POSIX I/O** | `_afopen/_wfopen/_fread/_fwrite/_afindfirst/_wfindfirst`, `__open/__read/__write/__lseek/__truncate`, built-in FAT12/16/32 driver (`0x30040000..0x30054000`) |
| 10 | `0x30058000..0x30073C00` | **YAFFS2 + Wear Leveling (`YAFFS-RWL`) + FTL** | Compiled `..\kernel\storage\yaffs2\*.c`, `/yaffs2/vfat/vfat%03i.vdk` virtual FAT disk, `FTL_*` sector layer, RAM Disk, TAD city table |
| 11 | `0x30073C00..0x3007B860` | **App / ELF / PE Dynamic Loaders** | `LoadProgramA/W`, `ExecuteProgram`, `RunApplicationA/W`, ELF loader, PE loader (`_LoadLibraryA/W`, `_GetProcAddress`, `_GetModuleHandleA`), `\\.\ARMFIR.ROM` |
| 12 | `0x3007B860..0x30088CA5` | ARM Runtime, SWI Tables, Fonts & `.data` | `0x3007F45C` (SDKLIB table), `0x3007FFF4` (KRNLLIB table), `0x30081AC4` vectors, `0x30083800` font bitmaps, `0x30086CBC` `.data` |

### S3C2416/2450 Hardware MMIO Blocks Touched Directly by Kernel

| Base | Peripheral | Kernel Usage |
| :--- | :--- | :--- |
| `0x48000000` | SSMC / Memory Controller | Early memory & sleep state control |
| `0x49000000` / `0x49800000` | USB UDC / OHCI Host | USB device/host controller & OHCI root hub |
| `0x4A000000` | INTC Interrupt Controller | Masking, pending (`0x4A000014` / `0x54`), ack |
| `0x4C000000` | SYSCON Clock & Power | Frequency scaling, sleep, power-off |
| `0x4C800000` | TFT LCD Controller | Refresh & power gating |
| `0x4E000000` | NAND Flash Controller | Raw flash commands & hardware RS ECC |
| `0x50000000` / `0x4000` / `0x8000` | UART 0/1/2 | Serial debug output |
| `0x51000000` | PWM Timers | OS tick (`Timer1`), buzzer, backlight |
| `0x53000000` | Watchdog Timer | Disabled at boot; used for reset |
| `0x54000000` | IIC / I2C Bus | PMU / external peripheral communication |
| `0x55000000` | IIS / I2S Audio | Audio hardware interface |
| `0x56000000` | GPIO & EINT (`GPA..GPJ`) | Key matrix scan, EINT keys, USB VBUS detection |
| `0x57000000` | RTC | System date/time read & write |
| `0x58000000` | ADC / Touchscreen | Touch sampling & battery voltage measurement |

---

## 4. Dual SWI Dispatch Architecture

The kernel SWI handler (`0x3007E41C`) routes across **two** separate service tables (846 entries total):

```text
0x3007E420: ldr r0, [lr, #-4]
0x3007E424: bic r0, r0, #0xff000000
0x3007E428: tst r0, #0x10000   --> table at 0x3007F45C (SDKLIB:  0x10000..0x102E5, 742 entries)
0x3007E430: tst r0, #0x20000   --> table at 0x3007FFF4 (KRNLLIB: 0x20000..0x20067, 104 entries)
```

| Service Table | ROM Address | Entries | Non-Stub in ROM | No-op Stub (`bx lr` / `mov r0,#C; bx lr`) | PrimU2 Coverage |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **SDKLIB (`0x10000..0x102E5`)** | `0x3007F45C` | 742 | 321 | 421 | **313** `HANDLE_IMPLEMENTED` (**296 / 321 = 92.2%** of ROM non-stubs, `0` placeholders) |
| **KRNLLIB (`0x20000..0x20067`)** | `0x3007FFF4` | 104 | 42 | 62 | **104 / 104 (100.0%)** wired (**42 / 42** real handlers + 62 ROM-matching stubs in [svc_krnl.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/svc_krnl.cpp)) |

> Combined: **417 / 846** total SVCs dispatched across `SDKLIB` + `KRNLLIB`, covering **338 / 363 (93.1%)** of all non-stub services in `PRIME_OS.ROM`.

---

## 5. Key Kernel ABI Findings for HLE

1. **5+ Stack Argument Offset (`+8`)**: SDKLIB call stubs execute `push {r0}; push {lr}` before `swi`, shifting the 5th+ stack argument to `[sp + 8 + (N - 4) * 4]` (fixed in [Marshal.h](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/Marshal.h)).
2. **GDI Pixel Format & Inclusive Bounds**: `SetPixel` (`0x3003019C`) stores 32bpp `0xFF000000 | (color & 0x00FFFFFF)` (`B, G, R, 0xFF` in LE); `FillRect` / `ClearSetArea` / `GetImage` bounds `[x0, y0, x1, y1]` are **inclusive**; `GetWindowSize` includes `sizeof(LCD_MAGIC)` (`0x14` bytes).
3. **Charset & Wide Conversion**: `_MultiByteToWideChar` (`0x3001BA34`) ignores `cchWideChar` (arg 6) and uses `lpWideCharStr == NULL` as the byte-size query signal; `ConvStrToUnicode` (`0x3001B800`) supports `charset & 0x8000` (`wcscpy`), `1`=Big5, `4`=SJIS, `8`=Korean, `0x10`=Thai, `0x7FFF`=UTF-8, `0xFFFF`=GBK.
4. **Filesystem & POSIX Semantics**:
   - `_afgetattr`/`_wfgetattr` take 1 argument (`path`) and return the FAT attribute bitmask directly (`-1` on error).
   - `_feof` and `__eof` test `cur_pos >= file_size` directly rather than C's sticky EOF flag.
   - `_getdiskchar` maps `0 -> 'C'`, `1 -> 'A'`, `2 -> 'B'`, `>=3 -> 'A' + disk`.
   - `__lseeki64` (`0x3007AAA8`) and `__truncate` (`0x3007AADC`) use unaligned register packing `r0=fd, r1=lo32, r2=hi32 (, r3=origin)` and return 64-bit results in `(r0, r1)`.
5. **Time Units**: `Delay(r0)` (`0x3001A4F8`) sleeps `r0 * 10` ms.
6. **`armfir.elf` Runtime Surface**: `armfir.elf` directly `BL`-calls **78** unique `SDKLIB` SVCs (`0` direct `0x20000` SWIs). All **78 / 78 (100.0%)** are now `HANDLE_IMPLEMENTED` in [Services.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/Services.cpp), with built-in drivers and virtual ROM device I/O implemented in [svc_devices.cpp](file:///home/antigravity/telecomadm1145/PrimeU2/PrimU/svc_devices.cpp).
