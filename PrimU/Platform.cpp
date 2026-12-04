#include "Platform.h"

#include <filesystem>

#ifdef _WIN32

std::wstring gw_to_host(const gwchar *s) { return s ? std::wstring(s) : L""; }
std::wstring gw_to_host(const gwchar *s, size_t n) {
  return s ? std::wstring(s, n) : L"";
}
gwstring host_to_gw(const std::wstring &w) { return w; }

#else

FILE *_wfopen(const wchar_t *path, const wchar_t *mode) {
  if (!path || !mode)
    return nullptr;
  std::string m;
  for (const wchar_t *p = mode; *p; ++p)
    m.push_back(static_cast<char>(*p));
  return std::fopen(std::filesystem::path(path).string().c_str(), m.c_str());
}

std::wstring gw_to_host(const gwchar *s, size_t n) {
  std::wstring out;
  if (!s)
    return out;
  out.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    char32_t c = s[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && s[i + 1] >= 0xDC00 &&
        s[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
      ++i;
    }
    out.push_back(static_cast<wchar_t>(c));
  }
  return out;
}
std::wstring gw_to_host(const gwchar *s) {
  return s ? gw_to_host(s, gw_strlen(s)) : std::wstring();
}

gwstring host_to_gw(const std::wstring &w) {
  gwstring out;
  out.reserve(w.size());
  for (wchar_t wc : w) {
    char32_t c = static_cast<char32_t>(wc);
    if (c >= 0x10000) {
      c -= 0x10000;
      out.push_back(static_cast<gwchar>(0xD800 + (c >> 10)));
      out.push_back(static_cast<gwchar>(0xDC00 + (c & 0x3FF)));
    } else {
      out.push_back(static_cast<gwchar>(c));
    }
  }
  return out;
}

#endif
