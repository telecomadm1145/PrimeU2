#pragma once
// PE/COFF on-disk structures. On Windows they come from <windows.h>; elsewhere
// they are declared here with the same names and layouts (winnt.h).

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else

#include <cstddef>
#include <cstdint>

typedef uint8_t BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef uint32_t UINT;

#pragma pack(push, 2)
struct IMAGE_DOS_HEADER {
  uint16_t e_magic, e_cblp, e_cp, e_crlc, e_cparhdr, e_minalloc, e_maxalloc,
      e_ss, e_sp, e_csum, e_ip, e_cs, e_lfarlc, e_ovno;
  uint16_t e_res[4];
  uint16_t e_oemid, e_oeminfo;
  uint16_t e_res2[10];
  int32_t e_lfanew;
};
#pragma pack(pop)

struct IMAGE_FILE_HEADER {
  uint16_t Machine;
  uint16_t NumberOfSections;
  uint32_t TimeDateStamp;
  uint32_t PointerToSymbolTable;
  uint32_t NumberOfSymbols;
  uint16_t SizeOfOptionalHeader;
  uint16_t Characteristics;
};

struct IMAGE_DATA_DIRECTORY {
  uint32_t VirtualAddress;
  uint32_t Size;
};

constexpr int IMAGE_NUMBEROF_DIRECTORY_ENTRIES = 16;

struct IMAGE_OPTIONAL_HEADER32 {
  uint16_t Magic;
  uint8_t MajorLinkerVersion, MinorLinkerVersion;
  uint32_t SizeOfCode, SizeOfInitializedData, SizeOfUninitializedData;
  uint32_t AddressOfEntryPoint, BaseOfCode, BaseOfData, ImageBase;
  uint32_t SectionAlignment, FileAlignment;
  uint16_t MajorOperatingSystemVersion, MinorOperatingSystemVersion;
  uint16_t MajorImageVersion, MinorImageVersion;
  uint16_t MajorSubsystemVersion, MinorSubsystemVersion;
  uint32_t Win32VersionValue, SizeOfImage, SizeOfHeaders, CheckSum;
  uint16_t Subsystem, DllCharacteristics;
  uint32_t SizeOfStackReserve, SizeOfStackCommit, SizeOfHeapReserve,
      SizeOfHeapCommit, LoaderFlags, NumberOfRvaAndSizes;
  IMAGE_DATA_DIRECTORY DataDirectory[IMAGE_NUMBEROF_DIRECTORY_ENTRIES];
};

struct IMAGE_NT_HEADERS32 {
  uint32_t Signature;
  IMAGE_FILE_HEADER FileHeader;
  IMAGE_OPTIONAL_HEADER32 OptionalHeader;
};
// The emulator only handles 32-bit images.
using IMAGE_NT_HEADERS = IMAGE_NT_HEADERS32;

constexpr int IMAGE_SIZEOF_SHORT_NAME = 8;
struct IMAGE_SECTION_HEADER {
  uint8_t Name[IMAGE_SIZEOF_SHORT_NAME];
  union {
    uint32_t PhysicalAddress;
    uint32_t VirtualSize;
  } Misc;
  uint32_t VirtualAddress, SizeOfRawData, PointerToRawData,
      PointerToRelocations, PointerToLinenumbers;
  uint16_t NumberOfRelocations, NumberOfLinenumbers;
  uint32_t Characteristics;
};

struct IMAGE_BASE_RELOCATION {
  uint32_t VirtualAddress;
  uint32_t SizeOfBlock;
};

struct IMAGE_EXPORT_DIRECTORY {
  uint32_t Characteristics, TimeDateStamp;
  uint16_t MajorVersion, MinorVersion;
  uint32_t Name, Base, NumberOfFunctions, NumberOfNames;
  uint32_t AddressOfFunctions, AddressOfNames, AddressOfNameOrdinals;
};

struct IMAGE_IMPORT_DESCRIPTOR {
  union {
    uint32_t Characteristics;
    uint32_t OriginalFirstThunk;
  };
  uint32_t TimeDateStamp, ForwarderChain, Name, FirstThunk;
};

struct IMAGE_IMPORT_BY_NAME {
  uint16_t Hint;
  char Name[1];
};

static_assert(sizeof(IMAGE_DOS_HEADER) == 64);
static_assert(sizeof(IMAGE_NT_HEADERS32) == 248);
static_assert(sizeof(IMAGE_SECTION_HEADER) == 40);

constexpr uint16_t IMAGE_DOS_SIGNATURE = 0x5A4D;     // MZ
constexpr uint32_t IMAGE_NT_SIGNATURE = 0x00004550;  // PE\0\0
constexpr uint16_t IMAGE_NT_OPTIONAL_HDR32_MAGIC = 0x10b;
constexpr uint16_t IMAGE_FILE_MACHINE_ARM = 0x01c0;
constexpr int IMAGE_DIRECTORY_ENTRY_EXPORT = 0;
constexpr int IMAGE_DIRECTORY_ENTRY_IMPORT = 1;
constexpr int IMAGE_DIRECTORY_ENTRY_BASERELOC = 5;
constexpr uint32_t IMAGE_ORDINAL_FLAG32 = 0x80000000u;
constexpr int IMAGE_REL_BASED_HIGHLOW = 3;

#define IMAGE_FIRST_SECTION(nt)                                                \
  ((IMAGE_SECTION_HEADER *)((const uint8_t *)(nt) +                            \
      offsetof(IMAGE_NT_HEADERS32, OptionalHeader) +                           \
      (nt)->FileHeader.SizeOfOptionalHeader))

#endif // _WIN32
