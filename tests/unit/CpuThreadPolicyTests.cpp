#include "veyra/base/CpuThreadPolicy.h"

#include <cstdio>
#include <cwchar>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

using veyra::base::CpuTopology;
using veyra::base::LiveCodec;
using veyra::base::ThreadPriorityClass;
using veyra::base::ThreadRole;
using veyra::base::backgroundThreads;
using veyra::base::fileDecodeThreads;
using veyra::base::fpsFromFrameDuration100ns;
using veyra::base::kHardwareDecoderThreads;
using veyra::base::kMaxSoftwareDecoderThreads;
using veyra::base::latencyCoreCap;
using veyra::base::liveDecodeThreads;
using veyra::base::scheduleFor;
using veyra::base::win32ThreadPriority;

const CpuTopology i9{16, 8};

void checkRole(ThreadRole role, ThreadPriorityClass priority, const wchar_t* task, const char* what) {
    const auto schedule = scheduleFor(role);
    check(schedule.priority == priority, what);
    check(!schedule.pinLogicalCpu, what);
    if (task == nullptr) check(schedule.mmcssTask == nullptr, what);
    else check(schedule.mmcssTask != nullptr && std::wcscmp(schedule.mmcssTask, task) == 0, what);
    const int win32 = win32ThreadPriority(schedule.priority);
    check(win32 == -1 || win32 == 0 || win32 == 1, what);
}
}

int main() {
    // i9-9900K: 8 cores, 16 logical processors. These are the defaults.
    check(latencyCoreCap(i9) == 6, "9900K leaves two physical cores outside the decoder cap");
    check(liveDecodeThreads(i9, LiveCodec::H264, 1920, 1080, 60) == 3, "1080p60 H.264 slice threads");
    check(liveDecodeThreads(i9, LiveCodec::Hevc, 1920, 1080, 60) == 3, "1080p60 HEVC uses the same slice budget");
    check(liveDecodeThreads(i9, LiveCodec::Av1, 1920, 1080, 60) == 3, "1080p60 AV1/dav1d tile threads");
    check(liveDecodeThreads(i9, LiveCodec::Other, 1920, 1080, 60) == 3, "other live codecs share the slice budget");
    check(liveDecodeThreads(i9, LiveCodec::H264, 1280, 720, 60) == 2, "720p60 stays at two slice threads");
    check(liveDecodeThreads(i9, LiveCodec::H264, 2560, 1440, 60) == 4, "1440p60 slice threads");
    check(liveDecodeThreads(i9, LiveCodec::H264, 3840, 2160, 60) == 6, "4K60 stops at the core cap, not at 8");
    check(liveDecodeThreads(i9, LiveCodec::H264, 1920, 1080, 120) == 6, "1080p120 asks for more threads, still inside the cap");
    check(liveDecodeThreads(i9, LiveCodec::H264, 1920, 1080, 30) == 2, "1080p30 steps the slice budget down");
    check(liveDecodeThreads(i9, LiveCodec::H264, 0, 0, 0) == 3, "unknown size and rate use the 1080p60 budget");
    check(liveDecodeThreads(i9, LiveCodec::Mjpeg, 1920, 1080, 60) == 2, "1080p60 MJPEG workers");
    check(liveDecodeThreads(i9, LiveCodec::Mjpeg, 3840, 2160, 60) == 4, "4K MJPEG keeps four workers inside the cap");
    check(liveDecodeThreads(i9, LiveCodec::Mjpeg, 1920, 1080, 120) == 4, "1080p120 MJPEG is not the light budget");
    check(fileDecodeThreads(i9) == 4, "file decode on the 9900K stays at four");
    check(backgroundThreads(CpuTopology{16, 0}) == 4, "background work on 16 logical processors");

    // No SMT report: do not halve the machine. 4K still hits the hard ceiling of 8.
    check(liveDecodeThreads(CpuTopology{16, 0}, LiveCodec::H264, 3840, 2160, 60) == 8,
        "unknown physical count does not invent SMT");
    check(fileDecodeThreads(CpuTopology{16, 0}) == 4, "file decode without a physical count");

    // 4 cores / 8 threads: the reserve cuts the old cores/2 pool.
    check(latencyCoreCap(CpuTopology{8, 4}) == 2, "4-core SMT cap");
    check(liveDecodeThreads(CpuTopology{8, 4}, LiveCodec::H264, 1920, 1080, 60) == 2, "1080p60 on 4-core SMT");
    check(fileDecodeThreads(CpuTopology{8, 4}) == 2, "file decode on 4-core SMT");
    check(liveDecodeThreads(CpuTopology{2, 1}, LiveCodec::Mjpeg, 1920, 1080, 60) == 1, "MJPEG stays single-threaded below 4 logical processors");
    check(fileDecodeThreads(CpuTopology{1, 1}) == 1, "one logical processor does not request two file threads");
    check(fileDecodeThreads(CpuTopology{2, 2}) == 2, "two logical processors keep the file-decode floor");
    check(kHardwareDecoderThreads == 1, "hardware decode is one thread");
    check(kMaxSoftwareDecoderThreads == 8, "software ceiling");
    check(liveDecodeThreads(CpuTopology{64, 32}, LiveCodec::H264, 7680, 4320, 120) == 8, "8K120 does not exceed the software ceiling");

    check(fpsFromFrameDuration100ns(0) == 60, "missing frame duration");
    check(fpsFromFrameDuration100ns(166667) == 60, "60 fps in 100 ns units");
    check(fpsFromFrameDuration100ns(333333) == 30, "30 fps in 100 ns units");
    check(fpsFromFrameDuration100ns(83333) == 120, "120 fps in 100 ns units");

    checkRole(ThreadRole::Ui, ThreadPriorityClass::Normal, nullptr, "UI");
    checkRole(ThreadRole::CaptureDelivery, ThreadPriorityClass::Normal, L"Pro Audio", "capture delivery");
    checkRole(ThreadRole::GraphOwner, ThreadPriorityClass::Normal, L"Playback", "graph owner");
    checkRole(ThreadRole::VfgWorker, ThreadPriorityClass::Normal, L"Playback", "VFG worker");
    checkRole(ThreadRole::AudioRender, ThreadPriorityClass::Normal, L"Pro Audio", "audio");
    checkRole(ThreadRole::LiveDecode, ThreadPriorityClass::Normal, nullptr, "live decode");
    checkRole(ThreadRole::FileDecode, ThreadPriorityClass::Normal, nullptr, "file decode");
    checkRole(ThreadRole::Demux, ThreadPriorityClass::Normal, nullptr, "demux");
    checkRole(ThreadRole::VirtualCamera, ThreadPriorityClass::Normal, nullptr, "virtual camera");
    checkRole(ThreadRole::Logging, ThreadPriorityClass::BelowNormal, nullptr, "logging");
    checkRole(ThreadRole::Diagnostics, ThreadPriorityClass::BelowNormal, nullptr, "diagnostics");
    checkRole(ThreadRole::Background, ThreadPriorityClass::BelowNormal, nullptr, "background");
    checkRole(ThreadRole::Input, ThreadPriorityClass::AboveNormal, nullptr, "input");
    check(win32ThreadPriority(ThreadPriorityClass::BelowNormal) == -1, "below-normal value");
    check(win32ThreadPriority(ThreadPriorityClass::Normal) == 0, "normal value");
    check(win32ThreadPriority(ThreadPriorityClass::AboveNormal) == 1, "above-normal value");

    std::printf("%s cpu thread policy\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
