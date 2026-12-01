#pragma once
// 从 EDID 字节里读出显示器声明的峰值亮度。
//
// 为什么需要这个
// -------------
// DXGI 的 DXGI_OUTPUT_DESC1.MaxLuminance 在 **HDR 模式**下不可用：驱动会忽略 EDID
// 声明，直接填满量程（实测三台显示器里两台 HDR 开着的都报 10000/10000，黑位 0；
// 唯一 HDR 关闭的那台报 270/270/0.5 的真实值）。WinRT 的
// DisplayMonitor.MaxLuminanceInNits() 实测三台全部返回 0，也拿不到。
//
// 唯一可靠的来源是 EDID 里的 CTA-861 "HDR Static Metadata Data Block"
// （扩展 tag 0x06），其中的 "Desired Content Max Luminance" 字段。以 XGIMI TV
// 为例它是 0x65，按 CTA-861 的编码折算 50 * 2^(0x65/32) = 446 nit。
//
// 编码参考 CTA-861.3，解析逻辑对照 edid-decode 的
// cta_hdr_static_metadata_block()：
//   Desired content max luminance: code, 50.0 * pow(2, code / 32.0) cd/m^2
//
// 这个文件只做字节解析，不碰 Windows API，因此可以完全离线单测。
// 取 EDID 字节的部分在 EdidSource.h / PresentSink.cpp。
#include <cstdint>
#include <cmath>

namespace veyra::gfx {

struct EdidPeakResult {
    // 解析出的峰值亮度（nit）。0 表示 EDID 里没有可用声明。
    unsigned peakNits = 0;
    // EDID 里确实有 HDR Static Metadata 块（无论是否有 DCL 字段）。
    bool hasHdrBlock = false;
    // DCL 字段存在（SMD bit0 置位）。
    bool hasDesiredContentMax = false;
    // 显示器厂商/型号，仅用于日志与 UI 区分多台屏。
    char manufacturer[4] = {0, 0, 0, 0};
    char modelName[14] = {0};
};

namespace edid_detail {

// CTA-861.3 的亮度编码：50 * 2^(code/32)。
// 0x65 -> 446.0，0x00 -> 50.0，0xFF -> 约 12486（超出可表示范围，调用方自行裁剪）。
inline double decodeLuminanceCode(uint8_t code) {
    return 50.0 * std::pow(2.0, double(code) / 32.0);
}

} // namespace edid_detail

// 解析一份 EDID。`data`/`size` 是完整的 EDID（128 字节基础块 + 可选扩展块）。
// 只在解析出 DCL 字段时填 peakNits；其余情况保持 0，由调用方走兜底。
inline EdidPeakResult parseEdidPeak(const uint8_t* data, size_t size) {
    EdidPeakResult out;
    // 基础块必须有 128 字节，且前 8 字节是 EDID 固定头。
    if (data == nullptr || size < 128) return out;
    static constexpr uint8_t kMagic[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i)
        if (data[i] != kMagic[i]) return out;

    // 厂商 ID：字节 8-9，3 个 5 位字母，最高位是 bit15 的保留位。
    const uint16_t mfg = uint16_t((data[8] << 8) | data[9]);
    out.manufacturer[0] = char(((mfg >> 10) & 0x1F) + 'A' - 1);
    out.manufacturer[1] = char(((mfg >> 5) & 0x1F) + 'A' - 1);
    out.manufacturer[2] = char((mfg & 0x1F) + 'A' - 1);
    // 型号名：通常是偏移 108 的 0xFC 描述符（Display Product Name）。
    for (int off = 54; off + 18 <= 126; off += 18) {
        if (data[off] != 0x00 || data[off + 1] != 0x00 || data[off + 3] != 0xFC) continue;
        // 0xFC 描述符的前 5 字节是头，文本从 +5 起，最长 13 字节，以 0x0A 结尾。
        int n = 0;
        for (int i = 0; i < 13 && n < 13; ++i) {
            const uint8_t c = data[off + 5 + i];
            if (c == 0x0A || c == 0x00) break;
            out.modelName[n++] = char(c);
        }
        break;
    }

    // 遍历扩展块。EDA 的块数是基础块偏移 126。
    const int blocks = data[126];
    for (int b = 1; b <= blocks; ++b) {
        const size_t base = size_t(b) * 128;
        if (base + 128 > size) break;
        const uint8_t* blk = data + base;
        // 只处理 CTA-861 扩展块（tag 0x02）。
        if (blk[0] != 0x02) continue;

        // 数据块从偏移 4 开始，到 DTD 偏移为止（blk[2]）。为 0 表示无 DTD。
        const size_t dtdOffset = blk[2];
        const size_t end = dtdOffset ? base + dtdOffset : base + 127;
        // 注意：每个数据块占 1 字节头 + len 字节体，即 len + 1 字节。
        // 早期实现按 len + 2 推进，导致后续块全部错位。
        for (size_t i = base + 4; i + 1 <= end && i + 1 < size;) {
            const uint8_t header = data[i];
            const uint8_t tag = uint8_t(header >> 5);
            const uint8_t len = uint8_t(header & 0x1F);
            if (tag == 0 && len == 0) break;   // padding

            // 扩展 tag 0x06 = HDR Static Metadata Data Block。
            if (tag == 7 && len >= 2 && data[i + 1] == 0x06) {
                out.hasHdrBlock = true;
                // 体布局：ext=0x06, EOTF(1), SMD(1), 然后按 SMD 位依次跟随
                //   bit0 Desired Content Max Lum
                //   bit1 Desired Content Max Frame-Average Lum
                //   bit2 Desired Content Min Lum
                const size_t body = i + 1;          // 指向 ext tag 字节
                const size_t avail = len;           // ext tag 之后的字节数 +1
                const uint8_t smd = (avail > 2) ? data[body + 2] : 0;
                if ((smd & 0x01) && avail > 3) {
                    const uint8_t code = data[body + 3];
                    out.hasDesiredContentMax = true;
                    out.peakNits = unsigned(std::lround(edid_detail::decodeLuminanceCode(code)));
                }
                // 一个 CTA 块里只会有一个 HDR Static Metadata 块，可以停了。
                break;
            }
            i += size_t(len) + 1;
        }
        if (out.hasHdrBlock) break;
    }
    return out;
}

} // namespace veyra::gfx
