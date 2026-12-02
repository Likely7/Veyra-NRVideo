// Unit tests for the EDID peak-luminance parser.
//
// The samples are real: the two 256-byte blobs below were exported verbatim from
// an XGIMI TV (XGM0030), from
// HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\XGM0030\...\Device Parameters\EDID
// Its HDR Static Metadata block is
// where 0x65 = 101, which CTA-861.3 turns into 50 * 2^(101/32) = 446 nit.
//      E6 06 07 01 65 00 35
// where 0x65 = 101, which CTA-861.3 turns into 50 * 2^(101/32) = 446 nit.
//
// The other two displays on this machine (LG TV / HDMI-2) carry no such block,
// which is what pins the contract: when nothing is declared the parser must
// return 0 and let the caller apply its own fallback.
#include <string>
#include <vector>

#include "veyra/gfx/EdidPeak.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) {
        std::printf("PASS %s\n", what.c_str());
        return;
    }
    std::printf("FAIL %s\n", what.c_str());
    ++failures;
}

void checkEq(unsigned got, unsigned want, const std::string& what) {
    if (got == want) {
        std::printf("PASS %s\n", what.c_str());
        return;
    }
    std::printf("FAIL %s (got %u want %u)\n", what.c_str(), got, want);
    ++failures;
}

std::vector<uint8_t> fromHex(const char* text) {
    std::vector<uint8_t> out;
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\n' || *p == '\t') ++p;
        if (!*p) break;
        unsigned v = 0;
        std::sscanf(p, "%2x", &v);
        out.push_back(uint8_t(v));
        while (*p && *p != ' ' && *p != '\n' && *p != '\t') ++p;
    }
    return out;
}

// The XGIMI TV (XGM0030) full 256-byte EDID - real hardware, declares 446 nit.
const char* kXgimiEdid =
    "00 FF FF FF FF FF FF 00 60 ED 30 00 01 00 00 00"
    " 01 23 01 03 80 73 41 78 0A CF 74 A3 57 4C B0 23"
    " 09 48 4C 00 00 00 01 FF 01 FF FF 01 01 20 01 01"
    " 01 01 01 01 01 01 08 E8 00 30 F2 70 5A 80 B0 58"
    " 8A 00 C0 1C 32 00 00 1E 02 3A 80 18 71 38 2D 40"
    " 58 2C 45 00 E0 0E 11 00 00 1E 00 00 00 FC 00 58"
    " 47 49 4D 49 20 54 56 0A 20 20 20 20 00 00 00 10"
    " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 01 BF"
    " 02 03 6C 70 52 05 84 03 01 12 13 14 90 1F 20 22"
    " 5D 5F 60 61 5E 02 21 2F 09 7F 07 15 07 50 3D 07"
    " C0 5F 7E 07 51 06 00 83 01 00 00 E2 00 FF 71 03"
    " 0C 00 10 00 F8 44 20 C0 64 01 02 03 01 41 00 00"
    " 68 D8 5D C4 01 78 80 6F 02 E3 05 FF 81 E5 0F 00"
    " 60 06 00 E6 06 07 01 65 00 35 E5 01 8B 84 90 01"
    " EB 01 46 D0 00 49 83 33 89 59 AF 5E 00 00 00 00"
    " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 61";

// The LG TV (GSM82CD) full 256-byte EDID - real hardware, carries NO HDR Static
// Metadata block.
const char* kLgEdid =
    "00 FF FF FF FF FF FF 00 1E 6D CD 82 01 01 01 01"
    " 01 22 01 03 80 A0 5A 78 0A EE 91 A3 54 4C 99 26"
    " 0F 50 54 A1 08 00 31 40 45 40 61 40 71 40 81 80"
    " D1 C0 01 01 01 01 08 E8 00 30 F2 70 5A 80 B0 58"
    " 8A 00 40 84 63 00 00 1E 6F C2 00 A0 A0 A0 55 50"
    " 30 20 35 00 40 84 63 00 00 1E 00 00 00 FD 00 18"
    " 78 1E FF 77 00 0A 20 20 20 20 20 20 00 00 00 FC"
    " 00 4C 47 20 54 56 20 53 53 43 52 32 0A 20 01 9B"
    " 02 03 6C F1 5D 61 60 76 75 66 65 DB DA 10 1F 04"
    " 13 05 14 03 02 12 20 21 22 15 5D 5E 5F 62 63 64"
    " 3F 40 32 09 57 07 15 07 50 57 07 01 3D 1E C0 5F"
    " 7E 07 67 04 07 6E 03 0C 00 40 00 B8 44 2C 00 80"
    " 01 02 03 04 6D D8 5D C4 01 78 80 6B 43 00 00 D3"
    " 33 05 E2 00 CF E3 05 C0 00 E3 06 0D 01 E2 0F FF"
    " EB 01 46 D0 00 48 02 76 88 5A 75 95 00 00 00 00"
    " 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 1B";

// --- 1) real samples ---
void testRealDisplays() {
    const auto xgimi = fromHex(kXgimiEdid);
    check(xgimi.size() == 256, "XGIMI blob is 256 bytes");
    const auto x = veyra::gfx::parseEdidPeak(xgimi.data(), xgimi.size());
    check(x.hasHdrBlock, "XGIMI: HDR Static Metadata block found");
    check(x.hasDesiredContentMax, "XGIMI: Desired Content Max Lum field found");
    checkEq(x.peakNits, 446, "XGIMI: peak = 446 nit (0x65 via CTA-861.3)");
    check(std::string(x.manufacturer, 3) == "XGM", "XGIMI: vendor id parses as XGM");
    check(std::string(x.modelName) == "XGIMI TV", "XGIMI: model name parses as XGIMI TV");

    const auto lg = fromHex(kLgEdid);
    check(lg.size() == 256, "LG blob is 256 bytes");
    const auto l = veyra::gfx::parseEdidPeak(lg.data(), lg.size());
    // The LG HDR block is `E3 06 0D 01` (len=3): only ext tag + EOTF + SMD.
    // SMD=0x01 claims a Desired Content Max Lum, but the block is truncated and
    // that byte is not there. This is a real "declared but absent" sample, so it
    // pins the out-of-bounds protection.
    check(!l.hasDesiredContentMax,
          "LG: SMD sets bit0 but the block is truncated, so no DCL field");
    checkEq(l.peakNits, 0, "LG: peak stays 0 (caller fallback; no DCL payload)");
    check(std::string(l.manufacturer, 3) == "GSM", "LG: vendor id parses as GSM");
}

// --- 2) the luminance encoding ---
void testLuminanceCode() {
    using veyra::gfx::edid_detail::decodeLuminanceCode;
    // Zero and the extreme ends all follow 50 * 2^(code/32).
    check(std::abs(decodeLuminanceCode(0x00) - 50.0) < 1e-9,
          "encoding: 0x00 = 50 nit");
    check(std::abs(decodeLuminanceCode(0x65) - 446.0) < 1.0,
          "encoding: 0x65 = 446 nit (the XGIMI value)");
    check(std::abs(decodeLuminanceCode(0x20) - 100.0) < 1e-9,
          "encoding: 0x20 = 100 nit (one doubling)");
    check(std::abs(decodeLuminanceCode(0x40) - 200.0) < 1e-9,
          "encoding: 0x40 = 200 nit (two doublings)");
    check(decodeLuminanceCode(0xFF) > 10000.0,
          "encoding: 0xFF exceeds 10000 nit (caller clamps)");
}

// --- 3) malformed input and safety ---
void testMalformed() {
    using veyra::gfx::parseEdidPeak;
    checkEq(parseEdidPeak(nullptr, 0).peakNits, 0, "null data returns 0");
    checkEq(parseEdidPeak(nullptr, 256).peakNits, 0, "null data with size 256 still returns 0");

    std::vector<uint8_t> shortEdid(64, 0);
    checkEq(parseEdidPeak(shortEdid.data(), shortEdid.size()).peakNits, 0,
            "input shorter than 128 bytes returns 0");

    // Wrong magic: corrupt the header.
    auto bad = fromHex(kXgimiEdid);
    bad[1] = 0x00;
    checkEq(parseEdidPeak(bad.data(), bad.size()).peakNits, 0,
            "mismatched EDID magic returns 0");

    // The extension count claims more blocks than the buffer holds.
    auto truncated = fromHex(kXgimiEdid);
    truncated[126] = 4;              // claims 4 extension blocks, only 1 present
    truncated.resize(256);           // and only 256 bytes total
    const auto t = parseEdidPeak(truncated.data(), truncated.size());
    check(t.peakNits == 446 || t.peakNits == 0,
          "claimed extension blocks exceeding the data are handled (no OOB read)");

    // The HDR block itself is truncated: len < 2, so there is no DCL byte.
    {
        auto edid = fromHex(kXgimiEdid);
        // [211] is the E6 06 07 01 65 00 35 header; shrink the length to 2 so only
        // EOTF + SMD remain.
        edid[211] = uint8_t((7 << 5) | 2);
        const auto r = parseEdidPeak(edid.data(), edid.size());
        check(r.hasHdrBlock, "truncated HDR block is still identified");
        checkEq(r.peakNits, 0, "truncated HDR block yields no peak (SMD bits imply data that is not there)");
    }

    // SMD without bit0: the following byte must not be read as DCL.
    //
    // The XGIMI HDR block sits at offset 211: `E6 06 07 01 65 00 35`
    //   211=E6(header)  212=06(extTag)  213=07(EOTF)  214=01(SMD)  215=65(DCL)
    {
        auto edid = fromHex(kXgimiEdid);
        edid[214] = 0x00;   // SMD is zero (213 holds EOTF, so this is the right byte)
        const auto r = parseEdidPeak(edid.data(), edid.size());
        check(r.hasHdrBlock, "HDR block still identified when SMD is 0");
        checkEq(r.peakNits, 0, "no DCL field when SMD bit0 is clear");
    }
}

// --- 4) the block-walk stride ---
//
// This is the trap that was actually hit: a CTA data block is a 1-byte header plus
// `len` body bytes, so the step is len + 1. An earlier version stepped len + 2,
// which shifted every block after the first and made the HDR block unreachable.
void testBlockWalkDoesNotDrift() {
    const auto xgimi = fromHex(kXgimiEdid);
    // The XGIMI HDR block sits at extension-block offset 211, behind Video(18),
    // Audio(15) and several vendor blocks - 8 data blocks in total. Reaching 211
    // exactly proves the stride is right.
    const auto r = veyra::gfx::parseEdidPeak(xgimi.data(), xgimi.size());
    check(r.hasHdrBlock && r.peakNits == 446,
          "reaches the HDR block after 8 preceding data blocks (stride is len+1)");
}

} // namespace

int main() {
    testRealDisplays();
    testLuminanceCode();
    testMalformed();
    testBlockWalkDoesNotDrift();

    if (failures == 0) {
        std::printf("ALL_PASSED\n");
        return 0;
    }
    std::printf("FAILED (%d failure%s)\n", failures, failures == 1 ? "" : "s");
    return 1;
}
