#pragma once
// Lightweight performance counters for PrimU.
//
// Counters are always collected (relaxed atomic increments are effectively
// free next to a Unicorn exit). Set the environment variable PRIMU_PERF=1 to
// print a summary line every PRIMU_PERF_INTERVAL seconds (default 2), plus a
// cumulative summary. Timing of SVC handlers is only done when PRIMU_PERF is
// set.

#include <atomic>
#include <chrono>
#include <cstdint>

namespace perf {

struct Counters {
  std::atomic<uint64_t> svcCount{0};    // SVCs dispatched
  std::atomic<uint64_t> svcNanos{0};    // host time spent inside SVC handlers
  std::atomic<uint64_t> emuStarts{0};   // uc_emu_start returns (run-loop exits)
  std::atomic<uint64_t> irqCount{0};    // ISRs dispatched
  std::atomic<uint64_t> lcdFrames{0};   // host LCD frames presented
};

inline Counters g;
inline bool g_enabled = false;

/// Reads PRIMU_PERF and, if set, starts the reporter thread. Call once.
void Init();

inline std::chrono::steady_clock::time_point Now() {
  return std::chrono::steady_clock::now();
}

} // namespace perf

#define PERF_COUNT(field) perf::g.field.fetch_add(1, std::memory_order_relaxed)
