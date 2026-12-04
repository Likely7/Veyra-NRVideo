#include "veyra/engine/LiveGpuScheduler.h"
#include "veyra/pipeline/PictureCompare.h"
#include "veyra/source/PlaneCopy.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool pass, const char* text) {
    std::cout << (pass ? "PASS " : "FAIL ") << text << '\n';
    failures += !pass;
}

unsigned scalarByte(uint8_t a, uint8_t b) { return a > b ? unsigned(a - b) : unsigned(b - a); }
unsigned scalarWord(const uint8_t* a) { return a[0] | (unsigned(a[1]) << 8); }

void expectBytes(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, unsigned band, bool wide) {
    uint64_t over = 0; unsigned max = 0;
    veyra::pipeline::PictureReference::compareSpanBytes(a.data(), b.data(), a.size(), band, wide, over, max);
    uint64_t wantOver = 0; unsigned wantMax = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const unsigned d = scalarByte(a[i], b[i]);
        wantMax = std::max(wantMax, d);
        wantOver += d > band;
    }
    check(over == wantOver && max == wantMax, wide ? "wide byte span matches scalar" : "narrow byte span matches scalar");
}

void expectWords(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, unsigned band, bool wide) {
    uint64_t over = 0; unsigned max = 0;
    veyra::pipeline::PictureReference::compareSpanWords(a.data(), b.data(), a.size() & ~size_t(1), band, wide, over, max);
    uint64_t wantOver = 0; unsigned wantMax = 0;
    for (size_t i = 0; i + 1 < a.size(); i += 2) {
        const unsigned x = scalarWord(a.data() + i), y = scalarWord(b.data() + i), d = x > y ? x - y : y - x;
        wantMax = std::max(wantMax, d);
        wantOver += d > band;
    }
    check(over == wantOver && max == wantMax, wide ? "wide word span matches scalar" : "narrow word span matches scalar");
}

std::vector<uint8_t> pattern(size_t n, int seed) {
    std::vector<uint8_t> out(n);
    unsigned state = unsigned(seed);
    for (auto& v : out) { state = state * 1664525u + 1013904223u; v = uint8_t(state >> 24); }
    return out;
}
}

int main() {
    using veyra::source::copyPlaneRows;
    {
        const unsigned height = 5, srcPitch = 80, dstPitch = 80, rowBytes = 64;
        auto src = pattern(srcPitch * height, 3);
        std::vector<uint8_t> dst(dstPitch * height, 0xAB), row(dstPitch * height, 0xAB);
        copyPlaneRows(dst.data(), dstPitch, src.data(), srcPitch, rowBytes, height);
        for (unsigned y = 0; y < height; ++y)
            std::memcpy(row.data() + y * dstPitch, src.data() + y * srcPitch, srcPitch);
        check(dst == row, "matched pitch copies the whole plane, including row padding");
    }
    {
        const unsigned height = 4, srcPitch = 1920, dstPitch = 2048, rowBytes = 1920;
        auto src = pattern(srcPitch * height, 9);
        std::vector<uint8_t> dst(dstPitch * height, 0xCD), row(dstPitch * height, 0xCD);
        copyPlaneRows(dst.data(), dstPitch, src.data(), srcPitch, rowBytes, height);
        for (unsigned y = 0; y < height; ++y)
            std::memcpy(row.data() + y * dstPitch, src.data() + y * srcPitch, rowBytes);
        check(dst == row, "1080-wide row into a 2048 pitch keeps padding and pixels");
    }
    {
        std::vector<uint8_t> dst(16, 7);
        copyPlaneRows(dst.data(), 8, nullptr, 8, 4, 0);
        check(dst[0] == 7, "empty plane copy writes nothing");
    }

    const size_t lengths[] = {0, 1, 15, 16, 17, 31, 32, 33, 63, 64, 100, 4096 + 7};
    for (size_t n : lengths) {
        auto a = pattern(n, 11), b = pattern(n, 29);
        if (n > 20) b[20] = uint8_t(a[20] + 4);
        if (n > 40) b[40] = a[40];
        expectBytes(a, b, 3, false);
        expectBytes(a, b, 3, true);
        expectBytes(a, a, 0, true);
        if (n >= 2) {
            expectWords(a, b, 768, false);
            expectWords(a, b, 768, true);
        }
    }
    std::cout << "INFO picture-compare avx2=" << veyra::pipeline::PictureReference::avx2Available()
#if defined(__AVX2__)
              << " compiledWithAvx2=1"
#else
              << " compiledWithAvx2=0"
#endif
              << '\n';

    {
        veyra::pipeline::PictureReference reference;
        auto plane = pattern(128, 5);
        veyra::pipeline::PicturePlane view{plane.data(), 32, 32, 4};
        const auto first = reference.observe(&view, 1, veyra::pipeline::PictureComponents::Bytes, 3);
        const auto again = reference.observe(&view, 1, veyra::pipeline::PictureComponents::Bytes, 3);
        check(!first.repeat && again.repeat && again.id == first.id, "identical plane is a repeat after it becomes the reference");
        plane[10] = uint8_t(plane[10] + 4);
        const auto changed = reference.observe(&view, 1, veyra::pipeline::PictureComponents::Bytes, 3);
        check(!changed.repeat && changed.id != first.id && changed.over >= 1, "one component past the band is a new picture");
    }

    {
        using Scheduler = veyra::engine::LiveGpuScheduler;
        Scheduler wide; int seen = 0;
        struct Bulk { unsigned char pad[3000]; int marker; };
        Bulk bulk{}; bulk.marker = 42;
        check(wide.push([bulk, &seen](int64_t) { seen = bulk.marker; return Scheduler::Step{Scheduler::State::Complete}; }, [] {}),
            "oversized presentation job fits the fixed slot");
        wide.advance(0);
        check(seen == 42 && wide.occupancy() == 0, "oversized presentation job runs and releases the slot");
        int phase = 0;
        wide.push([&](int64_t) { phase = 1; return Scheduler::Step{Scheduler::State::Complete}; }, [&] {
            wide.push([&](int64_t) { phase = 2; return Scheduler::Step{Scheduler::State::Complete}; }, [&] { phase += 10; });
        });
        wide.advance(1);
        check(phase == 12, "job queued from finish runs in the same advance");
    }

    {
        constexpr unsigned width = 3840, height = 2160, chromaRows = height / 2;
        const size_t bytes = size_t(width) * (height + chromaRows);
        auto src = pattern(bytes, 1);
        std::vector<uint8_t> bulk(bytes), rows(bytes);
        const auto time = [](auto&& fn) {
            const auto start = std::chrono::steady_clock::now();
            fn();
            return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        };
        const auto median = [&](auto&& fn) {
            double samples[9];
            for (double& sample : samples) sample = time(fn);
            std::sort(samples, samples + 9);
            return samples[4];
        };
        // Warm the pages, then time 4K NV12 copies. This is a CPU memcpy
        // microbenchmark on the machine running the test, not a frame rate.
        copyPlaneRows(bulk.data(), width, src.data(), width, width, height);
        copyPlaneRows(bulk.data() + size_t(width) * height, width, src.data() + size_t(width) * height, width, width, chromaRows);
        const double planeUs = median([&] {
            copyPlaneRows(bulk.data(), width, src.data(), width, width, height);
            copyPlaneRows(bulk.data() + size_t(width) * height, width, src.data() + size_t(width) * height, width, width, chromaRows);
        });
        const double rowUs = median([&] {
            for (unsigned y = 0; y < height; ++y) std::memcpy(rows.data() + size_t(y) * width, src.data() + size_t(y) * width, width);
            for (unsigned y = 0; y < chromaRows; ++y)
                std::memcpy(rows.data() + size_t(width) * height + size_t(y) * width, src.data() + size_t(width) * height + size_t(y) * width, width);
        });
        check(bulk == rows, "4K NV12 plane copy matches the row loop");
        std::cout << "BENCH 4K-NV12-copy medianPlaneUs=" << planeUs << " medianRowUs=" << rowUs << " n=9 (this CPU, not a frame rate)\n";

        veyra::pipeline::PictureReference repeatRef;
        veyra::pipeline::PicturePlane views[2] = {
            {src.data(), width, width, height},
            {src.data() + size_t(width) * height, width, width, chromaRows},
        };
        repeatRef.observe(views, 2, veyra::pipeline::PictureComponents::Bytes, 3);
        const double repeatUs = median([&] { repeatRef.observe(views, 2, veyra::pipeline::PictureComponents::Bytes, 3); });
        auto other = pattern(bytes, 2);
        veyra::pipeline::PicturePlane otherViews[2] = {
            {other.data(), width, width, height},
            {other.data() + size_t(width) * height, width, width, chromaRows},
        };
        double earlySamples[9];
        for (double& sample : earlySamples) {
            veyra::pipeline::PictureReference fresh;
            fresh.observe(views, 2, veyra::pipeline::PictureComponents::Bytes, 3);
            sample = time([&] { fresh.observe(otherViews, 2, veyra::pipeline::PictureComponents::Bytes, 3, true); });
        }
        std::sort(earlySamples, earlySamples + 9);
        std::cout << "BENCH 4K-NV12-compare medianRepeatUs=" << repeatUs << " medianEarlyExitUs=" << earlySamples[4]
                  << " avx2=" << veyra::pipeline::PictureReference::avx2Available() << " n=9 (this CPU, not a frame rate)\n";
    }

    std::cout << (failures ? "FAILED\n" : "OK\n");
    return failures ? 1 : 0;
}
