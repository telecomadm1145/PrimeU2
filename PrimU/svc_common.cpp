#include "svc_common.h"

#include <cerrno>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

// ================================================================
//  VMPath 实现
// ================================================================

static std::array<std::string, 26> g_cwds;
static char g_currentDrive = 'A';
static std::once_flag g_init_flag;

#ifdef _WIN32
std::string VMPath::native(const std::string &hostPath) { return hostPath; }
std::string VMPath::joinHost(const std::string &dir, const std::string &name) {
  return dir + "\\" + name;
}
#else
static bool EqualsNoCaseAscii(const std::string &a, const std::string &b) {
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i]))
      return false;
  return true;
}

std::string VMPath::native(const std::string &hostPath) {
  std::string s = hostPath;
  std::replace(s.begin(), s.end(), '\\', '/');
  if (s.empty())
    return s;
  // Walk component by component; keep the first component that matches
  // exactly, otherwise pick a case-insensitive match from the directory.
  fs::path cur = (s[0] == '/') ? fs::path("/") : fs::path();
  std::error_code ec;
  size_t pos = (s[0] == '/') ? 1 : 0;
  bool resolving = true;
  while (pos <= s.size()) {
    size_t next = s.find('/', pos);
    std::string comp =
        s.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
    if (!comp.empty()) {
      fs::path cand = cur / comp;
      if (resolving && comp != "." && comp != ".." && !fs::exists(cand, ec)) {
        bool found = false;
        fs::path dir = cur.empty() ? fs::path(".") : cur;
        for (const auto &e : fs::directory_iterator(dir, ec)) {
          if (EqualsNoCaseAscii(e.path().filename().string(), comp)) {
            cand = cur / e.path().filename();
            found = true;
            break;
          }
        }
        if (!found)
          resolving = false; // the rest does not exist yet (e.g. a new file)
      }
      cur = cand;
    }
    if (next == std::string::npos)
      break;
    pos = next + 1;
  }
  std::string out = cur.string();
  if (!s.empty() && s.back() == '/' && (out.empty() || out.back() != '/'))
    out.push_back('/');
  return out;
}

std::string VMPath::joinHost(const std::string &dir, const std::string &name) {
  return native(dir + "/" + name);
}
#endif

void VMPath::init() {
  std::call_once(g_init_flag, []() {
    for (int i = 0; i < 26; ++i) {
      std::string root = "prime_data\\";
      root.push_back(static_cast<char>('A' + i));
      root += "\\";
      g_cwds[i] = root;
      try {
        if (i == 0 || i == 2)
          fs::create_directories(native(root));
      } catch (...) {
      }
    }
  });
}

std::string VMPath::normalize_slashes(std::string s) {
  std::replace(s.begin(), s.end(), '/', '\\');
  std::string out;
  bool lastWasSlash = false;
  for (char c : s) {
    bool isSlash = (c == '\\');
    if (isSlash) {
      if (!lastWasSlash)
        out.push_back('\\');
    } else
      out.push_back(c);
    lastWasSlash = isSlash;
  }
  return out;
}

// Host wide strings are UTF-16 on Windows and UTF-32 elsewhere.
#ifdef _WIN32
using HostWideCodecvt = std::codecvt_utf8_utf16<wchar_t>;
#else
using HostWideCodecvt = std::codecvt_utf8<wchar_t>;
#endif

std::string VMPath::wstr_to_utf8(const std::wstring &w) {
  std::wstring_convert<HostWideCodecvt, wchar_t> conv;
  return conv.to_bytes(w);
}

std::wstring VMPath::utf8_to_wstr(const std::string &s) {
  std::wstring_convert<HostWideCodecvt, wchar_t> conv;
  return conv.from_bytes(s);
}

std::string VMPath::toHost(const char *vmPath) {
  init();

  if (!vmPath) {
    return native(normalize_slashes(g_cwds[g_currentDrive - 'A']));
  }

  std::string s(vmPath);
  // trim
  while (!s.empty() && isspace((unsigned char)s.front()))
    s.erase(s.begin());
  while (!s.empty() && isspace((unsigned char)s.back()))
    s.pop_back();
  if (!s.empty() && (s.front() == '"' || s.front() == '\''))
    s.erase(s.begin());
  if (!s.empty() && (s.back() == '"' || s.back() == '\''))
    s.pop_back();

  // "X:\..." or "X:/..."
  if (s.size() >= 2 && s[1] == ':') {
    char drive = static_cast<char>(std::toupper((unsigned char)s[0]));
    std::string rest = s.substr(2);
    if (!rest.empty() && (rest[0] == '\\' || rest[0] == '/'))
      rest.erase(rest.begin());
    return native(
        normalize_slashes(std::string("prime_data\\") + drive + "\\" + rest));
  }

  // absolute path starting with '\' or '/'
  if (!s.empty() && (s[0] == '\\' || s[0] == '/')) {
    std::string rest = s;
    while (!rest.empty() && (rest[0] == '\\' || rest[0] == '/'))
      rest.erase(rest.begin());
    return native(normalize_slashes(g_cwds[g_currentDrive - 'A'] + rest));
  }

  // relative path
  std::string base = g_cwds[g_currentDrive - 'A'];
  std::string out = base + s;
  try {
    // lexically_normal only understands '\\' on Windows, so normalise in the
    // native form.
    fs::path p(native(normalize_slashes(out)));
    p = p.lexically_normal();
    return native(normalize_slashes(p.string()));
  } catch (...) {
    return native(normalize_slashes(out));
  }
}

std::wstring VMPath::toHostW(const gwchar *vmPath) {
  if (!vmPath)
    return utf8_to_wstr(toHost(nullptr));
  return utf8_to_wstr(toHost(wstr_to_utf8(gw_to_host(vmPath)).c_str()));
}

std::string VMPath::toVM(const char *hostPath) {
  init();

  if (!hostPath) {
    return std::string(1, g_currentDrive) + ":\\";
  }

  // Accept both the internal '\\' form and native paths from toHost().
  std::string s = normalize_slashes(hostPath);
  std::string lower = s;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return (char)std::tolower(c); });

  const std::string prefix = normalize_slashes("prime_data\\");
  if (lower.size() > prefix.size() &&
      lower.compare(0, prefix.size(), prefix) == 0) {
    char drive = (char)std::toupper((unsigned char)lower[prefix.size()]);
    size_t pos = prefix.size() + 1;
    if (pos < lower.size() && (lower[pos] == '\\' || lower[pos] == '/')) {
      pos++;
    }
    std::string rest = s.substr(pos);
    return std::string(1, drive) + ":\\" + rest;
  }

  for (int i = 0; i < 26; ++i) {
    std::string cwdPrefix = normalize_slashes(g_cwds[i]);
    std::string lowerPrefix = cwdPrefix;
    std::transform(lowerPrefix.begin(), lowerPrefix.end(), lowerPrefix.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });

    if (lower.size() >= lowerPrefix.size() &&
        lower.compare(0, lowerPrefix.size(), lowerPrefix) == 0) {
      std::string rest = s.substr(cwdPrefix.size());
      char drive = (char)('A' + i);
      return std::string(1, drive) + ":\\" + rest;
    }
  }

  return "";
}

bool VMPath::chdir(const std::string &vmDirSpec) {
  init();

  std::string s = vmDirSpec;
  // trim
  while (!s.empty() && isspace((unsigned char)s.front()))
    s.erase(s.begin());
  while (!s.empty() && isspace((unsigned char)s.back()))
    s.pop_back();
  if (s.empty())
    return false;

  // "X:" only — switch drive
  if (s.size() >= 1 && s.size() <= 2 && s[1] == ':') {
    g_currentDrive = static_cast<char>(std::toupper((unsigned char)s[0]));
    return true;
  }

  auto applyPath = [](const std::string &mapped, char drive) -> bool {
    try {
      fs::path p(native(normalize_slashes(mapped)));
      p = p.lexically_normal();
      fs::create_directories(p);
      std::string pstr = normalize_slashes(p.string());
      g_cwds[drive - 'A'] =
          normalize_slashes(pstr) + ((pstr.back() == '\\') ? "" : "\\");
      g_currentDrive = drive;
      return true;
    } catch (...) {
      return false;
    }
  };

  // "X:\something" or "X:relative"
  if (s.size() >= 2 && s[1] == ':') {
    char drive = static_cast<char>(std::toupper((unsigned char)s[0]));
    std::string rest = s.substr(2);
    if (!rest.empty() && (rest[0] == '\\' || rest[0] == '/'))
      rest.erase(rest.begin());
    return applyPath(std::string("prime_data\\") + drive + "\\" + rest, drive);
  }

  // Absolute path starting with '\'
  if (!s.empty() && (s[0] == '\\' || s[0] == '/')) {
    std::string rest = s;
    while (!rest.empty() && (rest[0] == '\\' || rest[0] == '/'))
      rest.erase(rest.begin());
    return applyPath(g_cwds[g_currentDrive - 'A'] + rest, g_currentDrive);
  }

  // Relative path
  return applyPath(g_cwds[g_currentDrive - 'A'] + s, g_currentDrive);
}

bool VMPath::mkdir(const std::string &hostPath) {
  try {
    fs::path p(hostPath);
    if (!fs::exists(p))
      fs::create_directories(p);
    return true;
  } catch (...) {
    return false;
  }
}

bool VMPath::rmdir(const std::string &hostPath) {
  try {
    std::error_code ec;
    return fs::remove(fs::path(hostPath), ec) && !ec;
  } catch (...) {
    return false;
  }
}

bool VMPath::ensureParentDirs(const std::wstring &hostPath) {
  try {
    fs::path parent = fs::path(hostPath).parent_path();
    if (!parent.empty() && !fs::exists(parent))
      fs::create_directories(parent);
    return true;
  } catch (...) {
    return false;
  }
}

bool VMPath::ensureParentDirs(const std::string &hostPath) {
  return ensureParentDirs(utf8_to_wstr(hostPath));
}

char VMPath::getCurrentDrive() {
  init();
  return g_currentDrive;
}

bool VMPath::isDriveAvailable(char drive) {
  init();
  char d = static_cast<char>(std::toupper(static_cast<unsigned char>(drive)));
  if (d < 'A' || d > 'Z')
    return false;
  std::error_code ec;
  std::string root = native(std::string("prime_data\\") + d);
  return fs::is_directory(fs::path(root), ec);
}

bool VMPath::setCurrentDrive(char drive) {
  init();
  char d = static_cast<char>(std::toupper(static_cast<unsigned char>(drive)));
  if (!isDriveAvailable(d))
    return false;
  g_currentDrive = d;
  return true;
}

std::string VMPath::getCurDir(char drive) {
  init();
  char d = static_cast<char>(std::toupper(static_cast<unsigned char>(drive)));
  if (d < 'A' || d > 'Z')
    return "";
  std::string vm = toVM(g_cwds[d - 'A'].c_str());
  if (vm.empty())
    vm = std::string(1, d) + ":\\";
  while (vm.size() > 3 && (vm.back() == '\\' || vm.back() == '/'))
    vm.pop_back();
  return vm;
}

// ================================================================
//  VFileSystem 实现
// ================================================================

VFileSystem &VFileSystem::instance() {
  static VFileSystem inst;
  return inst;
}

uint32_t VFileSystem::open(const char *vmPath, const char *mode) {
  VMPath::init();

  const char *vmname = vmPath;
  if (!vmname)
    return 0;

  std::wstring hostPath = VMPath::utf8_to_wstr(VMPath::toHost(vmname));
  std::wstring wMode = mode ? VMPath::utf8_to_wstr(mode) : std::wstring(L"rb");

  printf("    +VM name: %s\n    +flags: %s\n    +Mapped host path: %ls\n",
         vmname, mode ? mode : "(null)", hostPath.c_str());

  // 如果是写模式，确保目录存在
  if (wMode.find('w') != std::wstring::npos ||
      wMode.find('a') != std::wstring::npos ||
      wMode.find('x') != std::wstring::npos) {
    VMPath::ensureParentDirs(hostPath);
  }

  FILE *f = _wfopen(hostPath.c_str(), wMode.c_str());
  if (!f) {
    printf("    _OpenFile: fopen failed for %s\n", VMPath::wstr_to_utf8(hostPath).c_str());
    return 0;
  }

  std::lock_guard lk(m_mtx);
  uint32_t handle = m_next++;
  m_files[handle] = VFile{f, hostPath, wMode};
  return handle;
}

uint32_t VFileSystem::openW(const gwchar *vmPath, const gwchar *mode) {
  VMPath::init();

  if (!vmPath)
    return 0;

  std::wstring hostPath = VMPath::toHostW(vmPath);
  std::wstring wMode = mode ? gw_to_host(mode) : std::wstring(L"rb");

  printf("    +__wfopen VM name: %s\n    +flags: %s\n    +Mapped host "
         "path: %s\n",
         VMPath::wstr_to_utf8(gw_to_host(vmPath)).c_str(),
         mode ? VMPath::wstr_to_utf8(wMode).c_str() : "(null)",
         VMPath::wstr_to_utf8(hostPath).c_str());

  if (wMode.find('w') != std::wstring::npos ||
      wMode.find('a') != std::wstring::npos) {
    VMPath::ensureParentDirs(hostPath);
  }

  FILE *f = _wfopen(hostPath.c_str(), wMode.c_str());
  if (!f)
    return 0;

  std::lock_guard lk(m_mtx);
  uint32_t handle = m_next++;
  m_files[handle] = VFile{f, hostPath, wMode};
  return handle;
}

uint32_t VFileSystem::close(uint32_t handle) {
  if (handle == 0)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end())
    return 0;

  if (it->second.fp) {
    fclose(it->second.fp);
    it->second.fp = nullptr;
  }
  return 1;
}

uint32_t VFileSystem::filesize(uint32_t handle) {
  if (handle == 0)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return 0;

  FILE *f = it->second.fp;
#if defined(_WIN32)
  __int64 cur = _ftelli64(f);
  if (cur == -1)
    return 0;
  if (_fseeki64(f, 0, SEEK_END) != 0) {
    _fseeki64(f, cur, SEEK_SET);
    return 0;
  }
  __int64 size = _ftelli64(f);
  _fseeki64(f, cur, SEEK_SET);
  if (size == -1)
    return 0;
  if (size > UINT32_MAX)
    return UINT32_MAX;
  return static_cast<uint32_t>(size);
#else
  long cur = ftell(f);
  if (cur == -1L)
    return 0;
  if (fseek(f, 0, SEEK_END) != 0) {
    fseek(f, cur, SEEK_SET);
    return 0;
  }
  long size = ftell(f);
  fseek(f, cur, SEEK_SET);
  if (size == -1L)
    return 0;
  return static_cast<uint32_t>(size);
#endif
}

uint32_t VFileSystem::seek(uint32_t handle, size_t offset, int whence) {
  if (handle == 0)
    return (uint32_t)-1;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return (uint32_t)-1;

  
  return _fseeki64(it->second.fp, (long long)offset, whence);
}

uint32_t VFileSystem::tell(uint32_t handle) {
  if (handle == 0)
    return (uint32_t)-1;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return (uint32_t)-1;

  return (uint32_t)ftell(it->second.fp);
}

size_t VFileSystem::read(uint32_t handle, void *dest, size_t size,
                         size_t count) {
  if (handle == 0 || size == 0 || !dest)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return 0;

  printf("    +_fread path: %ls, size: %zu, count: %zu\n",
         it->second.hostPath.c_str(), size, count);

  size_t nread = fread(dest, size, count, it->second.fp);
  if (nread == 0) {
    if (ferror(it->second.fp))
      clearerr(it->second.fp);
  }
  return nread;
}

size_t VFileSystem::write(uint32_t handle, const void *src, size_t size,
                          size_t count) {
  if (handle == 0 || size == 0 || !src)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return 0;

  printf("    +_fwrite path: %ls, size: %zu, count: %zu\n",
         it->second.hostPath.c_str(), size, count);
  return fwrite(src, size, count, it->second.fp);
}

static int file_is_eof_locked(FILE *fp) {
  if (!fp)
    return 0;
  if (std::feof(fp))
    return 1;
#ifdef _WIN32
  __int64 cur = _ftelli64(fp);
  if (cur < 0)
    return 0;
  if (_fseeki64(fp, 0, SEEK_END) != 0)
    return 0;
  __int64 end = _ftelli64(fp);
  _fseeki64(fp, cur, SEEK_SET);
  if (end < 0)
    return 0;
  return (cur >= end) ? 1 : 0;
#else
  long cur = std::ftell(fp);
  if (cur < 0)
    return 0;
  if (std::fseek(fp, 0, SEEK_END) != 0)
    return 0;
  long end = std::ftell(fp);
  std::fseek(fp, cur, SEEK_SET);
  if (end < 0)
    return 0;
  return (cur >= end) ? 1 : 0;
#endif
}

int VFileSystem::flush(uint32_t handle) {
  if (handle == 0)
    return flushAll();

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return -1;
  return (std::fflush(it->second.fp) == 0) ? 0 : -1;
}

int VFileSystem::flushAll() {
  std::lock_guard lk(m_mtx);
  int ret = 0;
  for (auto &[h, vf] : m_files) {
    if (vf.fp) {
      if (std::fflush(vf.fp) != 0)
        ret = -1;
    }
  }
  return ret;
}

int VFileSystem::rewind(uint32_t handle) {
  if (handle == 0)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return -1;
  std::clearerr(it->second.fp);
#ifdef _WIN32
  return (_fseeki64(it->second.fp, 0, SEEK_SET) == 0) ? 0 : -1;
#else
  return (std::fseek(it->second.fp, 0, SEEK_SET) == 0) ? 0 : -1;
#endif
}

int VFileSystem::eof(uint32_t handle) {
  if (handle == 0)
    return 0;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return 0;
  return file_is_eof_locked(it->second.fp);
}

int VFileSystem::getc(uint32_t handle) {
  if (handle == 0)
    return -1;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return -1;
  int ch = std::fgetc(it->second.fp);
  return (ch == EOF) ? -1 : (ch & 0xFF);
}

char *VFileSystem::gets(uint32_t handle, char *buf, int n) {
  if (handle == 0 || !buf || n <= 0)
    return nullptr;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return nullptr;
  return std::fgets(buf, n, it->second.fp);
}

int VFileSystem::putc(uint32_t handle, int ch) {
  if (handle == 0)
    return -1;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return -1;
  int res = std::fputc(ch & 0xFF, it->second.fp);
  return (res == EOF) ? -1 : (res & 0xFF);
}

int VFileSystem::puts(uint32_t handle, const char *str) {
  if (handle == 0 || !str)
    return -1;

  std::lock_guard lk(m_mtx);
  auto it = m_files.find(handle);
  if (it == m_files.end() || !it->second.fp)
    return -1;
  return (std::fputs(str, it->second.fp) >= 0) ? 0 : -1;
}

int VFileSystem::getAttributesW(const std::wstring &hostPath) {
  if (hostPath.empty())
    return -1;
#ifdef _WIN32
  DWORD attr = GetFileAttributesW(hostPath.c_str());
  if (attr == INVALID_FILE_ATTRIBUTES)
    return -1;
  // AM_RDO=0x01, AM_HID=0x02, AM_SYS=0x04, AM_DIR=0x10, AM_ARC=0x20
  return static_cast<int>(attr & 0x37u);
#else
  std::error_code ec;
  auto st = fs::status(fs::path(hostPath), ec);
  if (ec || !fs::exists(st))
    return -1;
  int attribs = fs::is_directory(st) ? 0x10 : 0x20;
  auto perms = st.permissions();
  if ((perms & fs::perms::owner_write) == fs::perms::none &&
      (perms & fs::perms::group_write) == fs::perms::none &&
      (perms & fs::perms::others_write) == fs::perms::none) {
    attribs |= 0x01;
  }
  return attribs;
#endif
}

int VFileSystem::setAttributesW(const std::wstring &hostPath, int attrib) {
  if (hostPath.empty())
    return -1;
#ifdef _WIN32
  DWORD existing = GetFileAttributesW(hostPath.c_str());
  if (existing == INVALID_FILE_ATTRIBUTES)
    return -1;
  DWORD winAttr = static_cast<DWORD>(attrib & 0x27); // AM_RDO|AM_HID|AM_SYS|AM_ARC
  if (winAttr == 0)
    winAttr = FILE_ATTRIBUTE_NORMAL;
  return SetFileAttributesW(hostPath.c_str(), winAttr) ? 0 : -1;
#else
  std::error_code ec;
  if (!fs::exists(fs::path(hostPath), ec))
    return -1;
  auto op = (attrib & 0x01) ? fs::perm_options::remove : fs::perm_options::add;
  fs::permissions(fs::path(hostPath),
                  fs::perms::owner_write | fs::perms::group_write |
                      fs::perms::others_write,
                  op, ec);
  return ec ? -1 : 0;
#endif
}

int VFileSystem::posixOpen(const char *vmPath, int oflag, int pmode) {
  VMPath::init();
  if (!vmPath || !*vmPath) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }
  std::wstring hostPath = VMPath::utf8_to_wstr(VMPath::toHost(vmPath));
  return posixOpenHostW(hostPath, oflag, pmode);
}

int VFileSystem::posixOpenW(const gwchar *vmPath, int oflag, int pmode) {
  VMPath::init();
  if (!vmPath || !*vmPath) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }
  std::wstring hostPath = VMPath::toHostW(vmPath);
  return posixOpenHostW(hostPath, oflag, pmode);
}

int VFileSystem::posixOpenHostW(const std::wstring &hostPath, int oflag,
                                int /*pmode*/) {
  constexpr int kO_WRONLY = 0x0001;
  constexpr int kO_RDWR = 0x0002;
  constexpr int kO_APPEND = 0x0008;
  constexpr int kO_CREAT = 0x0100;
  constexpr int kO_TRUNC = 0x0200;
  constexpr int kO_EXCL = 0x0400;
  constexpr int kO_TEXT = 0x4000;
  constexpr int kO_BINARY = 0x8000;

  int acc = oflag & 0x0003;
  if (acc == 3 || (oflag & (kO_TEXT | kO_BINARY)) == (kO_TEXT | kO_BINARY)) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }

  std::error_code ec;
  bool isDir = fs::is_directory(fs::path(hostPath), ec);
  if (isDir) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EACCES;
    return -1;
  }

  bool exists = fs::exists(fs::path(hostPath), ec) && !ec;
  if (exists && (oflag & kO_CREAT) && (oflag & kO_EXCL)) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EEXIST;
    return -1;
  }

  std::wstring wMode;
  if (oflag & kO_APPEND) {
    if (!exists && !(oflag & kO_CREAT)) {
      std::lock_guard lk(m_mtx);
      m_posixErrno = ENOENT;
      return -1;
    }
    wMode = (acc == kO_RDWR) ? L"a+" : L"a";
  } else if (acc == 0) {
    if (!exists) {
      std::lock_guard lk(m_mtx);
      m_posixErrno = ENOENT;
      return -1;
    }
    wMode = L"r";
  } else if (acc == kO_WRONLY) {
    if (!exists && !(oflag & kO_CREAT)) {
      std::lock_guard lk(m_mtx);
      m_posixErrno = ENOENT;
      return -1;
    }
    wMode = ((oflag & kO_TRUNC) || !exists) ? L"w" : L"r+";
  } else { // kO_RDWR
    if (!exists && !(oflag & kO_CREAT)) {
      std::lock_guard lk(m_mtx);
      m_posixErrno = ENOENT;
      return -1;
    }
    wMode = ((oflag & kO_TRUNC) || !exists) ? L"w+" : L"r+";
  }

  wMode.push_back((oflag & kO_TEXT) ? L't' : L'b');

  if ((oflag & kO_CREAT) || wMode[0] == L'w' || wMode[0] == L'a') {
    VMPath::ensureParentDirs(hostPath);
  }

#ifdef _WIN32
  FILE *fp = _wfopen(hostPath.c_str(), wMode.c_str());
#else
  std::string u8Mode = VMPath::wstr_to_utf8(wMode);
  u8Mode.erase(std::remove(u8Mode.begin(), u8Mode.end(), 't'), u8Mode.end());
  FILE *fp = std::fopen(VMPath::wstr_to_utf8(hostPath).c_str(), u8Mode.c_str());
#endif
  if (!fp) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = errno ? errno : ENOENT;
    return -1;
  }

  std::lock_guard lk(m_mtx);
  int fd = -1;
  for (int cand = 3; cand < 256; ++cand) {
    if (!m_posixFds.contains(cand)) {
      fd = cand;
      break;
    }
  }
  if (fd < 0) {
    std::fclose(fp);
    m_posixErrno = EMFILE;
    return -1;
  }

  auto pf = std::make_shared<PosixFile>();
  pf->fp = fp;
  pf->hostPath = hostPath;
  pf->mode = wMode;
  m_posixFds.emplace(fd, std::move(pf));
  return fd;
}

int VFileSystem::posixClose(int fd) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second) {
    m_posixErrno = EBADF;
    return -1;
  }
  m_posixFds.erase(it);
  return 0;
}

int VFileSystem::posixCommit(int fd) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  if (std::fflush(it->second->fp) != 0) {
    m_posixErrno = errno ? errno : EIO;
    return -1;
  }
  return 0;
}

int VFileSystem::posixDup(int fd) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  int newFd = -1;
  for (int cand = 3; cand < 256; ++cand) {
    if (!m_posixFds.contains(cand)) {
      newFd = cand;
      break;
    }
  }
  if (newFd < 0) {
    m_posixErrno = EMFILE;
    return -1;
  }
  m_posixFds.emplace(newFd, it->second);
  return newFd;
}

int VFileSystem::posixEof(int fd) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  return file_is_eof_locked(it->second->fp);
}

int64_t VFileSystem::posixLseek(int fd, int64_t offset, int whence) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) {
    m_posixErrno = EINVAL;
    return -1;
  }
#ifdef _WIN32
  if (_fseeki64(it->second->fp, offset, whence) != 0) {
    m_posixErrno = EINVAL;
    return -1;
  }
  int64_t pos = _ftelli64(it->second->fp);
#else
  if (std::fseek(it->second->fp, static_cast<long>(offset), whence) != 0) {
    m_posixErrno = EINVAL;
    return -1;
  }
  int64_t pos = static_cast<int64_t>(std::ftell(it->second->fp));
#endif
  if (pos < 0) {
    m_posixErrno = errno ? errno : EINVAL;
    return -1;
  }
  return pos;
}

int64_t VFileSystem::posixTell(int fd) {
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
#ifdef _WIN32
  int64_t pos = _ftelli64(it->second->fp);
#else
  int64_t pos = static_cast<int64_t>(std::ftell(it->second->fp));
#endif
  if (pos < 0) {
    m_posixErrno = errno ? errno : EBADF;
    return -1;
  }
  return pos;
}

int VFileSystem::posixRead(int fd, void *dest, unsigned int count) {
  if (!dest && count > 0) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  if (count == 0)
    return 0;
  size_t n = std::fread(dest, 1, count, it->second->fp);
  if (n == 0 && std::ferror(it->second->fp)) {
    std::clearerr(it->second->fp);
    m_posixErrno = EIO;
    return -1;
  }
  return static_cast<int>(n);
}

int VFileSystem::posixWrite(int fd, const void *src, unsigned int count) {
  if (!src && count > 0) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  if (count == 0)
    return 0;
  size_t n = std::fwrite(src, 1, count, it->second->fp);
  if (n == 0 && std::ferror(it->second->fp)) {
    std::clearerr(it->second->fp);
    m_posixErrno = EIO;
    return -1;
  }
  return static_cast<int>(n);
}

int VFileSystem::posixTruncate(int fd, int64_t size) {
  if (size < 0) {
    std::lock_guard lk(m_mtx);
    m_posixErrno = EINVAL;
    return -1;
  }
  std::lock_guard lk(m_mtx);
  auto it = m_posixFds.find(fd);
  if (it == m_posixFds.end() || !it->second || !it->second->fp) {
    m_posixErrno = EBADF;
    return -1;
  }
  FILE *fp = it->second->fp;
  std::fflush(fp);
#ifdef _WIN32
  errno_t err = _chsize_s(_fileno(fp), size);
  if (err != 0) {
    m_posixErrno = err;
    return -1;
  }
  _fseeki64(fp, size, SEEK_SET);
#else
  if (ftruncate(fileno(fp), static_cast<off_t>(size)) != 0) {
    m_posixErrno = errno ? errno : EIO;
    return -1;
  }
  std::fseek(fp, static_cast<long>(size), SEEK_SET);
#endif
  return 0;
}

int VFileSystem::getPosixErrno() {
  std::lock_guard lk(m_mtx);
  return m_posixErrno;
}

void VFileSystem::setPosixErrno(int err) {
  std::lock_guard lk(m_mtx);
  m_posixErrno = err;
}
