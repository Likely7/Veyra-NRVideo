// 内容峰值检测的单测。
//
// 这个模块是纯数值的（直方图 + 分位数 + IIR 平滑），所以判据全部手算，
// 不看实现怎么写。参考基准是 libplacebo / mpv 的 hdr-compute-peak：
//   peak_percentile   —— 取直方图哪个分位当峰值
//   peak_smoothing_period —— 一阶 IIR 平滑周期（帧）
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "veyra/pipeline/ContentPeakDetect.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void checkNear(double got, double want, double tol, const std::string& what) {
    if (std::abs(got - want) <= tol) {
        std::printf("PASS %s\n", what.c_str());
        return;
    }
    std::printf("FAIL %s (got %.3f want %.3f tol %.3f)\n", what.c_str(), got, want, tol);
    ++failures;
}

// 造一帧：所有样本同一个亮度。
std::vector<double> flat(int n, double nits) { return std::vector<double>(size_t(n), nits); }

// --- 1) 均匀帧取到的就是那个亮度 ---
void testFlatFrame() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto samples = flat(kPeakDetectSamples, 200.0);
    const auto r = d.frame(samples.data(), int(samples.size()));
    check(r.valid, "flat frame: valid");
    check(r.samples == kPeakDetectSamples, "flat frame: every sample counted");
    // PQ 直方图有 256 个桶，200 nit 落在其中一个桶里，量化误差就是桶宽。
    checkNear(r.framePeakNits, 200.0, 20.0, "flat 200-nit frame: peak is about 200 nit");
    check(d.seeded(), "flat frame: detector becomes seeded");
}

// --- 2) 分位点的作用：少数极亮样本不该主导峰值 ---
void testPercentileIgnoresOutliers() {
    using namespace veyra::pipeline;
    // 99% 的样本在 100 nit，1% 在 4000 nit。
    // percentile=100 时峰值被拉到 4000；percentile=99 时应该仍是 100 附近。
    std::vector<double> samples(kPeakDetectSamples, 100.0);
    const int outliers = std::max(1, kPeakDetectSamples / 100);   // 约 1%
    for (int i = 0; i < outliers; ++i) samples[size_t(i)] = 4000.0;

    ContentPeakSettings p100;
    p100.percentile = 100.0;
    ContentPeakDetector d100(p100);
    const auto r100 = d100.frame(samples.data(), int(samples.size()));
    check(r100.framePeakNits > 3000.0,
          "percentile 100: the 1% of very bright samples dominate the peak");

    ContentPeakSettings p99;
    p99.percentile = 99.0;
    ContentPeakDetector d99(p99);
    const auto r99 = d99.frame(samples.data(), int(samples.size()));
    check(r99.framePeakNits < 200.0,
          "percentile 99: the same outliers are ignored, peak stays near 100 nit");
    check(r99.framePeakNits < r100.framePeakNits,
          "lower percentile always yields a lower peak on the same frame");
}

// --- 3) 平滑：一次跳变不会立刻完全生效 ---
void testSmoothing() {
    using namespace veyra::pipeline;
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    // 关掉场景切换的直通，才能观察到纯 IIR 行为。
    // 关掉场景切换窗口（上下界都置 0），才能观察到纯 IIR 行为。
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);

    auto low = flat(kPeakDetectSamples, 100.0);
    auto r1 = d.frame(low.data(), int(low.size()));
    checkNear(r1.smoothedPeakNits, 100.0, 15.0, "smoothing: first frame seeds the state");

    // 突然跳到 400 nit：第一帧之后应该只走 1/20。
    auto high = flat(kPeakDetectSamples, 400.0);
    auto r2 = d.frame(high.data(), int(high.size()));
    const double expected = 100.0 + (400.0 - 100.0) / 20.0;   // 115
    checkNear(r2.smoothedPeakNits, expected, 25.0,
              "smoothing: one frame moves only 1/20 of the way (about 115 nit)");
    check(r2.smoothedPeakNits < r2.framePeakNits,
          "smoothing: the smoothed value lags the measured frame peak");

    // 连续喂 100 帧应该收敛到 400 附近。
    for (int i = 0; i < 100; ++i) r2 = d.frame(high.data(), int(high.size()));
    checkNear(r2.smoothedPeakNits, 400.0, 40.0,
              "smoothing: a steady 400-nit scene converges to about 400 nit");
}

// --- 4) 场景切换直通（不做拖尾）---
void testSceneChange() {
    using namespace veyra::pipeline;
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    // 官方默认窗口 1%..3% PQ。100 -> 500 nit 的 PQ 差远大于 3%，应完全旁路。
    ContentPeakDetector d(s);

    auto low = flat(kPeakDetectSamples, 100.0);
    d.frame(low.data(), int(low.size()));

    auto high = flat(kPeakDetectSamples, 500.0);
    const auto r = d.frame(high.data(), int(high.size()));
    checkNear(r.smoothedPeakNits, 500.0, 60.0,
              "scene change: a jump far beyond 3% PQ bypasses smoothing entirely");
}

// --- 4b) 场景窗口是渐变，不是硬阈值 ---
//
// libplacebo 明确说 "rather than a single hard cutoff ... we gradually disable it
// over a small window"，因为硬阈值会在淡入淡出时产生不连续。这一条钉住"渐变"
// 这个性质：PQ 差在 low 以下完全平滑、high 以上完全旁路、中间部分旁路。
void testSceneWindowIsGradual() {
    using namespace veyra::pipeline;
    // 三个探测点，PQ 差分别落在 1% 以下、窗口内部、3% 以上。
    // 用 PQ 直接构造亮度，避免反算误差。
    const auto nitsAtPq = [](double pq) {
        constexpr double m1 = 0.1593017578125, m2 = 78.84375;
        constexpr double c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
        const double p = std::pow(pq, 1.0 / m2);
        const double num = std::max(p - c1, 0.0);
        const double den = c2 - c3 * p;
        return den > 0.0 ? 10000.0 * std::pow(num / den, 1.0 / m1) : 0.0;
    };

    const auto measure = [&](double deltaPq) {
        ContentPeakSettings s;
        s.percentile = 100.0;
        s.smoothingFrames = 20.0;
        s.sceneThresholdLowPq = 0.01;
        s.sceneThresholdHighPq = 0.03;
        ContentPeakDetector d(s);
        // 起点固定 PQ 0.60
        auto a = flat(kPeakDetectSamples, nitsAtPq(0.60));
        d.frame(a.data(), int(a.size()));
        // 目标：PQ 高出 deltaPq
        auto b = flat(kPeakDetectSamples, nitsAtPq(0.60 + deltaPq));
        return d.frame(b.data(), int(b.size()));
    };

    // 判据用"旁路比例"而不是滞后绝对值：三次探测的跳变幅度本身不同，
    // 绝对值不可比。ratio = 实际走完的比例 / 完全平滑时应走的比例：
    //   ratio ≈ 1 -> 完全平滑未旁路
    //   ratio > 1 -> 有旁路（走得更快）
    // 直接比较"这一帧走完了多少比例"：以起点 0.60 PQ 对应亮度为基准。
    const auto ratioOf = [&](const ContentPeakResult& r) {
        // 一帧纯 IIR 应走 1/20 = 0.05；实际走的比例除以 0.05 就是旁路程度。
        const double startNits = nitsAtPq(0.60);
        const double span = r.framePeakNits - startNits;
        if (std::abs(span) < 1e-9) return 1.0;
        const double moved = r.smoothedPeakNits - startNits;
        return (moved / span) / 0.05;
    };

    // 三次探测：窗口以下 (0.5% PQ)、窗口内 (2% PQ)、窗口以上 (5% PQ)。
    // PQ 差用 nitsAtPq 直接构造成本帧亮度，避免反算误差。
    const auto below = measure(0.005);
    const auto mid   = measure(0.020);
    const auto above = measure(0.050);

    const auto belowRatio = ratioOf(below);
    const auto midRatio = ratioOf(mid);
    const auto aboveRatio = ratioOf(above);

    check(belowRatio < 1.5,
          "scene window: below the low threshold the filter is not bypassed (ratio near 1)");
    check(midRatio > belowRatio && midRatio < aboveRatio,
          "scene window: a delta inside the window lands strictly between no bypass and full bypass");
    check(aboveRatio > 10.0,
          "scene window: beyond the high threshold the filter is fully bypassed (ratio >> 1)");
}

// --- 4c) black_cutoff 的单位是 PQ，不是 nit ---
void testBlackCutoffIsPq() {
    using namespace veyra::pipeline;
    // 1% PQ 的默认截断约等于 0.002 nit，所以 1 nit 的样本必须仍然计入。
    ContentPeakSettings s;
    s.percentile = 100.0;
    s.smoothingFrames = 20.0;
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);
    auto dim = flat(kPeakDetectSamples, 1.0);
    const auto r = d.frame(dim.data(), int(dim.size()));
    check(r.samples == kPeakDetectSamples,
          "black cutoff: 1-nit samples survive the default 1% PQ cutoff");
    checkNear(r.framePeakNits, 1.0, 1.0,
              "black cutoff: a 1-nit scene reports about 1 nit");

    // 明显低于 1% PQ 的样本要被排除。PQ 0.005 约 0.0005 nit。
    ContentPeakDetector d2(s);
    auto veryDim = flat(kPeakDetectSamples, 0.0005);
    const auto r2 = d2.frame(veryDim.data(), int(veryDim.size()));
    check(r2.samples == 0, "black cutoff: samples below 1% PQ are excluded");
}

// --- 5) 黑场与黑边 ---
void testBlackFrames() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto black = flat(kPeakDetectSamples, 0.0);
    const auto r = d.frame(black.data(), int(black.size()));
    check(r.valid, "black frame: reported as valid");
    check(r.samples == 0, "black frame: no sample survives the black cutoff");
    checkNear(r.framePeakNits, 0.0, 1e-9, "black frame: frame peak is zero");
    // 关键：全黑不该把已建立的平滑状态拉下来，否则暗场会让曲线塌陷。
    auto mid = flat(kPeakDetectSamples, 200.0);
    d.frame(mid.data(), int(mid.size()));
    const double before = d.frame(mid.data(), int(mid.size())).smoothedPeakNits;
    d.frame(black.data(), int(black.size()));
    const auto afterBlack = d.frame(mid.data(), int(mid.size()));
    checkNear(afterBlack.smoothedPeakNits, before, 5.0,
              "black frame does not drag the smoothed peak down");
}

// --- 6) 复位 ---
void testReset() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    auto mid = flat(kPeakDetectSamples, 200.0);
    d.frame(mid.data(), int(mid.size()));
    check(d.seeded(), "reset: detector is seeded before reset");
    d.reset();
    check(!d.seeded(), "reset: seeded flag cleared");
    auto low = flat(kPeakDetectSamples, 80.0);
    const auto r = d.frame(low.data(), int(low.size()));
    checkNear(r.smoothedPeakNits, 80.0, 15.0,
              "reset: the next frame seeds fresh instead of easing from the old value");
}

// --- 7) 输入防护 ---
void testMalformed() {
    using namespace veyra::pipeline;
    ContentPeakDetector d;
    check(!d.frame(nullptr, 0).valid, "null input: invalid");
    check(!d.frame(nullptr, 100).valid, "null input with a count: invalid");
    std::vector<double> zeros(100, 0.0);
    check(!d.frame(zeros.data(), 0).valid, "zero count: invalid");

    // NaN / inf 样本必须被跳过，不能污染直方图。
    std::vector<double> mixed(kPeakDetectSamples, 200.0);
    mixed[0] = std::nan("");
    mixed[1] = std::numeric_limits<double>::infinity();
    const auto r = d.frame(mixed.data(), int(mixed.size()));
    check(r.valid, "NaN/inf samples: frame still valid");
    check(r.samples < kPeakDetectSamples, "NaN/inf samples: excluded from the histogram");
    checkNear(r.framePeakNits, 200.0, 20.0, "NaN/inf samples: peak unaffected");
}

// --- 8) 真实形态：渐变 + 高光 ---
void testRealisticFrame() {
    using namespace veyra::pipeline;
    // 模拟一个真实场景：大部分画面 20-120 nit，中间调 300，一小块高光 900。
    std::vector<double> samples(kPeakDetectSamples);
    for (int i = 0; i < kPeakDetectSamples; ++i) {
        const double t = double(i) / double(kPeakDetectSamples - 1);
        samples[size_t(i)] = 20.0 + t * 100.0;          // 20..120
    }
    // 中间调区域
    for (int i = 1000; i < 1300; ++i) samples[size_t(i)] = 300.0;
    // 高光块：35 个样本 = 2304 的 1.52%
    for (int i = 2000; i < 2035; ++i) samples[size_t(i)] = 900.0;

    // 先把分位定在能排除 1.52% 的位置：98.0% 意味着忽略最亮的 2%。
    // 这组数字是算出来的，不是试出来的：
    //   35 / 2304 = 1.52%，要排除它分位必须 <= 100 - 1.52 = 98.48%
    ContentPeakSettings s;
    s.percentile = 98.0;
    s.smoothingFrames = 20.0;
    s.sceneThresholdLowPq = 0.0;
    s.sceneThresholdHighPq = 0.0;
    ContentPeakDetector d(s);
    const auto r = d.frame(samples.data(), int(samples.size()));
    check(r.valid, "realistic frame: valid");
    check(r.framePeakNits > 120.0,
          "realistic frame: peak is above the flat gradient (the midtones count)");
    check(r.framePeakNits < 500.0,
          "realistic frame: a 1.52% specular patch is excluded at the 98th percentile");

    // 同一个帧，分位提高到 99.5% 时高光就该主导峰值 —— 这正是分位参数的意义。
    ContentPeakSettings high;
    high.percentile = 99.5;
    high.smoothingFrames = 20.0;
    ContentPeakDetector dHigh(high);
    const auto rHigh = dHigh.frame(samples.data(), int(samples.size()));
    check(rHigh.framePeakNits > 800.0,
          "realistic frame: at the 99.5th percentile the same patch IS the peak");
}

} // namespace

int main() {
    testFlatFrame();
    testPercentileIgnoresOutliers();
    testSmoothing();
    testSceneChange();
    testSceneWindowIsGradual();
    testBlackCutoffIsPq();
    testBlackFrames();
    testReset();
    testMalformed();
    testRealisticFrame();

    if (failures == 0) {
        std::printf("ALL_PASSED\n");
        return 0;
    }
    std::printf("FAILED (%d failure%s)\n", failures, failures == 1 ? "" : "s");
    return 1;
}
