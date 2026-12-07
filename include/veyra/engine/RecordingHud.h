#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace veyra::engine {

// One mailbox per manual recording. The engine supplies the actual video
// extent; the UI publishes only HUD pixels, without touching a video frame.
struct RecordingHudImage {
    uint64_t extent=0;
    std::vector<uint8_t> rgba; // top-down, premultiplied RGBA8
};
struct RecordingHud {
    std::atomic<uint64_t> extent{0};
    std::atomic<bool> failed{false};

    std::shared_ptr<const RecordingHudImage> snapshot() const {
        std::lock_guard lock(mutex);
        return image;
    }
    void publish(std::shared_ptr<const RecordingHudImage> next) {
        std::lock_guard lock(mutex);
        image.swap(next); // release the old allocation after unlocking
    }

    static uint64_t pack(uint32_t width, uint32_t height) noexcept {
        return (uint64_t(width)<<32)|height;
    }

private:
    mutable std::mutex mutex;
    std::shared_ptr<const RecordingHudImage> image;
};

} // namespace veyra::engine
