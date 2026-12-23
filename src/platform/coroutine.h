#pragma once
#include <cstddef>

// A function run as a coroutine on its own thread (D-045). Only one side runs
// at a time: resume() blocks the caller until the coroutine yields or ends,
// and yield() blocks the coroutine until the next resume(). Code on either
// side can therefore read and write shared state without locks, and the
// battle engine (which calls the scene and waits for answers deep inside its
// phases) runs unchanged while the UI keeps drawing at 60 fps.
//
// The 3DS build uses a libctru thread and two LightEvents
// (coroutine_3ds.cpp); host tests use std::thread (host/coroutine.cpp).
namespace pif::platform {

class Coroutine {
 public:
  using Fn = void (*)(void* ctx);

  Coroutine();
  ~Coroutine();
  Coroutine(const Coroutine&) = delete;
  Coroutine& operator=(const Coroutine&) = delete;

  // Creates the thread, parked until the first resume(). False if a
  // coroutine is still running or the thread could not be created.
  bool start(Fn fn, void* ctx, size_t stack_bytes);
  // Main side: runs the coroutine until its next yield() or its end.
  void resume();
  // Coroutine side: hands control back to the main side.
  void yield();
  bool running() const { return started_ && !finished_; }
  bool finished() const { return finished_; }

 private:
  static void entry(void* self);

  Fn fn_ = nullptr;
  void* ctx_ = nullptr;
  bool started_ = false;
  volatile bool finished_ = false;
  alignas(8) unsigned char impl_[128];
};

}  // namespace pif::platform
