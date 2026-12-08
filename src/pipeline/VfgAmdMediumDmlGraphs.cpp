// SPDX-License-Identifier: GPL-3.0-only
#include "VfgAmdMediumDmlGraphs.h"
#ifdef VEYRA_HAS_VFG_AMD_DML
#include <span>
#include "../../third_party/directmlx/DirectMLX.h"
#include <array>
#include <format>
#include <stdexcept>

namespace veyra::pipeline::amd_vfg_detail {
namespace {
using Weights = std::unordered_map<std::string, FgxTensor>;
constexpr auto fp = DML_TENSOR_DATA_TYPE_FLOAT16;

class GraphBuilder {
public:
    GraphBuilder(IDMLDevice* device, const Weights& weights) : graph(device), weights_(weights) {
        graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
    }
    dml::Expression input(dml::TensorDimensions dims, bool interleaved = false) {
        auto policy = interleaved ? dml::TensorPolicy::InterleavedChannel() : dml::TensorPolicy::Default();
        return dml::InputTensor(graph, nextInput_++, {fp, std::move(dims), policy});
    }
    dml::Expression parameter(const std::string& name, dml::TensorDimensions dims) {
        const auto& values = weights_.at(name).fp16;
        size_t elements = 1;
        for (auto dim : dims) elements *= dim;
        if (values.size() != elements) throw std::invalid_argument("bad Medium parameter shape: " + name);
        result_.parameters.push_back(&values);
        return input(std::move(dims));
    }
    dml::Expression convolution(dml::Expression x, const std::string& key, uint32_t stride, uint32_t dilation,
                                bool prelu, const std::string& slope = {}) {
        const auto& dims = weights_.at(key + ".weight").dims;
        if (dims.size() != 4 || dims[2] != dims[3]) throw std::invalid_argument("bad convolution: " + key);
        const auto in = uint32_t(dims[1]), out = uint32_t(dims[0]), k = uint32_t(dims[2]);
        const uint32_t st[] = {stride, stride}, dil[] = {dilation, dilation};
        const uint32_t pad[] = {dilation * (k / 2), dilation * (k / 2)};
        auto filter = parameter(key + ".weight", {out, in, k, k});
        auto bias = parameter(key + ".bias", {1, out, 1, 1});
        auto y = dml::Convolution(x, filter, bias, DML_CONVOLUTION_MODE_CROSS_CORRELATION,
                                  DML_CONVOLUTION_DIRECTION_FORWARD, st, dil, pad, pad);
        if (!prelu) return y;
        auto gain = parameter(slope.empty() ? key + ".prelu" : slope, {1, out, 1, 1});
        return dml::ActivationParameterizedRelu(y, dml::Reinterpret(gain, y.GetOutputDesc().sizes, dml::TensorStrides{0, 1, 0, 0}));
    }
    dml::Expression firstQkv(dml::Expression x, uint32_t stage, uint32_t channels, uint32_t h, uint32_t w) {
        const std::string key = std::format("attn{}.0.", stage);
        auto gain = parameter(key + "norm1.weight", {1, channels, 1, 1});
        gain = dml::Reinterpret(gain, {1, channels, h, w}, dml::TensorStrides{0, 1, 0, 0});
        const uint32_t axis[] = {1};
        auto norm = dml::MeanVarianceNormalization(x, gain, dml::NullOpt, axis, true, false, 0.0001220703125f / channels);
        auto tokens = dml::Reinterpret(norm, {1, 1, h * w, channels}, dml::NullOpt);
        graph.SetTensorPolicy(dml::TensorPolicy::Default());
        auto wq = parameter(key + "attn.qkv.weight", {1, 1, 3 * channels, channels});
        return dml::Gemm(tokens, wq, dml::NullOpt, DML_MATRIX_TRANSFORM_NONE, DML_MATRIX_TRANSFORM_TRANSPOSE);
    }
    MediumCompiledGraph compile(std::initializer_list<dml::Expression> outputs) {
        result_.op = graph.Compile(DML_EXECUTION_FLAG_ALLOW_HALF_PRECISION_COMPUTATION, {outputs.begin(), outputs.size()});
        return std::move(result_);
    }
    dml::Graph graph;
private:
    const Weights& weights_;
    uint32_t nextInput_ = 0;
    MediumCompiledGraph result_;
};

MediumCompiledGraph stem(GraphBuilder& g, uint32_t height, uint32_t width, bool singleEndpoint, bool emitQkv) {
    auto x = g.input({1, singleEndpoint ? 3u : 6u, height, width});
    std::array<dml::Expression, 3> pyramid;
    constexpr std::array<const char*, 8> layers{"block1.conv", "block1.conv", "patch_embed2",
        "block2.conv", "block2.conv", "patch_embed3", "block3.conv", "block3.conv"};
    constexpr std::array<int, 8> convIndex{0, 2, 0, 0, 2, 0, 0, 2};
    for (unsigned i = 1; i <= 8; ++i) {
        const unsigned stride = i == 3 || i == 6 ? 2u : 1u;
        if (singleEndpoint) {
            const auto name = std::format("feature_bone.{}.", layers[i - 1]);
            const auto index = convIndex[i - 1];
            x = g.convolution(x, name + std::to_string(index), stride, 1, true, name + std::to_string(index + 1) + ".weight");
        } else {
            x = g.convolution(x, std::format("conv{}", i), stride, 1, true);
        }
        if (i == 2 || i == 5 || i == 8) pyramid[(i - 2) / 3] = x;
    }
    std::vector<dml::Expression> branches;
    for (unsigned i = 0; i < 7; ++i) {
        const unsigned level = i == 0 ? 2 : i <= 2 ? 1 : 0;
        const unsigned dilation = i == 0 ? 1 : i <= 2 ? i : i - 2;
        const auto key = singleEndpoint ? std::format("feature_bone.patch_embed4.layers.{}", i) : std::format("conv_fused.branch{}", i);
        branches.push_back(g.convolution(pyramid[level], key, 8u >> level, dilation, false));
    }
    x = dml::Join(branches, 1);
    if (singleEndpoint) {
        // The high-quality tail consumes planar features for the two endpoints.
        g.graph.SetTensorPolicy(dml::TensorPolicy::Default());
        x = g.convolution(x, "feature_bone.patch_embed4.proj", 1, 1, false);
        return g.compile({x});
    }
    x = g.convolution(x, "conv_proj1", 1, 1, false);
    if (!emitQkv) return g.compile({x});
    auto qkv = g.firstQkv(x, 1, 128, height / 8, width / 8);
    return g.compile({x, qkv});
}

MediumCompiledGraph transition(GraphBuilder& g, MediumGraph kind, uint32_t height, uint32_t width, bool emitQkv) {
    const bool last = kind == MediumGraph::LastTransition;
    const uint32_t div = last ? 16 : 8, channels = last ? 256 : 128, h = height / div, w = width / div;
    auto residual = g.input({1, channels, h, w}, true);
    dml::Expression shuffled;
    if (kind != MediumGraph::FirstTransitionFromResidual) {
        residual = dml::Add(residual, g.input({1, channels, h, w}, true));
        g.graph.SetTensorPolicy(dml::TensorPolicy::Default());
        constexpr auto order = DML_DEPTH_SPACE_ORDER_COLUMN_ROW_DEPTH;
        shuffled = dml::DepthToSpace(dml::DepthToSpace(residual, 2, order), 2, order);
        if (last) return g.compile({shuffled});
    }
    g.graph.SetTensorPolicy(dml::TensorPolicy::InterleavedChannel());
    auto y = g.convolution(residual, "conv_proj2", 2, 1, false);
    if (!emitQkv)
        return kind == MediumGraph::FirstTransitionFromResidual ? g.compile({y}) : g.compile({shuffled, y});
    auto qkv = g.firstQkv(y, 2, 256, h / 2, w / 2);
    return kind == MediumGraph::FirstTransitionFromResidual ? g.compile({y, qkv}) : g.compile({shuffled, y, qkv});
}

MediumCompiledGraph head(GraphBuilder& g, bool fine, uint32_t height, uint32_t width) {
    const uint32_t div = fine ? 2 : 4, h = height / div, w = width / div;
    std::vector<dml::Expression> inputs;
    inputs.push_back(g.input({1, fine ? 8u : 16u, h, w}));
    inputs.push_back(g.input({1, 6, h, w}));
    if (fine) inputs.push_back(g.input({1, 24, h, w}));
    auto time = g.input({1, 1, 1, 1});
    inputs.push_back(dml::Reinterpret(time, {1, 1, h, w}, dml::TensorStrides{0, 0, 0, 0}));
    auto x = dml::Join(inputs, 1);
    for (unsigned i = 1; i <= 3; ++i) {
        if (i == 3) g.graph.SetTensorPolicy(dml::TensorPolicy::Default());
        const auto key = std::format("stage{}.conv_out{}{}", fine ? 2 : 1, i, fine && i == 1 ? "_b" : "");
        x = g.convolution(x, key, 1, 1, i < 3);
    }
    return g.compile({x});
}


}

bool supportsMediumGraphOperators(IDMLDevice* device) {
    constexpr DML_FEATURE_LEVEL level = DML_FEATURE_LEVEL_6_3;
    const DML_FEATURE_QUERY_FEATURE_LEVELS query{1, &level};
    DML_FEATURE_DATA_FEATURE_LEVELS supported{};
    return device && SUCCEEDED(device->CheckFeatureSupport(DML_FEATURE_FEATURE_LEVELS, sizeof(query), &query,
                                                           sizeof(supported), &supported)) &&
           supported.MaxSupportedFeatureLevel >= level;
}

MediumCompiledGraph compileMediumGraph(IDMLDevice* device, MediumGraph kind, uint32_t h, uint32_t w, const Weights& weights,
                                      bool emitQkv) {
    GraphBuilder builder(device, weights);
    switch (kind) {
    case MediumGraph::Stem: return stem(builder, h, w, false, emitQkv);
    case MediumGraph::HighEndpointStem: return stem(builder, h, w, true, false);
    case MediumGraph::FirstTransition:
    case MediumGraph::FirstTransitionFromResidual:
    case MediumGraph::LastTransition: return transition(builder, kind, h, w, emitQkv);
    case MediumGraph::CoarseHead: return head(builder, false, h, w);
    case MediumGraph::FineHead: return head(builder, true, h, w);
    }
    throw std::invalid_argument("invalid Medium graph");
}
}
#endif
