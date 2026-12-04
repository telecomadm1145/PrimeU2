#include "Perf.h"

#include <cstdio>
#include <cstdlib>
#include <thread>

namespace perf {

namespace {

struct Snapshot {
  uint64_t svc, svcNs, emu, irq, frames;
};

Snapshot Take() {
  return {g.svcCount.load(std::memory_order_relaxed),
          g.svcNanos.load(std::memory_order_relaxed),
          g.emuStarts.load(std::memory_order_relaxed),
          g.irqCount.load(std::memory_order_relaxed),
          g.lcdFrames.load(std::memory_order_relaxed)};
}

void Reporter(double interval) {
  auto t0 = Now();
  auto tPrev = t0;
  Snapshot prev = Take();
  for (;;) {
    std::this_thread::sleep_for(std::chrono::duration<double>(interval));
    auto t = Now();
    Snapshot cur = Take();
    double dt = std::chrono::duration<double>(t - tPrev).count();
    double total = std::chrono::duration<double>(t - t0).count();
    uint64_t dSvc = cur.svc - prev.svc;
    uint64_t dNs = cur.svcNs - prev.svcNs;
    std::printf("[PERF] t=%7.1fs  svc/s=%9.0f  avg_svc=%7.2fus  "
                "svc_time=%5.1f%%  emu_exits/s=%9.0f  irq/s=%7.0f  "
                "lcd_fps=%5.1f  (total svc=%llu)\n",
                total, dSvc / dt, dSvc ? dNs / 1000.0 / dSvc : 0.0,
                dNs / 1e9 / dt * 100.0, (cur.emu - prev.emu) / dt,
                (cur.irq - prev.irq) / dt, (cur.frames - prev.frames) / dt,
                (unsigned long long)cur.svc);
    std::fflush(stdout);
    prev = cur;
    tPrev = t;
  }
}

} // namespace

void Init() {
  const char *env = std::getenv("PRIMU_PERF");
  if (!env || !env[0] || env[0] == '0')
    return;
  g_enabled = true;
  double interval = 2.0;
  if (const char *iv = std::getenv("PRIMU_PERF_INTERVAL")) {
    double v = std::atof(iv);
    if (v > 0.05)
      interval = v;
  }
  std::printf("[PERF] enabled, interval %.2fs\n", interval);
  std::thread(Reporter, interval).detach();
}

} // namespace perf
