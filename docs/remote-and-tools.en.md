# Remote Control, MCP Server & QuickTransfer

This document describes PrimU2's external control and transfer toolchain: the **TCP CommandServer**, **Python MCP Server**, **HpInterOp Named Pipe Bridge**, and **QuickTransfer (.NET 8)**.

---

## 1. Emulator TCP CommandServer

At startup, PrimU2 listens on **`127.0.0.1:4321`** ([CommandServer.h](../PrimU/CommandServer.h) / [CommandServer.cpp](../PrimU/CommandServer.cpp)) using a newline-delimited (`\n`) text protocol:

| Command | Arguments | Response |
|---|---|---|
| `key <keycode> <action>` | `<keycode>` (numeric device keycode); `<action>` is `down`, `up`, or `press` (presses then releases after 50 ms) | `OK\n` or `ERROR: ...\n` |
| `touch <x> <y> <action>` | Coordinates `(x, y)`; `<action>` is `down`, `move`, or `up` | `OK\n` or `ERROR: ...\n` |
| `screenshot` | Captures the active LCD framebuffer | 4-byte big-endian `uint32` size prefix + 32-bit top-down BMP (54-byte header + 320×240×4 BGRA pixels), or 4-byte `0` if LCD is inactive |
| `state` | Queries emulator status | `Simulator running.\n` |

---

## 2. Python MCP Server (`mcp_server.py`)

[mcp_server.py](../mcp_server.py) implements the standard stdio JSON-RPC MCP protocol (`2024-11-05`), communicating with the emulator over `127.0.0.1:4321` and exposing **8 tools** to AI agents:

| Tool | Description |
|---|---|
| `touch_screen` | Send a batch of touch events (`x`, `y`, `action`: `tap`/`down`/`move`/`up`, `delay_ms`) |
| `get_screen` | Capture the LCD as a Base64-encoded PNG and save a local copy to `screenshot.png` |
| `get_state` | Query the emulator connection/running state |
| `get_buttons` | List all supported physical button aliases (case-insensitive) and descriptions |
| `press_button` | Press a sequence of physical calculator keys (`keys` array + `delay_ms`, default 100 ms) |
| `input_string` | Type arbitrary text into the active editor with `PPL`/`CAS`/`Python` case-mode awareness and balanced bracket/quote validation |
| `write_hpprgm` | Directly write a legacy binary `.hpprgm` file into `x64/Release/prime_data/C/DATA/<filename>.hpprgm` (requires running "Check" inside the emulator to upgrade format) |
| `create_hpappdir` | Clone `x64/Release/prime_data/C/DATA/&Function.hpappdir` to create a blank `.hpappdir` app template |

### Client Registration

Add the following to your MCP client configuration (e.g. `claude_desktop_config.json` or `.gemini/settings.json`):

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

## 3. HpInterOp Pipe Bridge & QuickTransfer

### `HpInterOp` Named Pipe Bridge ([HpInterOp.cpp](../PrimU/HpInterOp.cpp))

- Creates a bidirectional Windows named pipe **`\\.\pipe\primu`** (passing 64-byte USB packets in `TRANSPARENT` mode).
- Bridges guest `DeviceIoControl` (`USB` / `USBHOST`) bulk transfers (`usb_out_cb` / `usb_in_cb`) with host clients.

### `QuickTransfer` ([QuickTransfer/](../QuickTransfer/Program.cs))

A **.NET 8.0** (`net8.0`) CLI and client library included in `PrimU.sln` implementing a 64-byte packet protocol over three transports:

1. **Native Windows HID (default)**: Auto-discovers physical HP Prime devices (`VID=03F0`, `PID=1541` or `PID=2441`), or accepts `--dev=<path>`.
2. **Named Pipe (`--pipe`)**: Connects to `\\.\pipe\primu` exposed by PrimU2.
3. **Local Debug Stub (`stub`)**: Launches a mock pipe server (`hpprime_debug`) backed by a local root directory.

#### Usage Examples

```bash
# Test connectivity against a physical HP Prime over HID
QuickTransfer.exe ping

# Connect to PrimU2 via named pipe
QuickTransfer.exe --pipe ping
QuickTransfer.exe --pipe ls "/C/DATA/*"
QuickTransfer.exe --pipe get "/C/DATA/test.hpprgm" ./test.hpprgm
QuickTransfer.exe --pipe put ./test.hpprgm "/C/DATA/test.hpprgm"
QuickTransfer.exe --pipe rm "/C/DATA/test.hpprgm"
QuickTransfer.exe --pipe mkdir "/C/DATA/mydir"
QuickTransfer.exe --pipe info "/C/DATA/test.hpprgm"

# Advanced debug commands (requires firmware-side protocol support)
QuickTransfer.exe [--pipe] readmem <hex_addr> <hex_len> [outfile]
QuickTransfer.exe [--pipe] writemem <hex_addr> <file>
QuickTransfer.exe [--pipe] log
QuickTransfer.exe [--pipe] monitor
```
