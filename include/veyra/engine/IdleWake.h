#pragma once
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace veyra::engine {

// Lets an idle loop (paused picture, still image) sleep until either its poll
// interval elapses or a control call (pause, seek, settings, view) needs it.
// A notify that arrives while the loop is busy is kept, so the next wait
// returns at once instead of losing the request. The mutex is a leaf: notify()
// may be called with other locks held, waitFor() takes no other lock.
class IdleWake {
public:
    void notify() {
        {
            std::lock_guard lock(mutex_);
            pending_ = true;
        }
        cv_.notify_all();
    }
    // True when woken by notify(), false when the interval elapsed.
    template <class Rep, class Period>
    bool waitFor(std::chrono::duration<Rep, Period> interval) {
        std::unique_lock lock(mutex_);
        const bool woken = cv_.wait_for(lock, interval, [&] { return pending_; });
        pending_ = false;
        return woken;
    }

private:
    std::mutex mutex_;
    std::condition_variable cv_;
    bool pending_ = false;
};

} // namespace veyra::engine
