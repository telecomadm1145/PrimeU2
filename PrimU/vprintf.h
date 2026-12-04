#ifndef VPRINTF_EE_H
#define VPRINTF_EE_H

#include <cstdint>
#include <cstring>

/// Variadic arguments of a 32-bit ARM guest call, read straight from guest
/// memory. A host va_list cannot be built from a guest pointer portably (it
/// is a struct on x86-64 System V and AArch64), and host va_arg would read
/// 8-byte longs/pointers where the guest passes 4-byte ones.
struct GuestVaList {
  const uint32_t *p;

  uint32_t Next32() { return *p++; }
  uint64_t Next64() {
    // AAPCS: 64-bit values are 8-byte aligned in the argument area.
    if (reinterpret_cast<uintptr_t>(p) & 4)
      ++p;
    uint64_t v = p[0] | (uint64_t(p[1]) << 32);
    p += 2;
    return v;
  }
  double NextDouble() {
    uint64_t bits = Next64();
    double d;
    std::memcpy(&d, &bits, sizeof d);
    return d;
  }
};

void ee_vsprintf(const char *fmt, GuestVaList args);

#endif
