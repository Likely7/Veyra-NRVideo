// SPDX-License-Identifier: GPL-3.0-only
// A synthetic baseline frame, no capture card, private fixtures or encoders.
#include "../../src/source/CaptureMjpegBands.h"
#include "veyra/source/CaptureCompressedDecoder.h"
#include "MjpegFixture.h"
#include "veyra/source/CaptureDecodeTiming.h"
#include "MjpegDetail.h"
#include <cstring>
#include <windows.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include <stdexcept>

using namespace veyra::source;
namespace {
using mjpeg_fixture::frame;
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("MJPEG band test failed");
}
void run() {
    using namespace std::chrono;
    CaptureDecodeWindow window;
    const steady_clock::time_point start{};
    check(window.read(start).samples == 0);
    for (int i = 1; i <= 20; ++i)
        window.add(microseconds(i * 100), MjpegDecoderMode::Gpu, start + milliseconds(i));
    auto stats = window.read(start + milliseconds(25));
    check(stats.samples == 20 && std::abs(stats.meanMs - 1.05) < 1e-6 && stats.p95Ms == 1.9);
    check(stats.backend == MjpegDecoderMode::Gpu);
    window.add(milliseconds(2), MjpegDecoderMode::CpuFast, start + milliseconds(30));
    stats = window.read(start + milliseconds(31));
    check(stats.backend == MjpegDecoderMode::CpuFast && stats.samples == 1 && stats.meanMs == 2 && stats.p95Ms == 2);
    check(stats.fresh(start + milliseconds(1029)) && !stats.fresh(start + milliseconds(1030)));
    window.add(milliseconds(1), MjpegDecoderMode::Gpu, start + milliseconds(32));
    stats = window.read(start + milliseconds(33));
    check(stats.backend == MjpegDecoderMode::Gpu && stats.samples == 21 && stats.p95Ms == 1.9);
    check(window.read(start + milliseconds(1020)).samples == 1);
    check(window.read(start + milliseconds(1032)).samples == 0);
    for (int i = 0; i < 300; ++i)
        window.add(milliseconds(3), MjpegDecoderMode::Stock, start + milliseconds(1500 + i * 4));
    stats = window.read(start + milliseconds(2700));
    check(stats.samples == 249 && stats.p95Ms == 3 && stats.backend == MjpegDecoderMode::Stock);
    // Compare both accelerated output and same-packet fallback to a separate
    // whole-frame decoder. The fallback image differs from its predecessor.
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", nullptr);
    SetEnvironmentVariableW(L"VEYRA_MJPEG_CUDA", nullptr);
    CaptureCompressedDecoder stock, fast;
    check(stock.open(CaptureCodec::Mjpeg, 3840, 2160, nullptr, 0, nullptr, nullptr));
    SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", L"1");
    check(fast.open(CaptureCodec::Mjpeg, 3840, 2160, nullptr, 0, nullptr, nullptr));
    auto* expected = av_frame_alloc();
    auto* actual = av_frame_alloc();
    for (auto* dst : {expected, actual}) {
        check(dst != nullptr);
        dst->format = AV_PIX_FMT_YUYV422;
        dst->width = 3840;
        dst->height = 2160;
        check(av_frame_get_buffer(dst, 64) == 0);
    }
    for (int i = 0; i < 3; ++i) {
        auto packet = mjpeg_fixture::detail(i == 1 ? 12 : 8);
        if (i == 1)
            packet.insert(packet.begin() + 2, {255, 254, 0, 5, 'c', 'o', 'm'});
        AVFrame* out = nullptr;
        bool hw = false;
        check(stock.decode(packet.data(), packet.size(), i, expected, &out, hw) && out == expected && !hw);
        check(fast.decode(packet.data(), packet.size(), i, actual, &out, hw) && out == actual && !hw);
        const bool accelerated = i == 0 && CaptureMjpegBands::bandCount(std::thread::hardware_concurrency()) > 0;
        check(std::strcmp(fast.backendName(), accelerated ? "MJPEG-bands" : "software") == 0);
        for (int y = 0; y < 2160; ++y)
            check(std::memcmp(expected->data[0] + y * expected->linesize[0], actual->data[0] + y * actual->linesize[0],
                              7680) == 0);
    }
    av_frame_free(&expected);
    av_frame_free(&actual);
    auto jpeg = frame();
    check(CaptureMjpegBands::bandCount(2) == 0 && CaptureMjpegBands::bandCount(32) == 15);
    check(!CaptureMjpegBands::create(0) && !CaptureMjpegBands::create(4));
    for (unsigned n : {2, 3, 5, 6, 9, 10, 15}) {
        auto bands = CaptureMjpegBands::create(n);
        check(bool(bands));
        auto* f = bands->decode(jpeg.data(), jpeg.size(), 93);
        check(f && f->pts == 93 && f->format == AV_PIX_FMT_YUVJ422P);
        for (int y = 0; y < 2160; ++y) {
            auto row = f->data[0] + y * f->linesize[0];
            check(row[0] == 128 + 8 * ((y / 8) % 2) && row[3839] == row[0]);
        }
        auto broken = jpeg;
        broken[broken.size() - 5] ^= 1;
        check(!bands->decode(broken.data(), broken.size(), 94));
        check(!bands->decode(jpeg.data(), jpeg.size() - 2, 95));
    }
    for (auto format : {AV_PIX_FMT_NV12, AV_PIX_FMT_YUYV422}) {
        const bool packed = format == AV_PIX_FMT_YUYV422;
        SetEnvironmentVariableW(L"VEYRA_MJPEG_BANDS", packed ? nullptr : L"1");
        CaptureCompressedDecoder d;
        check(d.open(CaptureCodec::Mjpeg, 3840, 2160, nullptr, 0, nullptr, nullptr,
                     CaptureCompressedDecoder::HardwareMode::Default,
                     packed ? MjpegDecoderMode::CpuFast : MjpegDecoderMode::Legacy));
        AVFrame* dst = av_frame_alloc();
        check(dst != nullptr);
        dst->format = format;
        dst->width = 3840;
        dst->height = 2160;
        check(av_frame_get_buffer(dst, 64) == 0);
        auto comment = jpeg;
        comment.insert(comment.begin() + 2, {255, 254, 0, 5, 'c', 'o', 'm'});
        int64_t time = 123;
        for (auto p : {&jpeg, &comment, &jpeg}) {
            AVFrame* out = nullptr;
            bool hw = true;
            check(d.decode(p->data(), p->size(), time, dst, &out, hw));
            check(!hw && out == dst && out->pts == time && out->color_range == AVCOL_RANGE_JPEG);
            for (int y = 0; y < 2160; y++) {
                auto row = out->data[0] + y * out->linesize[0];
                for (int x = 0; x < 3840; x++) {
                    const auto expected = 128 + 8 * ((y / 8) % 2);
                    if (format == AV_PIX_FMT_YUYV422)
                        check(row[2 * x] == expected && row[2 * x + 1] == 128);
                    else
                        check(row[x] == expected && out->data[1][(y / 2) * out->linesize[1] + x] == 128);
                }
            }
            time += 166667;
        }
        av_frame_free(&dst);
    }
}
} // namespace
int main() {
    try {
        run();
        puts("MJPEG bands OK");
        return 0;
    } catch (const std::exception& e) {
        puts(e.what());
        return 1;
    }
}
