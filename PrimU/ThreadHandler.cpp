#include "ThreadHandler.h"
#include "Thread.h"

ThreadManager *ThreadManager::_instance = nullptr;

int ThreadManager::NewThread(VirtPtr start, uint32_t arg, uint8_t priority,
                             size_t stackSize, bool deferStart,
                             VirtPtr guestDesc) {
  Thread *newThread = new Thread(start, arg, priority, stackSize, deferStart);
  if (guestDesc) {
    newThread->SetGuestDescriptor(guestDesc);
  }
  int id = newThread->GetId();
  {
    std::lock_guard<std::mutex> lock(_threadMapMutex);
    _threads[id] = newThread;
  }

  // Start the thread natively (when deferStart is true, ThreadProc blocks on
  // _stateCv before uc_emu_start until Resume() is called)
  newThread->Start();
  return id;
}

int ThreadManager::SetThreadPriority(int threadId, uint8_t priority) {
  Thread *t = GetThread(threadId);
  if (t) {
    t->SetPriority(priority);
    return 1;
  }
  return 0;
}

Thread *ThreadManager::GetThread(int threadId) {
  std::lock_guard<std::mutex> lock(_threadMapMutex);
  auto it = _threads.find(threadId);
  if (it != _threads.end()) {
    return it->second;
  }
  return nullptr;
}

bool ThreadManager::SuspendThread(int threadId) {
  Thread *t = GetThread(threadId);
  return t ? t->Suspend() : false;
}

bool ThreadManager::ResumeThread(int threadId) {
  Thread *t = GetThread(threadId);
  return t ? t->Resume() : false;
}

bool ThreadManager::WakeUpThread(int threadId) {
  Thread *t = GetThread(threadId);
  return t ? t->WakeUp() : false;
}

bool ThreadManager::TerminateThread(int threadId, int32_t exitCode) {
  Thread *t = GetThread(threadId);
  if (!t)
    return false;
  t->Terminate(exitCode);
  return true;
}

void ThreadManager::SetLastError(uint32_t err) {
  if (Thread *t = GetCurrentThread()) {
    t->SetLastError(err);
  } else {
    _fallbackLastError.store(err, std::memory_order_release);
  }
}

uint32_t ThreadManager::GetLastError() const {
  if (Thread *t = currentThread) {
    return t->GetLastError();
  }
  return _fallbackLastError.load(std::memory_order_acquire);
}

void ThreadManager::SetThreadLastError(int threadId, uint32_t err) {
  if (Thread *t = GetThread(threadId)) {
    t->SetLastError(err);
  } else {
    _fallbackLastError.store(err, std::memory_order_release);
  }
}

uint32_t ThreadManager::GetThreadLastError(int threadId) const {
  Thread *t = nullptr;
  {
    std::lock_guard<std::mutex> lock(_threadMapMutex);
    auto it = _threads.find(threadId);
    if (it != _threads.end()) {
      t = it->second;
    }
  }
  if (t) {
    return t->GetLastError();
  }
  return _fallbackLastError.load(std::memory_order_acquire);
}

Thread *ThreadManager::GetCurrentThread() { return currentThread; }

int ThreadManager::GetCurrentThreadId() {
  return currentThread ? currentThread->GetId() : -1;
}
