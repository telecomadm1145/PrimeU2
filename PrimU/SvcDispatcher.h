#pragma once

#include <cstdint>
#include <unicorn/unicorn.h>


/// Handles SVC (Supervisor Call) dispatching for emulated ARM code.
/// Registers a UC_HOOK_INTR hook on each uc_engine that intercepts
/// SVC instructions, decodes the SVC number, and calls into the
/// service_table defined in Services.cpp.
struct SystemServiceArguments;

namespace SvcDispatcher {
/// Register the SVC interrupt hook on the given engine.
void RegisterHook(uc_engine *uc);

/// Run the HLE handler for SVC number `svc`. Backend-independent.
/// *setR1/*r1 report a handler-provided high word (64-bit returns).
uint32_t Dispatch(uint32_t svc, SystemServiceArguments &args,
                  bool *setR1, uint32_t *r1);

/// For handlers returning 64-bit values: set the r1 (high) result word.
void SetReturnHigh(uint32_t hi);
} // namespace SvcDispatcher
