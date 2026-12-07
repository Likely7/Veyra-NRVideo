#pragma once
#include "veyra/pipeline/FramePacket.h"

namespace veyra::source {
// HLG 自动识别（issue #350）
//
// 国内 IPTV 的 4K 频道常把 HLG 做成「BT.2020 原色 + BT.2020 矩阵 + 10 位」，却在
// 任何标准位置都不声明传输函数：SPS 的 VUI 里 colour_description_present=0（三个
// 颜色字段根本不存在），SEI 147 的 preferred_transfer_characteristics 写 0。
// 实测 CCTV-4K 的组播流就是这样。
//
// 这种流唯一的线索是「广色域 + 高位深」这个组合。它**不是**声明，只是统计上的强
// 相关：同样组合也可能是真正的 BT.2020-10 SDR（HDR 转制片源、专业 SDR 广播），
// 猜错会让画面明显变暗。所以推断本身默认关闭，由用户在设置里显式打开。
//
// HLG auto-detection (issue #350). Chinese IPTV 4K channels commonly carry HLG as
// BT.2020 + 10-bit while declaring no transfer anywhere: the SPS VUI sets
// colour_description_present=0 (the three colour fields are absent) and SEI 147
// writes 0 - measured on a real CCTV-4K multicast. Only the combination is left to
// go on, which is a correlation and not a declaration: the same combination can be
// genuine BT.2020-10 SDR, so the inference is opt-in and the viewer decides.

// 三档：关闭 / 打开 / 打开（8bit 兼容）。
//
// 8bit 兼容档是给国内运营商转码流的：这些流把 4K 转成 8 位播出，同样不声明传输
// 函数，观感是整片发白（HLG 被当 SDR 解码的典型症状）。它们不符合 BT.2100 的
// 10/12 位要求，按 HLG 解码只能近似还原，暗部可能有轻微色带——所以做成独立的
// 第三档，而不是直接放宽「打开」这一档。
//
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

// 四个条件同时成立才算「像 IPTV 的 HLG」：流没声明传输函数、原色 BT.2020、
// 矩阵 BT.2020 NCL、位深高于 8 位（8bit 兼容档放宽这一条）。推断和提示共用这一处判断。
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

// 按档位把「无声明」的广色域流解释成 HLG。返回 true 表示真的改了。
// `transferAssumed` 保持 true：这是推断，不是流里的声明，界面与日志据此区分。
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
