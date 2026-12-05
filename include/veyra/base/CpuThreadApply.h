#pragma once

// Windows half of CpuThreadPolicy. The policy header stays free of Win32 so
// the count and priority tests can build with g++.

#include "veyra/base/CpuThreadPolicy.h"

#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <avrt.h>
#include <cstdlib>

namespace veyra::base {

// Physical cores from GetLogicalProcessorInformationEx(RelationProcessorCore).
// One record per physical core. If the call fails, physical stays 0 and the
// budget does not assume SMT. Fact: this is a core count, not an affinity mask.
inline CpuTopology currentCpuTopology() noexcept {
    const unsigned reported = std::thread::hardware_concurrency();
    CpuTopology topo{reported == 0 ? 1u : reported, 0};
    DWORD bytes = 0;
    if (GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bytes)) return topo;
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes == 0 || bytes > (1u << 20)) return topo;
    auto* buffer = static_cast<unsigned char*>(std::malloc(bytes));
    if (buffer == nullptr) return topo;
    struct Release {
        unsigned char* pointer;
        ~Release() { std::free(pointer); }
    } release{buffer};
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer), &bytes)) {
        return topo;
    }
    unsigned cores = 0;
    DWORD offset = 0;
    while (offset < bytes) {
        auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer + offset);
        if (info->Size == 0 || offset + info->Size > bytes) break;
        if (info->Relationship == RelationProcessorCore) ++cores;
        offset += info->Size;
    }
    if (cores > 0 && cores <= topo.logical) topo.physical = cores;
    return topo;
}

// Joins the MMCSS task for this role and sets the Win32 base priority.
// Does not pin the thread. The MMCSS registration is reverted when the scope
// ends, which should be before the thread function returns.
class ThreadScheduleScope {
public:
    explicit ThreadScheduleScope(ThreadRole role) noexcept {
        const ThreadSchedule schedule = scheduleFor(role);
        SetThreadPriority(GetCurrentThread(), win32ThreadPriority(schedule.priority));
        if (schedule.mmcssTask == nullptr) return;
        DWORD index = 0;
        task_ = AvSetMmThreadCharacteristicsW(schedule.mmcssTask, &index);
    }
    ~ThreadScheduleScope() {
        if (task_ != nullptr) AvRevertMmThreadCharacteristics(task_);
    }
    ThreadScheduleScope(const ThreadScheduleScope&) = delete;
    ThreadScheduleScope& operator=(const ThreadScheduleScope&) = delete;
    bool multimediaClass() const noexcept { return task_ != nullptr; }

private:
    HANDLE task_ = nullptr;
};

} // namespace veyra::base

#else

namespace veyra::base {
inline CpuTopology currentCpuTopology() noexcept {
    const unsigned reported = std::thread::hardware_concurrency();
    return {reported == 0 ? 1u : reported, 0};
}
} // namespace veyra::base

#endif
