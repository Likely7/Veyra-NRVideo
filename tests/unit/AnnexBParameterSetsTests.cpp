// SPS/PPS collection used when an Intel Quick Sync MFT withholds
// MF_MT_MPEG_SEQUENCE_HEADER until the first encoded sample (#482).
#include "veyra/sink/AnnexBParameterSets.h"

#include <cstdio>
#include <cstdint>
#include <vector>

namespace {
int failures = 0;

void check(bool passed, const char* name) {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", name);
    if (!passed) ++failures;
}

std::vector<uint8_t> join(std::initializer_list<std::vector<uint8_t>> parts) {
    std::vector<uint8_t> out;
    for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
    return out;
}

std::vector<uint8_t> nal(std::initializer_list<uint8_t> start, std::initializer_list<uint8_t> bytes) {
    return join({std::vector<uint8_t>(start), std::vector<uint8_t>(bytes)});
}

const std::initializer_list<uint8_t> k4{0, 0, 0, 1};
const std::initializer_list<uint8_t> k3{0, 0, 1};
}

int main() {
    using veyra::sink::annexBParameterSets;

    const auto sps = nal(k4, {0x67, 0x64, 0x00, 0x1f});
    const auto pps = nal(k4, {0x68, 0xee, 0x3c, 0x80});
    const auto idr = nal(k4, {0x65, 0x88, 0x84, 0x00});
    const auto access = join({sps, pps, idr});
    const auto headers = annexBParameterSets(access.data(), access.size(), false);
    check(headers == join({sps, pps}), "h264 keeps SPS and PPS and drops the IDR slice");
    check(annexBParameterSets(headers.data(), headers.size(), false) == headers, "h264 parameter sets are stable when scanned again");

    const auto aud = nal(k4, {0x09, 0xf0});
    const auto sei = nal(k3, {0x06, 0x01, 0x02, 0x80});
    const auto shortSps = nal(k3, {0x67, 0x42});
    const auto shortPps = nal(k4, {0x68, 0xce});
    const auto mixed = join({std::vector<uint8_t>{0x00}, aud, shortSps, sei, shortPps, idr});
    check(annexBParameterSets(mixed.data(), mixed.size(), false) == join({shortSps, shortPps}),
          "h264 skips AUD and SEI and accepts 3-byte and 4-byte start codes");

    const auto spsOnly = annexBParameterSets(sps.data(), sps.size(), false);
    check(spsOnly.empty(), "h264 without PPS is not a header");
    check(annexBParameterSets(idr.data(), idr.size(), false).empty(), "h264 picture without parameter sets is not a header");
    const uint8_t avcc[] = {0x01, 0x64, 0x00, 0x1f, 0xff, 0xe1, 0x00, 0x04, 0x67, 0x64, 0x00, 0x1f};
    check(annexBParameterSets(avcc, sizeof(avcc), false).empty(), "an avcC record is not parsed as Annex B");

    const auto vps = nal(k4, {0x40, 0x01, 0x0c, 0x01});
    const auto hevcSps = nal(k4, {0x42, 0x01, 0x01, 0x02});
    const auto hevcPps = nal(k4, {0x44, 0x01, 0xc0});
    const auto hevcIdr = nal(k4, {0x26, 0x01, 0xaf});
    const auto hevc = join({vps, hevcSps, hevcPps, hevcIdr});
    check(annexBParameterSets(hevc.data(), hevc.size(), true) == join({vps, hevcSps, hevcPps}),
          "hevc keeps VPS SPS and PPS");
    const auto noVps = join({hevcSps, hevcPps, hevcIdr});
    check(annexBParameterSets(noVps.data(), noVps.size(), true).empty(), "hevc without VPS is not an hvcC source");

    const uint8_t forbidden[] = {0, 0, 0, 1, 0xe7, 0x11, 0, 0, 0, 1, 0x68, 0x22, 0, 0, 0, 1, 0x65, 0x01};
    check(annexBParameterSets(forbidden, sizeof(forbidden), false).empty(), "a forbidden_zero_bit SPS is ignored");

    check(annexBParameterSets(nullptr, 0, false).empty(), "empty input has no parameter sets");
    std::printf("%s (%d failed)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
