# 远程控制、MCP 服务端与管道桥接

本文档介绍 PrimU2 的外部控制与通信接口：**TCP CommandServer**、**Python MCP 服务端** 以及 **HpInterOp 命名管道桥接**。

---

## 1. 模拟器 TCP CommandServer

模拟器启动后会在本地回环地址 **`127.0.0.1:4321`** 开启 TCP 监听（见 [CommandServer.h](../PrimU/CommandServer.h) / [CommandServer.cpp](../PrimU/CommandServer.cpp)）。

支持以 `\n` 结尾的单行文本协议：

| 命令格式 | 参数说明 | 返回内容 |
|---|---|---|
| `key <keycode> <action>` | `<keycode>` 为十进制/设备键码；`<action>` 可为 `down`、`up`、`press`（按下后延迟 50 ms 释放） | `OK\n` 或 `ERROR: ...\n` |
| `touch <x> <y> <action>` | 屏幕坐标 `(x, y)`；`<action>` 可为 `down`、`move`、`up` | `OK\n` 或 `ERROR: ...\n` |
| `screenshot` | 捕获当前活跃 LCD 帧缓冲 | 4 字节大端 `uint32` 总长度 + 32-bit 自顶向下 BMP 图像（54 字节 BMP 头 + 320×240×4 BGRA 像素数据）；未就绪时返回 4 字节 `0` |
| `state` | 查询模拟器运行状态 | `Simulator running.\n` |

---

## 2. Python MCP 服务端（`mcp_server.py`）

根目录下的 [mcp_server.py](../mcp_server.py) 实现了标准 stdio JSON-RPC 协议（MCP `2024-11-05`），通过 `127.0.0.1:4321` 与模拟器通信，并向 AI 客户端暴露以下 **8 个工具**：

| 工具名 | 功能说明 |
|---|---|
| `touch_screen` | 批量发送触控事件数组（每项支持 `x`、`y`、`action`: `tap`/`down`/`move`/`up` 及 `delay_ms`） |
| `get_screen` | 抓取模拟器当前 LCD 画面并转换为 PNG，返回 Base64 图像同时在脚本同目录保存 `screenshot.png` |
| `get_state` | 查询模拟器连通与运行状态 |
| `get_buttons` | 列出所有受支持的物理按键名称（不区分大小写）及其功能说明 |
| `press_button` | 按顺序批量发送物理按键序列（`keys` 数组 + `delay_ms`，默认 100 ms） |
| `input_string` | 向当前活动文本编辑器输入字符串；支持 `PPL` / `CAS` / `Python` 大小写模式自动映射，并内置括号与双引号配对校验 |
| `write_hpprgm` | 直接按传统 `.hpprgm` 二进制格式将 PPL 源码写入 `x64/Release/prime_data/C/DATA/<filename>.hpprgm`（写入后需在模拟器内执行一次 Check 升级格式） |
| `create_hpappdir` | 克隆 `x64/Release/prime_data/C/DATA/&Function.hpappdir` 生成空白 `.hpappdir` 应用模板目录 |

### 在 AI 客户端中配置

在 Claude Desktop、IDE 插件或其他支持 MCP 的客户端配置（如 `claude_desktop_config.json` / `.gemini/settings.json`）中添加：

```json
{
  "mcpServers": {
    "primeu": {
      "command": "python",
      "args": [
        "C:\\path\\to\\PrimeU2\\mcp_server.py"
      ]
    }
  }
}
```

---

## 3. HpInterOp 命名管道桥接

源码位于 [HpInterOp.cpp](../PrimU/HpInterOp.cpp)。

- 模拟器启动后在宿主机创建双向命名管道 **`\\.\pipe\primu`**（以 `TRANSPARENT` 透明模式传输 64 字节 USB 数据包）。
- 当 guest 通过 `DeviceIoControl`（`USB` / `USBHOST`）发送或接收数据时，分别经 `usb_out_cb` 写入管道、或由工作线程从管道读取并调用 `usb_in_cb` 注入 guest，实现与 PC 侧连接工具或外部宿主机程序的数据交互。
