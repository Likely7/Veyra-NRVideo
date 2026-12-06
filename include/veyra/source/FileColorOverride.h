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

// 四个条件同时成立才算「像 IPTV 的 HLG」：流没声明传输函数、原色 BT.2020、
// 矩阵 BT.2020 NCL、位深高于 8 位。推断和提示共用这一处判断。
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

// 按开关把「无声明」的广色域高位深流解释成 HLG。返回 true 表示真的改了。
// `transferAssumed` 保持 true：这是推断，不是流里的声明，界面与日志据此区分。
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
