#pragma once

#include "stdafx.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <codecvt>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <locale>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>


#include "InterruptHandler.h"
#include "Marshal.h"
#include "MemoryManager.h"
#include "Services.h"
#include "common.h"


namespace fs = std::filesystem;

// ================================================================
//  VMPath — 虚拟路径 <-> 宿主路径映射与目录管理
// ================================================================

namespace VMPath {

void init();

// 核心映射
std::string toHost(const char *vmPath);
std::wstring toHostW(const gwchar *vmPath); // vmPath: guest UTF-16
std::string toVM(const char *hostPath);

// 目录与驱动器操作
bool chdir(const std::string &vmDirSpec);
bool mkdir(const std::string &hostPath);
bool rmdir(const std::string &hostPath);
bool ensureParentDirs(const std::wstring &hostPath);
bool ensureParentDirs(const std::string &hostPath);
char getCurrentDrive();
bool setCurrentDrive(char drive);
std::string getCurDir(char drive);
bool isDriveAvailable(char drive);

// 字符串工具
std::string normalize_slashes(std::string s);
/// Internal host paths use '\\' (the Windows form). On other hosts this turns
/// one into a real path: '/' separators, and each component matched
/// case-insensitively against what exists on disk (the guest's file system is
/// case-insensitive). Identity on Windows.
std::string native(const std::string &hostPath);
/// Join a host directory and a file name with the native separator.
std::string joinHost(const std::string &dir, const std::string &name);
std::string wstr_to_utf8(const std::wstring &w);
std::wstring utf8_to_wstr(const std::string &s);

} // namespace VMPath

// ================================================================
//  VFileSystem — 虚拟文件系统（thread-safe 句柄管理）
// ================================================================

class VFileSystem {
public:
  static VFileSystem &instance();

  // 打开文件，返回句柄 (0 = 失败)
  uint32_t open(const char *vmPath, const char *mode);
  uint32_t openW(const gwchar *vmPath, const gwchar *mode);

  // 关闭句柄，返回 1 成功 / 0 失败
  uint32_t close(uint32_t handle);

  // 文件操作（自动锁定、校验句柄）
  uint32_t filesize(uint32_t handle);
  uint32_t seek(uint32_t handle, size_t offset, int whence);
  uint32_t tell(uint32_t handle);
  size_t read(uint32_t handle, void *dest, size_t size, size_t count);
  size_t write(uint32_t handle, const void *src, size_t size, size_t count);

  // C stdio 扩展操作
  int flush(uint32_t handle);
  int flushAll();
  int rewind(uint32_t handle);
  int eof(uint32_t handle);
  int getc(uint32_t handle);
  char *gets(uint32_t handle, char *buf, int n);
  int putc(uint32_t handle, int ch);
  int puts(uint32_t handle, const char *str);

  // FAT 属性操作 (AM_RDO=0x01, AM_HID=0x02, AM_SYS=0x04, AM_DIR=0x10, AM_ARC=0x20)
  int getAttributesW(const std::wstring &hostPath);
  int setAttributesW(const std::wstring &hostPath, int attrib);

  // POSIX 低级文件描述符 I/O
  int posixOpen(const char *vmPath, int oflag, int pmode);
  int posixOpenW(const gwchar *vmPath, int oflag, int pmode);
  int posixClose(int fd);
  int posixCommit(int fd);
  int posixDup(int fd);
  int posixEof(int fd);
  int64_t posixLseek(int fd, int64_t offset, int whence);
  int64_t posixTell(int fd);
  int posixRead(int fd, void *dest, unsigned int count);
  int posixWrite(int fd, const void *src, unsigned int count);
  int posixTruncate(int fd, int64_t size);
  int getPosixErrno();
  void setPosixErrno(int err);

  // 获取底层 FILE*（加锁条件下）— 用于需要直接操作 FILE* 的遗留代码
  template <typename Fn>
  auto with(uint32_t handle, Fn &&fn)
      -> decltype(fn(std::declval<FILE *>(), std::declval<std::wstring &>())) {
    std::lock_guard lk(m_mtx);
    auto it = m_files.find(handle);
    if (it == m_files.end() || !it->second.fp) {
      using R =
          decltype(fn(std::declval<FILE *>(), std::declval<std::wstring &>()));
      if constexpr (std::is_void_v<R>)
        return;
      else
        return R{};
    }
    return fn(it->second.fp, it->second.hostPath);
  }

private:
  VFileSystem() = default;

  struct VFile {
    FILE *fp = nullptr;
    std::wstring hostPath;
    std::wstring mode;
  };

  struct PosixFile {
    FILE *fp = nullptr;
    std::wstring hostPath;
    std::wstring mode;
    ~PosixFile() {
      if (fp) {
        std::fclose(fp);
        fp = nullptr;
      }
    }
  };

  int posixOpenHostW(const std::wstring &hostPath, int oflag, int pmode);

  std::mutex m_mtx;
  std::unordered_map<uint32_t, VFile> m_files;
  uint32_t m_next = 0xDEAD'0001;
  std::unordered_map<int, std::shared_ptr<PosixFile>> m_posixFds;
  int m_posixErrno = 0;
};
