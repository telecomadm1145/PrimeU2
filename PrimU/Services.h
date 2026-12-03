#pragma once
#include "InterruptHandler.h"
#include "interrupts.h"
#include <array>
#include <cstdint>

using SyscallFn = uint32_t (*)(SystemServiceArguments *args);
extern std::array<SyscallFn, SDKLIB_LastService - SDKLIB_FirstService + 1>
    service_table;
extern std::array<SyscallFn, KRNLLIB_LastService - KRNLLIB_FirstService + 1>
    krnl_service_table;