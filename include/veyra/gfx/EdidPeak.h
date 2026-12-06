#pragma once
// Read the panel's declared peak luminance out of its EDID bytes.
//
// Why this is needed
// -----------------
// DXGI_OUTPUT_DESC1.MaxLuminance is unusable while HDR is on: the driver ignores
// the EDID declaration and fills full scale. Measured on three displays, the two
// with HDR on both reported 10000/10000 with a black level of 0; the only one
// with HDR off reported the real 270/270/0.5. WinRT's
// DisplayMonitor.MaxLuminanceInNits() returned 0 for all three, so it is no help
// either.
//
// The only reliable source is the CTA-861 "HDR Static Metadata Data Block" in the
// EDID (extended tag 0x06), specifically its "Desired Content Max Luminance"
// field. On an XGIMI TV that byte is 0x65, which the CTA-861 encoding turns into
// 50 * 2^(0x65/32) = 446 nit.
//
// Encoding per CTA-861.3; the parsing logic follows edid-decode's
// cta_hdr_static_metadata_block():
//   Desired content max luminance: code, 50.0 * pow(2, code / 32.0) cd/m^2
//
// This file is byte parsing only - it touches no Windows API, so it can be
// unit-tested entirely offline. Obtaining the EDID bytes lives in EdidSource.h /
// PresentSink.cpp.
#include <cstdint>
#include <cmath>

namespace veyra::gfx {

struct EdidPeakResult {
    // Parsed peak luminance in nit. 0 means the EDID had no usable declaration.
    unsigned peakNits = 0;
    // The EDID really does carry an HDR Static Metadata block, whether or not it
    // declares the DCL field.
    bool hasHdrBlock = false;
    // The DCL field is present (SMD bit0 set).
    bool hasDesiredContentMax = false;
    // Vendor and model, used only to tell several panels apart in logs and the UI.
    char manufacturer[4] = {0, 0, 0, 0};
    char modelName[14] = {0};
};

namespace edid_detail {

// CTA-861.3 luminance encoding: 50 * 2^(code/32).
// 0x65 -> 446.0, 0x00 -> 50.0, 0xFF -> about 12486 (beyond any real panel, so the
// caller decides whether to clamp).
inline double decodeLuminanceCode(uint8_t code) {
    return 50.0 * std::pow(2.0, double(code) / 32.0);
}

} // namespace edid_detail

// Parse one EDID. `data`/`size` describe the whole thing (the 128-byte base block
// plus any extension blocks). peakNits is filled only when the DCL field parses;
// otherwise it stays 0 and the caller applies its own fallback.
inline EdidPeakResult parseEdidPeak(const uint8_t* data, size_t size) {
    EdidPeakResult out;
    // The base block must be 128 bytes and start with the EDID magic.
    if (data == nullptr || size < 128) return out;
    static constexpr uint8_t kMagic[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i)
        if (data[i] != kMagic[i]) return out;

    // Vendor id: bytes 8-9, three 5-bit letters, with bit15 as the reserved bit.
    const uint16_t mfg = uint16_t((data[8] << 8) | data[9]);
    out.manufacturer[0] = char(((mfg >> 10) & 0x1F) + 'A' - 1);
    out.manufacturer[1] = char(((mfg >> 5) & 0x1F) + 'A' - 1);
    out.manufacturer[2] = char((mfg & 0x1F) + 'A' - 1);
    // Model name: usually the 0xFC descriptor (Display Product Name).
    for (int off = 54; off + 18 <= 126; off += 18) {
        if (data[off] != 0x00 || data[off + 1] != 0x00 || data[off + 3] != 0xFC) continue;
        // The 0xFC descriptor has a 5-byte header; the text follows it, up to 13
        // bytes, terminated by 0x0A.
        int n = 0;
        for (int i = 0; i < 13 && n < 13; ++i) {
            const uint8_t c = data[off + 5 + i];
            if (c == 0x0A || c == 0x00) break;
            out.modelName[n++] = char(c);
        }
        break;
    }

    // Walk the extension blocks. The count lives at base-block offset 126.
    const int blocks = data[126];
    for (int b = 1; b <= blocks; ++b) {
        const size_t base = size_t(b) * 128;
        if (base + 128 > size) break;
        const uint8_t* blk = data + base;
        // Only CTA-861 extension blocks (tag 0x02) matter here.
        if (blk[0] != 0x02) continue;

        // Data blocks start at offset 4 and run to the DTD offset (blk[2]). Zero
        // means there are no DTDs.
        const size_t dtdOffset = blk[2];
        const size_t end = dtdOffset ? base + dtdOffset : base + 127;
        // Note: each data block is a 1-byte header plus `len` body bytes, so the
        // step is len + 1. An earlier version stepped len + 2, which shifted every
        // following block and made the HDR block unreachable.
        for (size_t i = base + 4; i + 1 <= end && i + 1 < size;) {
            const uint8_t header = data[i];
            const uint8_t tag = uint8_t(header >> 5);
            const uint8_t len = uint8_t(header & 0x1F);
            if (tag == 0 && len == 0) break;   // padding

            // Extended tag 0x06 = HDR Static Metadata Data Block.
            if (tag == 7 && len >= 2 && data[i + 1] == 0x06) {
                out.hasHdrBlock = true;
                // Body layout: ext=0x06, EOTF(1), SMD(1), then the fields the SMD
                // bits announce, in order:
                //   bit0 Desired Content Max Lum
                //   bit1 Desired Content Max Frame-Average Lum
                //   bit2 Desired Content Min Lum
                const size_t body = i + 1;          // points at the ext tag byte
                const size_t avail = len;           // bytes after the ext tag, +1
                const uint8_t smd = (avail > 2) ? data[body + 2] : 0;
                if ((smd & 0x01) && avail > 3) {
                    const uint8_t code = data[body + 3];
                    out.hasDesiredContentMax = true;
                    out.peakNits = unsigned(std::lround(edid_detail::decodeLuminanceCode(code)));
                }
                // A CTA block carries at most one HDR Static Metadata block, so
                // there is nothing left to find.
                break;
            }
            i += size_t(len) + 1;
        }
        if (out.hasHdrBlock) break;
    }
    return out;
}

} // namespace veyra::gfx
