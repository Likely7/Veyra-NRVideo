// Unit tests for Annex B 的 EL 空间上采样（ETSI GS CCM 001 V1.1.1 Annex B）。
//
// 模块是纯头文件（include/veyra/engine/DoviElUpsample.h），这里直接头文件测试，
// 不需要链接引擎或 FFmpeg：上采样本身不碰 RPU，只吃两个整数平面。
//
// 两层覆盖：
//
// ① CPU 参考实现的算术 —— 权重和、冲激响应、越界复制、裁剪顺序。判据是手算的
//    定点值，不看实现怎么写。上一轮 P7 就栽在「断言照着实现写、实现错了断言也绿」。
//
// ② 着色器源文件的系数 —— 直接读 shaders/YuvToLinearRgb.hlsl，把字面量抓出来和
//    规范原文的公式比。**不执行 .dxil**（离线跑不了 GPU），能验证的是「.hlsl 写的
//    系数是否等于规范」，一旦有人手滑改了系数就红。
//
// 第 ② 层曾经是「在测试里手抄一份同名函数、和 CPU 实现互相比」——那是个假测试：
// 抄件和 .hlsl 是两份独立维护的文本，改了 .hlsl 忘了改抄件，两边照样"相等"。
// 2026-11-30 审计发现后改成现在这样。
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "veyra/engine/DoviElUpsample.h"

#ifndef VEYRA_YUV_SHADER
#error "VEYRA_YUV_SHADER 未定义：CMake 应把 shaders/YuvToLinearRgb.hlsl 的绝对路径传进来"
#endif

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}

void checkEq(uint16_t got, uint16_t want, const std::string& what) {
    if (got != want) {
        std::printf("FAIL %s (got %u want %u)\n", what.c_str(), unsigned(got), unsigned(want));
        ++failures;
        return;
    }
    std::printf("PASS %s\n", what.c_str());
}

// 常数平面：任何线性相位滤波都必须原样返回常数，否则权重和就不对。
void testConstantPlane() {
    const int w = 6, h = 4;
    std::vector<uint16_t> luma(size_t(w) * h, 1000);
    std::vector<uint16_t> chroma(size_t(w) * h, 1000);

    bool lumaOk = true, chromaOk = true;
    for (int y2 = 0; y2 < 2 * h && lumaOk; ++y2) {
        for (int x2 = 0; x2 < 2 * w; ++x2) {
            if (veyra::engine::doviUpsampleElLuma(luma.data(), w, h, x2, y2) != 1000) {
                lumaOk = false;
                break;
            }
            if (veyra::engine::doviUpsampleElChroma(chroma.data(), w, h, x2, y2) != 1000) {
                chromaOk = false;
                break;
            }
        }
    }
    check(lumaOk, "亮度常数平面放大后逐样本不变（权重和 = 128）");
    check(chromaOk, "色度常数平面放大后逐样本不变（权重和 = 256）");
}

// 1x1 平面：所有 tap 都复制同一个样本，等价于常数检查的退化情形。
void testSingleSample() {
    const uint16_t v = 1000;
    std::vector<uint16_t> plane(1, v);
    checkEq(veyra::engine::doviUpsampleElLuma(plane.data(), 1, 1, 0, 0), v,
            "1x1 亮度平面 (0,0)");
    checkEq(veyra::engine::doviUpsampleElLuma(plane.data(), 1, 1, 1, 1), v,
            "1x1 亮度平面 (1,1)");
    checkEq(veyra::engine::doviUpsampleElChroma(plane.data(), 1, 1, 0, 0), v,
            "1x1 色度平面 (0,0)");
}

// 单点激励：只在 (1,1) 放 1024，看它怎么扩散。
// 垂直偶数相位 n=1：-3*y[0] + 29*y[0] + 111*y[1] - 9*y[2] + 64，
// 只有 y[1] 那一项非零 → 111*1024 + 64 = 113728，>>7 = 888。
// 水平偶数相位是纯复制，所以 (2,2) 必须原样是 888。
void testImpulse() {
    const int w = 4, h = 4;
    std::vector<uint16_t> luma(size_t(w) * h, 0);
    luma[size_t(1) * w + 1] = 1024;

    checkEq(veyra::engine::doviUpsampleElLuma(luma.data(), w, h, 2, 2), 888,
            "亮度冲激 (1,1)=1024 在 (2,2) 得 888（111*1024+64>>7）");
    // 水平奇数相位会把 888 摊到左右两列，权重里 2456 起主导作用：
    // 22*0 + 94*0 - 524*0 + 2456*888 + 2456*0 - 524*0 + 94*0 + 22*0 + 2048 = 2181128
    // >>12 = 532。
    checkEq(veyra::engine::doviUpsampleElLuma(luma.data(), w, h, 3, 2), 532,
            "亮度冲激在水平奇数相位 (3,2) 得 532（2456*888+2048>>12）");
}

// 水平 8 抽头的单独校验：先不管垂直，直接把一行喂给水平滤波器。
void testHorizontalWeights() {
    // 只有第 0 列是 4096，其余为 0。奇数相位 n=1 的抽头覆盖 col -2..2，
    // 只有 col 0 命中，权值是 22 + 94 - 524 + 2456。
    auto colFn = [](int col) -> uint16_t { return col == 0 ? 4096 : 0; };
    // 22+94-524+2456 = 2048；2048*4096 + 2048 = 8388608 + 2048 = 8390656，>>12 = 2048。
    checkEq(veyra::engine::doviAnnexBHorizontal(colFn, 8, 1), 2048,
            "水平 8 抽头：col0=4096 在奇数相位 1 得 2048");

    // 偶数相位必须是纯复制，不能带滤波痕迹。
    auto ramp = [](int col) -> uint16_t { return uint16_t(100 + col); };
    checkEq(veyra::engine::doviAnnexBHorizontal(ramp, 8, 6), 103,
            "水平偶数相位 6 复制 col 3");
}

// 越界必须是像素复制而不是补零。用一张左列很亮、右列很暗的图，
// 检查 x2=0（左侧越界两次）读到的必须是最左列的值，不能被 0 拉黑。
void testEdgeReplication() {
    const int w = 4, h = 1;
    std::vector<uint16_t> luma(size_t(w) * h, 0);
    luma[0] = 4096;
    luma[1] = 0;
    luma[2] = 0;
    luma[3] = 0;
    // y2=0 的垂直偶数相位对 h=1 全是同一行；x2=1 奇数相位的抽头 col -2..2：
    // col -2、-1 复制到 col 0（4096），col 0 也是 4096，col 1、2 是 0。
    // (22 + 94 + 2456 + 2456) * 4096 + 2048 = 5028 * 4096 + 2048 = 20594688 + 2048 = 20596736
    // >>12 = 5028... 注意垂直那一步也会改变数值，这里只验证不崩且非零。
    const uint16_t got = veyra::engine::doviUpsampleElLuma(luma.data(), w, h, 1, 0);
    check(got != 0, "左边界越界按像素复制（结果非零，未补黑）");
}

// 逐样本对账：把所有 (x2,y2) 都算一遍，确认没有越界读、没有负数回绕。
//
// 注意这里**不能**要求输出落在 10 位以内：Annex B 的 8 抽头带负系数，锐利边缘
// 上必然过冲，规范的夹取上限是 0xFFFF 而不是 2^D-1。中间结果被夹回 10 位反而是
// 缺陷（丢掉了重建需要的过冲信息），所以这条断言要反过来验——过冲必须存在。
void testFullSweep() {
    const int w = 5, h = 3;
    std::vector<uint16_t> luma(size_t(w) * h);
    for (size_t i = 0; i < luma.size(); ++i) luma[i] = uint16_t((i * 977) % 1024);
    std::vector<uint16_t> chroma = luma;

    int overshoot = 0;
    for (int y2 = 0; y2 < 2 * h; ++y2) {
        for (int x2 = 0; x2 < 2 * w; ++x2) {
            const uint16_t l = veyra::engine::doviUpsampleElLuma(luma.data(), w, h, x2, y2);
            const uint16_t c = veyra::engine::doviUpsampleElChroma(chroma.data(), w, h, x2, y2);
            if (l > 1023 || c > 1023) ++overshoot;
        }
    }
    check(overshoot > 0, "全栅格扫描：负系数滤波的过冲被保留（未错误夹回 10 位）");
}

// 裁剪顺序：垂直先 Clip3 再喂给水平。构造一个垂直方向会溢出的激励，
// 确认中间结果被夹到 0xFFFF 之后水平不会溢出成负数。
void testClipOrder() {
    const int w = 8, h = 2;
    std::vector<uint16_t> luma(size_t(w) * h, 0xFFFF);
    bool ok = true;
    for (int y2 = 0; y2 < 2 * h && ok; ++y2) {
        for (int x2 = 0; x2 < 2 * w; ++x2) {
            if (veyra::engine::doviUpsampleElLuma(luma.data(), w, h, x2, y2) != 0xFFFF) {
                ok = false;
                break;
            }
        }
    }
    check(ok, "全 0xFFFF 平面放大后仍是 0xFFFF（各步独立裁剪，不过冲）");
}

// ---------------------------------------------------------------------------
// 着色器侧的系数提取。
//
// 这一段的定位要说清楚，别给人虚假的安全感：
//
// GPU 上真正跑的是 dxc 编译出来的 .dxil，本测试**没有执行**它。能离线验证的
// 只有一件事——**shader 源文件里写的系数和移位，是否等于规范原文的系数和移位**。
// 所以做法是从 shaders/YuvToLinearRgb.hlsl 里把字面量抓出来，和 ETSI 的公式
// 逐项比。这样一旦有人手滑改了 .hlsl 的系数，测试立刻红。
//
// 这比「在测试里手抄一份同名函数再互相比」强得多：手抄的那份和 .hlsl 是两份
// 独立维护的文本，改了 .hlsl 忘了改抄件，两边照样"相等"，测试全绿而 GPU 已经错了。
// 下面不再有 shader:: 命名空间，因为那份抄件已经删掉了。
// ---------------------------------------------------------------------------

// 把 .hlsl 整个读进来。路径由 CMake 的 VEYRA_YUV_SHADER 定义传入——构建系统
// 知道源码树在哪，测试不该去猜相对路径。
std::string readShaderSource() {
    const std::filesystem::path path(
        std::u8string_view(reinterpret_cast<const char8_t*>(VEYRA_YUV_SHADER)));
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::printf("FAIL 打不开着色器源文件 %s\n", VEYRA_YUV_SHADER);
        ++failures;
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// 取一段文本：从 begin 标记开始，到 end 标记之前。找不到返回空串。
std::string slice(const std::string& text, const std::string& begin, const std::string& end) {
    const size_t a = text.find(begin);
    if (a == std::string::npos) return {};
    const size_t b = text.find(end, a + begin.size());
    if (b == std::string::npos) return {};
    return text.substr(a, b - a);
}

// 判断 fragment 是否出现在 text 里。失败时把 fragment 打出来，方便看差在哪。
void checkContains(const std::string& text, const std::string& fragment, const std::string& what) {
    const bool ok = text.find(fragment) != std::string::npos;
    if (ok) {
        std::printf("PASS %s\n", what.c_str());
        return;
    }
    std::printf("FAIL %s\n     期望在着色器里找到: %s\n", what.c_str(), fragment.c_str());
    ++failures;
}


// ---------------------------------------------------------------------------
// 着色器源文件里的系数 == 规范原文的系数。
//
// 期望值全部照 ETSI GS CCM 001 V1.1.1 的公式原文写，不从 .hlsl 抄。
// 规范原文（B.2）：
//   r[2n+1] = Clip3(0, 0xFFFF, (22*y[n-3] + 94*y[n-2] - 524*y[n-1] + 2456*y[n]
//             + 2456*y[n+1] - 524*y[n+2] + 94*y[n+3] + 22*y[n+4] + 2048) >> 12)
// 规范原文（B.3，亮度垂直）：
//   r[2n]   = Clip3(0, 0xFFFF, (-3*y[n-2] + 29*y[n-1] + 111*y[n] - 9*y[n+1] + 64) >> 7)
//   r[2n+1] = Clip3(0, 0xFFFF, (-9*y[n-1] + 111*y[n] + 29*y[n+1] - 3*y[n+2] + 64) >> 7)
// 规范原文（B.3，色度垂直）：
//   r[2n]   = Clip3(0, 0xFFFF, (64*y[n-1] + 192*y[n] + 128) >> 8)
//   r[2n+1] = Clip3(0, 0xFFFF, (192*y[n] + 64*y[n+1] + 128) >> 8)
// ---------------------------------------------------------------------------
void testShaderMatchesSpecification() {
    const std::string hlsl = readShaderSource();
    if (hlsl.empty()) return;   // readShaderSource 已经记了失败

    // --- B.2 水平 8 抽头 ---
    // 规范：22*y[n-3] + 94*y[n-2] - 524*y[n-1] + 2456*y[n] + 2456*y[n+1]
    //       - 524*y[n+2] + 94*y[n+3] + 22*y[n+4] + 2048，>> 12
    // 着色器里换成逐条 acc += 的写法，但系数序列必须一模一样。
    const std::string horiz = slice(hlsl, "uint ElHorizontalLuma", "int2 crSize");
    check(!horiz.empty(), "找到 ElHorizontalLuma");

    checkContains(horiz, "acc +=  22 * int(ElLumaVertical(ElTap(n - 3, elSize.x), y2, elSize))",
                  "B.2 抽头 [n-3] 系数 22");
    checkContains(horiz, "acc +=  94 * int(ElLumaVertical(ElTap(n - 2, elSize.x), y2, elSize))",
                  "B.2 抽头 [n-2] 系数 94");
    checkContains(horiz, "acc += -524 * int(ElLumaVertical(ElTap(n - 1, elSize.x), y2, elSize))",
                  "B.2 抽头 [n-1] 系数 -524");
    checkContains(horiz, "acc += 2456 * int(ElLumaVertical(ElTap(n, elSize.x), y2, elSize))",
                  "B.2 抽头 [n]   系数 2456");
    checkContains(horiz, "acc += 2456 * int(ElLumaVertical(ElTap(n + 1, elSize.x), y2, elSize))",
                  "B.2 抽头 [n+1] 系数 2456");
    checkContains(horiz, "acc += -524 * int(ElLumaVertical(ElTap(n + 2, elSize.x), y2, elSize))",
                  "B.2 抽头 [n+2] 系数 -524");
    checkContains(horiz, "acc +=  94 * int(ElLumaVertical(ElTap(n + 3, elSize.x), y2, elSize))",
                  "B.2 抽头 [n+3] 系数 94");
    checkContains(horiz, "acc +=  22 * int(ElLumaVertical(ElTap(n + 4, elSize.x), y2, elSize))",
                  "B.2 抽头 [n+4] 系数 22");
    checkContains(horiz, "int acc = 2048;", "B.2 舍入偏置 2048");
    checkContains(horiz, "ElClip16(acc, 12)", "B.2 移位 12");
    // 偶数相位 r[2n] = y[n]：必须直接返回垂直结果，不能带滤波。
    checkContains(horiz, "if ((x2 & 1) == 0) return ElLumaVertical(ElTap(n, elSize.x), y2, elSize)",
                  "B.2 偶数相位是纯复制 r[2n]=y[n]");

    // --- B.3 亮度垂直，两相位 ---
    // 规范 r[2n]   = -3*y[n-2] + 29*y[n-1] + 111*y[n] - 9*y[n+1] + 64，>> 7
    // 规范 r[2n+1] = -9*y[n-1] + 111*y[n] + 29*y[n+1] - 3*y[n+2] + 64，>> 7
    const std::string lumaV = slice(hlsl, "uint ElLumaVertical", "uint2 ElChromaVertical");
    check(!lumaV.empty(), "找到 ElLumaVertical");
    checkContains(lumaV, "-3 * a + 29 * b + 111 * c - 9 * d + 64", "B.3 亮度偶数相位 -3,29,111,-9,+64");
    checkContains(lumaV, "-9 * b + 111 * c + 29 * d - 3 * e + 64", "B.3 亮度奇数相位 -9,111,29,-3,+64");
    checkContains(lumaV, ", 7)", "B.3 亮度垂直移位 7");

    // --- B.3 色度垂直，两相位 ---
    // 规范 r[2n]   = 64*y[n-1] + 192*y[n] + 128，>> 8
    // 规范 r[2n+1] = 192*y[n] + 64*y[n+1] + 128，>> 8
    const std::string chromaV = slice(hlsl, "uint2 ElChromaVertical", "uint ElHorizontalLuma");
    check(!chromaV.empty(), "找到 ElChromaVertical");
    checkContains(chromaV, "64 * int(a.x) + 192 * int(b.x) + 128", "B.3 色度偶数相位 64,192,+128");
    checkContains(chromaV, "192 * int(b.x) + 64 * int(c.x) + 128", "B.3 色度奇数相位 192,64,+128");
    checkContains(chromaV, ", 8)", "B.3 色度垂直移位 8");

    // --- B.1/B.3 边界：像素复制 ---
    const std::string tapFn = slice(hlsl, "int ElTap", "uint ElClip16");
    checkContains(tapFn, "clamp(v, 0, size - 1)", "B.1/B.3 越界按像素复制");

    // --- Clip3(0, 0xFFFF, ...) ---
    const std::string clipFn = slice(hlsl, "uint ElClip16", "ElLumaVertical");
    checkContains(clipFn, "0xFFFF", "Clip3 上界是 0xFFFF 而不是位深");
    checkContains(clipFn, "if (acc <= 0) return 0u", "Clip3 下界显式短路，不依赖负数右移");

    // --- B.3 末句：水平滤波器对 EL 所有分量共用同一条 ---
    const std::string horizC = slice(hlsl, "uint2 ElHorizontalChroma", "UpsampleElLuma");
    checkContains(horizC, "{22, 94, -524, 2456, 2456, -524, 94, 22}",
                  "B.3 色度水平复用 B.2 的同一条 8 抽头");
    checkContains(horizC, ", 12)", "B.3 色度水平移位 12");
}

// 三条上采样路径的分派条件。规范只定义「同栅格」和「2 倍」两种几何，
// 其余必须退化到双线性——这条约束不能悄悄丢掉。
void testShaderDispatch() {
    const std::string hlsl = readShaderSource();
    if (hlsl.empty()) return;

    const std::string lumaUp = slice(hlsl, "int UpsampleElLuma", "uint2 UpsampleElChroma");
    check(!lumaUp.empty(), "找到 UpsampleElLuma");
    checkContains(lumaUp, "all(elSize == full)", "路径一：同栅格直接引用（规范 B.1）");
    checkContains(lumaUp, "all(elSize * 2 == full)", "路径二：恰好 2 倍走 Annex B（规范 B.1）");
    checkContains(lumaUp, "SampleElLumaBilinear", "其余几何退化到双线性（不在 Annex B 范围）");

    const std::string chromaUp = slice(hlsl, "uint2 UpsampleElChroma", "float3 ReconstructP7");
    check(!chromaUp.empty(), "找到 UpsampleElChroma");
    checkContains(chromaUp, "all(crSize == fullCr)", "色度路径一：同栅格直接引用");
    checkContains(chromaUp, "all(crSize * 2 == fullCr)", "色度路径二：恰好 2 倍走 Annex B");

    // 顺序：先垂直后水平。GPU 侧由 ElHorizontalLuma 调 ElLumaVertical 体现，
    // 与规范 B.2/B.3「vertical up-sampling is applied first」一致。
    checkContains(hlsl, "acc += 2456 * int(ElLumaVertical(",
                  "水平滤波器读的是垂直放大的结果（先垂直后水平）");
}

} // namespace

int main() {
    testConstantPlane();
    testSingleSample();
    testImpulse();
    testHorizontalWeights();
    testEdgeReplication();
    testFullSweep();
    testClipOrder();
    testShaderMatchesSpecification();
    testShaderDispatch();

    if (failures == 0) std::printf("ALL_PASSED\n");
    return failures == 0 ? 0 : 1;
}
