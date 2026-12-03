#ifndef THREAD_HANDLER_H
#define THREAD_HANDLER_H

#include "common.h"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <queue>
#include <thread>
#include <unordered_map>

class Thread;

// Windows.h defines macros that collide with our method names
#undef GetCurrentThread
#undef GetCurrentThreadId
#undef SetThreadPriority

/// Manages all emulated guest threads.
/// Renamed from the original `StateManager` to reflect its actual
/// responsibility.
class ThreadManager {
public:
  static ThreadManager *GetInstance() {
    return !_instance ? _instance = new ThreadManager : _instance;
  }

  int NewThread(VirtPtr start, uint32_t arg = 0,
                uint8_t priority = THREAD_PRIORITY_NORMAL,
                size_t stackSize = 0x2000, bool deferStart = false,
                VirtPtr guestDesc = 0);

  int SetThreadPriority(int threadId, uint8_t priority);
  Thread *GetThread(int threadId);

  bool SuspendThread(int threadId);
  bool ResumeThread(int threadId);
  bool WakeUpThread(int threadId);
  bool TerminateThread(int threadId, int32_t exitCode = 0);

  void SetLastError(uint32_t err);
  uint32_t GetLastError() const;
  void SetThreadLastError(int threadId, uint32_t err);
  uint32_t GetThreadLastError(int threadId) const;

  // Called from within an emulated thread to get its active Thread back-pointer
  Thread *GetCurrentThread();
  int GetCurrentThreadId();

private:
  ThreadManager() {}
  ~ThreadManager() {}
  ThreadManager(ThreadManager const &) = delete;
  void operator=(ThreadManager const &) = delete;
  static ThreadManager *_instance;

  mutable std::mutex _threadMapMutex;
  std::unordered_map<int, Thread *> _threads;
  std::atomic<uint32_t> _fallbackLastError{0};
  friend class Thread;
};

#define sThreadHandler ThreadManager::GetInstance()

#endif
