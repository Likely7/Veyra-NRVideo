#pragma once
#include "veyra/pipeline/FramePacket.h"

namespace veyra::source {
// HLG auto-detection (issue #350). Chinese IPTV 4K channels commonly carry HLG as
// BT.2020 + 10-bit while declaring no transfer anywhere: the SPS VUI sets
// colour_description_present=0 (the three colour fields are absent) and SEI 147
// writes 0 - measured on a real CCTV-4K multicast. Only the combination is left to
// go on, which is a correlation and not a declaration: the same combination can be
// genuine BT.2020-10 SDR, so the inference is opt-in and the viewer decides.

// Three levels: off / on / on with 8-bit compatibility.
//
// The 8-bit level exists for Chinese carrier transcodes: 4K channels re-encoded to
// 8 bits that also declare no transfer, which look washed out because HLG is being
// decoded as SDR. They do not meet BT.2100's 10/12-bit requirement, so decoding them
// as HLG is an approximation that can band slightly in the shadows. That is why it is
// a separate level instead of widening the plain "on" level.
enum class IptvHlgMode : uint8_t {
    Off = 0,
    On = 1,
    OnWith8Bit = 2,
};

// The four conditions that make a stream look like an undeclared IPTV HLG feed:
// no declared transfer, BT.2020 primaries, BT.2020 NCL matrix, more than 8 bits
// (the 8-bit level relaxes only that last one). Both the inference and the hint use
// this one predicate.
inline bool looksLikeUndeclaredIptvHlg(const pipeline::ColorDescription& color, bool allow8Bit = false) {
    using namespace pipeline;
    // A declared value always wins; only the documented fallback is eligible.
    if (color.colorSource != ColorSource::Fallback || !color.transferAssumed) return false;
    if (color.primaries != ColorPrimaries::BT2020) return false;
    if (color.matrix != YuvMatrix::BT2020NCL) return false;
    // Bit depth comes from the pixel format: P010/P016 are the 10/16-bit semiplanar
    // formats a 4K HEVC capture or IPTV feed actually arrives in. The 8-bit level also
    // accepts the two 8-bit planar formats such transcodes actually decode to.
    if (color.pixelFormat == SourcePixelFormat::P010 || color.pixelFormat == SourcePixelFormat::P016) return true;
    if (!allow8Bit) return false;
    return color.pixelFormat == SourcePixelFormat::Yuv420P || color.pixelFormat == SourcePixelFormat::NV12;
}

// Applies the opt-in inference; returns true when the description changed.
// `transferAssumed` stays true because this is an inference, not a declaration.
inline bool applyIptvHlgInference(pipeline::ColorDescription& color, IptvHlgMode mode) {
    if (mode == IptvHlgMode::Off) return false;
    if (!looksLikeUndeclaredIptvHlg(color, mode == IptvHlgMode::OnWith8Bit)) return false;
    color.transfer = pipeline::TransferFunction::HLG;
    color.transferAssumed = true;
    color.colorSource = pipeline::ColorSource::IptvHlg;
    return true;
}
} // namespace veyra::source
