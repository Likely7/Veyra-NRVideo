// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <array>
#include <cstdint>

namespace veyra::diagnostics {

// Opt-in checkpoints on the presenting thread. Only the first call and slow
// calls are published, after the renderer has returned from Present.
class PresentCallTrace {
public:
    PresentCallTrace(int64_t begin, uint64_t source, uint64_t batch, bool generated) noexcept;
    ~PresentCallTrace();
    PresentCallTrace(const PresentCallTrace&)=delete;
    PresentCallTrace& operator=(const PresentCallTrace&)=delete;
    static void mark(const char* name) noexcept;
    void finish(int64_t call, int64_t end, bool presented) noexcept;

private:
    struct Point { const char* name; int64_t end; };
    static thread_local PresentCallTrace* active_;
    PresentCallTrace* previous_=nullptr;
    std::array<Point,64> points_;
    unsigned count_=0;
    int64_t begin_=0;
    uint64_t source_=0,batch_=0;
    bool generated_=false, armed_=false;
};

} // namespace veyra::diagnostics
