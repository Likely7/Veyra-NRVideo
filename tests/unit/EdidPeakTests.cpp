// EDID 峰值亮度解析的单测。
//
// 样本来自真实设备：下面两段 256 字节是 XGIMI TV（XGM0030）实际报告的 EDID，
// 从 HKLM\SYSTEM\CurrentControlSet\Enum\DISPLAY\XGM0030\...\Device Parameters\EDID
// 原样导出。它的 HDR Static Metadata 块是
//      E6 06 07 01 65 00 35
// 其中 0x65 = 101，按 CTA-861.3 折算 50 * 2^(101/32) = 446 nit。
//
// 这台机器上另外两台（LG TV / HDMI-2）的 EDID 里没有该块，用来验证「没有声明时
// 必须返回 0，由调用方兜底」这条契约。
#include <cmath>
#include <cstdint>
#include <cstdio>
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

// XGIMI TV (XGM0030) 的完整 256 字节 EDID —— 真实设备导出，带 HDR 声明 446 nit。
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

// LG TV (GSM82CD) 的 256 字节 EDID —— 真实设备导出，**没有** HDR Static Metadata。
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

// --- 1) 真实样本 ---
void testRealDisplays() {
    const auto xgimi = fromHex(kXgimiEdid);
    check(xgimi.size() == 256, "XGIMI 样本是 256 字节");
    const auto x = veyra::gfx::parseEdidPeak(xgimi.data(), xgimi.size());
    check(x.hasHdrBlock, "XGIMI: 找到 HDR Static Metadata 块");
    check(x.hasDesiredContentMax, "XGIMI: 找到 Desired Content Max Lum 字段");
    checkEq(x.peakNits, 446, "XGIMI: 峰值 = 446 nit（0x65，CTA-861.3 折算）");
    check(std::string(x.manufacturer, 3) == "XGM", "XGIMI: 厂商 ID 解析为 XGM");
    check(std::string(x.modelName) == "XGIMI TV", "XGIMI: 型号名解析为 XGIMI TV");

    const auto lg = fromHex(kLgEdid);
    check(lg.size() == 256, "LG 样本是 256 字节");
    const auto l = veyra::gfx::parseEdidPeak(lg.data(), lg.size());
    // LG 的 HDR 块是 `E3 06 0D 01`：len=3，体只有 ext tag + EOTF + SMD。
    // SMD=0x01 声称后面跟一个 Desired Content Max Lum，但块已经结束，所以没有
    // 那个字节。这正是"声称有但没有"的真实样本，用来钉住越界读的保护。
    check(l.hasHdrBlock, "LG: 有 HDR Static Metadata 块（E3 06 0D 01）");
    check(!l.hasDesiredContentMax,
          "LG: SMD 声称 bit0 但块已截断，不算有 DCL 字段");
    checkEq(l.peakNits, 0, "LG: 峰值返回 0，由调用方兜底（无 DCL 数据）");
    check(std::string(l.manufacturer, 3) == "GSM", "LG: 厂商 ID 解析为 GSM");
}

// --- 2) 亮度编码公式 ---
void testLuminanceCode() {
    using veyra::gfx::edid_detail::decodeLuminanceCode;
    // 中性/端点值，全部按 50 * 2^(code/32) 手算。
    check(std::abs(decodeLuminanceCode(0x00) - 50.0) < 1e-9,
          "亮度码 0x00 = 50 nit");
    check(std::abs(decodeLuminanceCode(0x65) - 446.0) < 1.0,
          "亮度码 0x65 = 446 nit（XGIMI 实际值）");
    check(std::abs(decodeLuminanceCode(0x20) - 100.0) < 1e-9,
          "亮度码 0x20 = 100 nit（翻倍一次）");
    check(std::abs(decodeLuminanceCode(0x40) - 200.0) < 1e-9,
          "亮度码 0x40 = 200 nit（再翻倍）");
    check(decodeLuminanceCode(0xFF) > 10000.0,
          "亮度码 0xFF 超出 10000 nit（调用方须裁剪）");
}

// --- 3) 畸形输入必须安全拒绝 ---
void testMalformed() {
    using veyra::gfx::parseEdidPeak;
    checkEq(parseEdidPeak(nullptr, 0).peakNits, 0, "空指针返回 0");
    checkEq(parseEdidPeak(nullptr, 256).peakNits, 0, "空指针即使声明 256 字节也返回 0");

    std::vector<uint8_t> shortEdid(64, 0);
    checkEq(parseEdidPeak(shortEdid.data(), shortEdid.size()).peakNits, 0,
            "短于 128 字节的输入返回 0");

    // 头部错误：把 magic 改掉。
    auto bad = fromHex(kXgimiEdid);
    bad[1] = 0x00;
    checkEq(parseEdidPeak(bad.data(), bad.size()).peakNits, 0,
            "EDID 固定头不匹配时返回 0");

    // 扩展块数量声称很多但数据不够：不能越界读。
    auto truncated = fromHex(kXgimiEdid);
    truncated[126] = 4;              // 声称有 4 个扩展块，实际只有 1 个
    truncated.resize(256);           // 仍只给 256 字节
    const auto t = parseEdidPeak(truncated.data(), truncated.size());
    check(t.peakNits == 446 || t.peakNits == 0,
          "声称的扩展块超出数据长度时不越界（仍能安全返回）");

    // 扩展块里 HDR 块被截断：len 声称 2 但后面没有 DCL 字节。
    {
        auto edid = fromHex(kXgimiEdid);
        // [211] 是 E6 06 07 01 65 00 35 的头字节，把长度改小到 2（只剩 EOTF+SMD）
        edid[211] = uint8_t((7 << 5) | 2);
        const auto r = parseEdidPeak(edid.data(), edid.size());
        check(r.hasHdrBlock, "截断的 HDR 块仍被识别");
        checkEq(r.peakNits, 0, "HDR 块截断后不再声称有峰值（SMD 位仍在但无数据）");
    }

    // SMD 没置 bit0：不应把后面的字节误当成 DCL。
    //
    // XGIMI 的 HDR 块在偏移 211：`E6 06 07 01 65 00 35`
    //   211=E6(header)  212=06(extTag)  213=07(EOTF)  214=01(SMD)  215=65(DCL)
    {
        auto edid = fromHex(kXgimiEdid);
        edid[214] = 0x00;   // SMD 清零（213 那一位是 EOTF，别改错）
        const auto r = parseEdidPeak(edid.data(), edid.size());
        check(r.hasHdrBlock, "SMD 为 0 时仍识别 HDR 块");
        checkEq(r.peakNits, 0, "SMD 未置 bit0 时不读 DCL 字段");
    }
}

// --- 4) 块遍历不能错位 ---
//
// 这条针对一个真实踩过的坑：CTA 数据块占 1 字节头 + len 字节体，即 len+1 字节。
// 早期实现按 len+2 推进，从第二个块开始就全错位，HDR 块永远找不到。
void testBlockWalkDoesNotDrift() {
    const auto xgimi = fromHex(kXgimiEdid);
    // XGIMI 的 HDR 块位于扩展块内偏移 211，前面跨过了 Video(18)、Audio(15)、
    // Speaker(3)、Extended(2)、Vendor(17)、Vendor(8)、Extended(3)、Extended(5)
    // 共 8 个数据块。能正确走到 211 就证明步进没错。
    const auto r = veyra::gfx::parseEdidPeak(xgimi.data(), xgimi.size());
    check(r.hasHdrBlock && r.peakNits == 446,
          "跨过 8 个前置数据块后仍能定位 HDR 块（块步进为 len+1）");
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
