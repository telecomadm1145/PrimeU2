// svc_devices.cpp — Windows/Device I/O, virtual ROM/Master files, and built-in driver HLE
// IMPORTANT: Do NOT #include <windows.h> here to avoid Win32 macro collisions with
// CreateFile, ReadFile, WriteFile, SetFilePointer, DeviceIoControl, CloseHandle, DeleteFile.

#include "svc_common.h"

#include "LCD.h"
#include "PELoader.h"
#include "Thread.h"
#include "ThreadHandler.h"
#include "executor.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// ================================================================
//  External globals shared with HpInterOp.cpp
// ================================================================

uint32_t usb_in_cb = 0;
void (*usb_out_cb)(void *dat, size_t sz) = nullptr;
bool is_factory_mount = false;

namespace {

// ================================================================
//  Persistent FRP storage (\\?\FACTORY)
// ================================================================

static std::mutex g_frp_mtx;
static std::vector<uint8_t> g_frp_data;
static constexpr const char *FRP_PERSIST_PATH = "frp_data.bin";

static void frp_load_locked() {
  if (!g_frp_data.empty())
    return;
  std::ifstream f(FRP_PERSIST_PATH, std::ios::binary | std::ios::ate);
  if (f.is_open()) {
    auto sz = f.tellg();
    if (sz > 0) {
      f.seekg(0);
      g_frp_data.resize(static_cast<size_t>(sz));
      f.read(reinterpret_cast<char *>(g_frp_data.data()), sz);
      std::cout << "    +FRP: loaded " << sz << " bytes from disk\n";
    }
  }
}

static void frp_save_locked() {
  if (g_frp_data.empty())
    return;
  std::ofstream f(FRP_PERSIST_PATH, std::ios::binary);
  if (f.is_open()) {
    f.write(reinterpret_cast<const char *>(g_frp_data.data()),
            static_cast<std::streamsize>(g_frp_data.size()));
    std::cout << "    +FRP: saved " << g_frp_data.size() << " bytes to disk\n";
  }
}

// ================================================================
//  Master Device Identity (PRIME_MASTER.DAT / PRIME_OS.ROM)
// ================================================================

#pragma pack(push, 1)
struct MASTER_ID_INFO {
  char a1[40];                // +0x00..0x27: reserved / hardware UID block
  char a2[18];                // +0x28..0x39: [0..15] version, [16..17] uint16 flags
  char master_id_suffix[18];  // +0x3A..0x4B: [0..15] serial, [16..17] uint16 langId (0x0409)
  char master_id_suffixa[18]; // +0x4C..0x5D: [0..1] uint16 hwRev, [2..17] model/vendor
  char a3[78];                // +0x5E..0xAB: [0..15] "EA656XXX.DAT", [16..17] uint16=1, [18..19] uint16=1
};
#pragma pack(pop)
static_assert(sizeof(MASTER_ID_INFO) == 0xAC, "MASTER_ID_INFO must be 172 bytes");

static constexpr const char *kMasterVersion = "V0.048.635";
static constexpr const char *kMasterSerial = "PRMU2SIM00000001";
static constexpr const char *kMasterDatName = "EA656XXX.DAT";
static constexpr const char *kMasterModel = "HP Prime";

static void FillMasterIDInfo(MASTER_ID_INFO *info) {
  std::memset(info, 0, sizeof(MASTER_ID_INFO));
  std::memcpy(info->a2, kMasterVersion, std::strlen(kMasterVersion));
  // +0x38: uint16_t flags = 0 (verified)
  info->a2[16] = 0;
  info->a2[17] = 0;

  // +0x3A: serial (16 chars, must NOT be "7382000058004" which armfir rejects as unprogrammed)
  std::memcpy(info->master_id_suffix, kMasterSerial, 16);
  // +0x4A: uint16_t langId = 0x0409 (US English)
  info->master_id_suffix[16] = 0x09;
  info->master_id_suffix[17] = 0x04;

  // +0x4C: uint16_t hwRev = 1
  info->master_id_suffixa[0] = 1;
  info->master_id_suffixa[1] = 0;
  std::memcpy(info->master_id_suffixa + 2, kMasterModel, std::strlen(kMasterModel));

  // +0x5E: "EA656XXX.DAT"
  std::memcpy(info->a3, kMasterDatName, std::strlen(kMasterDatName));
  // +0x6E (a3 + 0x10): uint16_t = 1
  info->a3[16] = 1;
  info->a3[17] = 0;
  // +0x70 (a3 + 0x12): uint16_t = 1
  info->a3[18] = 1;
  info->a3[19] = 0;
}

// ================================================================
//  Built-in Device Types & State
// ================================================================

enum class DeviceKind {
  None = 0,
  HostFile,
  Back,      // \\?\BACK (0x0E)
  Arch,      // \\?\ARCH (0x19)
  Com,       // \\?\COM  (0x1A)
  Bat,       // \\?\BAT  (0x11)
  Lcd,       // \\?\LCD  (0x06)
  Adc,       // \\?\ADC  (0x00)
  Rtc,       // \\?\RTC  (0x03)
  Tmr,       // \\?\TMR  (0x04)
  Kbd,       // \\?\KBD  (0x02)
  Nnd,       // \\?\NND  (0x18)
  Vnl,       // \\?\VNL  (0x1B)
  Ftl,       // \\?\FTL
  Cdsc,      // \\?\CDSC
  Indicator, // \\?\INDICATOR (0x1D)
  Factory,   // \\?\FACTORY
  Usb,       // \\?\USB (0x05)
  UsbHost,   // \\?\USBHOST (0x1E)
  UnknownDev
};

struct DeviceHandleEntry {
  DeviceKind kind = DeviceKind::None;
  std::string rawName;
  std::wstring hostPath;
  FILE *fp = nullptr;
  bool canRead = true;
  bool canWrite = false;
  std::mutex mtx;
};

static std::mutex g_dev_table_mtx;
static std::unordered_map<uint32_t, std::shared_ptr<DeviceHandleEntry>> g_dev_handles;
static uint32_t g_next_dev_handle = static_cast<uint32_t>(HandleDomain::Device) + 1;

// Persistent driver state
static std::mutex g_drv_state_mtx;
static uint32_t g_back_enabled = 1;
static uint32_t g_back_level = 2;
static uint32_t g_back_raw = 0x20;
static uint32_t g_back_mode = 0;
static uint32_t g_back_timeout = 180;
static uint32_t g_back_unk1c = 0;
static uint32_t g_lcd_enabled = 1;
static uint32_t g_lcd_refresh_hz = 60;
static uint32_t g_indicator_state = 0;

static std::string ToUpperAscii(std::string s) {
  for (char &c : s) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return s;
}

static std::string NormalizeDevSlashes(std::string s) {
  std::replace(s.begin(), s.end(), '/', '\\');
  return s;
}

static bool StartsWithInsensitive(const std::string &s, const char *prefix) {
  size_t plen = std::strlen(prefix);
  if (s.size() < plen)
    return false;
  for (size_t i = 0; i < plen; ++i) {
    if (std::toupper(static_cast<unsigned char>(s[i])) !=
        std::toupper(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
  }
  return true;
}

static DeviceKind ClassifyBuiltinDevice(const std::string &normPath) {
  if (!StartsWithInsensitive(normPath, "\\\\?\\"))
    return DeviceKind::None;

  std::string dev = ToUpperAscii(normPath.substr(4));
  // Strip optional trailing ':' or '\'
  while (!dev.empty() && (dev.back() == ':' || dev.back() == '\\'))
    dev.pop_back();

  if (dev == "BACK")
    return DeviceKind::Back;
  if (dev == "ARCH")
    return DeviceKind::Arch;
  if (dev == "COM" || dev == "COM1" || dev == "COM2")
    return DeviceKind::Com;
  if (dev == "BAT")
    return DeviceKind::Bat;
  if (dev == "LCD")
    return DeviceKind::Lcd;
  if (dev == "ADC")
    return DeviceKind::Adc;
  if (dev == "RTC")
    return DeviceKind::Rtc;
  if (dev == "TMR")
    return DeviceKind::Tmr;
  if (dev == "KBD")
    return DeviceKind::Kbd;
  if (dev == "NND")
    return DeviceKind::Nnd;
  if (dev == "VNL")
    return DeviceKind::Vnl;
  if (dev == "FTL")
    return DeviceKind::Ftl;
  if (dev == "CDSC")
    return DeviceKind::Cdsc;
  if (dev == "INDICATOR")
    return DeviceKind::Indicator;
  if (dev == "FACTORY")
    return DeviceKind::Factory;
  if (dev == "USB")
    return DeviceKind::Usb;
  if (dev == "USBHOST")
    return DeviceKind::UsbHost;
  return DeviceKind::UnknownDev;
}

static bool TryFindExistingCaseInsensitive(const fs::path &candidate,
                                           std::wstring &outHostPath) {
  std::error_code ec;
  if (fs::is_regular_file(candidate, ec)) {
    outHostPath = candidate.wstring();
    return true;
  }
  fs::path parent = candidate.parent_path();
  std::string targetName = ToUpperAscii(candidate.filename().string());
  if (!parent.empty() && fs::is_directory(parent, ec)) {
    for (const auto &entry : fs::directory_iterator(parent, ec)) {
      if (ec)
        break;
      if (entry.is_regular_file(ec) &&
          ToUpperAscii(entry.path().filename().string()) == targetName) {
        outHostPath = entry.path().wstring();
        return true;
      }
    }
  }
  return false;
}

static bool ResolveVirtualFileAlias(const std::string &normPath,
                                    std::wstring &outHostPath) {
  if (!StartsWithInsensitive(normPath, "\\\\.\\"))
    return false;

  std::string alias = ToUpperAscii(normPath.substr(4));
  while (!alias.empty() && alias.back() == '\\')
    alias.pop_back();

  VMPath::init();
  std::vector<fs::path> candidates;

  if (alias == "MF") {
    if (!runningApplicationImagePath.empty()) {
      fs::path appPath(runningApplicationImagePath);
      fs::path dir = appPath.parent_path();
      std::string stem = appPath.stem().string();
      candidates.push_back(dir / (stem + ".dat"));
      candidates.push_back(dir / (stem + ".DAT"));
    }
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\armfir.dat"));
    if (!runningApplicationImagePath.empty()) {
      candidates.emplace_back(runningApplicationImagePath);
    }
  } else if (alias == "ARMFIR.ROM") {
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\armfir.elf"));
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\armfir.dat"));
    candidates.emplace_back(VMPath::toHost("A:\\ARMFIR.ROM"));
    candidates.emplace_back("ARMFIR.ROM");
  } else if (alias == "DIAGNOSE.ROM") {
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\diagnose.exe"));
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\diagnose.dat"));
    candidates.emplace_back(VMPath::toHost("A:\\DIAGNOSE.ROM"));
    candidates.emplace_back("DIAGNOSE.ROM");
  } else if (alias == "BESTAFIR.ROM") {
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\bestafir.elf"));
    candidates.emplace_back(VMPath::toHost("A:\\BESTAFIR.ROM"));
    candidates.emplace_back("BESTAFIR.ROM");
  } else if (alias == "FOLDER.ROM") {
    candidates.emplace_back(VMPath::toHost("A:\\FOLDER.ROM"));
    candidates.emplace_back(VMPath::toHost("A:\\programs\\misc\\folder.rom"));
    candidates.emplace_back("FOLDER.ROM");
  } else if (alias == "ROMCARD1" || alias == "ROMCARD2" ||
             alias == "FLSCARD1" || alias == "FLSCARD2" ||
             alias == "ROMFILE" || alias == "DATAFILE") {
    candidates.emplace_back(VMPath::toHost(("A:\\" + alias).c_str()));
    candidates.emplace_back(VMPath::toHost(("A:\\" + alias + ".ROM").c_str()));
    candidates.emplace_back(VMPath::toHost(("A:\\" + alias + ".DAT").c_str()));
    candidates.emplace_back(VMPath::toHost(("C:\\" + alias).c_str()));
    candidates.emplace_back(fs::path("prime_data") / alias);
  } else {
    // Generic \\.\<path> fallback (e.g., \\.\programs\misc\...)
    candidates.emplace_back(VMPath::toHost(("A:\\" + normPath.substr(4)).c_str()));
    candidates.emplace_back(VMPath::toHost(("C:\\" + normPath.substr(4)).c_str()));
    candidates.emplace_back(fs::path("prime_data") / normPath.substr(4));
  }

  for (const auto &c : candidates) {
    if (TryFindExistingCaseInsensitive(c, outHostPath))
      return true;
  }
  return false;
}

static FILE *OpenHostFileW(const std::wstring &hostPath, const wchar_t *wMode) {
#ifdef _WIN32
  return _wfopen(hostPath.c_str(), wMode);
#else
  std::string u8Path = VMPath::wstr_to_utf8(hostPath);
  std::string u8Mode = VMPath::wstr_to_utf8(std::wstring(wMode));
  return std::fopen(u8Path.c_str(), u8Mode.c_str());
#endif
}

static int64_t SeekHostFile64(FILE *fp, int64_t offset, int whence) {
#ifdef _WIN32
  if (_fseeki64(fp, offset, whence) != 0)
    return -1;
  return _ftelli64(fp);
#else
  if (fseeko(fp, static_cast<off_t>(offset), whence) != 0)
    return -1;
  return static_cast<int64_t>(ftello(fp));
#endif
}

static std::shared_ptr<DeviceHandleEntry> LookupHandle(uint32_t handle) {
  if (handle == 0 || handle == 0xFFFFFFFFu)
    return nullptr;
  std::lock_guard lk(g_dev_table_mtx);
  auto it = g_dev_handles.find(handle);
  return (it != g_dev_handles.end()) ? it->second : nullptr;
}

static uint32_t RegisterHandle(std::shared_ptr<DeviceHandleEntry> entry) {
  std::lock_guard lk(g_dev_table_mtx);
  while (g_dev_handles.contains(g_next_dev_handle) || g_next_dev_handle == 0 ||
         g_next_dev_handle == 0xFFFFFFFFu) {
    ++g_next_dev_handle;
  }
  uint32_t h = g_next_dev_handle++;
  g_dev_handles.emplace(h, std::move(entry));
  return h;
}

// Win32 constants (defined locally without <windows.h>)
constexpr uint32_t kInvalidHandleValue = 0xFFFFFFFFu;
constexpr uint32_t kGenericRead = 0x80000000u;
constexpr uint32_t kGenericWrite = 0x40000000u;
constexpr uint32_t kGenericAll = 0x10000000u;

constexpr uint32_t kCreateNew = 1;
constexpr uint32_t kCreateAlways = 2;
constexpr uint32_t kOpenExisting = 3;
constexpr uint32_t kOpenAlways = 4;
constexpr uint32_t kTruncateExisting = 5;

constexpr uint32_t kFileBegin = 0;
constexpr uint32_t kFileCurrent = 1;
constexpr uint32_t kFileEnd = 2;

// ================================================================
//  AutoBind Implementation Helpers
// ================================================================

static uint32_t CreateFile_impl(const char *lpFileName, uint32_t dwDesiredAccess,
                                uint32_t /*dwShareMode*/,
                                uint32_t /*lpSecurityAttributes*/,
                                uint32_t dwCreationDisposition,
                                uint32_t /*dwFlagsAndAttributes*/,
                                uint32_t /*hTemplateFile*/) {
  if (!lpFileName || !*lpFileName)
    return kInvalidHandleValue;

  std::string norm = NormalizeDevSlashes(lpFileName);

  // 1. Built-in kernel drivers (\\?\...)
  DeviceKind kind = ClassifyBuiltinDevice(norm);
  if (kind != DeviceKind::None) {
    auto entry = std::make_shared<DeviceHandleEntry>();
    entry->kind = kind;
    entry->rawName = lpFileName;
    entry->canRead = true;
    entry->canWrite = true;
    uint32_t h = RegisterHandle(std::move(entry));
    std::cout << "    +CreateFile device: " << lpFileName << " -> 0x"
              << std::hex << h << std::dec << "\n";
    return h;
  }

  // 2. Virtual ROM / file device aliases (\\.\...) or regular host-mapped path
  std::wstring hostPath;
  bool isVirtualAlias = StartsWithInsensitive(norm, "\\\\.\\");
  if (isVirtualAlias) {
    if (!ResolveVirtualFileAlias(norm, hostPath)) {
      std::cout << "    +CreateFile virtual alias not found: " << lpFileName
                << "\n";
      return kInvalidHandleValue;
    }
  } else {
    VMPath::init();
    hostPath = VMPath::toHostW(VMPath::utf8_to_wstr(norm).c_str());
  }

  bool wantRead = (dwDesiredAccess == 0) ||
                  ((dwDesiredAccess & (kGenericRead | kGenericAll)) != 0);
  bool wantWrite = !isVirtualAlias &&
                   ((dwDesiredAccess & (kGenericWrite | kGenericAll)) != 0);

  if (dwCreationDisposition == 0)
    dwCreationDisposition = kOpenExisting;

  std::error_code ec;
  bool exists = fs::exists(fs::path(hostPath), ec) && !ec;
  if (exists && fs::is_directory(fs::path(hostPath), ec)) {
    return kInvalidHandleValue;
  }

  const wchar_t *mode = nullptr;
  switch (dwCreationDisposition) {
  case kCreateNew:
    if (exists)
      return kInvalidHandleValue;
    mode = L"w+b";
    wantWrite = true;
    break;
  case kCreateAlways:
    mode = wantRead ? L"w+b" : L"wb";
    wantWrite = true;
    break;
  case kOpenExisting:
    if (!exists)
      return kInvalidHandleValue;
    mode = wantWrite ? L"r+b" : L"rb";
    break;
  case kOpenAlways:
    if (exists) {
      mode = wantWrite ? L"r+b" : L"rb";
    } else {
      mode = L"w+b";
      wantWrite = true;
    }
    break;
  case kTruncateExisting:
    if (!exists || !wantWrite)
      return kInvalidHandleValue;
    mode = L"w+b";
    break;
  default:
    return kInvalidHandleValue;
  }

  if (wantWrite) {
    VMPath::ensureParentDirs(hostPath);
  }

  FILE *fp = OpenHostFileW(hostPath, mode);
  if (!fp) {
    std::cout << "    +CreateFile fopen failed: " << lpFileName << "\n";
    return kInvalidHandleValue;
  }

  auto entry = std::make_shared<DeviceHandleEntry>();
  entry->kind = DeviceKind::HostFile;
  entry->rawName = lpFileName;
  entry->hostPath = std::move(hostPath);
  entry->fp = fp;
  entry->canRead = wantRead;
  entry->canWrite = wantWrite;

  uint32_t h = RegisterHandle(std::move(entry));
  std::cout << "    +CreateFile file: " << lpFileName << " -> 0x" << std::hex
            << h << std::dec << "\n";
  return h;
}

static uint32_t DeleteFile_impl(const char *lpFileName) {
  if (!lpFileName || !*lpFileName)
    return 0;

  std::string norm = NormalizeDevSlashes(lpFileName);
  if (StartsWithInsensitive(norm, "\\\\?\\") ||
      StartsWithInsensitive(norm, "\\\\.\\")) {
    return 0;
  }

  VMPath::init();
  std::wstring hostPath = VMPath::toHostW(VMPath::utf8_to_wstr(norm).c_str());
  std::error_code ec;
  bool ok = fs::remove(fs::path(hostPath), ec);
  return (ok && !ec) ? 1u : 0u;
}

static uint32_t ReadFile_impl(uint32_t hFile, void *lpBuffer,
                              uint32_t nNumberOfBytesToRead,
                              uint32_t *lpNumberOfBytesRead,
                              uint32_t /*lpOverlapped*/) {
  if (lpNumberOfBytesRead)
    *lpNumberOfBytesRead = 0;

  auto entry = LookupHandle(hFile);
  if (!entry)
    return 0;

  std::lock_guard lk(entry->mtx);
  if (entry->kind == DeviceKind::HostFile) {
    if (!entry->fp || (!lpBuffer && nNumberOfBytesToRead > 0))
      return 0;
    if (nNumberOfBytesToRead == 0)
      return 1;
    size_t nread = std::fread(lpBuffer, 1, nNumberOfBytesToRead, entry->fp);
    bool err = std::ferror(entry->fp) != 0;
    if (err)
      std::clearerr(entry->fp);
    if (lpNumberOfBytesRead)
      *lpNumberOfBytesRead = static_cast<uint32_t>(nread);
    return err ? 0u : 1u;
  }

  // Built-in stream devices: COM, ADC, etc.
  if (lpNumberOfBytesRead)
    *lpNumberOfBytesRead = 0;
  return 1;
}

static uint32_t WriteFile_impl(uint32_t hFile, const void *lpBuffer,
                               uint32_t nNumberOfBytesToWrite,
                               uint32_t *lpNumberOfBytesWritten,
                               uint32_t /*lpOverlapped*/) {
  if (lpNumberOfBytesWritten)
    *lpNumberOfBytesWritten = 0;

  auto entry = LookupHandle(hFile);
  if (!entry)
    return 0;

  std::lock_guard lk(entry->mtx);
  if (entry->kind == DeviceKind::HostFile) {
    if (!entry->fp || !entry->canWrite || (!lpBuffer && nNumberOfBytesToWrite > 0))
      return 0;
    if (nNumberOfBytesToWrite == 0)
      return 1;
    size_t nwritten =
        std::fwrite(lpBuffer, 1, nNumberOfBytesToWrite, entry->fp);
    std::fflush(entry->fp);
    bool err = std::ferror(entry->fp) != 0;
    if (err)
      std::clearerr(entry->fp);
    if (lpNumberOfBytesWritten)
      *lpNumberOfBytesWritten = static_cast<uint32_t>(nwritten);
    return (!err && nwritten == nNumberOfBytesToWrite) ? 1u : 0u;
  }

  if (entry->kind == DeviceKind::Com && lpBuffer && nNumberOfBytesToWrite > 0) {
    std::string_view sv(reinterpret_cast<const char *>(lpBuffer),
                        nNumberOfBytesToWrite);
    std::cout << "[COM] " << sv;
    if (sv.back() != '\n')
      std::cout << "\n";
  }

  if (lpNumberOfBytesWritten)
    *lpNumberOfBytesWritten = nNumberOfBytesToWrite;
  return 1;
}

static uint32_t SetFilePointer_impl(uint32_t hFile, int32_t lDistanceToMove,
                                    int32_t *lpDistanceToMoveHigh,
                                    uint32_t dwMoveMethod) {
  auto entry = LookupHandle(hFile);
  if (!entry)
    return kInvalidHandleValue;

  if (dwMoveMethod != kFileBegin && dwMoveMethod != kFileCurrent &&
      dwMoveMethod != kFileEnd) {
    return kInvalidHandleValue;
  }

  std::lock_guard lk(entry->mtx);
  if (entry->kind != DeviceKind::HostFile || !entry->fp)
    return 0;

  int64_t dist = lpDistanceToMoveHigh
                     ? ((static_cast<int64_t>(*lpDistanceToMoveHigh) << 32) |
                        static_cast<uint32_t>(lDistanceToMove))
                     : static_cast<int64_t>(lDistanceToMove);

  int whence = SEEK_SET;
  if (dwMoveMethod == kFileCurrent)
    whence = SEEK_CUR;
  else if (dwMoveMethod == kFileEnd)
    whence = SEEK_END;

  int64_t newPos = SeekHostFile64(entry->fp, dist, whence);
  if (newPos < 0)
    return kInvalidHandleValue;

  if (lpDistanceToMoveHigh)
    *lpDistanceToMoveHigh = static_cast<int32_t>(newPos >> 32);

  return static_cast<uint32_t>(newPos & 0xFFFFFFFFu);
}

static uint32_t DeviceIoControl_impl(uint32_t handle, uint32_t request,
                                     VirtPtr inVp, uint32_t inSize,
                                     VirtPtr outVp, int32_t outLen,
                                     uint32_t *retlen,
                                     uint32_t /*overlapped*/) {
  if (retlen)
    *retlen = 0;

  auto entry = LookupHandle(handle);
  if (!entry) {
    std::cerr << "    +DeviceIoControl: Invalid handle 0x" << std::hex << handle
              << std::dec << "\n";
    return 0;
  }

  const uint8_t *inBytes = inVp ? __GET(const uint8_t *, inVp) : nullptr;
  uint8_t *outBytes = outVp ? __GET(uint8_t *, outVp) : nullptr;
  uint32_t outSize = (outLen > 0) ? static_cast<uint32_t>(outLen) : 0u;

  switch (entry->kind) {
  case DeviceKind::Bat: {
    // PRIME_OS.ROM 0x3000D5B0 / 0x3000D278:
    //   0x100: 16-byte battery status struct
    //   0x101: GetBatteryType (4 = Li-ion)
    switch (request) {
    case 4:
    case 5:
    case 6:
    case 7:
      return 1;
    case 0x100: {
      if (outBytes && outSize >= 16) {
        std::memset(outBytes, 0, outSize);
        uint16_t *w = reinterpret_cast<uint16_t *>(outBytes);
        // +0x00: voltage in mV (4100 mV)
        *reinterpret_cast<uint32_t *>(outBytes + 0) = 4100u;
        // +0x04: input parameter echo
        w[2] = (inBytes && inSize >= 2)
                   ? *reinterpret_cast<const uint16_t *>(inBytes)
                   : 0;
        // +0x06 (voltage[3]): 10-bit ADC (~3.42V-4.1V)
        w[3] = 1000;
        // +0x0A (voltage[5]): battery level bars 0..4 (armfir computes w[5]*100/4 = 100%)
        w[5] = 4;
        // +0x0C: battery present (1)
        outBytes[12] = 1;
        // +0x0D: battery type (4 = Li-ion)
        outBytes[13] = 4;
        // +0x0E (voltage[7]): 0 = not charging, 1 = charging, 2 = full
        outBytes[14] = 0;
        outBytes[15] = 0;
        if (retlen)
          *retlen = 16;
      }
      return 1;
    }
    case 0x101:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = 4; // Li-ion
        if (retlen)
          *retlen = 4;
      }
      return 1;
    default:
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      return 1;
    }
  }

  case DeviceKind::Arch: {
    // PRIME_OS.ROM 0x30004D68:
    //   0x100: arch info word
    //   0x101: FIMG boot info struct
    //   0x102: reboot
    //   0x103: reboot bootloader
    //   0x104: hardware revision (0 = VerA, 1 = VerC)
    //   0x105: raw hardware revision
    switch (request) {
    case 0x100:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = 0;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x101:
      if (inBytes && inSize >= 4 &&
          (*reinterpret_cast<const uint32_t *>(inBytes) & 1u)) {
        if (outBytes && outSize >= 12) {
          std::memset(outBytes, 0, outSize);
          // "FIMG" = 0x474D4946
          *reinterpret_cast<uint32_t *>(outBytes + 0) = 0x474D4946u;
          *reinterpret_cast<uint32_t *>(outBytes + 4) = 0;
          *reinterpret_cast<uint32_t *>(outBytes + 8) = 0;
          if (outSize >= 16)
            std::memcpy(outBytes + 12, "OS", 3);
          if (retlen)
            *retlen = outSize;
        }
        return 1;
      }
      return 0;
    case 0x102:
      std::cout << "    +ARCH: reboot requested\n";
      return 1;
    case 0x103:
      std::cout << "    +ARCH: reboot bootloader requested\n";
      return 1;
    case 0x104:
    case 0x105:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = 0; // VerA
        if (retlen)
          *retlen = 4;
      }
      return 1;
    default:
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      return 1;
    }
  }

  case DeviceKind::Back: {
    // PRIME_OS.ROM 0x3000CE84:
    //   4/5/6/7: enable/disable, 8: get enabled, 9: set power state
    //   0x100: set level, 0x101: get level, 0x102: set raw, 0x103: get raw
    //   0x104: set mode, 0x105: get mode, 0x106: set timeout
    //   0x107: swap state, 0x108: query level, 0x109: get max level (3)
    std::lock_guard lk(g_drv_state_mtx);
    switch (request) {
    case 4:
    case 6:
    case 7:
      g_back_enabled = 1;
      return 1;
    case 5:
      g_back_enabled = 0;
      return 1;
    case 8:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_back_enabled;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 9:
      if (inBytes && inSize >= 4) {
        g_back_enabled =
            (*reinterpret_cast<const uint32_t *>(inBytes) == 4) ? 0u : 1u;
      }
      return 1;
    case 0x100:
      if (inBytes && inSize >= 4) {
        g_back_level = *reinterpret_cast<const uint32_t *>(inBytes);
        sLCDHandler->brightness_level =
            static_cast<uint16_t>(g_back_level & 0xFFFFu);
      }
      return 1;
    case 0x101:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_back_level;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x102:
      if (inBytes && inSize >= 4) {
        g_back_raw = *reinterpret_cast<const uint32_t *>(inBytes);
      }
      return 1;
    case 0x103:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_back_raw;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x104:
      if (inBytes && inSize >= 4) {
        g_back_mode = *reinterpret_cast<const uint32_t *>(inBytes);
      }
      return 1;
    case 0x105:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_back_mode;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x106:
      if (inBytes && inSize >= 4) {
        g_back_timeout = *reinterpret_cast<const uint32_t *>(inBytes);
      }
      return 1;
    case 0x107:
      if (inBytes && inSize >= 4) {
        g_back_unk1c = *reinterpret_cast<const uint32_t *>(inBytes);
      }
      return 1;
    case 0x108:
      if (outBytes && outSize >= 4) {
        uint32_t v = (inBytes && inSize >= 4)
                         ? *reinterpret_cast<const uint32_t *>(inBytes)
                         : g_back_level;
        *reinterpret_cast<uint32_t *>(outBytes) = v;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x109:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = 3; // max level from ROM 0x3000D00C
        if (retlen)
          *retlen = 4;
      }
      return 1;
    default:
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      return 1;
    }
  }

  case DeviceKind::Lcd: {
    // PRIME_OS.ROM 0x3000C234
    std::lock_guard lk(g_drv_state_mtx);
    switch (request) {
    case 4:
    case 6:
    case 7:
      g_lcd_enabled = 1;
      return 1;
    case 5:
      g_lcd_enabled = 0;
      return 1;
    case 8:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_lcd_enabled;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 9:
      if (inBytes && inSize >= 4) {
        g_lcd_enabled =
            (*reinterpret_cast<const uint32_t *>(inBytes) == 4) ? 0u : 1u;
      }
      return 1;
    case 0x100:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) =
            sLCDHandler->GetActiveLCDPtr();
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x101:
      return 1;
    case 0x102:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_lcd_refresh_hz;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x103:
      if (inBytes && inSize >= 4) {
        uint32_t hz = *reinterpret_cast<const uint32_t *>(inBytes);
        if (hz >= 0x2Bu && hz <= 0x78u)
          g_lcd_refresh_hz = hz;
      }
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_lcd_refresh_hz;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x105:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_lcd_refresh_hz;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x106:
      if (outBytes && outSize >= 4) {
        LCD *lcd = sLCDHandler->GetActiveLCD();
        *reinterpret_cast<uint32_t *>(outBytes) = lcd ? lcd->xRes : 320u;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x107:
      if (outBytes && outSize >= 4) {
        LCD *lcd = sLCDHandler->GetActiveLCD();
        *reinterpret_cast<uint32_t *>(outBytes) = lcd ? lcd->yRes : 240u;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    default:
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      return 1;
    }
  }

  case DeviceKind::Com:
  case DeviceKind::Adc:
  case DeviceKind::Rtc:
  case DeviceKind::Tmr:
  case DeviceKind::Kbd:
  case DeviceKind::Ftl:
  case DeviceKind::Cdsc:
    if (outBytes && outSize > 0)
      std::memset(outBytes, 0, outSize);
    return 1;

  case DeviceKind::Nnd:
    // PRIME_OS.ROM 0x3000FCE8
    if (outBytes && outSize > 0)
      std::memset(outBytes, 0, outSize);
    if (request == 0x100 && outBytes && outSize >= 4 && retlen)
      *retlen = 4;
    return 1;

  case DeviceKind::Vnl:
    // PRIME_OS.ROM 0x30011D74
    if (outBytes && outSize > 0)
      std::memset(outBytes, 0, outSize);
    if (request == 0x101 && outBytes && outSize >= 4) {
      *reinterpret_cast<uint32_t *>(outBytes) = 1; // 1 partition
      if (retlen)
        *retlen = 4;
    } else if (request == 0x103 && outBytes && outSize >= 4) {
      *reinterpret_cast<uint32_t *>(outBytes) = 0;
      if (retlen)
        *retlen = 4;
    } else if ((request == 0x100 || request == 0x102) && outBytes &&
               outSize >= 0x84 && retlen) {
      *retlen = 0x84;
    }
    return 1;

  case DeviceKind::Indicator: {
    // PRIME_OS.ROM 0x3001A438:
    //   0x100: get indicator state
    //   0x101: set indicator state
    //   0x102/0x103: show/hide
    //   0x104: 40-byte indicator animation config
    std::lock_guard lk(g_drv_state_mtx);
    switch (request) {
    case 0x100:
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = g_indicator_state;
        if (retlen)
          *retlen = 4;
      }
      return 1;
    case 0x101:
      if (inBytes && inSize >= 4) {
        g_indicator_state = *reinterpret_cast<const uint32_t *>(inBytes);
      }
      return 1;
    case 0x102:
    case 0x103:
    case 0x104:
      return 1;
    default:
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      return 1;
    }
  }

  case DeviceKind::Factory: {
    std::lock_guard lk(g_frp_mtx);
    switch (request) {
    case 256:
      is_factory_mount = true;
      std::cout << "    +FRP: factory partition mounted\n";
      if (retlen)
        *retlen = 0;
      return 1;

    case 257:
      is_factory_mount = false;
      std::cout << "    +FRP: factory partition unmounted\n";
      if (retlen)
        *retlen = 0;
      return 1;

    case 258: {
      std::cout << "    +FRP data read! len:" << outLen << "\n";
      frp_load_locked();
      if (outBytes && outSize > 0) {
        std::memset(outBytes, 0, outSize);
        if (!g_frp_data.empty()) {
          uint32_t copyLen =
              std::min(outSize, static_cast<uint32_t>(g_frp_data.size()));
          std::memcpy(outBytes, g_frp_data.data(), copyLen);
          if (retlen)
            *retlen = copyLen;
        } else {
          if (retlen)
            *retlen = outSize;
        }
      }
      return 1;
    }

    case 259: {
      std::cout << "    +FRP data write! len:" << inSize << "\n";
      if (inBytes && inSize > 0) {
        g_frp_data.resize(inSize);
        std::memcpy(g_frp_data.data(), inBytes, inSize);
        frp_save_locked();
      } else {
        g_frp_data.clear();
      }
      if (retlen)
        *retlen = inSize;
      return 1;
    }

    case 260:
      std::cout << "    +FRP data erase!\n";
      g_frp_data.clear();
      std::remove(FRP_PERSIST_PATH);
      if (retlen)
        *retlen = 0;
      return 1;

    default:
      std::cout << "    +FRP: unknown request " << request << "\n";
      if (outBytes && outSize > 0)
        std::memset(outBytes, 0, outSize);
      if (retlen)
        *retlen = 0;
      return 1;
    }
  }

  case DeviceKind::Usb: {
    // S3C2416 USB Slave (Device) Controller emulation
    switch (request) {
    case 4:
      std::cout << "    +USB Slave: Enable (connect to host)\n";
      return 1;
    case 5:
      std::cout << "    +USB Slave: Disable (disconnect)\n";
      return 1;
    case 10:
      std::cout << "    +USB Slave: ChkWake -> awake\n";
      return 1;
    case 256:
      std::cout << "    +USB Slave: Status query -> connected\n";
      if (outBytes && outSize >= 4) {
        *reinterpret_cast<uint32_t *>(outBytes) = 1; // connected
      }
      if (retlen)
        *retlen = 4;
      return 1;
    case 258:
      std::cout << "    +USB Slave: Bulk Out " << inSize << " bytes\n";
      if (usb_out_cb && inBytes && inSize > 0)
        usb_out_cb(const_cast<uint8_t *>(inBytes), inSize);
      if (retlen)
        *retlen = inSize;
      return 1;
    case 259:
      std::cout << "    +USB Slave: Set IN callback -> 0x" << std::hex << inVp
                << std::dec << "\n";
      usb_in_cb = inVp;
      return 1;
    case 263:
      return 0;
    default:
      std::cout << "    +USB Slave: unknown IOCTL " << request << "\n";
      return 1;
    }
  }

  case DeviceKind::UsbHost: {
    // S3C2416 OHCI Host Controller emulation
    switch (request) {
    case 4:
      std::cout << "    +USB Host: Enable (power on root hub)\n";
      return 1;
    case 5:
      std::cout << "    +USB Host: Disable\n";
      return 1;
    case 256:
      return 0;
    case 257:
      return 0;
    case 258:
      std::cout << "    +USB Host: SendData " << inSize << " bytes\n";
      if (usb_out_cb && inBytes && inSize > 0)
        usb_out_cb(const_cast<uint8_t *>(inBytes), inSize);
      if (retlen)
        *retlen = inSize;
      return 1;
    case 259:
      std::cout << "    +USB Host: Set receive callback -> 0x" << std::hex
                << inVp << std::dec << "\n";
      usb_in_cb = inVp;
      return 1;
    case 260:
      std::cout << "    +USB Host: Extended status check\n";
      return 1;
    case 261:
      std::cout << "    +USB Host: Re-init host controller\n";
      return 1;
    case 262:
      std::cout << "    +USB Host: Set device address\n";
      return 1;
    case 263:
      std::cout << "    +USB Host: Get device speed\n";
      return 0;
    default:
      std::cout << "    +USB Host: unknown IOCTL " << request << "\n";
      return 1;
    }
  }

  case DeviceKind::HostFile:
    return 0;

  case DeviceKind::UnknownDev:
  default:
    std::cout << "    +DeviceIoControl file:" << entry->rawName
              << " request:" << request << " size:" << inSize << "\n";
    if (outBytes && outSize > 0)
      std::memset(outBytes, 0xFF, outSize);
    return 1;
  }
}

static uint32_t CloseHandle_impl(uint32_t handle) {
  if (handle == 0 || handle == kInvalidHandleValue)
    return 0;

  std::shared_ptr<DeviceHandleEntry> entry;
  {
    std::lock_guard lk(g_dev_table_mtx);
    auto it = g_dev_handles.find(handle);
    if (it == g_dev_handles.end())
      return 0;
    entry = std::move(it->second);
    g_dev_handles.erase(it);
  }

  if (entry) {
    std::lock_guard lk(entry->mtx);
    if (entry->fp) {
      std::fclose(entry->fp);
      entry->fp = nullptr;
    }
  }
  return 1;
}

static uint32_t GetMasterIDInfo_impl(VirtPtr outVp) {
  if (!outVp)
    return 0;
  auto *info = __GET(MASTER_ID_INFO *, outVp);
  FillMasterIDInfo(info);
  return outVp;
}

static uint32_t GetMasterSerialNumber_impl(char *outBuf) {
  if (!outBuf)
    return 0;
  std::memcpy(outBuf, kMasterSerial, 16);
  outBuf[16] = '\0';
  return static_cast<uint32_t>(std::strlen(outBuf));
}

static uint32_t GetMasterVendorInfo_impl(VirtPtr productVp, char *vendorOut) {
  if (productVp) {
    char *prodOut = __GET(char *, productVp);
    // PRIME_OS.ROM 0x300136F8 writes 4 ASCII chars "1541" (no NUL)
    prodOut[0] = '1';
    prodOut[1] = '5';
    prodOut[2] = '4';
    prodOut[3] = '1';
  }
  if (vendorOut) {
    // PRIME_OS.ROM 0x300136F8 writes 4 ASCII chars "03F0" (no NUL)
    vendorOut[0] = '0';
    vendorOut[1] = '3';
    vendorOut[2] = 'F';
    vendorOut[3] = '0';
  }
  return productVp;
}

} // namespace

// ================================================================
//  Exported SVC Handlers
// ================================================================

uint32_t CreateFile(SystemServiceArguments *args) {
  return AutoBind<decltype(CreateFile_impl)>::thunk<CreateFile_impl>(args);
}

uint32_t DeleteFile(SystemServiceArguments *args) {
  return AutoBind<decltype(DeleteFile_impl)>::thunk<DeleteFile_impl>(args);
}

uint32_t ReadFile(SystemServiceArguments *args) {
  return AutoBind<decltype(ReadFile_impl)>::thunk<ReadFile_impl>(args);
}

uint32_t WriteFile(SystemServiceArguments *args) {
  return AutoBind<decltype(WriteFile_impl)>::thunk<WriteFile_impl>(args);
}

uint32_t SetFilePointer(SystemServiceArguments *args) {
  return AutoBind<decltype(SetFilePointer_impl)>::thunk<SetFilePointer_impl>(
      args);
}

uint32_t DeviceIoControl(SystemServiceArguments *args) {
  return AutoBind<decltype(DeviceIoControl_impl)>::thunk<DeviceIoControl_impl>(
      args);
}

uint32_t CloseHandle(SystemServiceArguments *args) {
  return AutoBind<decltype(CloseHandle_impl)>::thunk<CloseHandle_impl>(args);
}

uint32_t GetMasterIDInfo(SystemServiceArguments *args) {
  return AutoBind<decltype(GetMasterIDInfo_impl)>::thunk<GetMasterIDInfo_impl>(
      args);
}

uint32_t GetMasterSerialNumber(SystemServiceArguments *args) {
  return AutoBind<decltype(GetMasterSerialNumber_impl)>::thunk<
      GetMasterSerialNumber_impl>(args);
}

uint32_t GetMasterVendorInfo(SystemServiceArguments *args) {
  return AutoBind<decltype(GetMasterVendorInfo_impl)>::thunk<
      GetMasterVendorInfo_impl>(args);
}
