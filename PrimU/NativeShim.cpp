#include "NativeShim.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__arm__) && defined(__linux__)
#define PRIMU_NATIVE_AVAILABLE 1
#else
#define PRIMU_NATIVE_AVAILABLE 0
#endif

#if !PRIMU_NATIVE_AVAILABLE

namespace NativeShim {
bool Enabled() { return false; }
void *MapFixed(uint32_t, size_t) { return nullptr; }
void Unmap(uint32_t, size_t) {}
int PatchModule(uint32_t, uint32_t) { return 0; }
uint32_t CallGuest(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                   bool *aborted) {
  if (aborted)
    *aborted = true;
  return 0;
}
void Kick(Thread *) {}
void CheckPending() {}
} // namespace NativeShim

#else // PRIMU_NATIVE_AVAILABLE

#include "InterruptHandler.h"
#include "MemoryManager.h"
#include "SvcDispatcher.h"
#include "Thread.h"

#include <cerrno>
#include <csetjmp>
#include <vector>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

extern "C" {
uint32_t primu_call_guest(uint32_t fn, uint32_t sp, const uint32_t *args);
void primu_svc_gateway();
uint64_t primu_native_svc_entry(uint32_t *frame, uint32_t num);
}

// ---------------------------------------------------------------------------
// Assembly glue (ARM state; the rest of the host may be Thumb-2).
//
// primu_call_guest(fn, sp, args[4]): switch to the guest stack, call fn with
// r0..r3 = args, switch back and return the guest's r0. AAPCS guarantees the
// guest preserves r4-r11, so r4 can hold the host sp.
//
// primu_svc_gateway: reached from a patched SVC stub through its trampoline
// with r12 = SVC number, lr = stub+12, and the stub's two pushes on the
// stack ([sp] = caller lr, [sp+4] = r0). The stack layout seen by the HLE
// handlers is therefore identical to the Unicorn backend's.
// ---------------------------------------------------------------------------
asm(R"(
    .text
    .arm
    .align 2
    .global primu_call_guest
    .type primu_call_guest, %function
primu_call_guest:
    push {r4-r11, lr}
    mov  r4, sp
    mov  r12, r0
    mov  sp, r1
    ldm  r2, {r0-r3}
    blx  r12
    mov  sp, r4
    pop  {r4-r11, pc}
    .size primu_call_guest, .-primu_call_guest

    .global primu_svc_gateway
    .type primu_svc_gateway, %function
primu_svc_gateway:
    push {r0-r3}
    mov  r0, sp
    mov  r1, r12
    push {r4, lr}
    bl   primu_native_svc_entry
    pop  {r4, lr}
    add  sp, sp, #16
    ldr  lr, [sp], #8
    bx   lr
    .size primu_svc_gateway, .-primu_svc_gateway
)");

namespace {

constexpr uint32_t kGuestLo = 0x10000000;
constexpr uint32_t kGuestHi = 0x40000000;

bool InGuest(uint32_t pc) { return pc >= kGuestLo && pc < kGuestHi; }

struct CallCtx {
  sigjmp_buf jb;
  CallCtx *prev;
};
thread_local CallCtx *t_ctx = nullptr;

std::once_flag g_sigOnce;

[[noreturn]] void AbortGuestCall() {
  CallCtx *c = t_ctx;
  siglongjmp(c->jb, 1);
}

void DumpRegs(const char *what, ucontext_t *uc, void *addr) {
  auto &m = uc->uc_mcontext;
  Thread *t = currentThread;
  fprintf(stderr,
          "[NATIVE] %s in thread %d at pc=%08lX addr=%p\n"
          "  r0=%08lX r1=%08lX r2=%08lX r3=%08lX r4=%08lX r5=%08lX r6=%08lX\n"
          "  r7=%08lX r8=%08lX r9=%08lX r10=%08lX fp=%08lX ip=%08lX\n"
          "  sp=%08lX lr=%08lX cpsr=%08lX\n",
          what, t ? t->GetId() : -1, m.arm_pc, addr, m.arm_r0, m.arm_r1,
          m.arm_r2, m.arm_r3, m.arm_r4, m.arm_r5, m.arm_r6, m.arm_r7, m.arm_r8,
          m.arm_r9, m.arm_r10, m.arm_fp, m.arm_ip, m.arm_sp, m.arm_lr,
          m.arm_cpsr);
}

void OnFault(int sig, siginfo_t *si, void *ctx) {
  auto *uc = static_cast<ucontext_t *>(ctx);
  uint32_t pc = uc->uc_mcontext.arm_pc;
  if (sig == SIGILL && InGuest(pc) && !(uc->uc_mcontext.arm_cpsr & 0x20)) {
    // "mrc p15, 0, pc, c7, c14, 3": test, clean and invalidate D-cache.
    // Privileged; on hardware it loops until Z is set. Report "clean".
    if (*reinterpret_cast<uint32_t *>(pc) == 0xEE17FF7Eu) {
      uc->uc_mcontext.arm_cpsr |= (1u << 30);
      uc->uc_mcontext.arm_pc = pc + 4;
      return;
    }
  }
  DumpRegs(sig == SIGILL ? "SIGILL" : sig == SIGBUS ? "SIGBUS" : "SIGSEGV", uc,
           si->si_addr);
  if (InGuest(pc) && t_ctx) {
    fprintf(stderr, "[NATIVE] aborting guest call on this thread\n");
    AbortGuestCall();
  }
  // Host fault: restore the default action and let it re-fault.
  signal(sig, SIG_DFL);
}

void OnKick(int, siginfo_t *, void *ctx) {
  auto *uc = static_cast<ucontext_t *>(ctx);
  // Only act when interrupted in guest code: host code may hold locks.
  // Otherwise the pending flag is handled after the current SVC.
  if (InGuest(uc->uc_mcontext.arm_pc))
    NativeShim::CheckPending();
}

void InstallSignals() {
  std::call_once(g_sigOnce, [] {
    struct sigaction sa {};
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = OnFault;
    sigaction(SIGILL, &sa, nullptr);
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    struct sigaction sk {};
    sk.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sk.sa_mask);
    sk.sa_sigaction = OnKick;
    sigaction(SIGUSR2, &sk, nullptr);
  });
}

// ARM encodings
uint32_t EncMovw(uint32_t rd, uint32_t imm) {
  return 0xE3000000u | ((imm >> 12) & 0xF) << 16 | rd << 12 | (imm & 0xFFF);
}
uint32_t EncMovt(uint32_t rd, uint32_t imm) {
  return 0xE3400000u | ((imm >> 12) & 0xF) << 16 | rd << 12 | (imm & 0xFFF);
}
uint32_t EncBl(uint32_t from, uint32_t to) {
  return 0xEB000000u | (((to - (from + 8)) >> 2) & 0x00FFFFFFu);
}
bool InBranchRange(uint32_t from, uint32_t to) {
  int64_t d = (int64_t)to - (int64_t)(from + 8);
  return d >= -(1 << 25) && d < (1 << 25);
}

std::mutex g_patchMutex;

} // namespace

extern "C" uint64_t primu_native_svc_entry(uint32_t *frame, uint32_t num) {
  SystemServiceArguments args;
  args.r0 = frame[0];
  args.r1 = frame[1];
  args.r2 = frame[2];
  args.r3 = frame[3];
  args.sp = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame + 4));
  args.caller_pc = frame[4] - 4;
  bool setR1 = false;
  uint32_t hi = 0;
  uint32_t r0 = SvcDispatcher::Dispatch(num, args, &setR1, &hi);
  uint32_t r1 = setR1 ? hi : frame[1];
  NativeShim::CheckPending();
  return (static_cast<uint64_t>(r1) << 32) | r0;
}

namespace NativeShim {

bool Enabled() {
  static const bool on = [] {
    const char *e = std::getenv("PRIMU_BACKEND");
    if (e && *e && std::strcmp(e, "native") != 0)
      return false;
    InstallSignals();
    return true;
  }();
  return on;
}

void *MapFixed(uint32_t addr, size_t size) {
  void *want = reinterpret_cast<void *>(static_cast<uintptr_t>(addr));
  void *p = mmap(want, size, PROT_READ | PROT_WRITE | PROT_EXEC,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
  if (p == MAP_FAILED) {
    fprintf(stderr, "[NATIVE] mmap %08X+%zX failed: %s\n", addr, size,
            strerror(errno));
    return nullptr;
  }
  if (p != want) { // kernels without MAP_FIXED_NOREPLACE treat it as a hint
    munmap(p, size);
    fprintf(stderr, "[NATIVE] %08X+%zX is in use by the host\n", addr, size);
    return nullptr;
  }
  return p;
}

void Unmap(uint32_t addr, size_t size) {
  munmap(reinterpret_cast<void *>(static_cast<uintptr_t>(addr)), size);
}

int PatchModule(uint32_t start, uint32_t size) {
  if (!Enabled() || size < 12)
    return 0;
  std::lock_guard<std::mutex> lk(g_patchMutex);
  auto *w = reinterpret_cast<uint32_t *>(static_cast<uintptr_t>(start));
  uint32_t words = size / 4;

  // push {r0}; push {lr}; svc #N
  std::vector<uint32_t> sites;
  for (uint32_t i = 0; i + 2 < words; ++i) {
    if (w[i] == 0xE92D0001u && w[i + 1] == 0xE92D4000u &&
        (w[i + 2] >> 24) == 0xEFu)
      sites.push_back(i + 2);
  }
  if (sites.empty())
    return 0;

  // One 16-byte trampoline per site, within BL range of the module.
  size_t trampBytes = (sites.size() * 16 + 0xFFF) & ~size_t(0xFFF);
  uint32_t first = start + sites.front() * 4;
  uint32_t last = start + sites.back() * 4;
  uint32_t tramp = 0;
  uint32_t base = (start + size + 0xFFFF) & ~0xFFFFu;
  for (int k = 0; k < 256 && !tramp; ++k) {
    uint32_t cand = base + k * 0x10000u;
    if (!InBranchRange(first, cand) ||
        !InBranchRange(last, cand + (uint32_t)trampBytes))
      break;
    if (sMemoryManager->StaticAlloc(cand, trampBytes) == ERROR_OK)
      tramp = cand;
  }
  if (!tramp) {
    uint32_t top = start & ~0xFFFFu;
    for (int k = 1; k < 256 && !tramp; ++k) {
      uint32_t cand = top - k * 0x10000u - (uint32_t)trampBytes;
      if (!InBranchRange(first, cand) || !InBranchRange(last, cand))
        break;
      if (sMemoryManager->StaticAlloc(cand, trampBytes) == ERROR_OK)
        tramp = cand;
    }
  }
  if (!tramp) {
    fprintf(stderr, "[NATIVE] no room for SVC trampolines near %08X\n", start);
    return 0;
  }

  auto *t = reinterpret_cast<uint32_t *>(static_cast<uintptr_t>(tramp));
  uint32_t gw = static_cast<uint32_t>(
      reinterpret_cast<uintptr_t>(&primu_svc_gateway));
  for (size_t j = 0; j < sites.size(); ++j) {
    uint32_t idx = sites[j];
    uint32_t num = w[idx] & 0xFFFFFu;
    uint32_t *e = t + j * 4;
    e[0] = EncMovw(12, num & 0xFFFF);
    e[1] = EncMovt(12, num >> 16);
    e[2] = 0xE51FF004u; // ldr pc, [pc, #-4]
    e[3] = gw;
    uint32_t site = start + idx * 4;
    w[idx] = EncBl(site, tramp + (uint32_t)j * 16);
  }
  __builtin___clear_cache(reinterpret_cast<char *>(t),
                          reinterpret_cast<char *>(t) + trampBytes);
  __builtin___clear_cache(reinterpret_cast<char *>(w),
                          reinterpret_cast<char *>(w + words));
  printf("[NATIVE] patched %zu SVC stubs in %08X+%X (trampolines at %08X)\n",
         sites.size(), start, size, tramp);
  return static_cast<int>(sites.size());
}

uint32_t CallGuest(uint32_t fn, uint32_t sp, uint32_t a0, uint32_t a1,
                   uint32_t a2, uint32_t a3, bool *aborted) {
  InstallSignals();
  CallCtx c;
  c.prev = t_ctx;
  t_ctx = &c;
  if (sigsetjmp(c.jb, 1)) {
    t_ctx = c.prev;
    if (aborted)
      *aborted = true;
    return 0;
  }
  const uint32_t args[4] = {a0, a1, a2, a3};
  uint32_t r0 = primu_call_guest(fn, sp & ~7u, args);
  t_ctx = c.prev;
  if (aborted)
    *aborted = false;
  return r0;
}

void Kick(Thread *t) {
  if (!t)
    return;
  t->nativeKickPending.store(true, std::memory_order_release);
  if (t == currentThread)
    return; // handled when the current SVC returns
  auto h = t->NativeHandle();
  if (h)
    pthread_kill(h, SIGUSR2);
}

void CheckPending() {
  Thread *t = currentThread;
  if (!t || !t->nativeKickPending.exchange(false, std::memory_order_acq_rel))
    return;
  if (!t->WaitWhileSuspended() && t_ctx)
    AbortGuestCall();
}

} // namespace NativeShim

#endif // PRIMU_NATIVE_AVAILABLE
