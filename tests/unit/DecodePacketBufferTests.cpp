#include "veyra/source/DecodePacketBuffer.h"

#include <cstdio>

int main() {
    using veyra::source::countDecodePacketAllocations;
    using veyra::source::kDecodePacketPadding;
    using veyra::source::planDecodePacket;
    int failed = 0;
    const auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };

    check(kDecodePacketPadding == 64, "padding matches the FFmpeg contract this tree builds against");
    check(!planDecodePacket(0, false, 1000).reuse, "the first access unit allocates");
    check(!planDecodePacket(0, true, 1000).reuse, "writable without a buffer still allocates");
    check(!planDecodePacket(1000, true, 1000).reuse, "a buffer that has no room for padding allocates");
    check(planDecodePacket(1000 + kDecodePacketPadding, true, 1000).reuse, "an exact high-water buffer is reused");
    check(planDecodePacket(2000 + kDecodePacketPadding, true, 1000).reuse, "a smaller access unit reuses the larger buffer");
    check(!planDecodePacket(2000 + kDecodePacketPadding, false, 1000).reuse,
          "a buffer the decoder still holds is not overwritten");
    check(!planDecodePacket(1000 + kDecodePacketPadding, true, 0).reuse, "an empty payload is not a packet");
    check(!planDecodePacket(-1, true, 1000).reuse, "a negative capacity is not a buffer");

    int steady[60];
    for (int& n : steady) n = 40000;
    check(countDecodePacketAllocations(steady, 60, false) == 1,
          "sixty equal access units allocate once when the decoder releases each buffer");
    check(countDecodePacketAllocations(steady, 60, true) == 60,
          "a decoder that keeps every buffer still allocates each unit");

    const int spike[] = {1000, 500, 1000, 8000, 100};
    check(countDecodePacketAllocations(spike, 5, false) == 2,
          "growth allocates; a later smaller unit does not");

    if (failed) {
        std::printf("FAILED %d\n", failed);
        return 1;
    }
    std::printf("OK\n");
    return 0;
}
