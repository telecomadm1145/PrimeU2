// svc_krnl.cpp — KRNLLIB (0x20000–0x20067, 104 exports) kernel extension SVC handlers
// Reverse-engineered from PRIME_OS.ROM (base 0x30000000, table 0x3007FFF4) & KRNLLIB.DLL
#include "svc_common.h"

#include "LCD.h"
#include "ui.h"
#include "handlers.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>

namespace {

// ================================================================
//  CRC-16/CCITT (reflected poly 0x8408, init 0xFFFF, PRIME_OS.ROM 0x300829A8)
// ================================================================

uint16_t ComputeCrc16Ccitt(const uint8_t *data, uint32_t len) {
  uint16_t crc = 0xFFFFu;
  if (!data)
    return crc;
  for (uint32_t i = 0; i < len; ++i) {
    crc ^= static_cast<uint16_t>(data[i]);
    for (int b = 0; b < 8; ++b) {
      if (crc & 1u)
        crc = static_cast<uint16_t>((crc >> 1) ^ 0x8408u);
      else
        crc = static_cast<uint16_t>(crc >> 1);
    }
  }
  return crc;
}

// ================================================================
//  TAD City Table (PRIME_OS.ROM 0x3008556C & fallback 0x30085BD4)
// ================================================================

#pragma pack(push, 1)
struct TADCityEntry {
  uint16_t id;
  uint16_t lcdFreq;
  char tel1[32];
  char tel2[32];
  char web[32];
  char city[32];
  char email[32];
};
#pragma pack(pop)

static_assert(sizeof(TADCityEntry) == 164, "TADCityEntry must be 164 bytes");

constexpr std::array<TADCityEntry, 16> kTadCities = {{
    {0, 50, "(021)54450800", "(021)54263300", "www.besta.com.cn", "ShangHai",
     "webmaster@bestash.com.cn"},
    {1, 60, "(02)8797-5111", "(02)8797-5222", "www.besta.com.tw", "Taipei",
     "cs@besta.com.tw "},
    {2, 50, "2375-2758", "2730-0595", "www.besta.com.hk", "HongKong",
     "support@besta.com.hk"},
    {3, 50, "63399533", "63395994", "www.besta.com.sg", "Singapore", ""},
    {4, 50, "1800-88-8282", "03-91329898", "www.besta.com.my", "Malaysia",
     "customercare@besta.com.my"},
    {5, 60, "626-2803000", "626-2800700", "www.bestausa.com", "Los Angeles",
     ""},
    {6, 60, "718-3588818", "718-3588869", "www.besta.com", "New York",
     "service@besta.com"},
    {7, 60, "416-4430988", "416-4410908", "", "Canada", ""},
    {8, 60, "02-97276836", "02-97276836", "", "Australia", ""},
    {9, 60, "02-2606-3323", "02-2606-3515", "www.mynurian.com", "Seoul",
     "as@mynurian.com"},
    {11, 50, "", "", "", "Self-line", ""},
    {10, 50, "", "", "", "No line", ""},
    {12, 50, "(029)88210476", "(029)88226050", "www.5dkg.com", "Xi'an",
     "service@bestaxc.com.cn"},
    {13, 50, "(962)65666261", "(962)65666411", "www.atlassite.com", "Amman",
     ""},
    {14, 60, "(66)0-2679-8008", "(66)0-2285-5040", "www.cyberdict.com",
     "Thailand", "info@cyberdict.com"},
    {15, 50, "62-21-6127808", "62-21-6010068", "", "Jakarta", ""},
}};

constexpr TADCityEntry kTadCityFallback = {
    11, 50, "", "", "", "Self-line", "",
};

// ================================================================
//  TAD (512-byte System Parameter Block) State
// ================================================================

constexpr const char kTadMagic[] = "BESTA DATASETTINGS";
constexpr size_t kTadSize = 512;

std::mutex g_tad_mtx;
bool g_tad_initialized = false;
std::array<uint8_t, kTadSize> g_tad_buf{};

void WriteLe16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void WriteLe32(uint8_t *p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

uint16_t ReadLe16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

void EnsureTadInitializedLocked() {
  if (g_tad_initialized)
    return;
  g_tad_buf.fill(0);
  std::memcpy(g_tad_buf.data(), kTadMagic, sizeof(kTadMagic));
  WriteLe32(g_tad_buf.data() + 0x18, static_cast<uint32_t>(kTadSize));
  std::memcpy(g_tad_buf.data() + 0x20, &kTadCities[0], sizeof(TADCityEntry));
  WriteLe16(g_tad_buf.data() + 0x26, 55u);  // default LCD freq
  WriteLe16(g_tad_buf.data() + 0xC8, 12u);  // default LCD contrast
  uint16_t crc = ComputeCrc16Ccitt(g_tad_buf.data() + 0x20, 480u);
  WriteLe32(g_tad_buf.data() + 0x1C, crc);
  g_tad_initialized = true;
}

// ================================================================
//  Virtual FTL / NAND / SmartMedia / RamDisk State
// ================================================================

constexpr size_t kFtlMaxDevices = 6;
constexpr uint32_t kFtlSectorSize = 512u;
constexpr uint32_t kInternalFlashSizeBytes = 64u * 1024u * 1024u;
constexpr uint32_t kRamDiskDevId = 5u;

struct FtlDeviceState {
  bool present = false;
  bool writeProtected = false;
  uint64_t sizeBytes = 0;
  VirtPtr existHandle = 0;
  std::vector<uint8_t> storage;
};

struct FtlContext {
  std::mutex mtx;
  bool initialized = false;
  uint16_t currentDevice = 0;
  std::array<FtlDeviceState, kFtlMaxDevices> devs{};

  void ensureInit() {
    if (initialized)
      return;
    devs[0].present = true;
    devs[0].writeProtected = false;
    devs[0].sizeBytes = kInternalFlashSizeBytes;
    initialized = true;
  }
} g_ftl;

// ================================================================
//  Alarm / Touch / MultiLanguage / LCD Hardware State
// ================================================================

struct AlarmTimeSetting {
  uint16_t year = 0;
  uint16_t month = 0;
  uint16_t day = 0;
  uint16_t hour = 0;
  uint16_t minute = 0;
  bool armed = false;
};

std::mutex g_alarm_mtx;
AlarmTimeSetting g_alarm_setting{};

std::mutex g_pen_mtx;
int16_t g_last_pen_x = 0;
int16_t g_last_pen_y = 0;
VirtPtr g_pen_event_scratch_vp = 0;

std::mutex g_multilang_mtx;
size_t g_multilang_idx = 0;
constexpr std::array<uint16_t, 3> kSupportedLangIds = {0x0409u, 0x0804u,
                                                       0x0404u};

std::atomic<uint16_t> g_lcd_freq_hz{55u};

// ================================================================
//  Master ROM (PRIME_MASTER.DAT) Helper
// ================================================================

std::string FindMasterDatPath() {
  static constexpr std::array<const char *, 4> kCandidates = {
      "PRIME_MASTER.DAT",
      "prime_data/PRIME_MASTER.DAT",
      "prime_data/A/PRIME_MASTER.DAT",
      "A:\\PRIME_MASTER.DAT",
  };
  for (const char *cand : kCandidates) {
    std::string p = (cand[1] == ':') ? VMPath::toHost(cand) : std::string(cand);
    std::error_code ec;
    if (fs::exists(p, ec) && fs::is_regular_file(p, ec))
      return p;
  }
  return {};
}

// ================================================================
//  Display / GDI Helpers
// ================================================================

constexpr int kLcdWidth = 320;
constexpr int kLcdHeight = 240;

inline uint32_t *GetActiveFb() {
  LCD *lcd = sLCDHandler->GetActiveLCD();
  if (!lcd)
    return nullptr;
  return reinterpret_cast<uint32_t *>(lcd->buffer);
}

} // namespace

// ================================================================
//  62 ROM-Stubbed KRNLLIB Entries
// ================================================================

uint32_t KRNL_StubZero(SystemServiceArguments *) { return 0u; }

uint32_t KRNL_StubOne(SystemServiceArguments *) { return 1u; }

uint32_t KRNL_StubNegOne(SystemServiceArguments *) {
  return static_cast<uint32_t>(-1);
}

uint32_t KRNL_StubVoid(SystemServiceArguments *args) {
  return args ? args->r0 : 0u;
}

// ================================================================
//  TAD / System Parameter Block (0x20000–0x20002)
// ================================================================

// 0x20000 ReadTADInfo(void *buf512) -> 0 on success, -1 on failure
uint32_t KRNL_ReadTADInfo(SystemServiceArguments *args) {
  uint8_t *out = args->r0 ? __GET(uint8_t *, args->r0) : nullptr;
  if (!out)
    return static_cast<uint32_t>(-1);

  std::lock_guard lk(g_tad_mtx);
  EnsureTadInitializedLocked();
  std::memcpy(out, g_tad_buf.data(), kTadSize);
  return 0u;
}

// 0x20001 WriteTADInfo(const void *buf512) -> 0 on success, -1 on failure
uint32_t KRNL_WriteTADInfo(SystemServiceArguments *args) {
  uint8_t *in = args->r0 ? __GET(uint8_t *, args->r0) : nullptr;
  if (!in)
    return static_cast<uint32_t>(-1);

  std::lock_guard lk(g_tad_mtx);
  EnsureTadInitializedLocked();
  std::memcpy(g_tad_buf.data(), in, kTadSize);
  std::memset(g_tad_buf.data(), 0, 24);
  std::memcpy(g_tad_buf.data(), kTadMagic, sizeof(kTadMagic));
  WriteLe32(g_tad_buf.data() + 0x18, static_cast<uint32_t>(kTadSize));
  uint16_t crc = ComputeCrc16Ccitt(g_tad_buf.data() + 0x20, 480u);
  WriteLe32(g_tad_buf.data() + 0x1C, crc);

  // Mirror header fields back to caller buffer as ROM 0x300729C8 does
  std::memcpy(in, g_tad_buf.data(), 0x20);
  return 0u;
}

// 0x20002 GetTADCityDefault(int cityIdx, void *out164) -> 1 if cityIdx < 16, else 0
uint32_t KRNL_GetTADCityDefault(SystemServiceArguments *args) {
  int32_t idx = static_cast<int32_t>(args->r0);
  void *out = args->r1 ? __GET(void *, args->r1) : nullptr;
  if (!out)
    return 0u;

  if (idx >= 0 && idx < static_cast<int32_t>(kTadCities.size())) {
    std::memcpy(out, &kTadCities[static_cast<size_t>(idx)],
                sizeof(TADCityEntry));
    return 1u;
  }
  std::memcpy(out, &kTadCityFallback, sizeof(TADCityEntry));
  return 0u;
}

// ================================================================
//  Error / CRC (0x20003, 0x20004, 0x20015)
// ================================================================

// 0x20003 _GetLastError() -> tagged OS error (|0x20000) or errno (|0x40000)
uint32_t KRNL__GetLastError(SystemServiceArguments *args) {
  uint32_t osErr = OSGetLastError(args);
  if (osErr != 0u) {
    if ((osErr >> 16) == 0u)
      osErr |= 0x20000u;
    return osErr;
  }
  uint32_t cErr = __get_errno(args) & 0xFFFFu;
  if (cErr != 0u)
    return cErr | 0x40000u;
  return 0u;
}

// 0x20004 _SetLastError(uint32_t err)
uint32_t KRNL__SetLastError(SystemServiceArguments *args) {
  uint32_t err = args->r0;
  SystemServiceArguments tmp{};
  if (err == 0u) {
    tmp.r0 = 0u;
    __set_errno(&tmp);
    OSSetLastError(&tmp);
    return 0u;
  }
  if ((err >> 16) == 0u) {
    err |= 0x20000000u;
  }
  tmp.r0 = err;
  return OSSetLastError(&tmp);
}

// 0x20015 CheckCRC(const void *buf, uint32_t len) -> CRC-16/CCITT
uint32_t KRNL_CheckCRC(SystemServiceArguments *args) {
  const uint8_t *buf = args->r0 ? __GET(const uint8_t *, args->r0) : nullptr;
  uint32_t len = args->r1;
  if (!buf || len == 0u)
    return 0xFFFFu;
  return static_cast<uint32_t>(ComputeCrc16Ccitt(buf, len));
}

// ================================================================
//  FTL / SmartMedia Disk Subsystem (0x20005–0x20014)
// ================================================================

// 0x20005 FTL_CheckBadBlock(uint16_t dev, uint32_t block)
uint32_t KRNL_FTL_CheckBadBlock(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);
  return 0u;
}

// 0x20006 FTL_GetCurDiskSize(uint32_t *outHigh32) -> low32 size bytes, or -1
uint32_t KRNL_FTL_GetCurDiskSize(SystemServiceArguments *args) {
  uint32_t *outHigh = args->r0 ? __GET(uint32_t *, args->r0) : nullptr;
  if (outHigh)
    *outHigh = 0u;

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  uint16_t dev = g_ftl.currentDevice;
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);

  uint64_t sz = g_ftl.devs[dev].sizeBytes;
  if (outHigh)
    *outHigh = static_cast<uint32_t>(sz >> 32);
  return static_cast<uint32_t>(sz & 0xFFFFFFFFu);
}

// 0x20007 FTL_WriteSector(uint32_t lba, const void *buf, uint32_t count)
uint32_t KRNL_FTL_WriteSector(SystemServiceArguments *args) {
  uint32_t lba = args->r0;
  const uint8_t *buf = args->r1 ? __GET(const uint8_t *, args->r1) : nullptr;
  uint32_t count = args->r2;
  if (count == 0u)
    return 0u;
  if (!buf)
    return static_cast<uint32_t>(-1);

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  uint16_t dev = g_ftl.currentDevice;
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present ||
      g_ftl.devs[dev].writeProtected)
    return static_cast<uint32_t>(-1);

  uint64_t totalSectors = g_ftl.devs[dev].sizeBytes / kFtlSectorSize;
  if (static_cast<uint64_t>(lba) + count > totalSectors)
    return static_cast<uint32_t>(-1);

  auto &storage = g_ftl.devs[dev].storage;
  if (!storage.empty()) {
    size_t off = static_cast<size_t>(lba) * kFtlSectorSize;
    size_t len = static_cast<size_t>(count) * kFtlSectorSize;
    if (off + len <= storage.size())
      std::memcpy(storage.data() + off, buf, len);
  }
  return 0u;
}

// 0x20008 FTL_SetDeviceExistHandle(uint16_t dev, VirtPtr callback)
uint32_t KRNL_FTL_SetDeviceExistHandle(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  VirtPtr cb = args->r1;
  if (!cb || dev >= kFtlMaxDevices)
    return 0u;

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  VirtPtr prev = g_ftl.devs[dev].existHandle;
  g_ftl.devs[dev].existHandle = cb;
  return prev;
}

// 0x20009 FTL_CheckParameter(uint32_t *out40) -> 0 on success, -1 on failure
uint32_t KRNL_FTL_CheckParameter(SystemServiceArguments *args) {
  uint32_t *out = args->r0 ? __GET(uint32_t *, args->r0) : nullptr;
  if (!out)
    return static_cast<uint32_t>(-1);
  std::memset(out, 0, 40);

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  uint16_t dev = g_ftl.currentDevice;
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);

  uint32_t totalSectors =
      static_cast<uint32_t>(g_ftl.devs[dev].sizeBytes / kFtlSectorSize);
  out[0] = totalSectors;
  out[1] = kFtlSectorSize;
  out[2] = 32u; // sectors per block
  out[3] = (totalSectors + 31u) / 32u;
  return 0u;
}

// 0x2000A FTL_GetCurrentDevice()
uint32_t KRNL_FTL_GetCurrentDevice(SystemServiceArguments *) {
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  return static_cast<uint32_t>(g_ftl.currentDevice);
}

// 0x2000B FTL_ChangeDriver(uint16_t dev)
uint32_t KRNL_FTL_ChangeDriver(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);
  g_ftl.currentDevice = dev;
  return 0u;
}

// 0x2000C FTL_Remove(uint32_t dev)
uint32_t KRNL_FTL_Remove(SystemServiceArguments *args) {
  uint32_t dev = args->r0;
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev < kFtlMaxDevices && dev != 0u) {
    g_ftl.devs[dev].present = false;
    g_ftl.devs[dev].sizeBytes = 0;
    g_ftl.devs[dev].storage.clear();
    if (g_ftl.currentDevice == dev)
      g_ftl.currentDevice = 0u;
  }
  return 0u;
}

// 0x2000D FTL_ReadSector(uint32_t lba, void *buf, uint32_t count)
uint32_t KRNL_FTL_ReadSector(SystemServiceArguments *args) {
  uint32_t lba = args->r0;
  uint8_t *buf = args->r1 ? __GET(uint8_t *, args->r1) : nullptr;
  uint32_t count = args->r2;
  if (count == 0u)
    return 0u;
  if (!buf)
    return static_cast<uint32_t>(-1);

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  uint16_t dev = g_ftl.currentDevice;
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);

  uint64_t totalSectors = g_ftl.devs[dev].sizeBytes / kFtlSectorSize;
  if (static_cast<uint64_t>(lba) + count > totalSectors)
    return static_cast<uint32_t>(-1);

  size_t len = static_cast<size_t>(count) * kFtlSectorSize;
  const auto &storage = g_ftl.devs[dev].storage;
  if (!storage.empty()) {
    size_t off = static_cast<size_t>(lba) * kFtlSectorSize;
    if (off + len <= storage.size()) {
      std::memcpy(buf, storage.data() + off, len);
      return 0u;
    }
  }
  std::memset(buf, 0, len);
  return 0u;
}

// 0x2000E FTL_CreateRamDisk(uint32_t sizeBytes) -> ramdisk dev ID (5) or -1
uint32_t KRNL_FTL_CreateRamDisk(SystemServiceArguments *args) {
  uint32_t sizeBytes = args->r0;
  if (sizeBytes == 0u || sizeBytes > 64u * 1024u * 1024u)
    return static_cast<uint32_t>(-1);

  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  auto &rd = g_ftl.devs[kRamDiskDevId];
  rd.storage.assign(sizeBytes, 0);
  rd.sizeBytes = sizeBytes;
  rd.present = true;
  rd.writeProtected = false;
  return kRamDiskDevId;
}

// 0x2000F FTL_DestroyRamDisk()
uint32_t KRNL_FTL_DestroyRamDisk(SystemServiceArguments *) {
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  auto &rd = g_ftl.devs[kRamDiskDevId];
  rd.present = false;
  rd.sizeBytes = 0;
  std::vector<uint8_t>().swap(rd.storage);
  if (g_ftl.currentDevice == kRamDiskDevId)
    g_ftl.currentDevice = 0u;
  return 0u;
}

// 0x20010 FTL_CheckWP() -> 0 if writable, -1 if write-protected
uint32_t KRNL_FTL_CheckWP(SystemServiceArguments *) {
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  uint16_t dev = g_ftl.currentDevice;
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return 0u;
  return g_ftl.devs[dev].writeProtected ? static_cast<uint32_t>(-1) : 0u;
}

// 0x20011 FTL_CheckExist(uint16_t dev) -> 0 if exists, -1 if not present
uint32_t KRNL_FTL_CheckExist(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);
  return 0u;
}

// 0x20012 InitSmartMediaInfo(uint16_t dev) -> 0 on success, -1 on failure
uint32_t KRNL_InitSmartMediaInfo(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);
  return 0u;
}

// 0x20013 FormatSmartMedia(uint16_t dev, uint32_t fsType) -> 0 on success, -1 on error
uint32_t KRNL_FormatSmartMedia(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present ||
      g_ftl.devs[dev].writeProtected)
    return static_cast<uint32_t>(-1);
  if (!g_ftl.devs[dev].storage.empty())
    std::fill(g_ftl.devs[dev].storage.begin(), g_ftl.devs[dev].storage.end(),
              0u);
  return 0u;
}

// 0x20014 UpdateDiskState(uint16_t dev) -> 0 on success, -1 on failure
uint32_t KRNL_UpdateDiskState(SystemServiceArguments *args) {
  uint16_t dev = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  std::lock_guard lk(g_ftl.mtx);
  g_ftl.ensureInit();
  if (dev >= kFtlMaxDevices || !g_ftl.devs[dev].present)
    return static_cast<uint32_t>(-1);
  return 0u;
}

// ================================================================
//  RTC Alarm & Pen Input (0x20016, 0x20017)
// ================================================================

// 0x20016 SetAlarmTime(const uint16_t *hourMin) -> 1 on success, 0 on error
uint32_t KRNL_SetAlarmTime(SystemServiceArguments *args) {
  const uint16_t *hm = args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  if (!hm)
    return 0u;

  uint16_t inHour = hm[0];
  uint16_t inMinute = hm[1];

  auto now = std::chrono::system_clock::now();
  if (inHour >= 24u) {
    now += std::chrono::hours(24u * (inHour / 24u));
  }
  std::time_t tt = std::chrono::system_clock::to_time_t(now);
  std::tm parts{};
#ifdef _WIN32
  localtime_s(&parts, &tt);
#else
  localtime_r(&tt, &parts);
#endif

  std::lock_guard lk(g_alarm_mtx);
  g_alarm_setting.year = static_cast<uint16_t>(parts.tm_year + 1900);
  g_alarm_setting.month = static_cast<uint16_t>(parts.tm_mon + 1);
  g_alarm_setting.day = static_cast<uint16_t>(parts.tm_mday);
  g_alarm_setting.hour = static_cast<uint16_t>(inHour % 24u);
  g_alarm_setting.minute = static_cast<uint16_t>(inMinute % 60u);
  g_alarm_setting.armed = true;
  return 1u;
}

// 0x20017 ScanPenPosition(int16_t *px, int16_t *py) -> -1 while pen down, 0 otherwise
uint32_t KRNL_ScanPenPosition(SystemServiceArguments *args) {
  int16_t *px = args->r0 ? __GET(int16_t *, args->r0) : nullptr;
  int16_t *py = args->r1 ? __GET(int16_t *, args->r1) : nullptr;

  uint32_t ret = 0u;
  std::lock_guard lk(g_pen_mtx);
  if (g_pen_event_scratch_vp == 0) {
    sMemoryManager->DyanmicAlloc(&g_pen_event_scratch_vp,
                                 sizeof(ui_event_prime_s));
  }
  if (g_pen_event_scratch_vp != 0) {
    SystemServiceArguments testArgs{};
    testArgs.r0 = g_pen_event_scratch_vp;
    if (TestKeyEvent(&testArgs) != 0u) {
      const auto *evt = __GET(const ui_event_prime_s *, g_pen_event_scratch_vp);
      if (evt && evt->event_type == UI_EVENT_TYPE_TOUCH) {
        const auto &tp = evt->multipress_events[0];
        if (tp.status == UI_EVENT_TYPE_TOUCH_BEGIN ||
            tp.status == UI_EVENT_TYPE_TOUCH_MOVE) {
          g_last_pen_x = static_cast<int16_t>(tp.touch_x);
          g_last_pen_y = static_cast<int16_t>(tp.touch_y);
          ret = static_cast<uint32_t>(-1);
        } else if (tp.status == UI_EVENT_TYPE_TOUCH_END) {
          g_last_pen_x = static_cast<int16_t>(tp.touch_x);
          g_last_pen_y = static_cast<int16_t>(tp.touch_y);
          ret = 0u;
        }
      }
    }
  }
  if (px)
    *px = g_last_pen_x;
  if (py)
    *py = g_last_pen_y;
  return ret;
}

// ================================================================
//  Master ROM / Checksum (0x20018, 0x20019)
// ================================================================

// 0x20018 GetMROMSetVer(void *out100)
uint32_t KRNL_GetMROMSetVer(SystemServiceArguments *args) {
  uint8_t *out = args->r0 ? __GET(uint8_t *, args->r0) : nullptr;
  if (!out)
    return static_cast<uint32_t>(-1);

  std::memset(out, 0, 100);
  std::string path = FindMasterDatPath();
  if (!path.empty()) {
    if (FILE *fp = std::fopen(path.c_str(), "rb")) {
      size_t n = std::fread(out, 1, 100, fp);
      std::fclose(fp);
      if (n == 100) {
        WriteLe32(out + 96, 0u);
        return 0u;
      }
    }
  }

  // Fallback to PRIME_MASTER.DAT header from firmware
  static constexpr char kDatName[] = "EA656XXX.DAT";
  static constexpr char kDatVer[] = "V0.048.635";
  std::memcpy(out + 0x00, kDatName, sizeof(kDatName));
  std::memcpy(out + 0x10, kDatVer, sizeof(kDatVer));
  WriteLe32(out + 0x30, 0x00400000u);
  WriteLe32(out + 0x38, 0x00400000u);
  WriteLe32(out + 0x40, 0x00400000u);
  WriteLe32(out + 0x60, 0u);
  return 0u;
}

// 0x20019 DataRomCheckSum(uint32_t offLo, uint32_t offHi, uint32_t len) -> 16-bit sum
uint32_t KRNL_DataRomCheckSum(SystemServiceArguments *args) {
  uint64_t offset =
      static_cast<uint64_t>(args->r0) | (static_cast<uint64_t>(args->r1) << 32);
  uint32_t len = args->r2;
  if (len == 0u)
    return 0u;

  std::string path = FindMasterDatPath();
  if (path.empty())
    return 0u;

  FILE *fp = std::fopen(path.c_str(), "rb");
  if (!fp)
    return 0u;

#ifdef _WIN32
  _fseeki64(fp, static_cast<long long>(offset), SEEK_SET);
#else
  fseeko(fp, static_cast<off_t>(offset), SEEK_SET);
#endif

  uint32_t sum = 0u;
  std::array<uint8_t, 4096> chunk{};
  uint32_t remaining = len;
  while (remaining > 0u) {
    size_t toRead = std::min<size_t>(remaining, chunk.size());
    size_t n = std::fread(chunk.data(), 1, toRead, fp);
    if (n == 0u)
      break;
    for (size_t i = 0; i < n; ++i)
      sum = (sum + chunk[i]) & 0xFFFFu;
    remaining -= static_cast<uint32_t>(n);
  }
  std::fclose(fp);
  return sum & 0xFFFFu;
}

// ================================================================
//  Battery & LCD Hardware Control (0x2001A–0x2001D, 0x20022)
// ================================================================

#pragma pack(push, 1)
struct BatteryValueInfo {
  float voltage;       // +0x00
  uint16_t mode;       // +0x04
  int16_t adcValue;    // +0x06
  uint16_t reserved08; // +0x08
  uint16_t level;      // +0x0A (0..4, or 0xFFFF low)
  uint8_t present;     // +0x0C (1)
  uint8_t batteryType; // +0x0D (4 = Li-ion)
  uint8_t chargeState; // +0x0E (1 = AC/charged, 2 = charging)
  uint8_t reserved0F;  // +0x0F
};
#pragma pack(pop)

static_assert(sizeof(BatteryValueInfo) == 16,
              "BatteryValueInfo must be 16 bytes");

// 0x2001A GetBatteryValue(uint16_t mode, BatteryValueInfo *info) -> adcValue
uint32_t KRNL_GetBatteryValue(SystemServiceArguments *args) {
  uint16_t mode = static_cast<uint16_t>(args->r0 & 0xFFFFu);
  BatteryValueInfo *info =
      args->r1 ? __GET(BatteryValueInfo *, args->r1) : nullptr;
  constexpr int16_t kFullAdc = 930; // 0x03A2
  constexpr float kFullVoltage = static_cast<float>(kFullAdc) * 0.004556f;
  if (info) {
    info->voltage = kFullVoltage;
    info->mode = mode;
    info->adcValue = kFullAdc;
    info->reserved08 = 0u;
    info->level = 4u;
    info->present = 1u;
    info->batteryType = 4u; // Li-ion
    info->chargeState = 1u; // AC / full
    info->reserved0F = 0u;
  }
  return static_cast<uint32_t>(static_cast<int32_t>(kFullAdc));
}

// 0x2001B InitLCDFreq()
uint32_t KRNL_InitLCDFreq(SystemServiceArguments *) {
  uint16_t freq = 55u;
  {
    std::lock_guard lk(g_tad_mtx);
    EnsureTadInitializedLocked();
    uint16_t tadFreq = ReadLe16(g_tad_buf.data() + 0x26);
    if (tadFreq >= 40u && tadFreq <= 80u)
      freq = 55u; // ROM 0x3000C01C sets hardware to 55Hz regardless
  }
  g_lcd_freq_hz.store(freq);
  return 0u;
}

// 0x2001C InitLCDContrast() -> previous contrast
uint32_t KRNL_InitLCDContrast(SystemServiceArguments *args) {
  int32_t contrast = 12;
  {
    std::lock_guard lk(g_tad_mtx);
    EnsureTadInitializedLocked();
    int16_t tadContrast =
        static_cast<int16_t>(ReadLe16(g_tad_buf.data() + 0xC8));
    if (tadContrast > 0 && tadContrast <= 15)
      contrast = tadContrast;
  }
  SystemServiceArguments setArgs = *args;
  setArgs.r0 = static_cast<uint32_t>(contrast);
  return SetLCDContrast(&setArgs);
}

// 0x2001D GetLCDContrastRange(int16_t *maxVal, int16_t *minVal)
uint32_t KRNL_GetLCDContrastRange(SystemServiceArguments *args) {
  if (auto *pMax = args->r0 ? __GET(int16_t *, args->r0) : nullptr)
    *pMax = 15;
  if (auto *pMin = args->r1 ? __GET(int16_t *, args->r1) : nullptr)
    *pMin = 0;
  return args->r0;
}

// 0x20022 GetActiveVRamAddress() -> guest VirtPtr of active LCD_MAGIC / VRam descriptor
uint32_t KRNL_GetActiveVRamAddress(SystemServiceArguments *) {
  LCD *lcd = sLCDHandler->GetActiveLCD();
  if (!lcd)
    return 0u;
  if (lcd->LCDMagicPtr)
    return static_cast<VirtPtr>(reinterpret_cast<uintptr_t>(lcd->LCDMagicPtr));
  return __ADDR(&lcd->LcdMagic);
}

// ================================================================
//  Numeric / Input Year Stubs (0x20023, 0x20026, 0x20027)
// ================================================================

// 0x20023 Number45Rule() -> ROM 0x3007B5AC loads {r0, r1} = {0, 0}
uint32_t KRNL_Number45Rule(SystemServiceArguments *) { return 0u; }

// 0x20026 GetInputYear() -> ROM 0x3007B5C4 loads {r0, r1} = {0, 0}
uint32_t KRNL_GetInputYear(SystemServiceArguments *) { return 0u; }

// 0x20027 SetInputYear() -> ROM 0x3007B5D0 loads {r0, r1} = {0, 0}
uint32_t KRNL_SetInputYear(SystemServiceArguments *) { return 0u; }

// ================================================================
//  Extended GDI (0x20051, 0x20052)
// ================================================================

// 0x20051 FillTransRect(x0, y0, x1, y1, color, alpha)
uint32_t KRNL_FillTransRect(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  int32_t alpha =
      static_cast<int16_t>(*__GET(uint32_t *, args->sp + 12) & 0xFFFFu);

  if (x0 > x1 || y0 > y1)
    return 0u;

  x0 = std::max(0, x0);
  y0 = std::max(0, y0);
  x1 = std::min(kLcdWidth - 1, x1);
  y1 = std::min(kLcdHeight - 1, y1);
  if (x0 > x1 || y0 > y1)
    return 0u;

  uint32_t *fb = GetActiveFb();
  if (!fb)
    return 0u;

  const uint8_t sr = static_cast<uint8_t>(color & 0xFFu);
  const uint8_t sg = static_cast<uint8_t>((color >> 8) & 0xFFu);
  const uint8_t sb = static_cast<uint8_t>((color >> 16) & 0xFFu);

  for (int y = y0; y <= y1; ++y) {
    uint32_t *row = fb + y * kLcdWidth;
    for (int x = x0; x <= x1; ++x) {
      uint32_t d = row[x];
      uint8_t dr = static_cast<uint8_t>(d & 0xFFu);
      uint8_t dg = static_cast<uint8_t>((d >> 8) & 0xFFu);
      uint8_t db = static_cast<uint8_t>((d >> 16) & 0xFFu);
      uint8_t nr =
          static_cast<uint8_t>(dr + (((static_cast<int32_t>(sr) - dr) * alpha) >> 8));
      uint8_t ng =
          static_cast<uint8_t>(dg + (((static_cast<int32_t>(sg) - dg) * alpha) >> 8));
      uint8_t nb =
          static_cast<uint8_t>(db + (((static_cast<int32_t>(sb) - db) * alpha) >> 8));
      row[x] = 0xFF000000u | (static_cast<uint32_t>(nb) << 16) |
               (static_cast<uint32_t>(ng) << 8) | static_cast<uint32_t>(nr);
    }
  }
  return 0u;
}

// 0x20052 FloodFillWithRegion(x, y, xMin, yMin, xMax, yMax, targetColor, mode)
uint32_t KRNL_FloodFillWithRegion(SystemServiceArguments *args) {
  int sx = static_cast<int16_t>(args->r0);
  int sy = static_cast<int16_t>(args->r1);
  int xMin = static_cast<int16_t>(args->r2);
  int yMin = static_cast<int16_t>(args->r3);
  int xMax = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 8));
  int yMax = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 12));
  uint32_t targetColor = *__GET(uint32_t *, args->sp + 16) & 0x00FFFFFFu;
  uint32_t mode = *__GET(uint32_t *, args->sp + 20);

  xMin = std::max(0, xMin);
  yMin = std::max(0, yMin);
  xMax = std::min(kLcdWidth - 1, xMax);
  yMax = std::min(kLcdHeight - 1, yMax);
  if (xMin > xMax || yMin > yMax)
    return 0u;
  if (sx < xMin || sx > xMax || sy < yMin || sy > yMax)
    return 0u;

  uint32_t *fb = GetActiveFb();
  if (!fb)
    return 0u;

  uint32_t fillRgb = 0u;
  uint32_t boundaryOrSeedRgb = 0u;
  if (mode == 0u) {
    fillRgb = rgbGetColor(args) & 0x00FFFFFFu;
    boundaryOrSeedRgb = targetColor;
    uint32_t startRgb = fb[sy * kLcdWidth + sx] & 0x00FFFFFFu;
    if (startRgb == boundaryOrSeedRgb || startRgb == fillRgb)
      return 0u;
  } else if (mode == 1u) {
    fillRgb = targetColor;
    boundaryOrSeedRgb = fb[sy * kLcdWidth + sx] & 0x00FFFFFFu;
    if (boundaryOrSeedRgb == fillRgb)
      return 0u;
  } else {
    return 0u;
  }

  const uint32_t fillPx = 0xFF000000u | fillRgb;
  auto canFill = [&](int x, int y) -> bool {
    uint32_t rgb = fb[y * kLcdWidth + x] & 0x00FFFFFFu;
    if (mode == 0u)
      return rgb != boundaryOrSeedRgb && rgb != fillRgb;
    return rgb == boundaryOrSeedRgb;
  };

  std::vector<std::pair<int16_t, int16_t>> stack;
  stack.reserve(256);
  stack.emplace_back(static_cast<int16_t>(sx), static_cast<int16_t>(sy));

  while (!stack.empty()) {
    auto [cx, cy] = stack.back();
    stack.pop_back();
    if (!canFill(cx, cy))
      continue;

    int lx = cx;
    while (lx > xMin && canFill(lx - 1, cy))
      --lx;
    int rx = cx;
    while (rx < xMax && canFill(rx + 1, cy))
      ++rx;

    for (int x = lx; x <= rx; ++x)
      fb[cy * kLcdWidth + x] = fillPx;

    auto scanNeighborRow = [&](int ny) {
      if (ny < yMin || ny > yMax)
        return;
      bool inSpan = false;
      for (int x = lx; x <= rx; ++x) {
        if (canFill(x, ny)) {
          if (!inSpan) {
            stack.emplace_back(static_cast<int16_t>(x),
                               static_cast<int16_t>(ny));
            inSpan = true;
          }
        } else {
          inSpan = false;
        }
      }
    };
    scanNeighborRow(cy - 1);
    scanNeighborRow(cy + 1);
  }
  return 0u;
}

// ================================================================
//  Raw NAND Flash Interface (0x20057, 0x20058, 0x20067)
// ================================================================

#pragma pack(push, 1)
struct NandParams {
  uint16_t structSize;    // +0x00 (must be 68)
  uint16_t idLen;         // +0x02
  uint8_t id[8];          // +0x04
  uint32_t sizeMB;        // +0x0C
  uint32_t blockSize;     // +0x10
  uint32_t pageSize;      // +0x14
  uint32_t oobSize;       // +0x18
  uint32_t pageShift;     // +0x1C
  char name[32];          // +0x20
  uint32_t isMlc;         // +0x40
};
#pragma pack(pop)

static_assert(sizeof(NandParams) == 68, "NandParams must be 68 bytes");

// 0x20057 nand_get_params(int chipIdx, NandParams *out) -> 0 on success, -1 on error
uint32_t KRNL_nand_get_params(SystemServiceArguments *args) {
  int32_t chipIdx = static_cast<int32_t>(args->r0);
  NandParams *out = args->r1 ? __GET(NandParams *, args->r1) : nullptr;
  if (chipIdx != 0 || !out || out->structSize != sizeof(NandParams))
    return static_cast<uint32_t>(-1);

  std::memset(out, 0, sizeof(NandParams));
  out->structSize = sizeof(NandParams);
  out->idLen = 5u;
  out->id[0] = 0xECu; // Samsung K9F1G08U0B 128MB SLC
  out->id[1] = 0xF1u;
  out->id[2] = 0x00u;
  out->id[3] = 0x95u;
  out->id[4] = 0x40u;
  out->sizeMB = 128u;
  out->blockSize = 131072u; // 128 KB
  out->pageSize = 2048u;
  out->oobSize = 64u;
  out->pageShift = 11u;
  std::snprintf(out->name, sizeof(out->name), "MXIC MX30LF1208AA");
  out->isMlc = 0u;
  return 0u;
}

// 0x20058 nand_read_page(int chipIdx, uint32_t pageAddr, void *buf, uint32_t count, uint32_t flags)
uint32_t KRNL_nand_read_page(SystemServiceArguments *args) {
  int32_t chipIdx = static_cast<int32_t>(args->r0);
  uint8_t *buf = args->r2 ? __GET(uint8_t *, args->r2) : nullptr;
  uint32_t count = args->r3;
  if (chipIdx != 0 || !buf)
    return static_cast<uint32_t>(-1);
  if (count > 0u)
    std::memset(buf, 0xFF, static_cast<size_t>(count) * 2048u);
  return 0u;
}

// 0x20067 nand_is_bad_block(int chipIdx, uint32_t blockIdx, uint32_t flags) -> 0 good, 1 bad
uint32_t KRNL_nand_is_bad_block(SystemServiceArguments *args) {
  int32_t chipIdx = static_cast<int32_t>(args->r0);
  uint32_t blockIdx = args->r1;
  if (chipIdx != 0 || blockIdx >= 1024u)
    return 1u;
  return 0u;
}

// ================================================================
//  MultiLanguage / Memory / Reset (0x20062, 0x20063, 0x20066)
// ================================================================

// 0x20062 GetNextMultiLanguage() -> next valid language ID
uint32_t KRNL_GetNextMultiLanguage(SystemServiceArguments *) {
  std::lock_guard lk(g_multilang_mtx);
  g_multilang_idx = (g_multilang_idx + 1u) % kSupportedLangIds.size();
  return static_cast<uint32_t>(kSupportedLangIds[g_multilang_idx]);
}

// 0x20063 GetFreeMemory() -> free bytes in dynamic heap
uint32_t KRNL_GetFreeMemory(SystemServiceArguments *) {
  size_t used = sMemoryManager->HeapAllocCount.load();
  size_t freeBytes =
      (MEM_DYNAMIC_HEAP_SIZE > used) ? (MEM_DYNAMIC_HEAP_SIZE - used) : 0u;
  return static_cast<uint32_t>(std::min<size_t>(freeBytes, 0xFFFFFFFFu));
}

// 0x20066 ResetSystem() -> power off / terminate emulation
uint32_t KRNL_ResetSystem(SystemServiceArguments *args) {
  return SysPowerOff(args);
}
