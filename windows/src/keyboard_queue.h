#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace cronq::keyboard_queue {
// One independent queue per producer. A paused producer cannot reserve the head
// of another producer's queue. No allocations, mutexes or OS waits on ingress.
template <class T, unsigned Capacity> class Spsc {
  public:
    static_assert(Capacity && (Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");
    static_assert(std::atomic<unsigned>::is_always_lock_free, "ingress requires lock-free indices");
    bool Push(const T &item) {
        const auto tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) >= Capacity)
            return false;
        data_[tail % Capacity] = item;
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }
    bool Peek(T *item) const {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire))
            return false;
        *item = data_[head % Capacity];
        return true;
    }
    bool Pop(T *item) {
        if (!Peek(item))
            return false;
        head_.fetch_add(1, std::memory_order_release);
        return true;
    }
    unsigned Size() const { return tail_.load(std::memory_order_acquire) - head_.load(std::memory_order_acquire); }
    void Reset() {
        head_ = 0;
        tail_ = 0;
    } // only while producer is stopped
  private:
    std::array<T, Capacity> data_{};
    alignas(64) std::atomic<unsigned> head_{0}, tail_{0};
};
struct Event {
    unsigned vk = 0;
    intptr_t packed = 0;
    uint64_t generation = 0, captured = 0;
    bool clipboard = false;
};
// UI-owned queue after source correlation; generation changes discard old work.
class Delivery {
  public:
    static constexpr unsigned kCapacity = 4096;
    static constexpr uint64_t kMaxAgeMs = 2000;
    uint64_t Generation() const { return generation_.load(std::memory_order_acquire); }
    void Boundary() {
        generation_.fetch_add(1, std::memory_order_acq_rel);
        dropped_ += tail_ - head_;
        head_ = tail_ = 0;
    }
    bool Push(Event event) {
        if (event.generation != Generation() || tail_ - head_ == kCapacity)
            return false;
        data_[tail_++ % kCapacity] = event;
        return true;
    }
    bool Pop(Event *event, uint64_t now) {
        while (head_ != tail_) {
            auto next = data_[head_++ % kCapacity];
            if (next.generation == Generation() && now >= next.captured && now - next.captured <= kMaxAgeMs) {
                *event = next;
                return true;
            }
            ++dropped_;
        }
        return false;
    }
    void DropAll() {
        dropped_ += tail_ - head_;
        head_ = tail_ = 0;
    }
    unsigned Size() const { return tail_ - head_; }
    uint64_t Dropped() const { return dropped_; }

  private:
    std::atomic<uint64_t> generation_{1};
    std::array<Event, kCapacity> data_{};
    unsigned head_ = 0, tail_ = 0;
    uint64_t dropped_ = 0;
};
} // namespace cronq::keyboard_queue
