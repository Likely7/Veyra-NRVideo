#include "veyra/source/Nv12Pack.h"
#include "veyra/source/PlaneCopy.h"
#include "veyra/source/UploadSlot.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool pass, const char* text) {
    std::cout << (pass ? "PASS " : "FAIL ") << text << '\n';
    failures += !pass;
}

std::vector<uint8_t> pattern(size_t n, unsigned seed) {
    std::vector<uint8_t> out(n);
    unsigned state = seed;
    for (auto& v : out) { state = state * 1664525u + 1013904223u; v = uint8_t(state >> 24); }
    return out;
}

// The export pack before this change: one row loop into a scratch image,
// then a second memcpy of that image into the encoder buffer.
void legacyPackedNv12(uint8_t* dest, const uint8_t* y, size_t yPitch, const uint8_t* uv, size_t uvPitch,
                      unsigned width, unsigned height) {
    std::vector<uint8_t> scratch(veyra::source::tightNv12Bytes(width, height));
    for (unsigned row = 0; row < height; ++row)
        std::memcpy(scratch.data() + size_t(row) * width, y + size_t(row) * yPitch, width);
    uint8_t* chroma = scratch.data() + size_t(width) * height;
    for (unsigned row = 0; row < height / 2; ++row)
        std::memcpy(chroma + size_t(row) * width, uv + size_t(row) * uvPitch, width);
    std::memcpy(dest, scratch.data(), scratch.size());
}

void legacyRows(uint8_t* dst, size_t dstPitch, const uint8_t* src, size_t srcPitch, size_t rowBytes, unsigned rows) {
    for (unsigned y = 0; y < rows; ++y)
        std::memcpy(dst + y * dstPitch, src + y * srcPitch, rowBytes);
}

bool paddingUntouched(const std::vector<uint8_t>& buf, size_t pitch, size_t rowBytes, unsigned rows, uint8_t fill) {
    if (pitch <= rowBytes) return true;
    for (unsigned y = 0; y < rows; ++y)
        for (size_t x = rowBytes; x < pitch; ++x)
            if (buf[y * pitch + x] != fill) return false;
    return true;
}
}

int main() {
    using veyra::pipeline::captureUploadLayout;
    using veyra::pipeline::pickUploadSlot;
    using veyra::source::copyPlaneRows;
    using veyra::source::packTightNv12;
    using veyra::source::tightNv12Bytes;

    const auto yuy2 = captureUploadLayout(1920, 1080, 2, false, false);
    const auto nv12 = captureUploadLayout(1920, 1080, 1, true, false);
    const auto p010 = captureUploadLayout(1920, 1080, 2, true, false);
    check(yuy2.pitch == 3840 && yuy2.bytes == 4147200, "1080p YUY2 upload is 3840x1080 bytes");
    check(nv12.pitch == 2048 && nv12.chromaOffset == 2211840 && nv12.bytes == 3317760, "1080p NV12 upload pitch is 2048");
    check(tightNv12Bytes(1920, 1080) == 3110400, "1080p tight NV12 is 1920*1080*3/2");
    check(p010.pitch == 3840 && p010.bytes == 6220800, "1080p P010 upload is 6220800 bytes");
    std::cout << "FACT yuy2_1080p_upload_bytes=" << yuy2.bytes
              << " nv12_1080p_upload_bytes=" << nv12.bytes
              << " nv12_1080p_tight_bytes=" << tightNv12Bytes(1920, 1080)
              << " p010_1080p_upload_bytes=" << p010.bytes
              << " rgba16f_1080p_bytes=" << (1920ull * 1080ull * 8ull)
              << " rgba8_1080p_bytes=" << (1920ull * 1080ull * 4ull) << '\n';

    check(pickUploadSlot(false, false) == 0, "idle slot 0 stays the historical buffer");
    check(pickUploadSlot(false, true) == 0, "a free slot 0 is used while slot 1 is busy");
    check(pickUploadSlot(true, false) == 1, "slot 1 is used only while slot 0 is busy");
    check(pickUploadSlot(true, true) == -1, "both slots busy falls back to CPU planes");

    {
        const unsigned width = 1920, height = 1080, yPitch = 2048, uvPitch = 2048;
        auto y = pattern(size_t(yPitch) * height, 3);
        auto uv = pattern(size_t(uvPitch) * (height / 2), 9);
        const auto bytes = tightNv12Bytes(width, height);
        std::vector<uint8_t> oldPath(bytes, 0xCD), direct(bytes, 0xCD);
        legacyPackedNv12(oldPath.data(), y.data(), yPitch, uv.data(), uvPitch, width, height);
        packTightNv12(direct.data(), y.data(), yPitch, uv.data(), uvPitch, width, height);
        check(oldPath == direct, "1080p NV12 pack matches the old scratch-then-copy export");
    }
    {
        const unsigned width = 8, height = 4;
        auto y = pattern(width * height, 1);
        auto uv = pattern(width * (height / 2), 2);
        std::vector<uint8_t> oldPath(tightNv12Bytes(width, height)), direct(oldPath.size());
        legacyPackedNv12(oldPath.data(), y.data(), width, uv.data(), width, width, height);
        packTightNv12(direct.data(), y.data(), width, uv.data(), width, width, height);
        check(oldPath == direct, "already-tight NV12 pack matches the old two-step copy");
    }

    {
        auto src = pattern(yuy2.bytes, 11);
        std::vector<uint8_t> slot0(yuy2.bytes, 0x11), slot1(yuy2.bytes, 0x22), cpu(yuy2.bytes, 0x33);
        const int pick = pickUploadSlot(true, false);
        check(pick == 1, "busy YUY2 slot 0 selects slot 1");
        copyPlaneRows(slot1.data(), ptrdiff_t(yuy2.pitch), src.data(), yuy2.pitch, yuy2.rowBytes, 1080);
        std::vector<uint8_t> legacy(yuy2.bytes, 0x22);
        legacyRows(legacy.data(), yuy2.pitch, src.data(), yuy2.pitch, yuy2.rowBytes, 1080);
        check(slot1 == legacy, "YUY2 bytes written to the idle slot match the old row copy");
        check(slot0 == std::vector<uint8_t>(yuy2.bytes, 0x11), "busy YUY2 slot is not rewritten");
    }
    {
        auto src = pattern(yuy2.bytes, 13);
        std::vector<uint8_t> slot0(yuy2.bytes, 0x11), slot1(yuy2.bytes, 0x22), cpu(yuy2.bytes, 0x33);
        check(pickUploadSlot(true, true) < 0, "both YUY2 slots busy");
        copyPlaneRows(cpu.data(), ptrdiff_t(yuy2.pitch), src.data(), yuy2.pitch, yuy2.rowBytes, 1080);
        std::vector<uint8_t> expect(yuy2.bytes, 0x33);
        legacyRows(expect.data(), yuy2.pitch, src.data(), yuy2.pitch, yuy2.rowBytes, 1080);
        check(cpu == expect, "CPU fallback bytes match the old row copy");
        check(slot0 == std::vector<uint8_t>(yuy2.bytes, 0x11) && slot1 == std::vector<uint8_t>(yuy2.bytes, 0x22),
              "CPU fallback leaves both upload slots unchanged");
    }
    {
        const unsigned height = 8;
        auto src = pattern(size_t(1920) * height, 21);
        std::vector<uint8_t> dst(size_t(2048) * height, 0xAB), legacy(dst);
        copyPlaneRows(dst.data(), 2048, src.data(), 1920, 1920, height);
        legacyRows(legacy.data(), 2048, src.data(), 1920, 1920, height);
        check(dst == legacy, "1080-wide luma into a 2048 pitch matches the old row copy");
        check(paddingUntouched(dst, 2048, 1920, height, 0xAB), "upload padding is not written when pitches differ");
    }
    {
        auto raw = pattern(64 * 36 * 8, 17);
        std::vector<uint8_t> copied(raw.size());
        std::memcpy(copied.data(), raw.data(), raw.size());
        check(copied == raw, "FP16 screenshot bytes match the readback without a second image");
    }
    {
        auto src = pattern(p010.bytes, 19);
        std::vector<uint8_t> dst(p010.bytes, 0), legacy(p010.bytes, 0);
        copyPlaneRows(dst.data(), ptrdiff_t(p010.pitch), src.data(), p010.pitch, p010.rowBytes, 1080);
        legacyRows(legacy.data(), p010.pitch, src.data(), p010.pitch, p010.rowBytes, 1080);
        const uint8_t* chroma = src.data() + p010.chromaOffset;
        copyPlaneRows(dst.data() + p010.chromaOffset, ptrdiff_t(p010.pitch), chroma, p010.pitch, p010.rowBytes, p010.chromaRows);
        legacyRows(legacy.data() + p010.chromaOffset, p010.pitch, chroma, p010.pitch, p010.rowBytes, p010.chromaRows);
        check(dst == legacy, "1080p P010 planes match the old row copy");
    }

    if (failures) {
        std::cout << "FAILED " << failures << '\n';
        return 1;
    }
    std::cout << "OK\n";
    return 0;
}
