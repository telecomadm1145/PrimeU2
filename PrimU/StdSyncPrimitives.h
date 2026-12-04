#ifndef STD_SYNC_PRIMITIVES_H
#define STD_SYNC_PRIMITIVES_H

#include "SyncPrimitives.h"

/// Portable ISyncFactory built on the C++ standard library. Used on every
/// platform except Windows, where Win32SyncFactory is kept.
class StdSyncFactory : public ISyncFactory {
public:
  IEvent *CreateEventObject(bool bManualReset, bool bInitialState) override;
  ISemaphore *CreateSemaphoreObject(int initialCount, int maxCount) override;
  ICriticalSection *CreateCriticalSectionObject() override;
  void SleepMillis(uint32_t ms) override;
  void YieldThread() override;
};

#endif // STD_SYNC_PRIMITIVES_H
