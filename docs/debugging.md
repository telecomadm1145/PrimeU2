# 调试功能与远程 GDB 指南

PrimU2 内置了三套互补的调试手段：**远程 GDB Stub**、**ImGui 可视化调试面板** 与 **异常故障诊断（FaultHandler）**。

---

## 1. 远程 GDB Stub（RSP 协议）

源码位于 [GdbStub.h](../PrimU/GdbStub.h) 与 [GdbStub.cpp](../PrimU/GdbStub.cpp)。

### 启用与端口配置

- 默认在 [executor.cpp](../PrimU/executor.cpp) 中通过 `#define ENABLE_GDB_STUB` 启用，监听 **`0.0.0.0:2345`**。
- 可在运行时通过环境变量 `PRIMU_GDB_PORT` 覆盖监听端口（例如 `set PRIMU_GDB_PORT=3333`）。
- 启用后，主线程（Thread 0）在入口处会阻塞等待调试器连接（`WaitForDebugger()`），连接成功后进入暂停状态（all-stop 模式）。

### 支持的 GDB 特性

- **寄存器读写**：ARM 核心寄存器 `r0`–`r12`、`sp`、`lr`、`pc`、`cpsr`（`g` / `G` / `p` / `P`，含 `target.xml` 描述）。
- **内存读写**：直接通过 `MemoryManager::GetRealAddr()` 读取/修改虚拟地址空间（`m` / `M` / `X`）。
- **断点与执行控制**：
  - 软件/硬件断点（`Z0` / `Z1` / `z0` / `z1`），基于 Unicorn `UC_HOOK_CODE` 实现，自动剥离 Thumb 最低位并同步应用到新建线程。
  - 继续执行（`c` / `vCont;c`）、单步执行（`s` / `vCont;s`）、`Ctrl+C` (`0x03`) 中断。
- **多线程支持**：支持 `qfThreadInfo` / `qsThreadInfo`、`qC`、`Hg<tid>` 切换当前检查的 guest 线程。

### 连接示例

使用 `arm-none-eabi-gdb` 或 `gdb-multiarch`：

```bash
arm-none-eabi-gdb prime_data/A/programs/misc/armfir.elf
(gdb) target remote 127.0.0.1:2345
(gdb) b *0x30001000
(gdb) c
```

---

## 2. ImGui 可视化调试面板

模拟器启动后会通过 SDL2 + SDLRenderer2 打开一个支持 Docking 的调试工作台窗口（见 [LCD.cpp](../PrimU/LCD.cpp) 与 [svclogwin.h](../PrimU/svclogwin.h)），包含以下子窗口：

| 窗口名称 | 功能说明 |
|---|---|
| **Key** | 交互式计算器面板（若工作目录存在 `Prime_compact.bmp` 则加载真机皮肤图，否则以按钮形式展示）、320×240 LCD 实时屏幕与鼠标触控、USB 事件注入按钮（`USB Gadget` / `USB Device` / `USB Ejection`）、`Toggle Timer` 开关及当前动态堆分配字节数显示 |
| **SVC Log** | 实时捕获并展示最多 1024 条 SVC 调用记录，结合 `syscalls_sdk.json` 显示服务名称、线程 ID、参数和时间戳 |
| **Block Log** | 基本块执行历史追踪，支持十六进制/十进制格式切换、过滤器与剪贴板复制 |
| **Editor** | 基于 `imgui_memory_editor` 的虚拟内存十六进制编辑器（默认起始视图 `0x20000000`），支持实时读写 |
| **Component Tree / Properties / Search** | **Desktop 组件浏览器**（基于 [PrimeObj.h](../PrimU/PrimeObj.h) 解析 `0x30D58570` 处 `CComponent` 树）：支持按类名高亮过滤、查看 VTable 与 C++ RTTI 继承链、跳转 Hex Editor、在线移除子节点及查看原始内存 |

---

## 3. 异常诊断与调用栈回溯（`FaultHandler`）

源码位于 [FaultHandler.h](../PrimU/FaultHandler.h) 与 [FaultHandler.cpp](../PrimU/FaultHandler.cpp)。

当 guest 发生未映射或权限错误的内存访问（`UC_HOOK_MEM_INVALID`，排除约定返回地址 `0xDEADC0DE`）时，控制台会自动输出：

1. 出错地址、访问类型（read / written / executed）及当前线程 ID。
2. 完整的 ARM 寄存器快照（`R0`–`R12`、`SP`、`LR`、`PC`）。
3. 使用 **Capstone** 对 `PC` 前后各 32 字节进行反汇编（自动识别 ARM / Thumb 模式）。
4. 基于 `R11` (FP) 帧指针的调用栈回溯与 `SP` 处 32 个字的栈内存转储。
