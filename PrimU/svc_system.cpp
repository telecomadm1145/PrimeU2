// svc_system.cpp — 系统级、事件输入、加载器文件、程序管理 handler
#include "svc_common.h"

#include "InterruptController.h"
#include "LCD.h"
#include "PELoader.h"
#include "PrimeObj.h"
#include "Thread.h"
#include "ThreadHandler.h"
#include "executor.h"
#include "ui.h"
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwchar>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <vector>

// ================================================================
//  LCD / 系统变量
// ================================================================

static std::atomic<bool> g_lcd_on{true};
static std::atomic<int32_t> g_lcd_contrast{8};

// 系统锁计数 (LockSystem / UnlockSystem, ROM 0x300c4dc2) 与系统状态变量
static std::atomic<uint16_t> g_sys_lock_count{0};
static std::atomic<uint16_t> g_shift_state{0};
static std::atomic<uint16_t> g_caps_state{0};

namespace {
struct SysVarState {
  std::mutex mtx;
  VirtPtr guest_struct_vp = 0; // 0x44 bytes, mirrored for var == 0 (ROM 0x300e69fc)
  uint32_t var2_val = 0;       // ROM [0x300c4dc0 + 0x04]
  uint16_t var3_val = 0;       // ROM [0x300c4dc0 + 0x00]
  uint16_t var5_val = 0;       // ROM [0x300e69fc + 0x1c]
  uint16_t var6_val = 2;       // ROM [0x300e69fc + 0x1e] (backlight level 0..3)
  uint16_t var7_val = 0;       // ROM [0x300e69fc + 0x1a]
  uint16_t var8_val = 0;       // ROM [0x300e69fc + 0x20]
  uint16_t var9_val = 0;       // ROM [0x300e69fc + 0x12] (read-only)
  uint16_t var10_val = 0;      // ROM [0x300e69fc + 0x14]
  uint16_t var12_val = 180;    // ROM [0x300e69fc + 0x16] (auto power-off timeout)
  uint16_t var12_idle = 0;     // ROM [0x300e69fc + 0x18]
  uint16_t var17_val = 0;      // ROM [0x300e69fc + 0x0c]
  uint16_t var18_val = 0;      // ROM [0x300e69fc + 0x0e]
  uint16_t var19_val = 0;      // ROM [0x300e69fc + 0x10]
  uint32_t var85_val = 0;      // ROM [0x300e69fc + 0x28]
  uint32_t var86_val = 0;      // ROM [0x300e69fc + 0x2c]
  uint32_t var87_val = 0;      // ROM [0x300e69fc + 0x30]
  uint32_t var88_val = 0;      // ROM [0x300e69fc + 0x34]
  uint32_t var1000_val = 0;    // ROM [0x300c4f50 + 0x08]
};
SysVarState g_sysvar;

VirtPtr EnsureSysVarGuestStructLocked() {
  if (g_sysvar.guest_struct_vp == 0) {
    VirtPtr vp = 0;
    if (sMemoryManager->DyanmicAlloc(&vp, 0x44) == ERROR_OK && vp != 0) {
      std::memset(__GET(void *, vp), 0xFF, 0x44);
      g_sysvar.guest_struct_vp = vp;
    }
  }
  if (g_sysvar.guest_struct_vp != 0) {
    uint8_t *p = __GET(uint8_t *, g_sysvar.guest_struct_vp);
    auto w16 = [&](size_t off, uint16_t v) { std::memcpy(p + off, &v, 2); };
    auto w32 = [&](size_t off, uint32_t v) { std::memcpy(p + off, &v, 4); };
    w16(0x0c, g_sysvar.var17_val);
    w16(0x0e, g_sysvar.var18_val);
    w16(0x10, g_sysvar.var19_val);
    w16(0x12, g_sysvar.var9_val);
    w16(0x14, g_sysvar.var10_val);
    w16(0x16, g_sysvar.var12_val);
    w16(0x18, g_sysvar.var12_idle);
    w16(0x1a, g_sysvar.var7_val);
    w16(0x1c, g_sysvar.var5_val);
    w16(0x1e, g_sysvar.var6_val);
    w16(0x20, g_sysvar.var8_val);
    w32(0x28, g_sysvar.var85_val);
    w32(0x2c, g_sysvar.var86_val);
    w32(0x30, g_sysvar.var87_val);
    w32(0x34, g_sysvar.var88_val);
  }
  return g_sysvar.guest_struct_vp;
}
} // namespace

uint32_t GetLCDContrast(SystemServiceArguments *args) {
  return static_cast<uint32_t>(g_lcd_contrast.load());
}

uint32_t SetLCDContrast(SystemServiceArguments *args) {
  int32_t val = static_cast<int32_t>(args->r0 & 0xFFu);
  if (val < 0)
    val = 0;
  if (val > 15)
    val = 15;
  int32_t prev = g_lcd_contrast.exchange(val);
  sLCDHandler->brightness_level = static_cast<uint16_t>(val);
  return static_cast<uint32_t>(prev);
}

uint32_t LCDOn(SystemServiceArguments *args) {
  g_lcd_on.store(true);
  return 0;
}

uint32_t LCDOff(SystemServiceArguments *args) {
  g_lcd_on.store(false);
  return 0;
}

uint32_t CheckLCDOn(SystemServiceArguments *args) {
  return g_lcd_on.load() ? 1u : 0u;
}

uint32_t GetActiveLCD(SystemServiceArguments *args) {
  return sLCDHandler->GetActiveLCDPtr();
}

static uint32_t SetSystemVariable_impl(uint32_t var, uint32_t type,
                                       uint32_t value) {
  const bool is_query = (type == 0xFFFFu);
  std::lock_guard lg(g_sysvar.mtx);
  uint32_t ret = 0;
  switch (var) {
  case 0:
    return EnsureSysVarGuestStructLocked();
  case 1:
    return static_cast<uint32_t>(g_sys_lock_count.load());
  case 2: {
    uint32_t prev = g_sysvar.var2_val;
    if (value != 0xFFFFFFFFu)
      g_sysvar.var2_val = value;
    return prev;
  }
  case 3: {
    uint16_t prev = g_sysvar.var3_val;
    if (!is_query)
      g_sysvar.var3_val = static_cast<uint16_t>(value & 0xFFFFu);
    return static_cast<uint32_t>(prev);
  }
  case 5: {
    uint16_t v16 = static_cast<uint16_t>(value & 0xFFFFu);
    if (v16 != 0xFFFFu)
      g_sysvar.var5_val = v16;
    ret = g_sysvar.var5_val;
    break;
  }
  case 6: {
    uint16_t v16 = static_cast<uint16_t>(value & 0xFFFFu);
    if (!is_query && v16 < 4u) {
      g_sysvar.var6_val = v16;
      sLCDHandler->brightness_level = v16;
    }
    ret = g_sysvar.var6_val;
    break;
  }
  case 7: {
    if (!is_query)
      g_sysvar.var7_val = (value != 0) ? 1u : 0u;
    ret = g_sysvar.var7_val;
    break;
  }
  case 8: {
    if (!is_query)
      g_sysvar.var8_val = static_cast<uint16_t>(value & 0xFFFFu);
    ret = g_sysvar.var8_val;
    break;
  }
  case 9:
    return static_cast<uint32_t>(g_sysvar.var9_val);
  case 10: {
    if (!is_query)
      g_sysvar.var10_val = (value != 0) ? 1u : 0u;
    ret = g_sysvar.var10_val;
    break;
  }
  case 12: {
    if (!is_query) {
      g_sysvar.var12_val = static_cast<uint16_t>(value & 0xFFFFu);
      g_sysvar.var12_idle = 0;
    }
    ret = g_sysvar.var12_val;
    break;
  }
  case 17: {
    uint16_t prev = g_sysvar.var17_val;
    if (!is_query)
      g_sysvar.var17_val = static_cast<uint16_t>(value & 0xFFFFu);
    EnsureSysVarGuestStructLocked();
    return static_cast<uint32_t>(prev);
  }
  case 18: {
    if (!is_query)
      g_sysvar.var18_val = static_cast<uint16_t>(value & 0xFFFFu);
    ret = g_sysvar.var18_val;
    break;
  }
  case 19: {
    if (!is_query)
      g_sysvar.var19_val = static_cast<uint16_t>(value & 0xFFFFu);
    ret = g_sysvar.var19_val;
    break;
  }
  case 85: {
    uint32_t prev = g_sysvar.var85_val;
    if (!is_query) {
      g_sysvar.var85_val = value;
      EnsureSysVarGuestStructLocked();
    }
    return prev;
  }
  case 86: {
    uint32_t prev = g_sysvar.var86_val;
    if (!is_query) {
      g_sysvar.var86_val = value;
      EnsureSysVarGuestStructLocked();
    }
    return prev;
  }
  case 87: {
    uint32_t prev = g_sysvar.var87_val;
    if (!is_query) {
      g_sysvar.var87_val = value;
      EnsureSysVarGuestStructLocked();
    }
    return prev;
  }
  case 88: {
    uint32_t prev = g_sysvar.var88_val;
    if (!is_query) {
      g_sysvar.var88_val = value;
      EnsureSysVarGuestStructLocked();
    }
    return prev;
  }
  case 89:
    // ROM 0x30003974 returns total free dynamic heap bytes
    return 32u * 1024u * 1024u;
  case 0x1000: {
    uint32_t prev = g_sysvar.var1000_val;
    if (!is_query)
      g_sysvar.var1000_val = value;
    return prev;
  }
  default:
    return 0;
  }
  EnsureSysVarGuestStructLocked();
  return ret;
}
uint32_t SetSystemVariable(SystemServiceArguments *args) {
  return AutoBind<decltype(SetSystemVariable_impl)>::thunk<
      SetSystemVariable_impl>(args);
}

// ================================================================
//  内存分配
// ================================================================

static uint32_t lcalloc_impl(uint32_t elem, uint32_t count) {
  VirtPtr addr;
  if (sMemoryManager->DyanmicAlloc(&addr, elem * count) == ERROR_OK)
    return addr;
  return VirtPtr{};
}
uint32_t lcalloc(SystemServiceArguments *args) {
  return AutoBind<decltype(lcalloc_impl)>::thunk<lcalloc_impl>(args);
}

static uint32_t lmalloc_impl(uint32_t size) {
  VirtPtr addr;
  if (sMemoryManager->DyanmicAlloc(&addr, size) == ERROR_OK)
    return addr;
  return VirtPtr{};
}
uint32_t lmalloc(SystemServiceArguments *args) {
  return AutoBind<decltype(lmalloc_impl)>::thunk<lmalloc_impl>(args);
}

static uint32_t lrealloc_impl(VirtPtr ptr, uint32_t new_size) {
  if (ptr == 0) {
    sMemoryManager->DyanmicAlloc(&ptr, new_size);
    return ptr;
  }
  sMemoryManager->DynamicRealloc(&ptr, static_cast<size_t>(new_size));
  return ptr;
}
uint32_t lrealloc(SystemServiceArguments *args) {
  return AutoBind<decltype(lrealloc_impl)>::thunk<lrealloc_impl>(args);
}

uint32_t _lfree(SystemServiceArguments *args) {
  ErrorCode err;
  if ((err = sMemoryManager->DynamicFree(args->r0)) != ERROR_OK)
    printf("    +error\n");
  return args->r0;
}

// ================================================================
//  系统时间
// ================================================================

struct SystemTime {
  uint16_t Year;
  uint16_t Month;
  uint16_t DayOfWeek;
  uint16_t Day;
  uint16_t Hour;
  uint16_t Minute;
  uint16_t Second;
  uint16_t Milliseconds;
};

static std::atomic<int64_t> g_sys_time_offset_ms{0};

uint32_t GetSysTime(SystemServiceArguments *args) {
  SystemTime *sysTime = __GET(SystemTime *, args->r0);
  if (!sysTime)
    return 0;
  auto now = std::chrono::system_clock::now() +
             std::chrono::milliseconds(g_sys_time_offset_ms.load());
  auto now_c = std::chrono::system_clock::to_time_t(now);
  tm *parts = std::localtime(&now_c);
  if (parts) {
    sysTime->Year = static_cast<uint16_t>(parts->tm_year + 1900);
    sysTime->Month = static_cast<uint16_t>(parts->tm_mon + 1);
    sysTime->DayOfWeek = static_cast<uint16_t>(parts->tm_wday);
    sysTime->Day = static_cast<uint16_t>(parts->tm_mday);
    sysTime->Hour = static_cast<uint16_t>(parts->tm_hour);
    sysTime->Minute = static_cast<uint16_t>(parts->tm_min);
    sysTime->Second = static_cast<uint16_t>(parts->tm_sec);
  }
  auto totalMSec = std::chrono::duration_cast<std::chrono::milliseconds>(
                       now.time_since_epoch())
                       .count();
  sysTime->Milliseconds = static_cast<uint16_t>((totalMSec % 1000 + 1000) % 1000);
  return args->r0;
}

uint32_t SetSysTime(SystemServiceArguments *args) {
  const SystemTime *sysTime =
      args->r0 ? __GET(const SystemTime *, args->r0) : nullptr;
  if (!sysTime)
    return 0;

  std::tm t{};
  t.tm_year = static_cast<int>(sysTime->Year) - 1900;
  t.tm_mon = static_cast<int>(sysTime->Month) - 1;
  t.tm_mday = static_cast<int>(sysTime->Day);
  t.tm_hour = static_cast<int>(sysTime->Hour);
  t.tm_min = static_cast<int>(sysTime->Minute);
  t.tm_sec = static_cast<int>(sysTime->Second);
  t.tm_isdst = -1;

  std::time_t target_sec = std::mktime(&t);
  if (target_sec == static_cast<std::time_t>(-1))
    return 0;

  auto target_tp = std::chrono::system_clock::from_time_t(target_sec) +
                   std::chrono::milliseconds(sysTime->Milliseconds % 1000);
  auto now = std::chrono::system_clock::now();
  auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(target_tp -
                                                                    now)
                  .count();
  g_sys_time_offset_ms.store(diff);
  return 1;
}

uint32_t Delay(SystemServiceArguments *args) {
  uint32_t ticks_10ms = args->r0;
  if (ticks_10ms > 0) {
    g_SyncFactory->SleepMillis(ticks_10ms * 10);
  }
  return 0;
}

// ================================================================
//  电源 / 中断
// ================================================================

static std::atomic<uint32_t> g_auto_power_off_enabled{1};
static std::atomic<uint32_t> g_auto_power_off_timeout{180};
static std::atomic<int32_t> g_battery_low_status{0};

static std::mutex g_sys_key_mtx;
static uint16_t g_sys_key_state[2]{0, 0};

struct IrqState {
  bool masked = true;
  VirtPtr event_handle = 0;
  VirtPtr isr_ptr = 0;
  uint32_t isr_arg = 0;
  uint32_t mode = 0;
  uint32_t polarity = 0;
  uint32_t filter = 0;
};
static std::mutex g_irq_mtx;
static std::unordered_map<uint32_t, IrqState> g_irq_table;

uint32_t SetAutoPowerOff(SystemServiceArguments *args) {
  uint32_t mode = args->r0;
  uint32_t timeout = args->r1;
  uint32_t prev = g_auto_power_off_enabled.load();
  if (mode == 0) {
    g_auto_power_off_enabled.store(0);
  } else if (mode == 1) {
    g_auto_power_off_enabled.store(1);
  } else if (mode == 2) {
    g_auto_power_off_timeout.store(timeout);
    g_auto_power_off_enabled.store(1);
  }
  return prev;
}

uint32_t SysPowerOff(SystemServiceArguments *args) {
  // ROM 0x3000407C: returns -1 if system is locked via LockSystem
  if (g_sys_lock_count.load() != 0)
    return static_cast<uint32_t>(-1);
  g_lcd_on.store(false);
  {
    std::lock_guard lg(g_sysvar.mtx);
    g_sysvar.var12_idle = 0;
  }
  printf("    +SysPowerOff: system suspended (LCD off)\n");
  return 0;
}

uint32_t SetSysKeyState(SystemServiceArguments *args) {
  const uint16_t *state =
      args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  if (!state)
    return 0;
  std::lock_guard lg(g_sys_key_mtx);
  g_sys_key_state[0] = state[0];
  g_sys_key_state[1] = state[1];
  return 0;
}

uint32_t GetSysKeyState(SystemServiceArguments *args) {
  uint16_t *state = args->r0 ? __GET(uint16_t *, args->r0) : nullptr;
  if (!state)
    return 0;
  std::lock_guard lg(g_sys_key_mtx);
  state[0] = g_sys_key_state[0];
  state[1] = g_sys_key_state[1];
  return 0;
}

uint32_t GetBatteryType(SystemServiceArguments *args) {
  // 4 = Li-ion / rechargeable (matches PRIME_OS.ROM 0x3000D1BC)
  return 4;
}

uint32_t BatteryLowCheck(SystemServiceArguments *args) {
  // ROM 0x3000D2E0: 0 = OK, -1 = battery low (<3.55V), -2 = battery critical (<=3.45V)
  return static_cast<uint32_t>(g_battery_low_status.load());
}

uint32_t InterruptInitialize(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  VirtPtr hEvent = args->r1;
  VirtPtr isr_ptr = args->r2;
  uint32_t isr_arg = args->r3;
  printf("   +InterruptInitialize IRQ: %u (evt=0x%08X, isr=0x%08X, arg=0x%X)\n",
         irq, hEvent, isr_ptr, isr_arg);
  {
    std::lock_guard lg(g_irq_mtx);
    IrqState &st = g_irq_table[irq];
    st.event_handle = hEvent;
    st.isr_ptr = isr_ptr;
    st.isr_arg = isr_arg;
    st.masked = false; // ROM 0x3000084C calls InterruptMask (unmasks IRQ)
  }
  if (isr_ptr != 0)
    sInterruptController->RegisterISR(irq, isr_ptr);
  sInterruptController->AcknowledgeIRQ(irq);
  return 1;
}

uint32_t InterruptDone(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  sInterruptController->AcknowledgeIRQ(irq);
  return 1;
}

uint32_t InterruptDisable(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  {
    std::lock_guard lg(g_irq_mtx);
    g_irq_table[irq].masked = true;
  }
  sInterruptController->UnregisterISR(irq);
  return 1;
}

uint32_t InterruptMask(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  // ROM 0x30000520: clears mask bit (enables/unmasks IRQ)
  {
    std::lock_guard lg(g_irq_mtx);
    g_irq_table[irq].masked = false;
  }
  return 1;
}

uint32_t InterruptSetMode(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  uint32_t mode = args->r1;
  uint32_t polarity = args->r2;
  uint32_t filter = args->r3;
  std::lock_guard lg(g_irq_mtx);
  IrqState &st = g_irq_table[irq];
  st.mode = mode;
  st.polarity = polarity;
  st.filter = filter;
  return 0;
}

// ================================================================
//  事件输入系统 & Pen 扩展
// ================================================================

static int _ui_thread_id = 0;
static std::mutex g_event_lock;
static std::vector<UIMultipressEvent> g_events_queue;
static std::deque<ui_event_prime_s> g_posted_events;
static std::deque<ui_event_prime_s> g_pen_events_queue;
static std::atomic<uint32_t> g_event_type_mask{0xFFFFFFFFu};
static constexpr size_t MAX_MULTIPRESS_EVENTS = 8;
static UIMultipressEvent touch_states[MAX_MULTIPRESS_EVENTS];
static std::atomic<int> special_event = 0;
static std::atomic<bool> touch = false;
// Touch updates that arrived while an earlier BEGIN/END edge was still
// unconsumed. Without this, a quick swipe coalesces into a single END and
// the firmware never sees the BEGIN/MOVE sequence (e.g. slide to unlock).
static std::deque<UIMultipressEvent> g_touch_backlog;
static constexpr size_t MAX_TOUCH_BACKLOG = 64;

static bool IsTouchEdge(uint32_t status) {
  return status == UI_EVENT_TYPE_TOUCH_BEGIN ||
         status == UI_EVENT_TYPE_TOUCH_END;
}

// Called with g_event_lock held after the current touch state was consumed.
static void ConsumeTouchLocked() {
  touch.store(false);
  if (g_touch_backlog.empty())
    return;
  UIMultipressEvent next = g_touch_backlog.front();
  g_touch_backlog.pop_front();
  // Collapse consecutive moves of the same finger into the latest one.
  while (!IsTouchEdge(next.status) && !g_touch_backlog.empty() &&
         g_touch_backlog.front().finger_id == next.finger_id &&
         !IsTouchEdge(g_touch_backlog.front().status)) {
    next = g_touch_backlog.front();
    g_touch_backlog.pop_front();
  }
  touch_states[next.finger_id] = next;
  touch.store(true);
}
static uint32_t g_pen_down = 0; // 1 = down, 8 = up, 0 = cleared
static uint16_t g_last_pen_x = 0;
static uint16_t g_last_pen_y = 0;
static uint16_t g_sys_timer_flag = 0;
static uint16_t g_device_timer_flag = 0;
static std::array<uint8_t, 64> g_secret_key{};

void EnqueueEvent(UIMultipressEvent uime) {
  std::lock_guard lg(g_event_lock);
  g_events_queue.push_back(uime);
}

void EnqueueSpecial(int val) { special_event.store(val); }

void TouchUpdate(int x, int y, int finger_id, ui_event_type_e status) {
  if (finger_id < 0 || finger_id >= (int)MAX_MULTIPRESS_EVENTS)
    return;
  std::lock_guard lg(g_event_lock);
  UIMultipressEvent ev = touch_states[finger_id];
  ev.finger_id = finger_id;
  ev.touch_x = x;
  ev.touch_y = y;
  ev.status = status;
  if (touch.load() &&
      (!g_touch_backlog.empty() ||
       IsTouchEdge(touch_states[finger_id].status))) {
    if (g_touch_backlog.size() >= MAX_TOUCH_BACKLOG)
      g_touch_backlog.pop_front();
    g_touch_backlog.push_back(ev);
  } else {
    touch_states[finger_id] = ev;
    touch.store(true);
  }

  if (finger_id == 0) {
    g_last_pen_x = static_cast<uint16_t>(x);
    g_last_pen_y = static_cast<uint16_t>(y);
    if (status == UI_EVENT_TYPE_TOUCH_BEGIN || status == UI_EVENT_TYPE_TOUCH_MOVE)
      g_pen_down = 1;
    else if (status == UI_EVENT_TYPE_TOUCH_END)
      g_pen_down = 8;

    ui_event_prime_s pe{};
    pe.event_type = status;
    pe.touch_x = g_last_pen_x;
    pe.touch_y = g_last_pen_y;
    if (g_pen_events_queue.size() >= 32)
      g_pen_events_queue.pop_front();
    g_pen_events_queue.push_back(pe);
  }
}

uint32_t GetEvent(SystemServiceArguments *args) {
  auto &event = *__GET(ui_event_prime_s *, args->r0);
  event = {};
restart:
  {
    std::lock_guard lg(g_event_lock);
    if (!g_posted_events.empty()) {
      event = g_posted_events.front();
      g_posted_events.pop_front();
      return 0;
    }
  }
  int k;
  if (k = special_event.load()) {
    special_event.store(0);
    if (k < 0x100 && k != 0x20) {
      event.event_type = UI_EVENT_TYPE_SYSTEM;
      event.key_code0 = k;
    } else
      event.event_type = (ui_event_type_e)k;
    return 0;
  }

  {
    std::lock_guard lg(g_event_lock);
    event.event_type = UI_EVENT_TYPE_TOUCH;
    if (touch.load()) {
      for (size_t i = 0; i < MAX_MULTIPRESS_EVENTS; ++i) {
        if (touch_states[i].status != UI_EVENT_TYPE_INVALID)
          event.multipress_events[event.available_multipress_events++] =
              touch_states[i];
      }
      event.available_multipress_events = 8;
      ConsumeTouchLocked();
      return 0;
    }
    if (!g_events_queue.empty()) {
      event.event_type = UI_EVENT_TYPE_KEY_BATCH;
      if (g_events_queue.size() > 8) {
        g_events_queue.clear();
        return 0;
      }
      event.available_multipress_events = (uint32_t)g_events_queue.size();
      std::copy(g_events_queue.begin(), g_events_queue.end(),
                event.multipress_events);
      g_events_queue.clear();
      return 0;
    }
  }
  g_SyncFactory->SleepMillis(50); // Sleep 50ms natively
  goto restart;
}

uint32_t SetEventType(SystemServiceArguments *args) {
  return g_event_type_mask.exchange(args->r0);
}

uint32_t GetEventType(SystemServiceArguments *args) {
  return g_event_type_mask.load();
}

uint32_t PutEvent(SystemServiceArguments *args) {
  const ui_event_prime_s *evt =
      args->r0 ? __GET(const ui_event_prime_s *, args->r0) : nullptr;
  if (!evt || evt->event_type == UI_EVENT_TYPE_INVALID)
    return 0;

  std::lock_guard lg(g_event_lock);
  if (g_posted_events.size() >= 32)
    g_posted_events.pop_front();
  g_posted_events.push_back(*evt);
  return 1;
}

uint32_t PutEventExt(SystemServiceArguments *args) {
  uint32_t eventType = args->r0;
  uint32_t param0 = args->r1;
  uint32_t param1 = args->r2;
  if (eventType == 0 || eventType == UI_EVENT_TYPE_DEVICE_TIMER)
    return 0;

  ui_event_prime_s ev{};
  ev.event_type = static_cast<ui_event_type_e>(eventType);
  ev.key_code0 = static_cast<unsigned short>(param0 & 0xFFFFu);
  ev.key_code1 = static_cast<unsigned short>((param0 >> 16) & 0xFFFFu);
  ev.usb_data = param1;

  std::lock_guard lg(g_event_lock);
  if (g_posted_events.size() >= 32)
    g_posted_events.pop_front();
  g_posted_events.push_back(ev);
  return 0;
}

uint32_t ClearEvent(SystemServiceArguments *args) {
  ui_event_prime_s *evt =
      args->r0 ? __GET(ui_event_prime_s *, args->r0) : nullptr;
  if (evt) {
    evt->event_type = UI_EVENT_TYPE_INVALID;
    evt->unk20 = 0;
  }
  return 0;
}

uint32_t ClearAllEvents(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  g_posted_events.clear();
  g_events_queue.clear();
  g_pen_events_queue.clear();
  special_event.store(0);
  touch.store(false);
  g_touch_backlog.clear();
  g_pen_down = 0;
  g_last_pen_x = 0;
  g_last_pen_y = 0;
  g_sys_timer_flag = 0;
  g_device_timer_flag = 0;
  std::memset(touch_states, 0, sizeof(touch_states));
  return 0;
}

uint32_t TestKeyEvent(SystemServiceArguments *args) {
  ui_event_prime_s *evt =
      args->r0 ? __GET(ui_event_prime_s *, args->r0) : nullptr;
  std::lock_guard lg(g_event_lock);

  if (!g_posted_events.empty()) {
    if (evt)
      *evt = g_posted_events.front();
    return 1;
  }

  if (int k = special_event.load()) {
    if (evt) {
      *evt = {};
      if (k < 0x100 && k != 0x20) {
        evt->event_type = UI_EVENT_TYPE_SYSTEM;
        evt->key_code0 = static_cast<unsigned short>(k);
      } else {
        evt->event_type = static_cast<ui_event_type_e>(k);
      }
    }
    return 1;
  }

  if (touch.load()) {
    if (evt) {
      *evt = {};
      evt->event_type = UI_EVENT_TYPE_TOUCH;
      for (size_t i = 0; i < MAX_MULTIPRESS_EVENTS; ++i) {
        if (touch_states[i].status != UI_EVENT_TYPE_INVALID)
          evt->multipress_events[evt->available_multipress_events++] =
              touch_states[i];
      }
      evt->available_multipress_events = 8;
    }
    return 1;
  }

  if (!g_events_queue.empty()) {
    if (evt) {
      *evt = {};
      evt->event_type = UI_EVENT_TYPE_KEY_BATCH;
      size_t count = std::min<size_t>(g_events_queue.size(), MAX_MULTIPRESS_EVENTS);
      evt->available_multipress_events = static_cast<unsigned short>(count);
      std::copy_n(g_events_queue.begin(), count, evt->multipress_events);
    }
    return 1;
  }

  if (evt)
    *evt = {};
  return 0;
}

uint32_t GetPenEvent(SystemServiceArguments *args) {
  ui_event_prime_s *evt =
      args->r0 ? __GET(ui_event_prime_s *, args->r0) : nullptr;
  if (!evt)
    return 0;
  std::lock_guard lg(g_event_lock);
  if (!g_pen_events_queue.empty()) {
    *evt = g_pen_events_queue.front();
    g_pen_events_queue.pop_front();
    return 1;
  }
  if (g_pen_down == 1) {
    evt->event_type = UI_EVENT_TYPE_TOUCH_BEGIN;
    evt->touch_x = g_last_pen_x;
    evt->touch_y = g_last_pen_y;
    return 1;
  }
  evt->event_type = UI_EVENT_TYPE_TOUCH_END;
  evt->touch_x = g_last_pen_x;
  evt->touch_y = g_last_pen_y;
  return 0;
}

uint32_t CheckPenEvent(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  if (!g_pen_events_queue.empty() || g_pen_down == 1)
    return 1;
  return 0;
}

uint32_t ClearPenEvent(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  g_pen_events_queue.clear();
  return 0;
}

uint32_t PutSystemEvent(SystemServiceArguments *args) {
  const ui_event_prime_s *evt =
      args->r0 ? __GET(const ui_event_prime_s *, args->r0) : nullptr;
  if (!evt)
    return 0;
  std::lock_guard lg(g_event_lock);
  if (evt->event_type == UI_EVENT_TYPE_DEVICE_TIMER) {
    g_device_timer_flag = 1;
    return 0;
  }
  if (evt->event_type == UI_EVENT_TYPE_SYS_TIMER && evt->key_code0 == 1) {
    g_sys_timer_flag = 1;
  }
  if (evt->event_type == UI_EVENT_TYPE_TOUCH_BEGIN ||
      evt->event_type == UI_EVENT_TYPE_TOUCH_MOVE ||
      evt->event_type == UI_EVENT_TYPE_TOUCH_END ||
      evt->event_type == UI_EVENT_TYPE_KEY) {
    if (!g_pen_events_queue.empty()) {
      auto &back = g_pen_events_queue.back();
      if (back.event_type == evt->event_type &&
          (evt->event_type == UI_EVENT_TYPE_TOUCH_BEGIN ||
           (evt->event_type == UI_EVENT_TYPE_KEY &&
            (back.key_code0 == KEY_USB_INSERTION ||
             back.key_code0 == KEY_POWER)))) {
        back.key_code0 = evt->key_code0;
        back.key_code1 = evt->key_code1;
        back.usb_data = evt->usb_data;
        return 0;
      }
    }
    if (g_pen_events_queue.size() >= 32)
      g_pen_events_queue.pop_front();
    g_pen_events_queue.push_back(*evt);
    return 0;
  }
  if (g_posted_events.size() >= 32)
    g_posted_events.pop_front();
  g_posted_events.push_back(*evt);
  return 0;
}

uint32_t GetPendEvent(SystemServiceArguments *args) {
  ui_event_prime_s *evt =
      args->r0 ? __GET(ui_event_prime_s *, args->r0) : nullptr;
  if (!evt)
    return 0;
  std::lock_guard lg(g_event_lock);
  if (!g_posted_events.empty()) {
    *evt = g_posted_events.front();
    g_posted_events.pop_front();
    return 1;
  }
  return 0;
}

uint32_t TestPendEvent(SystemServiceArguments *args) {
  ui_event_prime_s *evt =
      args->r0 ? __GET(ui_event_prime_s *, args->r0) : nullptr;
  uint32_t mask = g_event_type_mask.load();
  std::lock_guard lg(g_event_lock);
  if (!g_posted_events.empty()) {
    const auto &front = g_posted_events.front();
    if (evt)
      *evt = front;
    if ((static_cast<uint32_t>(front.event_type) & mask) != 0)
      return 1;
  }
  if (g_sys_timer_flag != 0) {
    if (evt)
      evt->event_type = UI_EVENT_TYPE_INVALID;
    return 1;
  }
  if (g_device_timer_flag != 0 && (mask & UI_EVENT_TYPE_DEVICE_TIMER) != 0) {
    if (evt)
      evt->event_type = UI_EVENT_TYPE_INVALID;
    return 1;
  }
  if (evt)
    evt->event_type = UI_EVENT_TYPE_INVALID;
  return 0;
}

uint32_t ClearPendEvent(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  g_posted_events.clear();
  return 0;
}

uint32_t ClearPenState(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  g_pen_down = 0;
  g_last_pen_x = 0;
  g_last_pen_y = 0;
  return 0;
}

uint32_t PenDelay(SystemServiceArguments *args) {
  uint32_t ticks_10ms = args->r0;
  uint16_t *outX = args->r1 ? __GET(uint16_t *, args->r1) : nullptr;
  uint16_t *outY = args->r2 ? __GET(uint16_t *, args->r2) : nullptr;
  uint32_t total_ms = ticks_10ms * 10;
  auto deadline = std::chrono::steady_clock::now() +
                  std::chrono::milliseconds(total_ms);
  while (true) {
    {
      std::lock_guard lg(g_event_lock);
      if (!g_pen_events_queue.empty()) {
        auto ev = g_pen_events_queue.front();
        g_pen_events_queue.pop_front();
        if (ev.event_type == UI_EVENT_TYPE_TOUCH_BEGIN) {
          g_last_pen_x = ev.touch_x;
          g_last_pen_y = ev.touch_y;
          g_pen_down = 1;
          if (outX && outY) {
            *outX = ev.touch_x;
            *outY = ev.touch_y;
          }
          return static_cast<uint32_t>(-1);
        }
        if (ev.event_type == UI_EVENT_TYPE_KEY) {
          int16_t kc = static_cast<int16_t>(ev.key_code0);
          if (kc == KEY_POWER)
            return static_cast<uint32_t>(-1);
          if (kc != 0)
            return static_cast<uint32_t>(static_cast<int32_t>(kc));
        }
      }
      if (!g_events_queue.empty()) {
        auto uime = g_events_queue.front();
        g_events_queue.erase(g_events_queue.begin());
        int16_t kc = static_cast<int16_t>(uime.key_code0);
        if (kc == KEY_POWER)
          return static_cast<uint32_t>(-1);
        if (kc != 0)
          return static_cast<uint32_t>(static_cast<int32_t>(kc));
      }
      if (touch.load()) {
        for (size_t i = 0; i < MAX_MULTIPRESS_EVENTS; ++i) {
          if (touch_states[i].status == UI_EVENT_TYPE_TOUCH_BEGIN) {
            g_last_pen_x = touch_states[i].touch_x;
            g_last_pen_y = touch_states[i].touch_y;
            g_pen_down = 1;
            ConsumeTouchLocked();
            if (outX && outY) {
              *outX = g_last_pen_x;
              *outY = g_last_pen_y;
            }
            return static_cast<uint32_t>(-1);
          }
        }
      }
    }
    if (ticks_10ms == 0 || std::chrono::steady_clock::now() >= deadline)
      return 0;
    g_SyncFactory->SleepMillis(10);
  }
}

uint32_t CompSecretkey(SystemServiceArguments *args) {
  const uint8_t *buf = args->r0 ? __GET(const uint8_t *, args->r0) : nullptr;
  uint32_t len = args->r1;
  if (!buf)
    return static_cast<uint32_t>(-1);
  std::lock_guard lg(g_event_lock);
  uint32_t n = std::min<uint32_t>(len, static_cast<uint32_t>(g_secret_key.size()));
  for (uint32_t i = 0; i < n; ++i) {
    if (buf[i] != g_secret_key[i]) {
      int16_t diff = static_cast<int16_t>(static_cast<int>(buf[i]) -
                                          static_cast<int>(g_secret_key[i]));
      return static_cast<uint32_t>(static_cast<int32_t>(diff));
    }
  }
  return 0;
}

uint32_t ClearSecretkey(SystemServiceArguments *args) {
  std::lock_guard lg(g_event_lock);
  g_secret_key.fill(0);
  return 0;
}

// ================================================================
//  程序管理
// ================================================================

static VirtPtr OpenLoaderFileForVmPath(const std::string &vmPath);
static void CloseLoaderFile(VirtPtr fdVp);

static VirtPtr g_program_struc = 0;
static std::string g_program_struc_path;
static std::mutex g_program_mtx;

struct LoadedProgramRecord {
  VirtPtr struc_vp = 0;
  VirtPtr path_w_vp = 0;
  VirtPtr exe_fd_vp = 0;
  std::string vm_path;
  std::string host_path;
  uint32_t ref_count = 0;
  uint32_t running_count = 0;
  uint32_t image_base = 0;
  uint32_t entry_va = 0;
  uint16_t flags = 0;
};
static std::vector<LoadedProgramRecord> g_loaded_programs;
static VirtPtr g_find_apps_buf = 0;

static std::string NormalizeVmPathKey(const std::string &vmPath) {
  std::string s = VMPath::normalize_slashes(vmPath);
  for (char &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

static std::string ResolveLibraryHostPath(const std::string &libname) {
  auto path = VMPath::toHost(libname.c_str());
  if (fs::exists(path))
    return path;

  if (!runningApplicationImagePath.empty()) {
    try {
      fs::path appDir = fs::path(runningApplicationImagePath).parent_path();
      if (!appDir.empty()) {
        fs::path candidate = appDir / fs::path(libname).filename();
        if (fs::exists(candidate))
          return candidate.string();
      }
    } catch (...) {
    }
  }

  std::string sysPath = VMPath::toHost(("A:\\WINDOW\\SYSTEM\\" + libname).c_str());
  if (fs::exists(sysPath))
    return sysPath;

  std::string winPath = VMPath::toHost(("A:\\WINDOW\\" + libname).c_str());
  if (fs::exists(winPath))
    return winPath;

  return path;
}

static void WriteProgramStrucFields(VirtPtr vp, const std::string &vmPath,
                                    uint32_t slot, uint32_t refCount,
                                    uint32_t runningCount, uint16_t type,
                                    uint16_t flags, uint32_t modHandle,
                                    VirtPtr pathWVp, VirtPtr exeFdVp) {
  uint8_t *p = __GET(uint8_t *, vp);
  std::memset(p, 0, 0x250);
  size_t copyLen = std::min<size_t>(vmPath.size(), 0x4F);
  std::memcpy(p, vmPath.data(), copyLen);
  p[copyLen] = '\0';

  auto w16 = [&](size_t off, uint16_t v) { std::memcpy(p + off, &v, 2); };
  auto w32 = [&](size_t off, uint32_t v) { std::memcpy(p + off, &v, 4); };
  w32(0x50, slot);
  w32(0x54, refCount);
  w32(0x58, runningCount);
  w32(0x5C, modHandle);
  w16(0x64, type);
  w16(0x66, flags);
  w32(0x68, modHandle);
  w32(0x6C, pathWVp);
  w32(0x70, 0);
  w32(0x74, exeFdVp);
}

static VirtPtr GetCurrentProgramStructLocked() {
  std::string curVmPath = VMPath::toVM(runningApplicationImagePath.c_str());
  if (curVmPath.empty())
    curVmPath = runningApplicationImagePath;
  if (g_program_struc == 0 || g_program_struc_path != curVmPath) {
    if (g_program_struc == 0) {
      if (sMemoryManager->DyanmicAlloc(&g_program_struc, 0x250) != ERROR_OK ||
          !g_program_struc) {
        return 0;
      }
    }
    gwstring wpath = host_to_gw(VMPath::utf8_to_wstr(curVmPath));
    VirtPtr pathWVp = 0;
    size_t wbytes = (wpath.size() + 1) * sizeof(gwchar);
    if (sMemoryManager->DyanmicAlloc(&pathWVp, wbytes) == ERROR_OK && pathWVp) {
      std::memcpy(__GET(void *, pathWVp), wpath.c_str(), wbytes);
    }
    VirtPtr exeFdVp = OpenLoaderFileForVmPath(curVmPath);
    auto img = GetPEImageByName("");
    uint32_t modBase = img ? img->actualImageBase : 0;
    WriteProgramStrucFields(g_program_struc, curVmPath, 0, 1, 1, 1, 0, modBase,
                            pathWVp, exeFdVp);
    g_program_struc_path = curVmPath;
  }
  return g_program_struc;
}

static bool PathsMatchProgram(const std::string &queryVm,
                              const std::string &targetVm) {
  if (queryVm.empty() || targetVm.empty())
    return false;
  std::string q = NormalizeVmPathKey(queryVm);
  std::string t = NormalizeVmPathKey(targetVm);
  if (q == t)
    return true;
  std::string qname = fs::path(q).filename().string();
  std::string tname = fs::path(t).filename().string();
  return !qname.empty() && qname == tname;
}

static uint32_t ExtractPeEntryVa(uint32_t imageBase) {
  if (!imageBase)
    return 0;
  const uint8_t *base = __GET(const uint8_t *, imageBase);
  if (!base || base[0] != 'M' || base[1] != 'Z')
    return 0;
  uint32_t lfanew = 0;
  std::memcpy(&lfanew, base + 0x3C, sizeof(uint32_t));
  if (lfanew > 0x1000)
    return 0;
  const uint8_t *nt = base + lfanew;
  if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0)
    return 0;
  uint32_t entryRva = 0;
  std::memcpy(&entryRva, nt + 24 + 16, sizeof(uint32_t));
  return entryRva ? (imageBase + entryRva) : 0;
}

static std::string DescribeResArg(uint32_t v) {
  if (v < 0x10000u)
    return "#" + std::to_string(v);
  const gwchar *w = __GET(const gwchar *, v);
  return w ? "\"" + VMPath::wstr_to_utf8(gw_to_host(w)) + "\"" : "?";
}

uint32_t _FindResourceW(SystemServiceArguments *args) {
  printf("Warn: FindResourceW stub!!! hMod=%08X name=%s type=%s\n", args->r0,
         DescribeResArg(args->r1).c_str(), DescribeResArg(args->r2).c_str());
  return 0;
}

uint32_t _SizeofResource(SystemServiceArguments *args) { return 0; }

uint32_t _OpenResourceItemFile(SystemServiceArguments *args) { return 0; }

uint32_t _CloseResourceItemFile(SystemServiceArguments *args) { return 0; }

uint32_t _FreeFindResInfo(SystemServiceArguments *args) { return 0; }

uint32_t _LoadLibraryA(SystemServiceArguments *args) {
  auto libname = args->r0 ? __GET(char *, args->r0) : nullptr;
  if (!libname || !*libname)
    return 0;
  auto path = ResolveLibraryHostPath(libname);
  PEImage pei;
  if (LoadPEImage(path, pei, VMPath::toHost("A:\\WINDOW\\SYSTEM")) ==
      ERROR_OK) {
    return pei.actualImageBase;
  } else {
    printf("LoadLibraryA failed: %s\n", libname);
  }
  return 0;
}

uint32_t _LoadLibraryW(SystemServiceArguments *args) {
  const gwchar *libnameW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  if (!libnameW || !*libnameW)
    return 0;
  std::string libname = VMPath::wstr_to_utf8(gw_to_host(libnameW));
  auto path = ResolveLibraryHostPath(libname);
  PEImage pei;
  if (LoadPEImage(path, pei, VMPath::toHost("A:\\WINDOW\\SYSTEM")) ==
      ERROR_OK) {
    return pei.actualImageBase;
  } else {
    printf("LoadLibraryW failed: %s\n", libname.c_str());
  }
  return 0;
}

uint32_t _FreeLibrary(SystemServiceArguments *args) {
  printf("Warn: FreeLibrary stub!!!\n");
  return 0;
}

uint32_t _GetProcAddress(SystemServiceArguments *args) {
  uint32_t hModule = args->r0;
  uint32_t procArg = args->r1;
  if (!hModule || !procArg)
    return 0;
  if ((procArg >> 16) == 0) {
    return ResolvePEExportByOrdinal(hModule, procArg & 0xFFFFu);
  }
  const char *procName = __GET(const char *, procArg);
  return ResolvePEExportByName(hModule, procName);
}

uint32_t _GetModuleHandleA(SystemServiceArguments *args) {
  const char *modName = args->r0 ? __GET(const char *, args->r0) : nullptr;
  auto img = GetPEImageByName(modName ? std::string(modName) : std::string());
  return img ? img->actualImageBase : 0;
}

uint32_t _GetModuleHandleW(SystemServiceArguments *args) {
  const gwchar *modNameW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  std::string modName =
      modNameW ? VMPath::wstr_to_utf8(gw_to_host(modNameW)) : std::string();
  auto img = GetPEImageByName(modName);
  return img ? img->actualImageBase : 0;
}

uint32_t prgrmIsRunning(SystemServiceArguments *args) {
  const char *name = args->r0 ? __GET(const char *, args->r0) : nullptr;
  if (!name || !*name)
    return 0;
  std::lock_guard lg(g_program_mtx);
  for (const auto &rec : g_loaded_programs) {
    if (rec.running_count > 0 && PathsMatchProgram(name, rec.vm_path))
      return rec.struc_vp;
  }
  VirtPtr cur = GetCurrentProgramStructLocked();
  if (cur && PathsMatchProgram(name, g_program_struc_path))
    return cur;
  return 0;
}

uint32_t ProgramIsRunningW(SystemServiceArguments *args) {
  const gwchar *nameW = args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  if (!nameW || !*nameW)
    return 0;
  std::string name = VMPath::wstr_to_utf8(gw_to_host(nameW));
  std::lock_guard lg(g_program_mtx);
  for (const auto &rec : g_loaded_programs) {
    if (rec.running_count > 0 && PathsMatchProgram(name, rec.vm_path))
      return rec.struc_vp;
  }
  VirtPtr cur = GetCurrentProgramStructLocked();
  if (cur && PathsMatchProgram(name, g_program_struc_path))
    return cur;
  return 0;
}

uint32_t CheckProgramIsStayResident(SystemServiceArguments *args) {
  return 0;
}

uint32_t GetCurrentExecutable(SystemServiceArguments *) {
  auto app = VMPath::toVM(runningApplicationImagePath.c_str());
  VirtPtr vp;
  sMemoryManager->DyanmicAlloc(&vp, app.size() + 1);
  std::memcpy(__GET(void *, vp), app.c_str(), app.size() + 1);
  return vp;
}

uint32_t GetCurrentPathW(SystemServiceArguments *) {
  static std::mutex s_path_w_mtx;
  static gwstring s_cached_wpath;
  static VirtPtr s_cached_vp = 0;

  gwstring wapp = host_to_gw(
      VMPath::utf8_to_wstr(VMPath::toVM(runningApplicationImagePath.c_str())));
  std::lock_guard lg(s_path_w_mtx);
  if (s_cached_vp == 0 || s_cached_wpath != wapp) {
    VirtPtr vp = 0;
    size_t bytes = (wapp.size() + 1) * sizeof(gwchar);
    if (sMemoryManager->DyanmicAlloc(&vp, bytes) != ERROR_OK || !vp)
      return 0;
    std::memcpy(__GET(void *, vp), wapp.c_str(), bytes);
    s_cached_wpath = std::move(wapp);
    s_cached_vp = vp;
  }
  return s_cached_vp;
}

uint32_t _GetModuleFileNameA(SystemServiceArguments *args) {
  auto ptr = args->r1 ? __GET(char *, args->r1) : nullptr;
  auto sz = args->r2;
  if (!ptr || sz == 0)
    return 0;
  auto img =
      (args->r0 == 0) ? GetPEImageByName("") : GetPEImageByHandle(args->r0);
  std::string hostPath = img ? img->path
                             : (args->r0 == 0 ? runningApplicationImagePath
                                              : std::string());
  if (hostPath.empty()) {
    ptr[0] = '\0';
    return 0;
  }
  auto vmpath = VMPath::toVM(hostPath.c_str());
  if (vmpath.size() >= sz) {
    std::memcpy(ptr, vmpath.c_str(), sz - 1);
    ptr[sz - 1] = '\0';
    return sz;
  }
  std::memcpy(ptr, vmpath.c_str(), vmpath.size() + 1);
  return (uint32_t)vmpath.size();
}

uint32_t _GetModuleFileNameW(SystemServiceArguments *args) {
  gwchar *ptr = args->r1 ? __GET(gwchar *, args->r1) : nullptr;
  uint32_t sz = args->r2;
  if (!ptr || sz == 0)
    return 0;
  auto img =
      (args->r0 == 0) ? GetPEImageByName("") : GetPEImageByHandle(args->r0);
  std::string hostPath = img ? img->path
                             : (args->r0 == 0 ? runningApplicationImagePath
                                              : std::string());
  if (hostPath.empty()) {
    ptr[0] = L'\0';
    return 0;
  }
  gwstring wvmpath =
      host_to_gw(VMPath::utf8_to_wstr(VMPath::toVM(hostPath.c_str())));
  if (wvmpath.size() >= sz) {
    std::memcpy(ptr, wvmpath.c_str(), (sz - 1) * sizeof(gwchar));
    ptr[sz - 1] = L'\0';
    return sz;
  }
  std::memcpy(ptr, wvmpath.c_str(), (wvmpath.size() + 1) * sizeof(gwchar));
  return static_cast<uint32_t>(wvmpath.size());
}

static uint32_t FillAppHeadInfoFromFile(FILE *fp, void *outBuf) {
  if (!fp || !outBuf)
    return static_cast<uint32_t>(-1);
  std::memset(outBuf, 0, 0x84);
  uint8_t hdr[0x80]{};
  size_t n = std::fread(hdr, 1, sizeof(hdr), fp);
  std::fclose(fp);
  if (n >= 6) {
    uint16_t magic = static_cast<uint16_t>(hdr[0] | (hdr[1] << 8));
    if (magic == 0x464Du || magic == 0x4649u) { // "MF" or "IF"
      uint16_t f4 = static_cast<uint16_t>(hdr[4] | (hdr[5] << 8));
      uint8_t *out = static_cast<uint8_t *>(outBuf);
      std::memcpy(out + 0, &magic, sizeof(uint16_t));
      std::memcpy(out + 4, &f4, sizeof(uint16_t));
    }
  }
  return 0;
}

uint32_t GetApplicationHeadInfoA(SystemServiceArguments *args) {
  const char *vmPath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  void *outInfo = args->r1 ? __GET(void *, args->r1) : nullptr;
  if (!vmPath || !outInfo)
    return static_cast<uint32_t>(-1);
  std::string hostPath = VMPath::toHost(vmPath);
  FILE *fp = std::fopen(hostPath.c_str(), "rb");
  if (!fp)
    return static_cast<uint32_t>(-1);
  return FillAppHeadInfoFromFile(fp, outInfo);
}

uint32_t GetApplicationHeadInfoW(SystemServiceArguments *args) {
  const gwchar *vmPathW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  void *outInfo = args->r1 ? __GET(void *, args->r1) : nullptr;
  if (!vmPathW || !outInfo)
    return static_cast<uint32_t>(-1);
  std::wstring hostPathW = VMPath::toHostW(vmPathW);
#ifdef _WIN32
  FILE *fp = _wfopen(hostPathW.c_str(), L"rb");
#else
  FILE *fp = std::fopen(VMPath::wstr_to_utf8(hostPathW).c_str(), "rb");
#endif
  if (!fp)
    return static_cast<uint32_t>(-1);
  return FillAppHeadInfoFromFile(fp, outInfo);
}

static uint32_t ExtractAppDisplayNameW(const std::string &vmPath,
                                       gwchar *outNameW, uint32_t maxChars) {
  if (!outNameW)
    return 0;
  if (maxChars == 0)
    return 0;
  outNameW[0] = L'\0';
  if (vmPath.empty())
    return 0;

  std::string norm = VMPath::normalize_slashes(vmPath);
  while (!norm.empty() && norm.back() == '\\')
    norm.pop_back();
  size_t slash = norm.find_last_of('\\');
  std::string base =
      (slash == std::string::npos) ? norm : norm.substr(slash + 1);
  size_t dot = base.find_last_of('.');
  std::string stem = (dot == std::string::npos || dot == 0)
                         ? base
                         : base.substr(0, dot);
  gwstring wstem = host_to_gw(VMPath::utf8_to_wstr(stem));
  size_t n = std::min<size_t>(wstem.size(), maxChars - 1);
  if (n > 0)
    std::memcpy(outNameW, wstem.data(), n * sizeof(gwchar));
  outNameW[n] = L'\0';
  return static_cast<uint32_t>(n);
}

uint32_t GetApplicationNameA(SystemServiceArguments *args) {
  const char *vmPath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  gwchar *outNameW = args->r1 ? __GET(gwchar *, args->r1) : nullptr;
  uint32_t maxLenAndFlags = args->r2;
  if (!outNameW)
    return 0;
  uint32_t maxChars =
      (maxLenAndFlags == 0xFFFFu || maxLenAndFlags == 0)
          ? 0x32u
          : (maxLenAndFlags & 0x7FFFu);
  if (maxChars == 0)
    maxChars = 0x32u;
  if (!vmPath) {
    outNameW[0] = L'\0';
    return 0;
  }
  return ExtractAppDisplayNameW(vmPath, outNameW, maxChars);
}

uint32_t GetApplicationNameW(SystemServiceArguments *args) {
  const gwchar *vmPathW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  gwchar *outNameW = args->r1 ? __GET(gwchar *, args->r1) : nullptr;
  uint32_t maxLenAndFlags = args->r2;
  if (!outNameW)
    return 0;
  uint32_t maxChars =
      (maxLenAndFlags == 0xFFFFu || maxLenAndFlags == 0)
          ? 0x32u
          : (maxLenAndFlags & 0x7FFFu);
  if (maxChars == 0)
    maxChars = 0x32u;
  if (!vmPathW) {
    outNameW[0] = L'\0';
    return 0;
  }
  std::string vmPath = VMPath::wstr_to_utf8(gw_to_host(vmPathW));
  return ExtractAppDisplayNameW(vmPath, outNameW, maxChars);
}

uint32_t FindApplications(SystemServiceArguments *args) {
  const char *pattern = args->r0 ? __GET(const char *, args->r0) : nullptr;
  // uint16_t appType = static_cast<uint16_t>(args->r1 & 0xFFFFu);
  VirtPtr *outArray = args->r2 ? __GET(VirtPtr *, args->r2) : nullptr;

  std::lock_guard lg(g_program_mtx);
  if (g_find_apps_buf != 0) {
    sMemoryManager->DynamicFree(g_find_apps_buf);
    g_find_apps_buf = 0;
  }
  if (!pattern || !*pattern)
    return 0;

  std::vector<std::string> found;
  auto scanDir = [&](const std::string &vmDir) {
    std::string hostDir = VMPath::toHost(vmDir.c_str());
    std::error_code ec;
    if (!fs::is_directory(hostDir, ec))
      return;
    for (const auto &entry : fs::directory_iterator(
             hostDir, fs::directory_options::skip_permission_denied, ec)) {
      if (!entry.is_regular_file(ec))
        continue;
      std::string ext = ToLower(entry.path().extension().string());
      if (ext == ".elf" || ext == ".exe" || ext == ".app" || ext == ".bin") {
        std::string vm = VMPath::toVM(entry.path().string().c_str());
        if (!vm.empty() && vm.size() < 0x50)
          found.push_back(std::move(vm));
      }
      if (found.size() >= 3000)
        break;
    }
  };

  std::string patStr(pattern);
  if (patStr.rfind("\\\\.\\", 0) == 0) {
    scanDir("A:\\");
    scanDir("C:\\");
  } else {
    scanDir(patStr);
  }

  if (found.empty())
    return 0;

  size_t totalBytes = (found.size() + 2) * 0x50;
  VirtPtr bufVp = 0;
  if (sMemoryManager->DyanmicAlloc(&bufVp, totalBytes) != ERROR_OK || !bufVp)
    return 0;
  char *buf = __GET(char *, bufVp);
  std::memset(buf, 0, totalBytes);
  for (size_t i = 0; i < found.size(); ++i) {
    std::memcpy(buf + i * 0x50, found[i].c_str(), found[i].size() + 1);
  }
  g_find_apps_buf = bufVp;
  if (outArray)
    *outArray = bufVp;
  return static_cast<uint32_t>(static_cast<int32_t>(found.size()));
}

uint32_t FreeFindApplications(SystemServiceArguments *args) {
  std::lock_guard lg(g_program_mtx);
  if (g_find_apps_buf != 0) {
    sMemoryManager->DynamicFree(g_find_apps_buf);
    g_find_apps_buf = 0;
  }
  return 0;
}

uint32_t GetApplicationInfo(SystemServiceArguments *args) {
  const char *appPath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  // uint32_t appType = args->r1;
  uint8_t *outInfo = args->r2 ? __GET(uint8_t *, args->r2) : nullptr;
  if (!appPath || !*appPath || !outInfo)
    return static_cast<uint32_t>(-1);

  std::string hostPath = VMPath::toHost(appPath);
  std::error_code ec;
  if (!fs::exists(hostPath, ec))
    return static_cast<uint32_t>(-1);

  std::memset(outInfo, 0, 0xBE);
  size_t pathLen = std::min<size_t>(std::strlen(appPath), 0x4F);
  std::memcpy(outInfo, appPath, pathLen);
  outInfo[pathLen] = '\0';

  gwchar appNameW[25]{};
  ExtractAppDisplayNameW(appPath, appNameW, 25);
  std::memcpy(outInfo + 0x50, appNameW, sizeof(appNameW));
  std::memcpy(outInfo + 0x82, appNameW, sizeof(appNameW));
  return 0;
}

static VirtPtr LoadProgramInternal(const std::string &vmPath, uint16_t flags) {
  if (vmPath.empty())
    return 0;
  std::lock_guard lg(g_program_mtx);

  for (auto &rec : g_loaded_programs) {
    if (PathsMatchProgram(vmPath, rec.vm_path)) {
      rec.ref_count++;
      uint8_t *p = __GET(uint8_t *, rec.struc_vp);
      std::memcpy(p + 0x54, &rec.ref_count, 4);
      return rec.struc_vp;
    }
  }

  std::string hostPath = ResolveLibraryHostPath(vmPath);
  std::error_code ec;
  if (!fs::exists(hostPath, ec))
    return 0;

  VirtPtr strucVp = 0;
  if (sMemoryManager->DyanmicAlloc(&strucVp, 0x250) != ERROR_OK || !strucVp)
    return 0;

  uint32_t imageBase = 0;
  uint32_t entryVa = 0;
  PEImage pei;
  if (LoadPEImage(hostPath, pei, VMPath::toHost("A:\\WINDOW\\SYSTEM")) ==
      ERROR_OK) {
    imageBase = pei.actualImageBase;
    entryVa = ExtractPeEntryVa(imageBase);
  }

  gwstring wpath = host_to_gw(VMPath::utf8_to_wstr(vmPath));
  VirtPtr pathWVp = 0;
  size_t wbytes = (wpath.size() + 1) * sizeof(gwchar);
  if (sMemoryManager->DyanmicAlloc(&pathWVp, wbytes) == ERROR_OK && pathWVp) {
    std::memcpy(__GET(void *, pathWVp), wpath.c_str(), wbytes);
  }
  VirtPtr exeFdVp = OpenLoaderFileForVmPath(vmPath);

  uint32_t slot = static_cast<uint32_t>(g_loaded_programs.size() + 1);
  WriteProgramStrucFields(strucVp, vmPath, slot, 1, 0, 1, flags, imageBase,
                          pathWVp, exeFdVp);

  LoadedProgramRecord rec;
  rec.struc_vp = strucVp;
  rec.path_w_vp = pathWVp;
  rec.exe_fd_vp = exeFdVp;
  rec.vm_path = vmPath;
  rec.host_path = hostPath;
  rec.ref_count = 1;
  rec.running_count = 0;
  rec.image_base = imageBase;
  rec.entry_va = entryVa;
  rec.flags = flags;
  g_loaded_programs.push_back(std::move(rec));
  return strucVp;
}

uint32_t LoadProgramA(SystemServiceArguments *args) {
  const char *vmPath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  uint16_t flags = static_cast<uint16_t>(args->r1 & 0xFFFFu);
  if (!vmPath || !*vmPath)
    return 0;
  return LoadProgramInternal(vmPath, flags);
}

uint32_t LoadProgramW(SystemServiceArguments *args) {
  const gwchar *vmPathW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  uint16_t flags = static_cast<uint16_t>(args->r1 & 0xFFFFu);
  if (!vmPathW || !*vmPathW)
    return 0;
  return LoadProgramInternal(VMPath::wstr_to_utf8(gw_to_host(vmPathW)),
                             flags);
}

uint32_t FreeProgram(SystemServiceArguments *args) {
  VirtPtr progVp = args->r0;
  if (!progVp)
    return 0;
  std::lock_guard lg(g_program_mtx);
  for (auto it = g_loaded_programs.begin(); it != g_loaded_programs.end();
       ++it) {
    if (it->struc_vp == progVp) {
      if (it->ref_count > 0)
        it->ref_count--;
      uint8_t *p = __GET(uint8_t *, progVp);
      std::memcpy(p + 0x54, &it->ref_count, 4);
      if (it->ref_count == 0 && it->running_count == 0) {
        if (it->exe_fd_vp)
          CloseLoaderFile(it->exe_fd_vp);
        if (it->path_w_vp)
          sMemoryManager->DynamicFree(it->path_w_vp);
        sMemoryManager->DynamicFree(it->struc_vp);
        g_loaded_programs.erase(it);
      }
      break;
    }
  }
  return 0;
}

static uint32_t ExecuteProgramInternal(VirtPtr progVp, uint32_t arg1,
                                       uint32_t arg2, uint32_t arg3) {
  if (!progVp)
    return static_cast<uint32_t>(-1);

  uint32_t entryVa = 0;
  uint32_t imageBase = 0;
  {
    std::lock_guard lg(g_program_mtx);
    auto it = std::find_if(
        g_loaded_programs.begin(), g_loaded_programs.end(),
        [progVp](const LoadedProgramRecord &r) { return r.struc_vp == progVp; });
    if (it == g_loaded_programs.end()) {
      if (progVp == g_program_struc)
        return 0;
      return static_cast<uint32_t>(-1);
    }
    it->running_count++;
    uint8_t *p = __GET(uint8_t *, progVp);
    std::memcpy(p + 0x58, &it->running_count, 4);
    entryVa = it->entry_va;
    imageBase = it->image_base;
  }

  uint32_t exitCode = 0;
  if (entryVa != 0) {
    auto *worker = new Thread(0, 0, THREAD_PRIORITY_NORMAL, 0x10000, true);
    worker->ExecuteCustomCode(entryVa, imageBase, arg1, arg2, arg3);
    uc_reg_read(worker->engine(), UC_ARM_REG_R0, &exitCode);
    delete worker;
  }

  {
    std::lock_guard lg(g_program_mtx);
    for (auto &rec : g_loaded_programs) {
      if (rec.struc_vp == progVp && rec.running_count > 0) {
        rec.running_count--;
        uint8_t *p = __GET(uint8_t *, progVp);
        std::memcpy(p + 0x58, &rec.running_count, 4);
        break;
      }
    }
  }
  return exitCode;
}

uint32_t ExecuteProgram(SystemServiceArguments *args) {
  return ExecuteProgramInternal(args->r0, args->r1, args->r2, args->r3);
}

uint32_t RunApplicationA(SystemServiceArguments *args) {
  const char *vmPath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  if (!vmPath || !*vmPath)
    return static_cast<uint32_t>(-1);
  VirtPtr progVp = LoadProgramInternal(vmPath, 0);
  if (!progVp)
    return static_cast<uint32_t>(-1);
  uint32_t res = ExecuteProgramInternal(progVp, args->r1, args->r2, args->r3);
  SystemServiceArguments freeArgs{};
  freeArgs.r0 = progVp;
  FreeProgram(&freeArgs);
  return res;
}

uint32_t RunApplicationW(SystemServiceArguments *args) {
  const gwchar *vmPathW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  if (!vmPathW || !*vmPathW)
    return static_cast<uint32_t>(-1);
  std::string vmPath = VMPath::wstr_to_utf8(gw_to_host(vmPathW));
  VirtPtr progVp = LoadProgramInternal(vmPath, 0);
  if (!progVp)
    return static_cast<uint32_t>(-1);
  uint32_t res = ExecuteProgramInternal(progVp, args->r1, args->r2, args->r3);
  SystemServiceArguments freeArgs{};
  freeArgs.r0 = progVp;
  FreeProgram(&freeArgs);
  return res;
}

// ================================================================
//  加载器文件描述符
// ================================================================

typedef struct loader_file_descriptor_s {
  VirtPtr cart;
  VirtPtr parent_fd;
  uint32_t subfile_base;
  uint32_t size;
  uint32_t subfile_offset;
  short unk_0x14;
  short unk_0x16;
  unsigned int unk_0x18;
  unsigned int unk_0x1c;
} loader_file_descriptor_t;

uint32_t _OpenFile(SystemServiceArguments *args) {
  uint32_t cart = VFileSystem::instance().open(__GET(const char *, args->r0),
                                               __GET(const char *, args->r1));
  if (!cart)
    return 0;

  VirtPtr vp;
  sMemoryManager->DyanmicAlloc(&vp, sizeof(loader_file_descriptor_t));
  loader_file_descriptor_t *fd = __GET(loader_file_descriptor_t *, vp);
  if (!fd) {
    VFileSystem::instance().close(cart);
    errno = ENOMEM;
    return 0;
  }

  fd->cart = cart;
  fd->parent_fd = 0;
  fd->subfile_base = 0;
  fd->subfile_offset = 0;
  fd->unk_0x14 = 0;
  fd->unk_0x16 = 0;
  fd->unk_0x18 = 0;
  fd->unk_0x1c = 0;

  fd->size = VFileSystem::instance().filesize(cart);
  return (uint32_t)vp;
}

uint32_t _OpenFileW(SystemServiceArguments *args) {
  const gwchar *vmPathW =
      args->r0 ? __GET(const gwchar *, args->r0) : nullptr;
  if (!vmPathW)
    return 0;

  gwstring wMode = host_to_gw(L"rb");
  if (args->r1) {
    const uint8_t *rawMode = __GET(const uint8_t *, args->r1);
    if (rawMode[0] != 0 && rawMode[1] != 0) {
      // Fallback if caller passed narrow ASCII mode string (e.g. "rb")
      wMode = host_to_gw(
          VMPath::utf8_to_wstr(reinterpret_cast<const char *>(rawMode)));
    } else {
      wMode = gwstring(reinterpret_cast<const gwchar *>(rawMode));
    }
  }

  uint32_t cart = VFileSystem::instance().openW(vmPathW, wMode.c_str());
  if (!cart)
    return 0;

  VirtPtr vp = 0;
  sMemoryManager->DyanmicAlloc(&vp, sizeof(loader_file_descriptor_t));
  loader_file_descriptor_t *fd =
      vp ? __GET(loader_file_descriptor_t *, vp) : nullptr;
  if (!fd) {
    VFileSystem::instance().close(cart);
    errno = ENOMEM;
    return 0;
  }

  fd->cart = cart;
  fd->parent_fd = 0;
  fd->subfile_base = 0;
  fd->subfile_offset = 0;
  fd->unk_0x14 = 0;
  fd->unk_0x16 = 0;
  fd->unk_0x18 = 0;
  fd->unk_0x1c = 0;
  fd->size = VFileSystem::instance().filesize(cart);
  return (uint32_t)vp;
}

uint32_t _OpenFileEx(SystemServiceArguments *args) {
  uint32_t addrOrId = args->r0;
  uint32_t type = args->r1;
  // type == 1: memory-backed stream at guest virtual address (matches ROM 0x3001C2D4)
  if (type != 1 || addrOrId == 0) {
    return 0;
  }

  VirtPtr vp = 0;
  sMemoryManager->DyanmicAlloc(&vp, sizeof(loader_file_descriptor_t));
  loader_file_descriptor_t *fd =
      vp ? __GET(loader_file_descriptor_t *, vp) : nullptr;
  if (!fd) {
    errno = ENOMEM;
    return 0;
  }

  fd->cart = 0;
  fd->parent_fd = 0;
  fd->subfile_base = 0;
  fd->size = 0x3FFFFFFFu;
  fd->subfile_offset = 0;
  fd->unk_0x14 = 0;
  fd->unk_0x16 = 0;
  fd->unk_0x18 = addrOrId;
  fd->unk_0x1c = 0;
  return (uint32_t)vp;
}

uint32_t _FileSize(SystemServiceArguments *args) {
  loader_file_descriptor_t *stream =
      __GET(loader_file_descriptor_t *, args->r0);
  if (!stream) {
    errno = EINVAL;
    return (uint32_t)(size_t)-1;
  }
  return stream->size;
}

uint32_t _TellFile(SystemServiceArguments *args) {
  loader_file_descriptor_t *stream =
      args->r0 ? __GET(loader_file_descriptor_t *, args->r0) : nullptr;
  if (!stream) {
    errno = EINVAL;
    return (uint32_t)-1;
  }
  return stream->subfile_offset;
}

uint32_t _OpenSubFile(SystemServiceArguments *args) {
  loader_file_descriptor_t *parent =
      __GET(loader_file_descriptor_t *, args->r0);
  size_t base = args->r1;
  size_t max_size = args->r2;
  if (!parent) {
    errno = EINVAL;
    return 0;
  }
  if (base + max_size > parent->size) {
    errno = EINVAL;
    return 0;
  }

  VirtPtr vp;
  sMemoryManager->DyanmicAlloc(&vp, sizeof(loader_file_descriptor_t));
  loader_file_descriptor_t *fd = __GET(loader_file_descriptor_t *, vp);
  if (!fd) {
    errno = ENOMEM;
    return 0;
  }

  fd->cart = parent->cart;
  fd->parent_fd = args->r0;
  fd->subfile_base = parent->subfile_base + (uint32_t)base;
  fd->size = (uint32_t)max_size;
  fd->subfile_offset = 0;
  fd->unk_0x14 = 1;
  fd->unk_0x16 = 0;
  fd->unk_0x18 = parent->unk_0x18;
  fd->unk_0x1c = 0;
  return vp;
}

uint32_t _CloseFile(SystemServiceArguments *args) {
  loader_file_descriptor_t *stream =
      __GET(loader_file_descriptor_t *, args->r0);
  if (!stream)
    return 0;
  if (!stream->parent_fd && stream->cart)
    VFileSystem::instance().close(stream->cart);
  sMemoryManager->DynamicFree(args->r0);
  return 0;
}

static VirtPtr OpenLoaderFileForVmPath(const std::string &vmPath) {
  if (vmPath.empty())
    return 0;
  // The firmware reads its resources (strings, fonts, ...) through the
  // program's loader fd, which on hardware refers to the companion data
  // file (e.g. armfir.elf -> armfir.dat). Prefer "<stem>.dat" if present.
  std::string dataVm = vmPath;
  {
    size_t dot = dataVm.find_last_of('.');
    size_t sep = dataVm.find_last_of("\\/");
    if (dot != std::string::npos && (sep == std::string::npos || dot > sep))
      dataVm = dataVm.substr(0, dot) + ".dat";
    else
      dataVm += ".dat";
  }
  uint32_t cart = 0;
  if (NormalizeVmPathKey(dataVm) != NormalizeVmPathKey(vmPath) &&
      fs::exists(VMPath::toHost(dataVm.c_str())))
    cart = VFileSystem::instance().open(dataVm.c_str(), "rb");
  if (!cart)
    cart = VFileSystem::instance().open(vmPath.c_str(), "rb");
  if (!cart)
    return 0;
  VirtPtr vp = 0;
  if (sMemoryManager->DyanmicAlloc(&vp, sizeof(loader_file_descriptor_t)) !=
          ERROR_OK ||
      !vp) {
    VFileSystem::instance().close(cart);
    return 0;
  }
  loader_file_descriptor_t *fd = __GET(loader_file_descriptor_t *, vp);
  std::memset(fd, 0, sizeof(loader_file_descriptor_t));
  fd->cart = cart;
  fd->size = VFileSystem::instance().filesize(cart);
  return vp;
}

static void CloseLoaderFile(VirtPtr fdVp) {
  if (!fdVp)
    return;
  loader_file_descriptor_t *stream = __GET(loader_file_descriptor_t *, fdVp);
  if (stream) {
    if (!stream->parent_fd && stream->cart)
      VFileSystem::instance().close(stream->cart);
  }
  sMemoryManager->DynamicFree(fdVp);
}

enum sys_seek_whence_e {
  _SYS_SEEK_SET = 0,
  _SYS_SEEK_CUR,
  _SYS_SEEK_END,
};

uint32_t _FseekFile(SystemServiceArguments *args) {
  loader_file_descriptor_t *stream =
      __GET(loader_file_descriptor_t *, args->r0);
  size_t offset = args->r1;
  int whence = args->r2;
  if (!stream) {
    errno = EINVAL;
    return (uint32_t)-1;
  }

  size_t new_offset;
  switch (whence) {
  case _SYS_SEEK_SET:
    new_offset = offset;
    break;
  case _SYS_SEEK_CUR:
    new_offset = stream->subfile_offset + offset;
    break;
  case _SYS_SEEK_END:
    new_offset = stream->size + offset;
    break;
  default:
    errno = EINVAL;
    return (uint32_t)-1;
  }

  if (new_offset > stream->size) {
    errno = EINVAL;
    return (uint32_t)-1;
  }
  stream->subfile_offset = (uint32_t)new_offset;
  return 0;
}

uint32_t _ReadFile(SystemServiceArguments *args) {
  loader_file_descriptor_t *stream =
      __GET(loader_file_descriptor_t *, args->r0);
  void *ptr = __GET(void *, args->r1);
  size_t size = args->r2;
  if (!stream || !ptr) {
    errno = EINVAL;
    return 0;
  }

  size_t bytes_remaining = stream->size - stream->subfile_offset;
  if (bytes_remaining == 0)
    return 0;
  size_t to_read = std::min(size, bytes_remaining);
  size_t absolute_offset = stream->subfile_base + stream->subfile_offset;

  size_t bytes_read = 0;
  if (stream->cart == 0 && stream->unk_0x18 != 0) {
    const void *src = __GET(const void *,
                            stream->unk_0x18 + static_cast<uint32_t>(absolute_offset));
    std::memcpy(ptr, src, to_read);
    bytes_read = to_read;
  } else {
    bytes_read = VFileSystem::instance().with(
        stream->cart, [&](FILE *fp, std::wstring &) -> size_t {
          if (fseek(fp, (long)absolute_offset, SEEK_SET) != 0)
            return 0;
          return fread(ptr, 1, to_read, fp);
        });
  }

  stream->subfile_offset += (uint32_t)bytes_read;
  return (uint32_t)bytes_read;
}

uint32_t FSGetDiskRoomState(SystemServiceArguments *args) {
  auto dat = __GET(uint32_t *, args->r1 + 52);
  dat[0] = (uint32_t)-1;
  return 0;
}

// ================================================================
//  语言 / 字体
// ================================================================

static std::atomic<uint16_t> g_system_lang_id{0x0804u}; // Simplified Chinese
static std::atomic<uint16_t> g_chinese_font{0u};

static uint32_t LangIdToCodePage(uint16_t langId) {
  uint16_t primary = langId & 0x3FFu;
  uint16_t sub = (langId >> 10) & 0x3Fu;
  switch (primary) {
  case 0x04:
    return (sub == 1 || sub == 3 || sub == 5) ? 950u : 936u;
  case 0x11:
    return 932u;
  case 0x12:
    return 949u;
  case 0x1E:
    return 874u;
  case 0x2A:
    return 1258u;
  case 0x01:
    return 1256u;
  case 0x09:
  default:
    return 1252u;
  }
}

uint32_t GetSystemDefaultLangID(SystemServiceArguments *args) {
  return static_cast<uint32_t>(g_system_lang_id.load());
}

uint32_t SetSystemDefaultLangID(SystemServiceArguments *args) {
  uint16_t newLang = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  uint16_t prev = g_system_lang_id.exchange(newLang);
  return static_cast<uint32_t>(prev);
}

static uint32_t LangIdToLanguageType(uint16_t langId) {
  switch (langId & 0x3FFu) {
  case 0x04:
    return 1; // Chinese
  case 0x11:
    return 2; // Japanese
  case 0x12:
    return 3; // Korean
  case 0x1E:
    return 4; // Thai
  case 0x01:
    return 5; // Arabic
  default:
    return 0; // English / other
  }
}

uint32_t GetLanguageType(SystemServiceArguments *args) {
  return LangIdToLanguageType(g_system_lang_id.load());
}

uint32_t SetLanguageType(SystemServiceArguments *args) {
  uint32_t type = args->r0;
  uint32_t prev = LangIdToLanguageType(g_system_lang_id.load());
  if (type == 0xFFFFu)
    return prev;

  uint16_t newLang = 0x0409u;
  switch (type) {
  case 1:
    newLang = 0x0804u;
    break;
  case 2:
    newLang = 0x0411u;
    break;
  case 3:
    newLang = 0x0412u;
    break;
  case 4:
    newLang = 0x041Eu;
    break;
  case 5:
    newLang = 0x0401u;
    break;
  default:
    newLang = 0x0409u;
    break;
  }
  g_system_lang_id.store(newLang);
  return prev;
}

uint32_t GetChineseFont(SystemServiceArguments *args) {
  return static_cast<uint32_t>(g_chinese_font.load());
}

uint32_t SetChineseFont(SystemServiceArguments *args) {
  uint16_t font = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  if (font >= 0xFFu)
    return static_cast<uint32_t>(g_chinese_font.load());
  return static_cast<uint32_t>(g_chinese_font.exchange(font));
}

struct UserFontSlot {
  bool used = false;
  uint16_t width = 0;
  uint16_t height = 0;
  uint16_t type = 0;
};
static std::mutex g_user_font_mtx;
static std::array<UserFontSlot, 100> g_user_fonts{};

uint32_t RegisterUserFont(SystemServiceArguments *args) {
  const uint16_t *info = args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  uint16_t *outHandle = args->r1 ? __GET(uint16_t *, args->r1) : nullptr;
  if (!info || !outHandle)
    return 0;

  std::lock_guard lg(g_user_font_mtx);
  for (size_t i = 0; i < g_user_fonts.size(); ++i) {
    if (!g_user_fonts[i].used) {
      g_user_fonts[i].used = true;
      g_user_fonts[i].width = info[0];
      g_user_fonts[i].height = info[1];
      g_user_fonts[i].type = info[2];
      outHandle[0] = static_cast<uint16_t>(0x64u + i);
      outHandle[1] = info[0];
      outHandle[2] = info[1];
      return 1;
    }
  }
  return 0;
}

uint32_t UnRegisterUserFont(SystemServiceArguments *args) {
  const uint16_t *handle =
      args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  if (!handle)
    return 0;
  uint16_t fontId = handle[0];
  if (fontId >= 0x64u) {
    size_t idx = fontId - 0x64u;
    if (idx < g_user_fonts.size()) {
      std::lock_guard lg(g_user_font_mtx);
      g_user_fonts[idx] = {};
    }
  }
  return 0;
}

// ================================================================
//  编码转换
// ================================================================

uint32_t _MultiByteToWideChar(SystemServiceArguments *args) {
  uint32_t codePage = args->r0;
  uint32_t dwFlags = args->r1;
  const char *src = args->r2 ? __GET(const char *, args->r2) : nullptr;
  int cbSrc = static_cast<int>(args->r3);
  VirtPtr dstVp = *__GET(VirtPtr *, args->sp + 8);
  int cchDst = *__GET(int *, args->sp + 12);
  gwchar *dst = dstVp ? __GET(gwchar *, dstVp) : nullptr;

  if (!src || cbSrc == 0)
    return 0;
  if (dst && cchDst > 0)
    dst[0] = L'\0';

  if (codePage == 42u) {
    if (!dst) {
      size_t len = (cbSrc < 0) ? std::strlen(src)
                               : strnlen(src, static_cast<size_t>(cbSrc));
      return static_cast<uint32_t>((len + 1) * 2);
    }
    return 0;
  }

  uint32_t winCp = codePage;
  if (codePage == 65001u) {
    winCp = 65001u;
  } else if (codePage == 0u) {
    uint16_t langId = (dwFlags != 0) ? static_cast<uint16_t>(dwFlags & 0xFFFFu)
                                     : g_system_lang_id.load();
    winCp = LangIdToCodePage(langId);
  }

  if (!dst) {
    if (codePage == 0u) {
      size_t len = (cbSrc < 0) ? std::strlen(src)
                               : strnlen(src, static_cast<size_t>(cbSrc));
      return static_cast<uint32_t>((len + 1) * 2);
    }
    return static_cast<uint32_t>(
        HostMultiByteToWideChar(winCp, src, cbSrc, nullptr, 0));
  }

  int maxOut = cchDst;
  if (maxOut <= 0) {
    maxOut = HostMultiByteToWideChar(winCp, src, cbSrc, nullptr, 0);
  }
  if (maxOut <= 0)
    return 0;

  int written = HostMultiByteToWideChar(winCp, src, cbSrc, dst, maxOut);
  return static_cast<uint32_t>(written);
}

uint32_t _WideCharToMultiByte(SystemServiceArguments *args) {
  uint32_t codePage = args->r0;
  uint32_t dwFlags = args->r1;
  const gwchar *src = args->r2 ? __GET(const gwchar *, args->r2) : nullptr;
  int cchSrc = static_cast<int>(args->r3);
  VirtPtr dstVp = *__GET(VirtPtr *, args->sp + 8);
  int cbDst = *__GET(int *, args->sp + 12);
  char *dst = dstVp ? __GET(char *, dstVp) : nullptr;

  if (!src || cchSrc == 0)
    return 0;
  if (dst && cbDst > 0)
    dst[0] = '\0';

  uint32_t winCp = codePage;
  if (codePage == 65001u) {
    winCp = 65001u;
  } else if (codePage == 0u) {
    uint16_t langId = (dwFlags != 0) ? static_cast<uint16_t>(dwFlags & 0xFFFFu)
                                     : g_system_lang_id.load();
    winCp = LangIdToCodePage(langId);
  }

  if (!dst) {
    return static_cast<uint32_t>(
        HostWideCharToMultiByte(winCp, src, cchSrc, nullptr, 0));
  }

  int maxOut = cbDst;
  if (maxOut <= 0) {
    maxOut = HostWideCharToMultiByte(winCp, src, cchSrc, nullptr, 0);
  }
  if (maxOut <= 0)
    return 0;

  int written = HostWideCharToMultiByte(winCp, src, cchSrc, dst, maxOut);
  return static_cast<uint32_t>(written);
}

static uint32_t CharsetToCodePage(uint32_t charset) {
  switch (charset) {
  case 1:
    return 950u; // Big5
  case 4:
    return 932u; // Shift-JIS
  case 8:
    return 949u; // Korean
  case 0x10:
    return 874u; // Thai
  case 0x7FFF:
    return 65001u; // UTF-8
  default:
    return 936u; // GBK
  }
}

uint32_t ConvCharToUnicode(SystemServiceArguments *args) {
  uint16_t ch = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  uint32_t charset = args->r1;
  if (charset == 0xFFFFu)
    charset = 0x1000u;
  if (charset & 0x8000u)
    return static_cast<uint32_t>(ch);
  if (ch < 0x80u)
    return static_cast<uint32_t>(ch);

  uint32_t cp = CharsetToCodePage(charset);
  char bytes[2]{};
  int len = 0;
  if (ch < 0x100u) {
    bytes[0] = static_cast<char>(ch & 0xFFu);
    len = 1;
  } else {
    bytes[0] = static_cast<char>((ch >> 8) & 0xFFu);
    bytes[1] = static_cast<char>(ch & 0xFFu);
    len = 2;
  }
  gwchar out = 0;
  if (HostMultiByteToWideChar(cp, bytes, len, &out, 1) >= 1)
    return static_cast<uint32_t>(static_cast<uint16_t>(out));
  return static_cast<uint32_t>(ch);
}

uint32_t ConvStrToUnicode(SystemServiceArguments *args) {
  VirtPtr srcVp = args->r0;
  VirtPtr dstVp = args->r1;
  uint32_t charset = args->r2;
  if (!dstVp)
    return 0;

  gwchar *dst = __GET(gwchar *, dstVp);
  dst[0] = L'\0';
  if (!srcVp)
    return dstVp;

  if (charset == 0xFFFFu)
    charset = 0x1000u;
  if (charset & 0x8000u) {
    const gwchar *wsrc = __GET(const gwchar *, srcVp);
    size_t len = gw_strlen(wsrc);
    std::memcpy(dst, wsrc, (len + 1) * sizeof(gwchar));
    return dstVp;
  }

  const char *src = __GET(const char *, srcVp);
  uint32_t cp = CharsetToCodePage(charset);
  int needed = HostMultiByteToWideChar(cp, src, -1, nullptr, 0);
  if (needed > 0) {
    HostMultiByteToWideChar(cp, src, -1, dst, needed);
  }
  return dstVp;
}

// ================================================================
//  剪贴板
// ================================================================

static std::mutex g_clipboard_mtx;
static std::string g_clipboard_text;

uint32_t CopyToClipBoard(SystemServiceArguments *args) {
  const char *text = args->r0 ? __GET(const char *, args->r0) : nullptr;
  int len = static_cast<int>(args->r1);
  if (!text)
    return 0;

  size_t copyLen = 0;
  if (len > 0 && len < 0x100000) {
    copyLen = strnlen(text, static_cast<size_t>(len));
  } else {
    copyLen = std::strlen(text);
  }

  std::lock_guard lg(g_clipboard_mtx);
  g_clipboard_text.assign(text, copyLen);
  return 1;
}

uint32_t CopyFromClipBoard(SystemServiceArguments *args) {
  char *buf = args->r0 ? __GET(char *, args->r0) : nullptr;
  int maxLen = static_cast<int>(args->r1);
  if (!buf)
    return 0;

  std::lock_guard lg(g_clipboard_mtx);
  size_t avail = g_clipboard_text.size();
  size_t toCopy = avail;
  if (maxLen > 0 && maxLen < 0x100000) {
    if (toCopy >= static_cast<size_t>(maxLen))
      toCopy = static_cast<size_t>(maxLen) - 1;
  }
  if (toCopy > 0)
    std::memcpy(buf, g_clipboard_text.data(), toCopy);
  buf[toCopy] = '\0';
  return static_cast<uint32_t>(toCopy);
}

uint32_t ClearClipBoard(SystemServiceArguments *args) {
  std::lock_guard lg(g_clipboard_mtx);
  g_clipboard_text.clear();
  return 0;
}

uint32_t GetClipBoardTextLength(SystemServiceArguments *args) {
  std::lock_guard lg(g_clipboard_mtx);
  return static_cast<uint32_t>(g_clipboard_text.size());
}

// ================================================================
//  目录 / INI 操作
// ================================================================

static std::string TrimIniStr(std::string s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
    s.erase(s.begin());
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
    s.pop_back();
  return s;
}

static bool EqualsIgnoreCaseAscii(const std::string &a, const std::string &b) {
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  }
  return true;
}

uint32_t _GetSystemDirectory(SystemServiceArguments *args) {
  char *buf = args->r0 ? __GET(char *, args->r0) : nullptr;
  uint32_t size = args->r1;
  static constexpr const char kSysDir[] = "C:\\SYSTEM\\";
  static constexpr size_t kLen = sizeof(kSysDir) - 1;
  if (!buf || size == 0)
    return 0;
  buf[0] = '\0';
  if (size <= kLen)
    return 0;
  try {
    fs::create_directories(VMPath::toHost(kSysDir));
  } catch (...) {
  }
  std::memcpy(buf, kSysDir, kLen + 1);
  return static_cast<uint32_t>(kLen);
}

uint32_t _GetTempPath(SystemServiceArguments *args) {
  // ROM 0x3003A484: r0 = nBufferLength, r1 = lpBuffer
  uint32_t size = args->r0;
  char *buf = args->r1 ? __GET(char *, args->r1) : nullptr;
  static constexpr const char kTempDir[] = "C:\\TEMP\\";
  static constexpr size_t kLen = sizeof(kTempDir) - 1;
  if (!buf || size == 0)
    return 0;
  buf[0] = '\0';
  if (size <= kLen)
    return 0;
  try {
    fs::create_directories(VMPath::toHost(kTempDir));
  } catch (...) {
  }
  std::memcpy(buf, kTempDir, kLen + 1);
  return static_cast<uint32_t>(kLen);
}

uint32_t _GetPrivateProfileInt(SystemServiceArguments *args) {
  VMPath::init();
  const char *appName = args->r0 ? __GET(const char *, args->r0) : nullptr;
  const char *keyName = args->r1 ? __GET(const char *, args->r1) : nullptr;
  int32_t defVal = static_cast<int32_t>(args->r2);
  const char *filename = args->r3 ? __GET(const char *, args->r3) : nullptr;
  if (!filename || !*filename)
    return static_cast<uint32_t>(defVal);

  std::string hostPath = VMPath::toHost(filename);
  std::ifstream inFile(hostPath, std::ios::binary);
  if (!inFile.is_open())
    return static_cast<uint32_t>(defVal);

  std::string section = appName ? TrimIniStr(appName) : std::string();
  std::string key = keyName ? TrimIniStr(keyName) : std::string();
  bool inSection = section.empty();
  std::string foundVal;
  std::string line;
  while (std::getline(inFile, line)) {
    std::string l = TrimIniStr(std::move(line));
    if (l.empty() || l.front() == ';' || l.front() == '#')
      continue;
    if (l.front() == '[' && l.back() == ']') {
      std::string name = TrimIniStr(l.substr(1, l.size() - 2));
      inSection = EqualsIgnoreCaseAscii(name, section);
      continue;
    }
    if (inSection) {
      size_t eq = l.find('=');
      if (eq != std::string::npos) {
        std::string k = TrimIniStr(l.substr(0, eq));
        if (EqualsIgnoreCaseAscii(k, key)) {
          foundVal = TrimIniStr(l.substr(eq + 1));
          break;
        }
      }
    }
  }
  if (foundVal.empty())
    return static_cast<uint32_t>(defVal);

  char *endPtr = nullptr;
  long parsed = 0;
  if (foundVal.size() >= 2 && foundVal[0] == '0' &&
      (foundVal[1] == 'x' || foundVal[1] == 'X')) {
    parsed = static_cast<long>(std::strtoul(foundVal.c_str() + 2, &endPtr, 16));
  } else {
    parsed = std::strtol(foundVal.c_str(), &endPtr, 10);
  }
  if (endPtr == foundVal.c_str() ||
      (foundVal.size() >= 2 && foundVal[0] == '0' &&
       (foundVal[1] == 'x' || foundVal[1] == 'X') &&
       endPtr == foundVal.c_str() + 2)) {
    return static_cast<uint32_t>(defVal);
  }
  return static_cast<uint32_t>(static_cast<int32_t>(parsed));
}

uint32_t _WritePrivateProfileString(SystemServiceArguments *args) {
  VMPath::init();
  const char *appName = args->r0 ? __GET(const char *, args->r0) : nullptr;
  const char *keyName = args->r1 ? __GET(const char *, args->r1) : nullptr;
  const char *stringToWrite = args->r2 ? __GET(const char *, args->r2) : nullptr;
  const char *filename = args->r3 ? __GET(const char *, args->r3) : nullptr;

  if (!filename || !*filename || !appName)
    return 0;

  std::string hostPath = VMPath::toHost(filename);
  if (hostPath.empty())
    return 0;

  try {
    std::vector<std::string> lines;
    {
      std::ifstream inFile(hostPath, std::ios::binary);
      if (inFile.is_open()) {
        std::string line;
        while (std::getline(inFile, line)) {
          if (!line.empty() && line.back() == '\r')
            line.pop_back();
          lines.push_back(std::move(line));
        }
      }
    }

    std::string targetSec = TrimIniStr(appName);
    std::string targetKey = keyName ? TrimIniStr(keyName) : std::string();
    int sectionStartLine = -1, keyLine = -1, sectionEndLine = -1;
    bool inSec = false;

    for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
      std::string trimmed = TrimIniStr(lines[i]);
      if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#')
        continue;
      if (trimmed.front() == '[' && trimmed.back() == ']') {
        std::string curSec = TrimIniStr(trimmed.substr(1, trimmed.size() - 2));
        if (inSec) {
          sectionEndLine = i;
          inSec = false;
        }
        if (EqualsIgnoreCaseAscii(curSec, targetSec)) {
          sectionStartLine = i;
          inSec = true;
        }
      } else if (inSec && keyName) {
        size_t eq = trimmed.find('=');
        if (eq != std::string::npos) {
          std::string curKey = TrimIniStr(trimmed.substr(0, eq));
          if (EqualsIgnoreCaseAscii(curKey, targetKey))
            keyLine = i;
        }
      }
    }
    if (inSec)
      sectionEndLine = static_cast<int>(lines.size());

    if (!keyName && !stringToWrite) {
      if (sectionStartLine != -1)
        lines.erase(lines.begin() + sectionStartLine,
                    lines.begin() + sectionEndLine);
    } else if (keyName && !stringToWrite) {
      if (keyLine != -1)
        lines.erase(lines.begin() + keyLine);
    } else if (keyName && stringToWrite) {
      std::string newPair = std::string(keyName) + "=" + std::string(stringToWrite);
      if (keyLine != -1) {
        lines[keyLine] = std::move(newPair);
      } else if (sectionStartLine != -1) {
        lines.insert(lines.begin() + sectionEndLine, std::move(newPair));
      } else {
        if (!lines.empty() && !lines.back().empty())
          lines.emplace_back();
        lines.push_back("[" + std::string(appName) + "]");
        lines.push_back(std::move(newPair));
      }
    } else {
      return 0;
    }

    VMPath::ensureParentDirs(hostPath);
    std::ofstream outFile(hostPath, std::ios::binary | std::ios::trunc);
    if (!outFile.is_open())
      return 0;
    for (const auto &l : lines)
      outFile << l << "\r\n";
    return outFile.good() ? 1u : 0u;
  } catch (...) {
    return 0;
  }
}

// ================================================================
//  运行时 / 状态 / 简繁转换
// ================================================================

uint32_t LockSystem(SystemServiceArguments *args) {
  g_sys_lock_count.fetch_add(1);
  return 0;
}

uint32_t UnlockSystem(SystemServiceArguments *args) {
  uint16_t cur = g_sys_lock_count.load();
  while (cur > 0 && !g_sys_lock_count.compare_exchange_weak(cur, cur - 1)) {
  }
  return 0;
}

uint32_t SetShiftState(SystemServiceArguments *args) {
  uint16_t next = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  return static_cast<uint32_t>(g_shift_state.exchange(next));
}

uint32_t SetCapsState(SystemServiceArguments *args) {
  uint16_t next = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  return static_cast<uint32_t>(g_caps_state.exchange(next));
}

uint32_t GetShiftState(SystemServiceArguments *args) {
  return static_cast<uint32_t>(g_shift_state.load());
}

uint32_t GetCapsState(SystemServiceArguments *args) {
  return static_cast<uint32_t>(g_caps_state.load());
}

uint32_t StrToNumeric(SystemServiceArguments *args) {
  // ROM 0x3007AD60 returns 0
  return 0;
}

uint32_t _GetDriverType(SystemServiceArguments *args) {
  const char *drivePath = args->r0 ? __GET(const char *, args->r0) : nullptr;
  if (!drivePath || !std::isalpha(static_cast<unsigned char>(drivePath[0])))
    return static_cast<uint32_t>(-1);
  char d = static_cast<char>(std::toupper(static_cast<unsigned char>(drivePath[0])));
  if (d == 'A' || d == 'C')
    return 3; // DRIVE_FIXED (NAND / NOR Flash)
  if (VMPath::isDriveAvailable(d))
    return 2; // DRIVE_REMOVABLE (SD / MMC / CF)
  return static_cast<uint32_t>(-1);
}

uint32_t FormatMessage(SystemServiceArguments *args) {
  uint32_t dwFlags = args->r0;
  VirtPtr lpSourceVp = args->r1;
  uint32_t dwMessageId = args->r2;
  // uint32_t dwLanguageId = args->r3;
  VirtPtr lpBufferVp = *__GET(VirtPtr *, args->sp + 8);
  uint32_t nSize = *__GET(uint32_t *, args->sp + 12);
  VirtPtr argumentsVp = *__GET(VirtPtr *, args->sp + 16);

  if (!lpBufferVp)
    return 0;

  gwstring msg; // guest UTF-16
  if ((dwFlags & 0x0400u) != 0 && lpSourceVp != 0) { // FORMAT_MESSAGE_FROM_STRING
    const gwchar *src = __GET(const gwchar *, lpSourceVp);
    if ((dwFlags & 0x0200u) != 0 || !argumentsVp) { // IGNORE_INSERTS
      msg = src;
    } else {
      const uint32_t *argArr = __GET(const uint32_t *, argumentsVp);
      for (const gwchar *p = src; *p; ++p) {
        if (*p == L'%' && p[1] >= L'1' && p[1] <= L'9') {
          uint32_t idx = static_cast<uint32_t>(p[1] - L'1');
          uint32_t val = argArr[idx];
          if (val != 0 && sMemoryManager->isVAddrAllocated(val)) {
            const gwchar *sarg = __GET(const gwchar *, val);
            msg += sarg;
          } else {
            msg += host_to_gw(VMPath::utf8_to_wstr(std::to_string(val)));
          }
          ++p;
        } else {
          msg.push_back(*p);
        }
      }
    }
  } else if ((dwFlags & 0x1000u) != 0) { // FORMAT_MESSAGE_FROM_SYSTEM
    const char *text = "Unknown error";
    char buf[64]{};
    switch (dwMessageId) {
    case 0:
      text = "The operation completed successfully.";
      break;
    case 2:
      text = "The system cannot find the file specified.";
      break;
    case 3:
      text = "The system cannot find the path specified.";
      break;
    case 5:
      text = "Access is denied.";
      break;
    case 6:
      text = "The handle is invalid.";
      break;
    case 8:
      text = "Not enough memory resources are available.";
      break;
    case 87:
      text = "The parameter is incorrect.";
      break;
    case 183:
      text = "Cannot create a file when that file already exists.";
      break;
    default:
      std::snprintf(buf, sizeof(buf), "System error 0x%X", dwMessageId);
      text = buf;
      break;
    }
    msg = host_to_gw(VMPath::utf8_to_wstr(text));
  } else {
    return 0;
  }

  if ((dwFlags & 0x0100u) != 0) { // FORMAT_MESSAGE_ALLOCATE_BUFFER
    size_t capChars = std::max<size_t>(msg.size() + 1, nSize);
    VirtPtr outVp = 0;
    if (sMemoryManager->DyanmicAlloc(&outVp, capChars * sizeof(gwchar)) !=
            ERROR_OK ||
        !outVp) {
      return 0;
    }
    gwchar *outPtr = __GET(gwchar *, outVp);
    std::memcpy(outPtr, msg.c_str(), (msg.size() + 1) * sizeof(gwchar));
    *__GET(VirtPtr *, lpBufferVp) = outVp;
    return static_cast<uint32_t>(msg.size());
  }

  if (nSize == 0)
    return 0;
  gwchar *outBuf = __GET(gwchar *, lpBufferVp);
  size_t copyLen = std::min<size_t>(msg.size(), nSize - 1);
  if (copyLen > 0)
    std::memcpy(outBuf, msg.data(), copyLen * sizeof(gwchar));
  outBuf[copyLen] = L'\0';
  return static_cast<uint32_t>(copyLen);
}

namespace {
struct TradSimpPair {
  uint16_t trad;
  uint16_t simp;
};
constexpr TradSimpPair kTradSimpTable[] = {
    {0x4E1F, 0x4E22}, {0x4E26, 0x5E76}, {0x4E82, 0x4E71}, {0x4E9E, 0x4E9A},
    {0x500B, 0x4E2A}, {0x5011, 0x4EEC}, {0x5049, 0x4F1F}, {0x50B3, 0x4F20},
    {0x50B7, 0x4F24}, {0x50C5, 0x4EC5}, {0x50E7, 0x50E7}, {0x5104, 0x4EBF},
    {0x512A, 0x4F18}, {0x5149, 0x5149}, {0x5152, 0x513F}, {0x5169, 0x4E24},
    {0x5177, 0x5177}, {0x5178, 0x5178}, {0x518A, 0x518C}, {0x51AA, 0x5E42},
    {0x51CD, 0x51BB}, {0x5283, 0x5212}, {0x529B, 0x529B}, {0x529F, 0x529F},
    {0x52D5, 0x52A8}, {0x52D9, 0x52A1}, {0x52DE, 0x52B3}, {0x52E2, 0x52BF},
    {0x5340, 0x533A}, {0x5354, 0x534F}, {0x5377, 0x5377}, {0x539F, 0x539F},
    {0x53C3, 0x53C2}, {0x53E3, 0x53E3}, {0x53E5, 0x53E5}, {0x5408, 0x5408},
    {0x554F, 0x95EE}, {0x555F, 0x542F}, {0x559C, 0x559C}, {0x55AE, 0x5355},
    {0x5617, 0x5C1D}, {0x5668, 0x5668}, {0x56B4, 0x4E25}, {0x570B, 0x56FD},
    {0x5716, 0x56FE}, {0x5718, 0x56E2}, {0x5730, 0x5730}, {0x5831, 0x62A5},
    {0x5834, 0x573A}, {0x589E, 0x589E}, {0x58D3, 0x538B}, {0x58DE, 0x574F},
    {0x5922, 0x68A6}, {0x5927, 0x5927}, {0x5931, 0x5931}, {0x596E, 0x594B},
    {0x5B78, 0x5B66}, {0x5B89, 0x5B89}, {0x5B8C, 0x5B8C}, {0x5B9A, 0x5B9A},
    {0x5BE6, 0x5B9E}, {0x5BEB, 0x5199}, {0x5C07, 0x5C06}, {0x5C08, 0x4E13},
    {0x5C0D, 0x5BF9}, {0x5C0E, 0x5BFC}, {0x5C64, 0x5C42}, {0x5CA1, 0x5188},
    {0x5CB3, 0x5CB3}, {0x5D8B, 0x5C9B}, {0x5DEE, 0x5DEE}, {0x5E2B, 0x5E08},
    {0x5E36, 0x5E26}, {0x5E6B, 0x5E2E}, {0x5E7E, 0x51E0}, {0x5EE3, 0x5E7F},
    {0x5F35, 0x5F20}, {0x5F37, 0x5F3A}, {0x5F48, 0x5F39}, {0x5F8C, 0x540E},
    {0x5FA9, 0x590D}, {0x5FB9, 0x5F7B}, {0x5FC3, 0x5FC3}, {0x5FFD, 0x5FFD},
    {0x601D, 0x601D}, {0x6027, 0x6027}, {0x610F, 0x610F}, {0x611B, 0x7231},
    {0x61C9, 0x5E94}, {0x6210, 0x6210}, {0x6230, 0x6218}, {0x624B, 0x624B},
    {0x6280, 0x6280}, {0x62DB, 0x62DB}, {0x6307, 0x6307}, {0x6377, 0x6377},
    {0x640D, 0x635F}, {0x64DA, 0x636E}, {0x64FA, 0x6446}, {0x6539, 0x6539},
    {0x6578, 0x6570}, {0x6587, 0x6587}, {0x65B0, 0x65B0}, {0x65B9, 0x65B9},
    {0x6613, 0x6613}, {0x6642, 0x65F6}, {0x66F8, 0x4E66}, {0x6703, 0x4F1A},
    {0x6708, 0x6708}, {0x6709, 0x6709}, {0x672C, 0x672C}, {0x6771, 0x4E1C},
    {0x689D, 0x6761}, {0x696D, 0x4E1A}, {0x69CB, 0x6784}, {0x6A02, 0x4E50},
    {0x6A19, 0x6807}, {0x6A23, 0x6837}, {0x6A5F, 0x673A}, {0x6B0A, 0x6743},
    {0x6B77, 0x5386}, {0x6B78, 0x5F52}, {0x6C23, 0x6C14}, {0x6C7A, 0x51B3},
    {0x6E2C, 0x6D4B}, {0x6E96, 0x51C6}, {0x6EFF, 0x6EE1}, {0x7063, 0x6E7E},
    {0x70BA, 0x4E3A}, {0x7121, 0x65E0}, {0x71B1, 0x70ED}, {0x722D, 0x4E89},
    {0x7368, 0x72EC}, {0x73FE, 0x73B0}, {0x7406, 0x7406}, {0x7522, 0x4EA7},
    {0x756B, 0x753B}, {0x7570, 0x5F02}, {0x767C, 0x53D1}, {0x76E3, 0x76D1},
    {0x76EE, 0x76EE}, {0x770B, 0x770B}, {0x771F, 0x771F}, {0x78BA, 0x786E},
    {0x7A2E, 0x79CD}, {0x7A31, 0x79F0}, {0x7A7A, 0x7A7A}, {0x7AEF, 0x7AEF},
    {0x7B26, 0x7B26}, {0x7B46, 0x7B14}, {0x7B49, 0x7B49}, {0x7B97, 0x7B97},
    {0x7C21, 0x7B80}, {0x7C3D, 0x7B7E}, {0x7D00, 0x7EAA}, {0x7D22, 0x7D22},
    {0x7D42, 0x7EC8}, {0x7D44, 0x7EC4}, {0x7D50, 0x7ED3}, {0x7D61, 0x7EDC},
    {0x7D71, 0x7EDF}, {0x7D93, 0x7ECF}, {0x7DB2, 0x7F51}, {0x7DDA, 0x7EBF},
    {0x7E3D, 0x603B}, {0x7E8C, 0x7EED}, {0x7FA9, 0x4E49}, {0x7FD2, 0x4E60},
    {0x806F, 0x8054}, {0x807D, 0x542C}, {0x8166, 0x8111}, {0x8207, 0x4E0E},
    {0x821F, 0x821F}, {0x842C, 0x4E07}, {0x8449, 0x53F6}, {0x8655, 0x5904},
    {0x865F, 0x53F7}, {0x884C, 0x884C}, {0x8853, 0x672F}, {0x8868, 0x8868},
    {0x88FD, 0x5236}, {0x898B, 0x89C1}, {0x898F, 0x89C4}, {0x8996, 0x89C6},
    {0x89BA, 0x89C9}, {0x89C0, 0x89C2}, {0x89E3, 0x89E3}, {0x8A08, 0x8BA1},
    {0x8A0A, 0x8BAF}, {0x8A18, 0x8BB0}, {0x8A2D, 0x8BBE}, {0x8A5E, 0x8BCD},
    {0x8A66, 0x8BD5}, {0x8A71, 0x8BDD}, {0x8A8D, 0x8BA4}, {0x8A9E, 0x8BED},
    {0x8AAA, 0x8BF4}, {0x8AB0, 0x8C01}, {0x8ABF, 0x8C03}, {0x8AC7, 0x8C08},
    {0x8ACB, 0x8BF7}, {0x8B49, 0x8BC1}, {0x8B58, 0x8BC6}, {0x8B80, 0x8BFB},
    {0x8B8A, 0x53D8}, {0x8C93, 0x732B}, {0x8CC7, 0x8D44}, {0x8CE3, 0x5356},
    {0x8CB7, 0x4E70}, {0x8CC8, 0x8D3E}, {0x8CCD, 0x8D3C}, {0x8D0F, 0x8D62},
    {0x8D77, 0x8D77}, {0x8ECA, 0x8F66}, {0x8EDF, 0x8F6F}, {0x8F49, 0x8F6C},
    {0x8F9B, 0x8F9B}, {0x9019, 0x8FD9}, {0x9023, 0x8FDE}, {0x9032, 0x8FDB},
    {0x904E, 0x8FC7}, {0x9054, 0x8FBE}, {0x9078, 0x9009}, {0x9084, 0x8FD8},
    {0x908A, 0x8FB9}, {0x9109, 0x4E61}, {0x91D1, 0x91D1}, {0x9280, 0x94F6},
    {0x932F, 0x9519}, {0x937E, 0x949F}, {0x9435, 0x94C1}, {0x9577, 0x957F},
    {0x9580, 0x95E8}, {0x958B, 0x5F00}, {0x9593, 0x95F4}, {0x95DC, 0x5173},
    {0x9632, 0x9632}, {0x969B, 0x9645}, {0x96AA, 0x9669}, {0x96C6, 0x96C6},
    {0x96D9, 0x53CC}, {0x96E3, 0x96BE}, {0x96F2, 0x4E91}, {0x96FB, 0x7535},
    {0x9762, 0x9762}, {0x97FF, 0x54CD}, {0x9801, 0x9875}, {0x9805, 0x9879},
    {0x982D, 0x5934}, {0x984C, 0x9898}, {0x985E, 0x7C7B}, {0x98A8, 0x98CE},
    {0x98DB, 0x98DE}, {0x99AC, 0x9A6C}, {0x9AD4, 0x4F53}, {0x9B5A, 0x9C7C},
    {0x9CE5, 0x9E1F}, {0x9EBB, 0x9EBB}, {0x9EC3, 0x9EC4}, {0x9EDE, 0x70B9},
    {0x9F8D, 0x9F99}, {0x9F9C, 0x9F9F},
};
} // namespace

uint32_t Tradional2Simple(SystemServiceArguments *args) {
  uint16_t ch = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  if (ch == 0 || ch == 0x5671u || ch < 0x100u)
    return static_cast<uint32_t>(ch);
  for (const auto &entry : kTradSimpTable) {
    if (entry.trad == ch)
      return static_cast<uint32_t>(entry.simp);
  }
  return static_cast<uint32_t>(ch);
}

uint32_t Simple2Tradional(SystemServiceArguments *args) {
  uint16_t ch = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  uint16_t *outBuf = args->r1 ? __GET(uint16_t *, args->r1) : nullptr;
  if (ch < 0x100u)
    return 0;
  uint16_t count = 0;
  for (const auto &entry : kTradSimpTable) {
    if (entry.simp == ch && entry.trad != entry.simp) {
      if (outBuf)
        outBuf[count] = entry.trad;
      ++count;
    }
  }
  if (outBuf)
    outBuf[count] = 0;
  return static_cast<uint32_t>(count);
}

// ================================================================
//  sys_init
// ================================================================

void sys_init() {
  // 保留，可用于未来初始化
}
