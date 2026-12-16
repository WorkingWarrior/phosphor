#pragma once

// Cross-task snapshots (architecture/gui-lvgl/02-target-architecture.md 4.2).
//
// MuxSnapshot<T, Lock>: a small trivially copyable struct written by one task and read by others. The writer copies
// the whole struct in under the lock, a reader copies it out under the lock: a reader never sees a mix of two writes.
// The critical section is a memcpy of at most 256 B; nothing in it allocates, logs or blocks. (A sequence lock over a
// plain struct would be a data race, see 4.2; this is the portMUX copy the contract allows instead.)
//
// SharedSnapshot<T, Mutex>: larger or non-trivial state (strings, vectors). The writer publishes a new immutable
// object by swapping a std::shared_ptr<const T> under the mutex; readers take the pointer under the mutex and use the
// object outside it, for as long as they hold the pointer. The mutex is held for the pointer copy only.
//
// No ESP dependency: Lock and Mutex are any types with lock()/unlock() (a portMUX or a FreeRTOS mutex on the board,
// std::mutex in firmware/test/snapshot_host_test.cpp).

#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <utility>

template <class T, class Lock>
class MuxSnapshot {
  static_assert(std::is_trivially_copyable<T>::value, "MuxSnapshot copies with memcpy");
  static_assert(sizeof(T) <= 256, "MuxSnapshot holds the lock for the copy: keep it small (4.2)");

 public:
  void publish(const T &v)
  {
    lock_.lock();
    memcpy(&value_, &v, sizeof(T));
    gen_++;
    lock_.unlock();
  }

  T read() const
  {
    T out;
    lock_.lock();
    memcpy(&out, &value_, sizeof(T));
    lock_.unlock();
    return out;
  }

  // The value and how many times it was published, taken together.
  T read(uint32_t &gen) const
  {
    T out;
    lock_.lock();
    memcpy(&out, &value_, sizeof(T));
    gen = gen_;
    lock_.unlock();
    return out;
  }

 private:
  mutable Lock lock_;
  T value_{};
  uint32_t gen_ = 0;
};

template <class T, class Mutex>
class SharedSnapshot {
 public:
  using Ptr = std::shared_ptr<const T>;

  void publish(Ptr next)
  {
    lock_.lock();
    cur_.swap(next);
    gen_++;
    lock_.unlock();
    // the previous object (now in next) is released here, outside the lock, if no reader holds it
  }

  Ptr get() const
  {
    lock_.lock();
    Ptr p = cur_;
    lock_.unlock();
    return p;
  }

  uint32_t gen() const
  {
    lock_.lock();
    uint32_t g = gen_;
    lock_.unlock();
    return g;
  }

 private:
  mutable Mutex lock_;
  Ptr cur_;
  uint32_t gen_ = 0;
};
