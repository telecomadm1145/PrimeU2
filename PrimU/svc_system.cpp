// svc_system.cpp — 系统级、事件输入、加载器文件、程序管理、设备 I/O handler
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
#include <ctime>
#include <cwchar>
#include <deque>
#include <iomanip>
#include <iostream>
#include <vector>


// ================================================================
//  LCD / 系统变量
// ================================================================

static std::atomic<bool> g_lcd_on{true};
static std::atomic<int32_t> g_lcd_contrast{8};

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
  printf("    + sys.var %d (type %d) <- %d\n", var, type, value);
  if (var == 89)
    return (uint32_t)-1;
  if (var == 6 && type == 2)
    sLCDHandler->brightness_level = value;
  return (uint32_t)0;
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

extern "C" uint32_t ExitProcess(uint32_t);

static std::atomic<uint32_t> g_auto_power_off_enabled{1};
static std::atomic<uint32_t> g_auto_power_off_timeout{180};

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
  ExitProcess(0);
  return 0;
}

uint32_t GetBatteryType(SystemServiceArguments *args) {
  // 4 = Li-ion / rechargeable (matches PRIME_OS.ROM 0x3000D1BC)
  return 4;
}

uint32_t BatteryLowCheck(SystemServiceArguments *args) {
  // -1 battery low
  // -2 battery critical
  return 0;
}

uint32_t InterruptInitialize(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  VirtPtr isr_ptr = args->r2;
  printf("   +InterruptInitialize IRQ: %d -> %p\n", irq,
         (void *)(uintptr_t)isr_ptr);
  sInterruptController->RegisterISR(irq, isr_ptr);
  return 1;
}

uint32_t InterruptDone(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  // printf("   +InterruptDone IRQ: %d\n", irq);
  sInterruptController->AcknowledgeIRQ(irq);
  return 1;
}

uint32_t InterruptDisable(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  // printf("   +InterruptDisable IRQ: %d\n", irq);
  sInterruptController->UnregisterISR(irq);
  return 1;
}

uint32_t InterruptMask(SystemServiceArguments *args) {
  uint32_t irq = args->r0;
  // printf("   +InterruptMask IRQ: %d\n", irq);
  return 1;
}

// ================================================================
//  事件输入系统
// ================================================================

static int _ui_thread_id = 0;
static std::mutex g_event_lock;
static std::vector<UIMultipressEvent> g_events_queue;
static std::deque<ui_event_prime_s> g_posted_events;
static std::atomic<uint32_t> g_event_type_mask{0xFFFFFFFFu};
static constexpr size_t MAX_MULTIPRESS_EVENTS = 8;
static UIMultipressEvent touch_states[MAX_MULTIPRESS_EVENTS];
static std::atomic<int> special_event = 0;
static std::atomic<bool> touch = false;


void EnqueueEvent(UIMultipressEvent uime) {
  std::lock_guard lg(g_event_lock);
  g_events_queue.push_back(uime);
}

void EnqueueSpecial(int val) { special_event.store(val); }

void TouchUpdate(int x, int y, int finger_id, ui_event_type_e status) {
  if (finger_id < 0 || finger_id >= (int)MAX_MULTIPRESS_EVENTS)
    return;
  touch_states[finger_id].finger_id = finger_id;
  touch_states[finger_id].touch_x = x;
  touch_states[finger_id].touch_y = y;
  touch_states[finger_id].status = status;
  touch.store(true);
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
      touch.store(false);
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
  special_event.store(0);
  touch.store(false);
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

// ================================================================
//  程序管理
// ================================================================

static VirtPtr g_program_struc = 0;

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

uint32_t _FindResourceW(SystemServiceArguments *args) {
  printf("Warn: FindResourceW stub!!!\n");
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
  const wchar_t *libnameW =
      args->r0 ? __GET(const wchar_t *, args->r0) : nullptr;
  if (!libnameW || !*libnameW)
    return 0;
  std::string libname = VMPath::wstr_to_utf8(std::wstring(libnameW));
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
  const wchar_t *modNameW =
      args->r0 ? __GET(const wchar_t *, args->r0) : nullptr;
  std::string modName =
      modNameW ? VMPath::wstr_to_utf8(std::wstring(modNameW)) : std::string();
  auto img = GetPEImageByName(modName);
  return img ? img->actualImageBase : 0;
}

uint32_t prgrmIsRunning(SystemServiceArguments *args) {
  printf("    program: %s\n", __GET(char *, args->r0));
  if (g_program_struc == 0)
    sMemoryManager->DyanmicAlloc(&g_program_struc, 0x250);
  return g_program_struc;
}

uint32_t ProgramIsRunningW(SystemServiceArguments *args) {
  printf("    program: %ls\n", __GET(wchar_t *, args->r0));
  if (g_program_struc == 0)
    sMemoryManager->DyanmicAlloc(&g_program_struc, 0x250);
  return g_program_struc;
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
  static std::wstring s_cached_wpath;
  static VirtPtr s_cached_vp = 0;

  std::wstring wapp =
      VMPath::utf8_to_wstr(VMPath::toVM(runningApplicationImagePath.c_str()));
  std::lock_guard lg(s_path_w_mtx);
  if (s_cached_vp == 0 || s_cached_wpath != wapp) {
    VirtPtr vp = 0;
    size_t bytes = (wapp.size() + 1) * sizeof(wchar_t);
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
  wchar_t *ptr = args->r1 ? __GET(wchar_t *, args->r1) : nullptr;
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
  std::wstring wvmpath = VMPath::utf8_to_wstr(VMPath::toVM(hostPath.c_str()));
  if (wvmpath.size() >= sz) {
    std::memcpy(ptr, wvmpath.c_str(), (sz - 1) * sizeof(wchar_t));
    ptr[sz - 1] = L'\0';
    return sz;
  }
  std::memcpy(ptr, wvmpath.c_str(), (wvmpath.size() + 1) * sizeof(wchar_t));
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
  const wchar_t *vmPathW =
      args->r0 ? __GET(const wchar_t *, args->r0) : nullptr;
  void *outInfo = args->r1 ? __GET(void *, args->r1) : nullptr;
  if (!vmPathW || !outInfo)
    return static_cast<uint32_t>(-1);
  std::wstring hostPathW = VMPath::toHostW(vmPathW);
  FILE *fp = _wfopen(hostPathW.c_str(), L"rb");
  if (!fp)
    return static_cast<uint32_t>(-1);
  return FillAppHeadInfoFromFile(fp, outInfo);
}

#pragma pack(push, 1)
typedef struct _MASTER_ID_INFO {
  char a1[40];
  char a2[18];
  char master_id_suffix[18];
  char master_id_suffixa[18];
  char a3[78];
} MASTER_ID_INFO;
#pragma pack(pop)

uint32_t GetMasterIDInfo(SystemServiceArguments *args) {
  auto ptr = __GET(_MASTER_ID_INFO *, args->r0);
  memset(ptr, 0, sizeof(_MASTER_ID_INFO));
  strcpy(ptr->a2, "PrimU2");
  strcpy(ptr->master_id_suffix, "watashi no onanii o mite kudasai");
  // strcpy(ptr->a3, "BESTARTOS114514");
  return 0;
}

// ================================================================
//  设备 I/O（CreateFile / DeviceIoControl / CloseHandle）
// ================================================================

static std::unordered_map<uint32_t, std::string> g_vdev_table;
static uint32_t g_next_dev_handle = 1;

uint32_t CreateFile(SystemServiceArguments *args) {
  std::cout << "    +CreateFile_stub name:" << __GET(char *, args->r0) << "\n";
  g_vdev_table[++g_next_dev_handle] = __GET(char *, args->r0);
  return g_next_dev_handle;
}

bool is_factory_mount = false;

// 持久化 FRP 数据存储
static std::vector<uint8_t> g_frp_data;
static const char *FRP_PERSIST_PATH = "frp_data.bin";

static void frp_load() {
  if (!g_frp_data.empty())
    return;
  std::ifstream f(FRP_PERSIST_PATH, std::ios::binary | std::ios::ate);
  if (f.is_open()) {
    auto sz = f.tellg();
    f.seekg(0);
    g_frp_data.resize(sz);
    f.read((char *)g_frp_data.data(), sz);
    std::cout << "    +FRP: loaded " << sz << " bytes from disk\n";
  }
}

static void frp_save() {
  if (g_frp_data.empty())
    return;
  std::ofstream f(FRP_PERSIST_PATH, std::ios::binary);
  f.write((char *)g_frp_data.data(), g_frp_data.size());
  std::cout << "    +FRP: saved " << g_frp_data.size() << " bytes to disk\n";
}

uint32_t usb_in_cb = 0;
void (*usb_out_cb)(void *dat, size_t sz) = 0;
uint32_t DeviceIoControl(SystemServiceArguments *args) {
  uint32_t handle = args->r0;
  uint32_t request = args->r1;
  char *in = __GET(char *, args->r2);
  uint32_t size = args->r3;
  char *out = __GET(char *, *__GET(uint32_t *, args->sp + 8));
  int outlen = *__GET(int *, args->sp + 12);
  uint32_t *retlen = __GET(uint32_t *, *__GET(int *, args->sp + 16));
  void *overlapped = __GET(void *, *__GET(int *, args->sp + 20));

  if (g_vdev_table.find(handle) == g_vdev_table.end()) {
    std::cerr << "    +DeviceIoControl_stub: Invalid handle " << handle << "\n";
    return 0;
  }

  if (g_vdev_table[handle].ends_with("BAT")) {
    auto voltage = (uint16_t *)out;
    memset(voltage, 0, outlen);
    voltage[5] = 4;    // 0-4 bat level
    voltage[7] = 0;    // 0: not charging, 1: charging, 2: full
    voltage[3] = 1000; // a/d value, 10bit, v_ref = 5v, ~3.42v
    return 1;
  }

  if (g_vdev_table[handle].ends_with("ARCH")) {
    // req 258: reboot
    // req 259: reboot bootloader
    // req 260: get hardware type (VerA or VerC)
    auto voltage = (uint32_t *)out;
    voltage[0] = 0;
    return 1;
  }

  if (g_vdev_table[handle].ends_with("FACTORY")) {
    switch (request) {
    case 256:
      // Mount factory partition
      is_factory_mount = true;
      std::cout << "    +FRP: factory partition mounted\n";
      if (retlen)
        *retlen = 0;
      return 1;

    case 257:
      // Unmount factory partition
      is_factory_mount = false;
      std::cout << "    +FRP: factory partition unmounted\n";
      if (retlen)
        *retlen = 0;
      return 1;

    case 258: {
      // Read FRP data
      std::cout << "    +FRP data read! len:" << outlen << "\n";
      frp_load();

      memset(out, 0, outlen);
      if (!g_frp_data.empty()) {
        uint32_t copy_len =
            std::min((uint32_t)outlen, (uint32_t)g_frp_data.size());
        memcpy(out, g_frp_data.data(), copy_len);
        if (retlen)
          *retlen = copy_len;
      } else {
        // 未设置过 FRP，返回全 0（表示未锁定）
        if (retlen)
          *retlen = outlen;
      }
      return 1;
    }

    case 259: {
      // Write FRP data
      std::cout << "    +FRP data write! len:" << size << "\n";
      g_frp_data.resize(size);
      memcpy(g_frp_data.data(), in, size);
      frp_save();
      if (retlen)
        *retlen = size;
      return 1;
    }

    case 260: {
      // Erase/Clear FRP data
      std::cout << "    +FRP data erase!\n";
      g_frp_data.clear();
      std::remove(FRP_PERSIST_PATH);
      if (retlen)
        *retlen = 0;
      return 1;
    }

    default:
      std::cout << "    +FRP: unknown request " << request << "\n";
      if (out && outlen > 0)
        memset(out, 0, outlen);
      if (retlen)
        *retlen = 0;
      return 1;
    }
  }
  if (g_vdev_table[handle].ends_with("USB")) {
    // ── USB Slave (Device) IOCTLs ──
    // S3C2416 USB Device Controller emulation
    switch (request) {
    case 4:
      // DeviceIoEnable: pull up USB connection, start descriptor handshake
      std::cout << "    +USB Slave: Enable (connect to host)\n";
      return 1;

    case 5:
      // DeviceIoDisable: disconnect / power down
      std::cout << "    +USB Slave: Disable (disconnect)\n";
      return 1;

    case 10:
      // DeviceIoChkwake: check wake/suspend status
      // Return 1 = awake, 0 = suspended
      std::cout << "    +USB Slave: ChkWake -> awake\n";
      return 1;

    case 256: {
      // Status query: is USB Slave connected to external host (PC)?
      // Return connection status in output buffer
      std::cout << "    +USB Slave: Status query -> connected\n";
      if (out && outlen >= 4) {
        *(uint32_t *)out = 1; // 1 = connected
      }
      if (retlen)
        *retlen = 4;
      return 1;
    }

    case 258:
      // USBDRV_IO_SET_REVCALLBACK / Bulk Out:
      // Send data from guest to host PC via named pipe bridge
      std::cout << "    +USB Slave: Bulk Out " << size << " bytes\n";
      if (usb_out_cb)
        usb_out_cb(in, size);
      return 1;

    case 259:
      // Set receive callback: guest registers function pointer for
      // async notification when host PC sends data to device
      std::cout << "    +USB Slave: Set IN callback -> 0x" << std::hex
                << (uint32_t)args->r2 << std::dec << "\n";
      usb_in_cb = args->r2;
      return 1;

    case 263:
      // Extended status / capability query
      return 0;

    default:
      std::cout << "    +USB Slave: unknown IOCTL " << request << "\n";
      return 1;
    }
  }

  if (g_vdev_table[handle].ends_with("USBHOST")) {
    // ── USB Host (OHCI) IOCTLs ──
    // S3C2416 OHCI Host Controller emulation
    switch (request) {
    case 4:
      // Enable host controller / root hub power
      std::cout << "    +USB Host: Enable (power on root hub)\n";
      return 1;

    case 5:
      // Disable host controller
      std::cout << "    +USB Host: Disable\n";
      return 1;

    case 256: {
      return 0;
    }

    case 257: {
      return 0;
    }

    case 258: {
      std::cout << "    +USB Host: SendData " << size << " bytes\n";
      if (usb_out_cb)
        usb_out_cb(in, size);
      return 1;
    }

    case 259: {
      std::cout << "    +USB Host: Set receive callback -> 0x" << std::hex
                << (uint32_t)args->r2 << std::dec << "\n";
      usb_in_cb = args->r2;
      return 1;
    }

    case 260: {
      // dword_30015318 + 1: status check (sub_300155A8 ? 2 : sub_3001307C)
      std::cout << "    +USB Host: Extended status check\n";
      return 1; // device present
    }

    case 261: {
      // dword_30015318 + 2: init_usb_host() re-init
      std::cout << "    +USB Host: Re-init host controller\n";
      return 1;
    }

    case 262: {
      // dword_30015318 + 3: sub_30018E54(1) - set device address
      std::cout << "    +USB Host: Set device address\n";
      return 1;
    }

    case 263: {
      // dword_30015318 + 4: return *off_30015330 (device address/speed)
      std::cout << "    +USB Host: Get device speed\n";
      return 0;
    }

    default:
      std::cout << "    +USB Host: unknown IOCTL " << request << "\n";
      return 1;
    }
  }
  if (g_vdev_table[handle].ends_with("INDICATOR")) {
    return 1;
  }
  std::cout << "    +DeviceIoControl_stub file:" << g_vdev_table[handle]
            << " request:" << request << " size:" << size << "\n";
  // 未知设备的默认处理
  if (out && outlen > 0)
    memset(out, 0xff, outlen);
  return 1;
}
uint32_t CloseHandle(SystemServiceArguments *args) {
  uint32_t handle = args->r0;
  if (handle == 0)
    return 0;
  std::cout << "    +CloseHandle_stub handle:" << handle << "\n";
  auto it = g_vdev_table.find(handle);
  if (it != g_vdev_table.end()) {
    g_vdev_table.erase(it);
    return 1;
  }
  return 0;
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
  const wchar_t *vmPathW =
      args->r0 ? __GET(const wchar_t *, args->r0) : nullptr;
  if (!vmPathW)
    return 0;

  std::wstring wMode = L"rb";
  if (args->r1) {
    const uint8_t *rawMode = __GET(const uint8_t *, args->r1);
    if (rawMode[0] != 0 && rawMode[1] != 0) {
      // Fallback if caller passed narrow ASCII mode string (e.g. "rb")
      wMode = VMPath::utf8_to_wstr(reinterpret_cast<const char *>(rawMode));
    } else {
      wMode = std::wstring(reinterpret_cast<const wchar_t *>(rawMode));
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
  wchar_t *dst = dstVp ? __GET(wchar_t *, dstVp) : nullptr;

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
  const wchar_t *src = args->r2 ? __GET(const wchar_t *, args->r2) : nullptr;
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
  wchar_t out = 0;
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

  wchar_t *dst = __GET(wchar_t *, dstVp);
  dst[0] = L'\0';
  if (!srcVp)
    return dstVp;

  if (charset == 0xFFFFu)
    charset = 0x1000u;
  if (charset & 0x8000u) {
    const wchar_t *wsrc = __GET(const wchar_t *, srcVp);
    size_t len = std::wcslen(wsrc);
    std::memcpy(dst, wsrc, (len + 1) * sizeof(wchar_t));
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
//  sys_init
// ================================================================

void sys_init() {
  // 保留，可用于未来初始化
}
