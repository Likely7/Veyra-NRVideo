#pragma once
#include "veyra/pipeline/FramePacket.h"

namespace veyra::source {
// HLG automatic recognition (issue #350)
//
// Domestic IPTV 4K channels often use HLG as "BT.2020 primary color + BT.2020 matrix + 10 bits", but in
// Transfer functions are not declared in any standard location: In the VUI of SPS, colour_description_present=0 (three
// color field does not exist at all), SEI 147's preferred_transfer_characteristics is written as 0.
// This is the case for measured CCTV-4K multicast streams.
//
// The only clue to this flow is the combination of "wide color gamut + high bit depth". It's not a statement, just statistically strong
// Related: The same combination could also be true BT.2020-10 SDR (HDR converted source, professional SDR broadcast),
// Guessing wrong will darken the picture significantly. Therefore, inference itself is turned off by default and must be turned on explicitly by the user in the settings.
//
// HLG auto-detection (issue #350). Chinese IPTV 4K channels commonly carry HLG as
// BT.2020 + 10-bit while declaring no transfer anywhere: the SPS VUI sets
// colour_description_present=0 (the three colour fields are absent) and SEI 147
// writes 0 - measured on a real CCTV-4K multicast. Only the combination is left to
// go on, which is a correlation and not a declaration: the same combination can be
// genuine BT.2020-10 SDR, so the inference is opt-in and the viewer decides.

// Four conditions must be met at the same time to be considered "IPTV-like HLG": stream no declaration transfer function, primary color BT.2020,
// Matrix BT.2020 NCL, bit depth higher than 8 bits. Inference and prompting share this judgment.
// The four conditions that make a stream look like an undeclared IPTV HLG feed:
// no declared transfer, BT.2020 primaries, BT.2020 NCL matrix, more than 8 bits.
// Both the inference and the hint use this one predicate.
inline bool looksLikeUndeclaredIptvHlg(const pipeline::ColorDescription& color) {
    using namespace pipeline;
    // A declared value always wins; only the documented fallback is eligible.
    if (color.colorSource != ColorSource::Fallback || !color.transferAssumed) return false;
    if (color.primaries != ColorPrimaries::BT2020) return false;
    if (color.matrix != YuvMatrix::BT2020NCL) return false;
    // Bit depth comes from the pixel format: P010/P016 are the 10/16-bit semiplanar
    // formats a 4K HEVC capture or IPTV feed actually arrives in.
    return color.pixelFormat == SourcePixelFormat::P010 || color.pixelFormat == SourcePixelFormat::P016;
}

// Press the switch to interpret "undeclared" wide color gamut high bit depth streams as HLG. Returning true means it has really been changed.
// `transferAssumed` Keep true: This is inference, not a statement in the flow, and the interface and log are distinguished accordingly.
// Applies the opt-in inference; returns true when the description changed.
// `transferAssumed` stays true because this is an inference, not a declaration.
inline bool applyIptvHlgInference(pipeline::ColorDescription& color, bool enabled) {
    if (!enabled || !looksLikeUndeclaredIptvHlg(color)) return false;
    color.transfer = pipeline::TransferFunction::HLG;
    color.transferAssumed = true;
    color.colorSource = pipeline::ColorSource::IptvHlg;
    return true;
}
} // namespace veyra::source
