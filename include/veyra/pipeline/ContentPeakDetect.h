#pragma once
// 内容峰值检测：从每一帧的亮度分布里估计"这个场景实际有多亮"。
//
// 为什么需要它
// -----------
// "显示峰值"回答的是「这块屏能亮到多少」，用户设一次就定了。但内容本身可能
// 远低于它：一个 100 nit 的暗场景，用 446 nit 的屏去 tone map，高光压缩永远
// 不触发。libplacebo / mpv 因此把两者分开：
//
//   * 显示峰值   —— 用户/EDID 给的静态值（本项目的 displayPeakNits）
//   * 内容峰值   —— 每帧测出来的动态值（本文件）
//
// mpv 的对应选项是 hdr-compute-peak=yes，配套三个参数（libplacebo 的
// peak_percentile / peak_smoothing_period / scene_threshold_*）：
//
//   * peak_percentile（默认 100 = 最亮像素）
//       取亮度直方图的多分位点。设成 100 时单个刺眼的孤立高光就会把整帧的
//       峰值拉满；调低一点可以让那种亮点被忽略，动态范围更好用。
//   * peak_smoothing_period（默认 20 帧）
//       一阶 IIR 平滑系数，压掉逐帧抖动。不平滑的话画面会"呼吸"或闪烁。
//   * allow_delayed_peak
//       允许当前帧沿用上一帧的结果（少算一次），本实现不做。
//
// 本文件只做纯数值计算，不碰 GPU 也不碰播放器：调用方把一帧的亮度样本
// （HdrCurveCoverage 探针采的 64x36 网格）喂进来，拿回平滑后的场景峰值。
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace veyra::pipeline {

// 探针的采样网格：与 shaders/HdrCurveCoverage.hlsl 的 64x36 一致。
inline constexpr int kPeakDetectColumns = 64;
inline constexpr int kPeakDetectRows = 36;
inline constexpr int kPeakDetectSamples = kPeakDetectColumns * kPeakDetectRows;

inline constexpr int kPeakHistogramBins = 256;

struct ContentPeakSettings {
    // 取直方图的哪个分位当"场景峰值"。100 = 最亮样本。
    //
    // 对齐对象是 libplacebo 的 peak_percentile（本项目的探针就是照它的
    // peak_detect 做的）。官方两个预设：
    //   default       100.0
    //   high_quality   99.995   <- 官方称"very conservative"
    //
    // 但那个 99.995 是给 **整帧像素直方图** 用的（数百万像素，0.005% 仍是几百
    // 个像素）。本项目的探针只采 64x36 = 2304 个样本，直接照抄没有意义：
    //
    //   2304 * (1 - 0.99995) = 0.115 个样本  ->  排除 0 个，等同 100
    //
    // 所以按"等效排除量"折算：取**能真正排除最亮 1 个样本**的分位。边界是算出来的：
    //
    //   排除 1 个 -> percentile <= 99.9566
    //   排除 2 个 -> percentile <= 99.9132
    //   排除 3 个 -> percentile <= 99.8698
    //
    // 定 99.95：比官方 default(100) 保守一档，又不像早先试过的 99.0 那样激进 ——
    // 官方对过低的取值有明确警告："Setting this too low will cause clipping of
    // very bright details"。99.0 在 2304 样本下会砍掉 23 个（1%），那种幅度已经
    // 不是"忽略孤立高光"，而是改变场景峰值的定义。
    double percentile = 99.95;
    // 平滑周期（帧）。1/cutoff，对齐 libplacebo peak_smoothing_period 默认 20.0。
    double smoothingFrames = 20.0;
    // 黑位截断，单位 PQ（0..1），对齐 libplacebo black_cutoff 的默认 1% PQ。
    // 注意官方单位是 **PQ 百分比**，不是 nit：PQ 0.01 相当于 0.002 nit。
    // 早先这里写过 0.05 nit，量纲错了，而且比官方严格得多。
    double blackCutoffPq = 0.01;
    // 场景切换的渐变窗口，单位 PQ，对齐 libplacebo 的
    // scene_threshold_low / scene_threshold_high 默认 1.0 / 3.0（即 1% 和 3% PQ）。
    //
    // 官方原文："rather than a single hard cutoff, which would lead to weird
    // discontinuities on fades, we gradually disable it over a small window"。
    // 早先这里用的是"差值超过 2 倍就硬跳变"，正是官方说会导致淡入淡出不连续的写法。
    double sceneThresholdLowPq = 0.01;
    double sceneThresholdHighPq = 0.03;
};

// 一帧的检测结果。
struct ContentPeakResult {
    bool valid = false;
    // 本帧未平滑的峰值（nit）。
    double framePeakNits = 0.0;
    // 平滑后的峰值（nit），这是调用方该用的值。
    double smoothedPeakNits = 0.0;
    // 统计到的有效样本数。
    int samples = 0;
};

// 把一帧的亮度样本按 PQ 归入直方图，再取指定分位。
//
// 用 PQ 而非线性 nit 建直方图：人眼和 tone mapping 都是感知的，线性空间里
// 少数极亮像素会占满整个范围的尾部，分位数就没意义了。PQ 空间里的分布更接近
// "看上去的亮度"。
class ContentPeakDetector {
public:
    explicit ContentPeakDetector(ContentPeakSettings settings = {})
        : settings_(settings) {}

    const ContentPeakSettings& settings() const { return settings_; }

    void setSettings(const ContentPeakSettings& s) {
        settings_ = s;
        // 参数变了，旧的平滑状态不再对应新的分位定义，重新开始。
        seeded_ = false;
    }

    // 重置（换片源、切 HDR 模式、seek 之后都要调，否则旧场景会污染新场景）。
    void reset() {
        seeded_ = false;
        smoothedNits_ = 0.0;
    }

    bool seeded() const { return seeded_; }

    // 送入一帧的亮度样本（nit）。`count` 可以不等于 kPeakDetectSamples，
    // 探针在某些几何下会跳过样本。返回本帧与平滑后的峰值。
    ContentPeakResult frame(double* nits, int count) {
        ContentPeakResult out;
        if (nits == nullptr || count <= 0) return out;

        // 1) 建 PQ 直方图。黑场以下的样本直接跳过：它们不携带高光信息，
        //    而且黑边会让分位落在一个毫无意义的低值上。
        //
        //    截断值用 PQ 而不是 nit（对齐 libplacebo 的 black_cutoff）。用 PQ 还能
        //    省掉一次换算：样本本来就要转 PQ 才入桶。
        int bins[kPeakHistogramBins]{};
        int total = 0;
        const double cutoffPq = std::max(0.0, settings_.blackCutoffPq);
        for (int i = 0; i < count; ++i) {
            const double v = nits[i];
            if (!std::isfinite(v) || v <= 0.0) continue;
            const double pq = nitsToPqInternal(v);
            if (pq < cutoffPq) continue;
            int bin = int(std::lround(pq * (kPeakHistogramBins - 1)));
            bin = std::clamp(bin, 0, kPeakHistogramBins - 1);
            ++bins[bin];
            ++total;
        }
        out.samples = total;
        if (total == 0) {
            // 全黑帧：峰值就是黑场。不更新平滑值，避免暗场把曲线拉下去。
            out.valid = true;
            out.framePeakNits = 0.0;
            out.smoothedPeakNits = seeded_ ? smoothedNits_ : 0.0;
            return out;
        }

        // 2) 找分位点。percentile=100 取最后一个非空桶。
        const double want = std::clamp(settings_.percentile, 0.0, 100.0) / 100.0;
        const int target = std::max(1, int(std::ceil(want * double(total))));
        int seen = 0;
        int chosen = kPeakHistogramBins - 1;
        for (int b = 0; b < kPeakHistogramBins; ++b) {
            seen += bins[b];
            if (seen >= target) { chosen = b; break; }
        }
        // 桶中心还原成 PQ，再转回 nit。
        const double pq = double(chosen) / double(kPeakHistogramBins - 1);
        out.framePeakNits = pqToNitsInternal(pq);
        out.valid = true;

        // 3) 一阶 IIR 平滑，并且在场景切换时**渐变地**旁路它。
        //
        // 对齐 libplacebo 的 scene_threshold_low / high（默认 1% / 3% PQ）：
        //
        //   "In order to avoid reacting sluggishly on scene changes as a result of
        //    the low-pass filter, we disable it when the difference between the
        //    current frame brightness and the average frame brightness exceeds a
        //    given threshold difference. But rather than a single hard cutoff,
        //    which would lead to weird discontinuities on fades, we gradually
        //    disable it over a small window of brightness ranges."
        //
        // 早先这里用的是"新旧峰值比值超过 2 倍就硬跳变"。那正是官方说的
        // hard cutoff：淡入淡出的过程中，一次越过阈值就会整帧突跳，看起来像闪一下。
        // 现在改成：差值在 low 以下完全平滑、在 high 以上完全旁路、中间线性过渡。
        const double period = std::max(settings_.smoothingFrames, 1.0);
        if (!seeded_) {
            smoothedNits_ = out.framePeakNits;
            seeded_ = true;
        } else {
            // 差值按 PQ 计算（亮度是感知量），用本帧与已平滑值之间 PQ 的距离。
            const double deltaPq = std::abs(
                nitsToPqInternal(out.framePeakNits) - nitsToPqInternal(smoothedNits_));
            const double low = std::max(0.0, settings_.sceneThresholdLowPq);
            const double high = std::max(low, settings_.sceneThresholdHighPq);
            // bypass: 0 = 完全平滑, 1 = 完全旁路（直接跟上）。
            double bypass = 0.0;
            if (high > 0.0) {
                if (high > low)
                    bypass = std::clamp((deltaPq - low) / (high - low), 0.0, 1.0);
                else if (deltaPq >= high)
                    bypass = 1.0;   // 窗口宽度为 0：退化成硬阈值
            }
            // low == high == 0 表示"关闭场景旁路"（libplacebo 的
            // "Setting either one of these to 0.0 disables this logic"）。
            // 早先漏了这个判断，0 会走进 `deltaPq >= 0` 恒真分支，导致每帧都全旁路、
            // 平滑彻底失效 —— 这正是第一次编译后三个平滑断言失败的原因。
            // 旁路时把等效周期压到 1 帧，让结果连续地从平滑过渡到直通，
            // 而不是在某个阈值上突然切换。
            const double effectivePeriod = period + (1.0 - period) * bypass;
            smoothedNits_ += (out.framePeakNits - smoothedNits_) / effectivePeriod;
        }
        out.smoothedPeakNits = smoothedNits_;
        return out;
    }

private:
    // ST 2084 换算。放在这里而不是 include PqTransfer.h，是为了让这个文件
    // 只依赖标准库，单测不必牵进整个 pipeline 头。
    static double nitsToPqInternal(double nits) {
        if (!(nits > 0.0)) return 0.0;
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double l = std::min(nits / 10000.0, 1.0);
        const double lm = std::pow(l, m1);
        return std::pow((c1 + c2 * lm) / (1.0 + c3 * lm), m2);
    }

    static double pqToNitsInternal(double pq) {
        if (!(pq > 0.0)) return 0.0;
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double p = std::pow(pq, 1.0 / m2);
        const double num = std::max(p - c1, 0.0);
        const double den = c2 - c3 * p;
        if (den <= 0.0) return 0.0;
        return 10000.0 * std::pow(num / den, 1.0 / m1);
    }

    ContentPeakSettings settings_{};
    bool seeded_ = false;
    double smoothedNits_ = 0.0;
};

} // namespace veyra::pipeline
