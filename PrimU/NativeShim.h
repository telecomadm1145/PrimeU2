#pragma once
// Native ("shim") execution backend.
//
// On 32-bit ARM Linux hosts (real hardware, or any host under qemu-user) the
// firmware's ARM code can run directly on the CPU instead of inside Unicorn:
//   * guest memory is mmap'd at its guest address, so guest == host pointers;
//   * every SVC stub (push {r0}; push {lr}; svc N) is rewritten to
//     push {r0}; push {lr}; bl <trampoline N>, and the trampoline calls the
//     HLE dispatcher directly (no trap, no signal);
//   * guest threads and ISRs are plain host function calls on a guest stack.
//
// Select with PRIMU_BACKEND=native|unicorn. Native is the default when it is
// available (ARM32 Linux builds), Unicorn everywhere else.

#include <cstddef>
#include <cstdint>

class Thread;

namespace NativeShim {

/// True when the native backend is compiled in and selected.
bool Enabled();

/// Map [addr, addr+size) at exactly that host address (RWX, zeroed).
/// Returns the host pointer (== addr) or nullptr.
void *MapFixed(uint32_t addr, size_t size);
void Unmap(uint32_t addr, size_t size);

/// Rewrite all SVC stubs in [start, start+size). Returns the number patched.
int PatchModule(uint32_t start, uint32_t size);

/// Call guest function `fn` (ARM, or Thumb if bit 0 set) with r0..r3 on the
/// guest stack `sp`. Returns r0. If the call is aborted (thread terminated
/// or a fault), returns 0 and sets *aborted.
uint32_t CallGuest(uint32_t fn, uint32_t sp, uint32_t a0, uint32_t a1,
                   uint32_t a2, uint32_t a3, bool *aborted = nullptr);

/// Interrupt a thread that may be running guest code so it re-checks its
/// suspend/terminate state.
void Kick(Thread *t);

/// Called on the current thread after every SVC and from the kick signal:
/// blocks while suspended, unwinds out of guest code when terminated.
void CheckPending();

} // namespace NativeShim
