#ifndef THREAD_H
#define THREAD_H

#include "SyncPrimitives.h"
#include "executor.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <unicorn/unicorn.h>
#include <unordered_map>

class Thread;
inline thread_local Thread *currentThread = nullptr;

class Thread {
public:
  Thread(VirtPtr start, uint32_t arg, uint8_t priority, size_t stackSize,
         bool deferStart = false);
  ~Thread();

  /// Start the native std::thread that runs ThreadProc().
  void Start();

  /// Sleep this thread natively (interruptible by WakeUp / Terminate).
  void Sleep(uint32_t time);

  /// Suspend execution (blocks before next uc_emu_start, stops running engine).
  bool Suspend();

  /// Resume a suspended thread. Returns true if the thread was suspended.
  bool Resume();

  /// Wake a sleeping or suspended thread. Returns true if the thread was woken.
  bool WakeUp();

  /// Mark thread terminated, wake if suspended/sleeping, and stop uc_engine.
  void Terminate(int32_t exitCode = 0);

  bool IsSuspended() const;
  bool IsTerminated() const;
  int32_t GetExitCode() const;

  void SetPriority(uint8_t priority) { _priority = priority; }
  uint8_t GetPriority() const { return _priority; }

  void SetLastError(uint32_t err);
  uint32_t GetLastError() const;

  void SetGuestDescriptor(VirtPtr desc) {
    _guestDesc.store(desc, std::memory_order_release);
  }
  VirtPtr GetGuestDescriptor() const {
    return _guestDesc.load(std::memory_order_acquire);
  }

  /// Execute arbitrary guest code on this thread's uc_engine.
  /// Used by InterruptController to run ISRs, and by other subsystems
  /// that need to invoke guest functions from host context.
  using Arg = std::optional<uint32_t>;
  /// Returns the guest's r0 when the code returns.
  uint32_t ExecuteCustomCode(VirtPtr pc, Arg a = {}, Arg b = {}, Arg c = {},
                             Arg d = {});

  /// Native backend: block while suspended. Returns false if terminated.
  bool WaitWhileSuspended();
  std::thread::native_handle_type NativeHandle() {
    return _nativeThread.native_handle();
  }
  std::atomic<bool> nativeKickPending{false};

  int GetId() const { return _id; }

  /// Each thread gets its own UC Instance pointing to the shared memory blocks.
  uc_engine *engine() const { return _uc; }

  /// Force this thread out of uc_emu_start so its run loop re-checks its
  /// state (suspend / terminate / GDB halt). Safe to call from any thread.
  /// Replaces the old per-block UC_HOOK_BLOCK poll, which cost a callback on
  /// every translated block.
  void Kick();

private:
  static int GenerateUniqueId();

  void ThreadProc();
  void NativeThreadProc();
  bool MapSharedMemoryToLocalEngine();

  uc_engine *_uc = nullptr;
  std::thread _nativeThread;

  bool inited = false;

  uint8_t _priority;
  int _id;
  size_t _stackSize = 0x2000;
  VirtPtr _stackAddr = 0;

  VirtPtr _startPc;
  uint32_t _startArg;
  VirtPtr _startSp = 0;

  std::atomic<uint32_t> _lastError{0};
  std::atomic<VirtPtr> _guestDesc{0};
  // Kick protocol (see Thread::Kick): _kickPending is set by the kicker and
  // consumed by the run loop; _inEmu is true from just before uc_emu_start
  // until it returns.
  std::atomic<bool> _kickPending{false};
  std::atomic<bool> _inEmu{false};

  mutable std::mutex _stateMutex;
  std::condition_variable _stateCv;
  bool _suspended = false;
  bool _sleeping = false;
  bool _wakeRequested = false;
  bool _terminated = false;
  int32_t _exitCode = 0;

  friend class ThreadManager;
};

#endif
