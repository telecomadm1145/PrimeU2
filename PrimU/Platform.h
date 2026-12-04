#pragma once
// Small portability shims so the MSVC-era sources build with GCC/Clang.
// Included from stdafx.h, so nearly every translation unit sees it.

#include <cstdint>
#include <string>
#include <cstdio>
#include <cstring>
#include <ctime>

#ifdef _WIN32

#define PRIMU_NOINLINE __declspec(noinline)
#define PRIMU_DEBUGBREAK() __debugbreak()

#else // !_WIN32

#include <csignal>
#include <sys/types.h>

#define PRIMU_NOINLINE __attribute__((noinline))
#define PRIMU_DEBUGBREAK() std::raise(SIGTRAP)
#ifndef __debugbreak
#define __debugbreak() PRIMU_DEBUGBREAK()
#endif

typedef long long __int64;

inline int _fseeki64(FILE *f, long long off, int whence) {
  return fseeko(f, static_cast<off_t>(off), whence);
}
inline long long _ftelli64(FILE *f) { return static_cast<long long>(ftello(f)); }

inline int memcpy_s(void *dst, size_t dstSize, const void *src, size_t n) {
  if (!dst || (n && !src) || n > dstSize)
    return 22; // EINVAL / ERANGE, non-zero like MSVC
  std::memcpy(dst, src, n);
  return 0;
}

// Host paths stay std::wstring in the VFS; open them through std::filesystem,
// which converts to the native (UTF-8) encoding.
FILE *_wfopen(const wchar_t *path, const wchar_t *mode);

// MSVC argument order: (tm*, const time_t*), returns 0 on success.
inline int localtime_s(std::tm *out, const std::time_t *t) {
  return localtime_r(t, out) ? 0 : 1;
}

#endif // _WIN32

// ── Guest wide strings ──
// The guest (HP Prime / WinCE-style ABI) uses 16-bit UTF-16 wchar_t. On
// Windows the host wchar_t matches; elsewhere it is 32-bit, so guest memory
// must be read as char16_t. Use gwchar for anything that points into guest
// memory, and the helpers below to convert to host std::wstring.
#ifdef _WIN32
using gwchar = wchar_t;
#else
using gwchar = char16_t;
#endif
using gwstring = std::basic_string<gwchar>;

inline size_t gw_strlen(const gwchar *s) {
  return std::char_traits<gwchar>::length(s);
}
inline gwchar *gw_strcpy(gwchar *dst, const gwchar *src) {
  std::char_traits<gwchar>::copy(dst, src, gw_strlen(src) + 1);
  return dst;
}
/// Guest UTF-16 -> host wide string (UTF-16 on Windows, UTF-32 elsewhere).
std::wstring gw_to_host(const gwchar *s);
std::wstring gw_to_host(const gwchar *s, size_t n);
/// Host wide string -> guest UTF-16. Characters outside the BMP become
/// surrogate pairs on non-Windows hosts.
gwstring host_to_gw(const std::wstring &w);
