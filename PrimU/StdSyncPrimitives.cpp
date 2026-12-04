#include "StdSyncPrimitives.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {

constexpr uint32_t kInfinite = 0xFFFFFFFF;

// Waits on cv until pred() holds, honouring the Win32-style timeout
// (0xFFFFFFFF = forever). Returns pred().
template <class Pred>
bool WaitFor(std::condition_variable &cv, std::unique_lock<std::mutex> &lk,
             uint32_t timeoutMillis, Pred pred) {
  if (timeoutMillis == kInfinite) {
    cv.wait(lk, pred);
    return true;
  }
  return cv.wait_for(lk, std::chrono::milliseconds(timeoutMillis), pred);
}

class StdEvent : public IEvent {
public:
  StdEvent(bool manualReset, bool initialState)
      : _manual(manualReset), _signaled(initialState) {}
  void Set() override {
    {
      std::lock_guard<std::mutex> lk(_m);
      _signaled = true;
    }
    if (_manual)
      _cv.notify_all();
    else
      _cv.notify_one();
  }
  void Reset() override {
    std::lock_guard<std::mutex> lk(_m);
    _signaled = false;
  }
  bool Wait(uint32_t timeoutMillis) override {
    std::unique_lock<std::mutex> lk(_m);
    if (!WaitFor(_cv, lk, timeoutMillis, [this] { return _signaled; }))
      return false;
    if (!_manual)
      _signaled = false; // auto-reset releases exactly one waiter
    return true;
  }

private:
  std::mutex _m;
  std::condition_variable _cv;
  bool _manual;
  bool _signaled;
};

class StdSemaphore : public ISemaphore {
public:
  StdSemaphore(int initialCount, int maxCount)
      : _count(initialCount), _max(maxCount) {}
  bool Wait(uint32_t timeoutMillis) override {
    std::unique_lock<std::mutex> lk(_m);
    if (!WaitFor(_cv, lk, timeoutMillis, [this] { return _count > 0; }))
      return false;
    --_count;
    return true;
  }
  void Release(int releaseCount, int *previousCount) override {
    int prev;
    {
      std::lock_guard<std::mutex> lk(_m);
      prev = _count;
      // Like ReleaseSemaphore: exceeding the maximum leaves the count as is.
      if (releaseCount > 0 && _count + releaseCount <= _max)
        _count += releaseCount;
    }
    if (previousCount)
      *previousCount = prev;
    _cv.notify_all();
  }

private:
  std::mutex _m;
  std::condition_variable _cv;
  int _count;
  int _max;
};

// CRITICAL_SECTION is recursive, so this is too.
class StdCriticalSection : public ICriticalSection {
public:
  void Enter() override { _m.lock(); }
  void Leave() override { _m.unlock(); }

private:
  std::recursive_mutex _m;
};

} // namespace

IEvent *StdSyncFactory::CreateEventObject(bool bManualReset,
                                          bool bInitialState) {
  return new StdEvent(bManualReset, bInitialState);
}

ISemaphore *StdSyncFactory::CreateSemaphoreObject(int initialCount,
                                                  int maxCount) {
  return new StdSemaphore(initialCount, maxCount);
}

ICriticalSection *StdSyncFactory::CreateCriticalSectionObject() {
  return new StdCriticalSection();
}

void StdSyncFactory::SleepMillis(uint32_t ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void StdSyncFactory::YieldThread() { std::this_thread::yield(); }
