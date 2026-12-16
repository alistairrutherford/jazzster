#pragma once

#include <array>
#include <atomic>

namespace chordcore {

/**
 * Lock-free hand-off of a value from one writer thread to one reader thread (e.g. UI -> audio).
 *
 * The writer fills back() and calls publish(); the reader calls consume() and, if it returns true,
 * front() holds the newest published value. Neither side blocks or allocates, and the reader may
 * modify its front() freely: it is never shared with the writer while the reader owns it.
 */
template <typename T>
class TripleBuffer {
public:
    /** Writer only: the buffer to fill before publish(). Its old contents are stale. */
    T& back() { return buffers_[static_cast<std::size_t>(back_)]; }

    /** Writer only: makes back() the newest value. */
    void publish() { back_ = middle_.exchange(back_ | kDirty, std::memory_order_acq_rel) & kIndex; }

    /** Reader only: adopts the newest published value, if there is one. */
    bool consume() {
        if ((middle_.load(std::memory_order_acquire) & kDirty) == 0) return false;
        front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kIndex;
        return true;
    }

    /** Reader only. */
    T& front() { return buffers_[static_cast<std::size_t>(front_)]; }
    const T& front() const { return buffers_[static_cast<std::size_t>(front_)]; }

private:
    static constexpr int kDirty = 4;
    static constexpr int kIndex = 3;

    std::array<T, 3> buffers_{};
    int front_ = 0;
    int back_ = 1;
    std::atomic<int> middle_{2};
};

}  // namespace chordcore
