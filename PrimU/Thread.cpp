#include "Thread.h"
#include "GdbStub.h"
#include "MemoryManager.h"
#include "ThreadHandler.h"
#include "Perf.h"
#include "NativeShim.h"

int Thread::GenerateUniqueId() {
  static std::atomic<int> currentInt = -1;
  return ++currentInt;
}

Thread::Thread(VirtPtr start, uint32_t arg, uint8_t priority, size_t stackSize,
               bool deferStart)
    : _priority(priority), _id(GenerateUniqueId()), _startPc(start),
      _startArg(arg), _suspended(deferStart) {

  if (stackSize != 0)
    _stackSize = stackSize;

  // Natively, HLE handlers run on the guest stack, so give it room.
  if (NativeShim::Enabled() && _stackSize < 0x80000)
    _stackSize = 0x80000;
  sMemoryManager->DyanmicAlloc(&_stackAddr, _stackSize);
  _startSp = sMemoryManager->GetAllocSize(_stackAddr) + _stackAddr;
  printf("Thread [%i] -> %08X stack starts at %08X and ends at %08X\n", _id,
         start, _startSp, _stackAddr);

  if (NativeShim::Enabled())
    return;
  // Initialize the thread's own Unicorn engine instance
  uc_err err = uc_open(UC_ARCH_ARM, UC_MODE_THUMB, &_uc);
  if (err != UC_ERR_OK) {
    printf("Failed on uc_open with error returned: %u\n", err);
  }
}

Thread::~Thread() {
  Terminate(0);
  if (_nativeThread.joinable()) {
    if (std::this_thread::get_id() != _nativeThread.get_id()) {
      _nativeThread.join();
    } else {
      _nativeThread.detach();
    }
  }
  if (_stackAddr) {
    sMemoryManager->DynamicFree(_stackAddr);
    _stackAddr = 0;
  }
  if (_uc) {
    uc_close(_uc);
    _uc = nullptr;
  }
}

void Thread::Kick() {
  if (NativeShim::Enabled()) {
    NativeShim::Kick(this);
    return;
  }
  if (!_uc)
    return;
  // From inside this thread's own hook (e.g. an SVC suspending itself) the
  // engine is running, so a single uc_emu_stop always takes effect.
  if (currentThread == this) {
    uc_emu_stop(_uc);
    return;
  }
  _kickPending.store(true, std::memory_order_release);
  // uc_emu_stop is a no-op while the engine is not (yet) running, and
  // uc_emu_start clears any earlier stop request. So keep stopping until the
  // run loop has consumed the kick (cleared _kickPending) or is outside
  // uc_emu_start (it then consumes the kick before the next start). The race
  // window is a few microseconds; the 2 ms cap only guards against bugs.
  auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(2);
  do {
    uc_emu_stop(_uc);
    if (!_kickPending.load(std::memory_order_acquire) ||
        !_inEmu.load(std::memory_order_acquire))
      return;
    std::this_thread::yield();
  } while (std::chrono::steady_clock::now() < deadline);
}

bool Thread::MapSharedMemoryToLocalEngine() {
  for (auto *block : sMemoryManager->GetMemoryBlocks()) {
    uc_err err = uc_mem_map_ptr(_uc, block->GetVAddr(), block->GetSize(),
                                UC_PROT_ALL, block->GetRAddr());
    if (err != UC_ERR_OK) {
      printf(
          "Failed to map memory block %08lX into Thread %d's uc_engine: %u\n",
          (uint32_t)block->GetVAddr(), _id, err);
      return false;
    }
  }
  return true;
}

void Thread::Start() { _nativeThread = std::thread(&Thread::ThreadProc, this); }

bool Thread::Suspend() {
  uc_engine *ucToStop = nullptr;
  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    if (_terminated)
      return false;
    _suspended = true;
    VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
    if (desc) {
      auto *real = reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
      if (real) {
        uint16_t &flags = *reinterpret_cast<uint16_t *>(real + 0x20);
        flags |= static_cast<uint16_t>(0x08);
      }
    }
    ucToStop = _uc;
  }
  if (ucToStop) {
    Kick();
  }
  return true;
}

bool Thread::Resume() {
  bool resumed = false;
  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    if (_terminated)
      return false;
    if (_suspended) {
      _suspended = false;
      VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
      if (desc) {
        auto *real =
            reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
        if (real) {
          uint16_t &flags = *reinterpret_cast<uint16_t *>(real + 0x20);
          flags &= ~static_cast<uint16_t>(0x08);
        }
      }
      resumed = true;
    }
  }
  if (resumed) {
    _stateCv.notify_all();
  }
  return resumed;
}

bool Thread::WakeUp() {
  bool woken = false;
  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    if (_terminated)
      return false;
    if (_sleeping || _suspended) {
      woken = true;
      if (_sleeping) {
        _wakeRequested = true;
      }
      _suspended = false;
      VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
      if (desc) {
        auto *real =
            reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
        if (real) {
          *reinterpret_cast<uint16_t *>(real + 0x1E) = 0;
          uint16_t &flags = *reinterpret_cast<uint16_t *>(real + 0x20);
          flags &= ~static_cast<uint16_t>(0x08);
        }
      }
    }
  }
  if (woken) {
    _stateCv.notify_all();
  }
  return woken;
}

void Thread::Terminate(int32_t exitCode) {
  uc_engine *ucToStop = nullptr;
  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    _exitCode = exitCode;
    _terminated = true;
    _suspended = false;
    _wakeRequested = true;
    VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
    if (desc) {
      auto *real = reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
      if (real) {
        *reinterpret_cast<int32_t *>(real + 0x0C) = exitCode;
        uint16_t &flags = *reinterpret_cast<uint16_t *>(real + 0x20);
        flags &= ~static_cast<uint16_t>(0x08);
      }
    }
    ucToStop = _uc;
  }
  _stateCv.notify_all();
  if (ucToStop) {
    Kick();
  }
}

bool Thread::IsSuspended() const {
  std::lock_guard<std::mutex> lk(_stateMutex);
  return _suspended;
}

bool Thread::IsTerminated() const {
  std::lock_guard<std::mutex> lk(_stateMutex);
  return _terminated;
}

int32_t Thread::GetExitCode() const {
  std::lock_guard<std::mutex> lk(_stateMutex);
  return _exitCode;
}

void Thread::SetLastError(uint32_t err) {
  _lastError.store(err, std::memory_order_release);
  VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
  if (desc) {
    auto *real = reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
    if (real) {
      *reinterpret_cast<uint32_t *>(real + 0x10) = err;
    }
  }
}

uint32_t Thread::GetLastError() const {
  return _lastError.load(std::memory_order_acquire);
}

bool Thread::WaitWhileSuspended() {
  std::unique_lock<std::mutex> lk(_stateMutex);
  _stateCv.wait(lk, [this] { return !_suspended || _terminated; });
  return !_terminated;
}

void Thread::NativeThreadProc() {
  if (!WaitWhileSuspended()) {
    currentThread = nullptr;
    return;
  }
  bool aborted = false;
  uint32_t r0 = NativeShim::CallGuest(_startPc, _startSp, _startArg, 0, 0, 0,
                                      &aborted);
  if (!aborted)
    Terminate(static_cast<int32_t>(r0));
  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    _terminated = true;
    _suspended = false;
  }
  _stateCv.notify_all();
  currentThread = nullptr;
  printf("Emulated Thread %d exited.\n", _id);
}

void Thread::ThreadProc() {
  printf("Starting native thread for emulated Thread %d\n", _id);
  currentThread = this;
  if (NativeShim::Enabled()) {
    NativeThreadProc();
    return;
  }
  if (!MapSharedMemoryToLocalEngine()) {
    printf("Thread %d shutting down due to memory mapping failure.\n", _id);
    {
      std::lock_guard<std::mutex> lk(_stateMutex);
      _terminated = true;
    }
    _stateCv.notify_all();
    currentThread = nullptr;
    return;
  }

  // Set up initial registers
  uint32_t initLr = 0xDEADC0DE;
  uc_reg_write(_uc, UC_ARM_REG_R0, &_startArg);
  uc_reg_write(_uc, UC_ARM_REG_SP, &_startSp);
  uc_reg_write(_uc, UC_ARM_REG_LR, &initLr);
  uc_reg_write(_uc, UC_ARM_REG_PC, &_startPc);

  sExecutor->RegisterHooksForEngine(_uc);

  // Register this thread with the GDB stub
  sGdbStub->RegisterThread(this);

  // If this is the first thread and GDB is active, wait for debugger
  if (_id == 0) {
    sGdbStub->WaitForDebugger();
  }

  // Main execution loop
  VirtPtr pc = _startPc;
  bool firstRun = true;
  while (1) {
    // Wait while suspended (or exit immediately if terminated)
    {
      std::unique_lock<std::mutex> lk(_stateMutex);
      _stateCv.wait(lk, [this] { return !_suspended || _terminated; });
      if (_terminated)
        break;
    }

    // GDB: block if all-stopped; returns count (0=run, 1=step, -1=exit)
    int emuCount = sGdbStub->WaitIfHalted(_id);
    if (emuCount < 0)
      break;

    // Re-check suspension/termination after WaitIfHalted without holding
    // _stateMutex during uc_emu_start or WaitIfHalted
    {
      std::lock_guard<std::mutex> lk(_stateMutex);
      if (_terminated)
        break;
      if (_suspended)
        continue;
      // Set under _stateMutex: a Kick() issued after Suspend()/Terminate()
      // changed state either sees _inEmu == false (and we re-check state on
      // the next iteration) or keeps stopping us until we consume it.
      _inEmu.store(true, std::memory_order_release);
    }
    if (_kickPending.exchange(false, std::memory_order_acq_rel)) {
      _inEmu.store(false, std::memory_order_release);
      continue;
    }

    VirtPtr runPc = pc;
    if (!firstRun) {
      uint32_t cpsr = 0;
      uc_reg_read(_uc, UC_ARM_REG_CPSR, &cpsr);
      if (cpsr & (1u << 5))
        runPc |= 1u;
    }
    firstRun = false;

    g_gdbBpHit = false;
    uc_err err = uc_emu_start(_uc, runPc, 0, 0, (uint32_t)emuCount);
    _kickPending.store(false, std::memory_order_release);
    _inEmu.store(false, std::memory_order_release);
    PERF_COUNT(emuStarts);

    if (IsTerminated())
      break;

    if (err == UC_ERR_INSN_INVALID) {
      uc_reg_read(_uc, UC_ARM_REG_PC, &pc);
      auto pp = __GET(uint32_t *, pc);
      if (!pc)
        break;
      if (*pp != 0xee17ff7e)
        break;
      uint32_t cpsr;
      uc_reg_read(_uc, UC_ARM_REG_CPSR, &cpsr);
      cpsr |= (1 << 30);
      uc_reg_write(_uc, UC_ARM_REG_CPSR, &cpsr);
      pc += 4;
      uc_reg_write(_uc, UC_ARM_REG_PC, &pc);
      continue;
    }

    if (err) {
      uint32_t curPc = 0;
      uc_reg_read(_uc, UC_ARM_REG_PC, &curPc);
      if ((curPc & ~1u) == 0xDEADC0DE) {
        uint32_t r0 = 0;
        uc_reg_read(_uc, UC_ARM_REG_R0, &r0);
        Terminate(static_cast<int32_t>(r0));
        break;
      }
      printf("Thread %d emu_start returned: %u (%s)\n", _id, err,
             uc_strerror(err));
      break;
    }

    uc_reg_read(_uc, UC_ARM_REG_PC, &pc);

    // GDB: breakpoint hit?
    if (g_gdbBpHit) {
      g_gdbBpHit = false;
      sGdbStub->NotifyStop(_uc, GdbStopReason::Breakpoint, g_gdbBpAddr);
      continue;
    }
    // GDB: step complete?
    if (emuCount == 1) {
      sGdbStub->NotifyStop(_uc, GdbStopReason::Step, pc);
      continue;
    }
  }

  {
    std::lock_guard<std::mutex> lk(_stateMutex);
    _terminated = true;
    _suspended = false;
  }
  _stateCv.notify_all();
  currentThread = nullptr;
  printf("Emulated Thread %d exited.\n", _id);
}

void Thread::Sleep(uint32_t time) {
  if (time == 0) {
    g_SyncFactory->YieldThread();
    return;
  }
  std::unique_lock<std::mutex> lk(_stateMutex);
  if (_terminated)
    return;
  _sleeping = true;
  _wakeRequested = false;
  VirtPtr desc = _guestDesc.load(std::memory_order_acquire);
  if (desc) {
    auto *real = reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
    if (real) {
      *reinterpret_cast<uint16_t *>(real + 0x1E) = static_cast<uint16_t>(time);
    }
  }
  auto woken = [this] { return _wakeRequested || _terminated; };
  if (time == 0xFFFFFFFFu)
    _stateCv.wait(lk, woken);
  else
    _stateCv.wait_for(lk, std::chrono::milliseconds(time), woken);
  _sleeping = false;
  _wakeRequested = false;
  if (desc) {
    auto *real = reinterpret_cast<uint8_t *>(sMemoryManager->GetRealAddr(desc));
    if (real) {
      *reinterpret_cast<uint16_t *>(real + 0x1E) = 0;
    }
  }
}

uint32_t Thread::ExecuteCustomCode(VirtPtr pc, Arg a, Arg b, Arg c, Arg d) {
  if (NativeShim::Enabled()) {
    return NativeShim::CallGuest(pc, _startSp, a.value_or(0), b.value_or(0),
                                 c.value_or(0), d.value_or(0));
  }
  if (!inited) {
    if (!MapSharedMemoryToLocalEngine()) {
      printf("Thread %d shutting down due to memory mapping failure.\n", _id);
      return 0;
    }
    sExecutor->RegisterHooksForEngine(_uc);
    inited = true;
  }
  // Set up ARM calling convention registers R0-R3
  if (a.has_value()) {
    uint32_t val = a.value();
    uc_reg_write(_uc, UC_ARM_REG_R0, &val);
  }
  if (b.has_value()) {
    uint32_t val = b.value();
    uc_reg_write(_uc, UC_ARM_REG_R1, &val);
  }
  if (c.has_value()) {
    uint32_t val = c.value();
    uc_reg_write(_uc, UC_ARM_REG_R2, &val);
  }
  if (d.has_value()) {
    uint32_t val = d.value();
    uc_reg_write(_uc, UC_ARM_REG_R3, &val);
  }

  // Set LR to magic value; when guest code does BX LR, it jumps to
  // 0xDEADC0DE which triggers an address fault and we detect return.
  uint32_t lr = 0xDEADC0DE;
  uc_reg_write(_uc, UC_ARM_REG_LR, &lr);
  uc_reg_write(_uc, UC_ARM_REG_PC, &pc);
  uc_reg_write(_uc, UC_ARM_REG_SP, &_startSp);

  VirtPtr current_pc = pc;
  while (1) {
    uc_err err = uc_emu_start(_uc, current_pc, 0, 0, 0);
    if (err == UC_ERR_INSN_INVALID) {
        uc_reg_read(_uc, UC_ARM_REG_PC, &pc);
        {
            uint32_t r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, sp, pc, lr;
            void* args[16] = { &r0, &r1, &r2,  &r3,  &r4,  &r5, &r6, &r7,
                              &r8, &r9, &r10, &r11, &r12, &sp, &lr, &pc };
            int regs[16] = { UC_ARM_REG_R0,  UC_ARM_REG_R1, UC_ARM_REG_R2,  UC_ARM_REG_R3,
                            UC_ARM_REG_R4,  UC_ARM_REG_R5, UC_ARM_REG_R6,  UC_ARM_REG_R7,
                            UC_ARM_REG_R8,  UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11,
                            UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR,  UC_ARM_REG_PC };
            uc_reg_read_batch(_uc, regs, args, 16);
            printf("    r0: %08X|%i\n    r1: %08X|%i\n    r2: %08X|%i\n    r3: %08X|%i\n "
                "   r4: %08X|%i\n"
                "    r5: %08X|%i\n    r6: %08X|%i\n    r7: %08X|%i\n    r8: %08X|%i\n "
                "   r9: %08X|%i\n"
                "   r10: %08X|%i\n   r11: %08X|%i\n   r12: %08X|%i\n"
                "    sp: %08X\n    pc: %08X\n    lr: %08X\n",
                r0, r0, r1, r1, r2, r2, r3, r3, r4, r4, r5, r5, +r6, r6, r7, r7, r8,
                r8, r9, r9, r10, r10, r11, r11, r12, r12, sp, pc, lr);
        }
        auto pp = __GET(uint32_t*, pc);
        if (!pc)
            break;
        if (*pp != 0xee17ff7e)
            break;
        uint32_t cpsr;
        uc_reg_read(_uc, UC_ARM_REG_CPSR, &cpsr);
        cpsr |= (1 << 30);
        uc_reg_write(_uc, UC_ARM_REG_CPSR, &cpsr);
        pc += 4;
        uc_reg_write(_uc, UC_ARM_REG_PC, &pc);
        continue;
    }

    if (err) {
      uc_reg_read(_uc, UC_ARM_REG_PC, &current_pc);
      if (current_pc == 0xDEADC0DE)
        break;
      printf("Thread %d ExecuteCustomCode error: %u (%s) %p\n", _id, err,
             uc_strerror(err), (void *)(uintptr_t)current_pc);
      break;
    }
  }
  uint32_t r0 = 0;
  uc_reg_read(_uc, UC_ARM_REG_R0, &r0);
  return r0;
}