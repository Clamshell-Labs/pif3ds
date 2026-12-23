// Host implementation of platform::Coroutine (tests and tools).
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

#include "platform/coroutine.h"

namespace pif::platform {
namespace {
struct Impl {
  std::thread thread;
  std::mutex mu;
  std::condition_variable cv;
  bool co_turn = false;  // true while the coroutine side may run
};
static_assert(sizeof(Impl) <= 128, "Coroutine::impl_ too small");
Impl& impl(unsigned char* p) { return *reinterpret_cast<Impl*>(p); }
}  // namespace

Coroutine::Coroutine() { new (impl_) Impl(); }

Coroutine::~Coroutine() {
  Impl& m = impl(impl_);
  if (m.thread.joinable()) {
    if (finished_) m.thread.join();
    else m.thread.detach();  // parked forever; the process is ending
  }
  if (finished_ || !started_) m.~Impl();
}

void Coroutine::entry(void* arg) {
  auto* self = static_cast<Coroutine*>(arg);
  Impl& m = impl(self->impl_);
  {
    std::unique_lock<std::mutex> lk(m.mu);
    m.cv.wait(lk, [&] { return m.co_turn; });
  }
  self->fn_(self->ctx_);
  std::lock_guard<std::mutex> lk(m.mu);
  self->finished_ = true;
  m.co_turn = false;
  m.cv.notify_all();
}

bool Coroutine::start(Fn fn, void* ctx, size_t) {
  Impl& m = impl(impl_);
  if (running()) return false;
  if (m.thread.joinable()) m.thread.join();
  fn_ = fn;
  ctx_ = ctx;
  finished_ = false;
  m.co_turn = false;
  m.thread = std::thread(entry, this);
  started_ = true;
  return true;
}

void Coroutine::resume() {
  Impl& m = impl(impl_);
  if (!running()) return;
  std::unique_lock<std::mutex> lk(m.mu);
  m.co_turn = true;
  m.cv.notify_all();
  m.cv.wait(lk, [&] { return !m.co_turn; });
}

void Coroutine::yield() {
  Impl& m = impl(impl_);
  std::unique_lock<std::mutex> lk(m.mu);
  m.co_turn = false;
  m.cv.notify_all();
  m.cv.wait(lk, [&] { return m.co_turn; });
}

}  // namespace pif::platform
