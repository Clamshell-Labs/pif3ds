#include <3ds.h>

#include <new>

#include "platform/coroutine.h"

namespace pif::platform {
namespace {
struct Impl {
  Thread thread = nullptr;
  LightEvent to_co{}, to_main{};
};
static_assert(sizeof(Impl) <= 128, "Coroutine::impl_ too small");
Impl& impl(unsigned char* p) { return *reinterpret_cast<Impl*>(p); }
}  // namespace

Coroutine::Coroutine() { new (impl_) Impl(); }

Coroutine::~Coroutine() {
  Impl& m = impl(impl_);
  // A coroutine still parked in yield() at exit is left to the OS.
  if (m.thread && finished_) {
    threadJoin(m.thread, U64_MAX);
    threadFree(m.thread);
  }
}

void Coroutine::entry(void* arg) {
  auto* self = static_cast<Coroutine*>(arg);
  Impl& m = impl(self->impl_);
  LightEvent_Wait(&m.to_co);
  self->fn_(self->ctx_);
  self->finished_ = true;
  __sync_synchronize();
  LightEvent_Signal(&m.to_main);
}

bool Coroutine::start(Fn fn, void* ctx, size_t stack_bytes) {
  Impl& m = impl(impl_);
  if (running()) return false;
  if (m.thread) {
    threadJoin(m.thread, U64_MAX);
    threadFree(m.thread);
    m.thread = nullptr;
  }
  fn_ = fn;
  ctx_ = ctx;
  finished_ = false;
  LightEvent_Init(&m.to_co, RESET_ONESHOT);
  LightEvent_Init(&m.to_main, RESET_ONESHOT);
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  // Same core as the main thread (strict hand-off: never both running), so
  // no cache or core-affinity concerns.
  m.thread = threadCreate(entry, this, stack_bytes, prio, -2, false);
  started_ = m.thread != nullptr;
  return started_;
}

void Coroutine::resume() {
  Impl& m = impl(impl_);
  if (!running()) return;
  LightEvent_Signal(&m.to_co);
  LightEvent_Wait(&m.to_main);
  __sync_synchronize();
}

void Coroutine::yield() {
  Impl& m = impl(impl_);
  __sync_synchronize();
  LightEvent_Signal(&m.to_main);
  LightEvent_Wait(&m.to_co);
}

}  // namespace pif::platform
