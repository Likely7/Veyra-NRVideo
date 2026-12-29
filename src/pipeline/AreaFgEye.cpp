#include "AreaFgEye.h"

#include <DirectXPackedVector.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>

namespace veyra::pipeline {
namespace {

constexpr float kSure = .6f, kStay = .7f;
constexpr unsigned kChannels[6] = { 6, 12, 18, 24, 36, 36 };      // tensors in slices of 4 channels
constexpr UINT groups(UINT n, UINT size) { return (n + size - 1) / size; }

// Where every result lies in the readback buffer.
struct Part { UINT64 at; DXGI_FORMAT format; UINT w, h, pitch; };
enum { kAnswer, kGray, kRgb, kSearch, kFar1, kFar2, kFar3, kMoves, kParts };
struct Layout {
    Part p[kParts]; UINT64 size = 0;
    constexpr Layout() : p{} {
        const Part all[kParts] = {
            { 0, DXGI_FORMAT_R8_UINT, 960, 540, 1024 }, { 0, DXGI_FORMAT_R8_UNORM, 480, 270, 512 }, { 0, DXGI_FORMAT_R8G8B8A8_UNORM, 240, 135, 1024 },
            { 0, DXGI_FORMAT_R8G8B8A8_UNORM, 480, 270, 2048 }, { 0, DXGI_FORMAT_R16G16_FLOAT, 240, 135, 1024 }, { 0, DXGI_FORMAT_R16G16_FLOAT, 240, 135, 1024 },
            { 0, DXGI_FORMAT_R16G16_FLOAT, 240, 135, 1024 }, { 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 8, 5, 256 } };
        for (int i = 0; i < kParts; ++i) { p[i] = all[i]; p[i].at = size; size += UINT64(all[i].pitch) * all[i].h; size = (size + 511) & ~UINT64(511); }
    }
};
constexpr Layout kLayout;

} // namespace

bool AreaFgEye::loadWeights(const std::filesystem::path& path)
{
    std::ifstream f(path, std::ios::binary);
    std::vector<char> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    uint32_t count = 0;
    if (file.size() < 8 || std::memcmp(file.data(), "VAF1", 4) != 0) { log::error("area-fg", std::format("model missing or damaged: {}", runtime::pathUtf8(path))); return false; }
    std::memcpy(&count, file.data() + 4, 4);
    // The layers as network() runs them: kind (0 same size, 1 half, 2 double, 3 the last), slices in and out.
    layers_.clear();
    auto layer = [&](uint32_t kind, uint32_t a, uint32_t b, uint32_t out) { layers_.push_back({ kind, a, b, out, kind != 3, 4 * (1 + 64 * b + 36 * a), 0 }); };
    for (unsigned l = 0; l < kLevels; ++l) { layer(l ? 1 : 0, l ? kChannels[l - 1] : 5, 0, kChannels[l]); layer(0, kChannels[l], 0, kChannels[l]); }
    for (unsigned l = kLevels - 1; l-- > 0;) { layer(2, kChannels[l], kChannels[l + 1], kChannels[l]); layer(0, kChannels[l], 0, kChannels[l]); }
    layer(3, kChannels[0], 0, 2);
    const size_t at = 8 + layers_.size() * 24; size_t floats = 0;
    if (count != layers_.size() || at > file.size()) { log::error("area-fg", "model has another structure"); return false; }
    UINT64 bytes = 0;
    for (size_t i = 0; i < layers_.size(); ++i) {
        auto& l = layers_[i]; const uint32_t own[6] = { l.kind, l.a, l.b, l.out, l.relu, l.floats };
        if (std::memcmp(own, file.data() + 8 + i * 24, 24) != 0) { log::error("area-fg", "model has other layers"); return false; }
        l.at = bytes; bytes += UINT64((l.floats * 4 + 255) & ~255u) * l.out; floats += size_t(l.floats) * l.out;
    }
    if (file.size() != at + floats * 2) { log::error("area-fg", "model has another length"); return false; }
    weights_ = gpu_->buffer(bytes, D3D12_HEAP_TYPE_DEFAULT); upload_ = gpu_->buffer(bytes, D3D12_HEAP_TYPE_UPLOAD);
    uint8_t* map = nullptr;
    if (!weights_ || !upload_ || FAILED(upload_->Map(0, nullptr, reinterpret_cast<void**>(&map)))) return false;
    const auto* half = reinterpret_cast<const DirectX::PackedVector::HALF*>(file.data() + at);
    for (const auto& l : layers_) for (uint32_t o = 0; o < l.out; ++o, half += l.floats)
        DirectX::PackedVector::XMConvertHalfToFloatStream(reinterpret_cast<float*>(map + l.at + UINT64((l.floats * 4 + 255) & ~255u) * o), 4, half, 2, l.floats);
    upload_->Unmap(0, nullptr);
    return true;
}

bool AreaFgEye::create(AreaFgGpu& gpu, const std::filesystem::path& weights)
{
    gpu_ = &gpu;
    if (!loadWeights(weights)) return false;
    const auto f16 = DXGI_FORMAT_R16G16B16A16_FLOAT;
    bool ok = true;
    auto make = [&](ComPtr<ID3D12Resource>& r, UINT w, UINT h, DXGI_FORMAT f, UINT slices = 0) { r = gpu.texture(w, h, f, slices); ok = ok && r; };
    for (unsigned i = 0; i < kRing; ++i) {
        make(luma_[i], 960, 540, DXGI_FORMAT_R8_UNORM); make(colour_[i], 480, 270, DXGI_FORMAT_R8G8B8A8_UNORM); make(tiny_[i], 240, 135, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    make(gray_, 480, 270, DXGI_FORMAT_R8_UNORM); make(input_, 960, 544, f16, 5); make(answer_, 960, 540, DXGI_FORMAT_R8_UINT);
    make(mask_, 480, 270, DXGI_FORMAT_R8_UINT); make(moveErrors_, 1089, 40, DXGI_FORMAT_R32_FLOAT); make(moves_, 8, 5, DXGI_FORMAT_R32G32B32A32_FLOAT);
    make(search_, 480, 270, DXGI_FORMAT_R8G8B8A8_UNORM);
    for (auto& r : far_) make(r, 240, 135, DXGI_FORMAT_R16G16_FLOAT);
    for (unsigned l = 0; l < kLevels; ++l) {
        make(down_[l], 960 >> l, 544 >> l, f16, kChannels[l]); make(work_[l], 960 >> l, 544 >> l, f16, kChannels[l]);
        if (l < kLevels - 1) make(up_[l], 960 >> l, 544 >> l, f16, kChannels[l]);
    }
    make(values_, 960, 544, f16, 2); make(swap_, 960, 544, f16, 2); make(average_, 960, 544, f16, 2); make(averageBefore_, 960, 544, f16, 2);
    for (auto& r : shares_) make(r, 960, 544, f16, 2);
    for (auto& r : readback_) { r = gpu.buffer(kLayout.size, D3D12_HEAP_TYPE_READBACK); ok = ok && r; }
    auto pipe = [&](ComPtr<ID3D12PipelineState>& p, const char* name) { p = gpu.pipeline(name); ok = ok && p; };
    pipe(shrink_, "AreaFgShrink.dxil"); pipe(netInput_, "AreaFgNetInput.dxil");
    pipe(conv_[0], "AreaFgConvSame.dxil"); pipe(conv_[1], "AreaFgConvDown.dxil"); pipe(conv_[2], "AreaFgConvUp.dxil");
    pipe(answers_[0], "AreaFgAnswerShares.dxil"); pipe(answers_[1], "AreaFgAnswerAcross.dxil"); pipe(answers_[2], "AreaFgAnswerDown.dxil"); pipe(answers_[3], "AreaFgAnswerPick.dxil");
    pipe(searchNear_, "AreaFgSearchNear.dxil"); pipe(searchFar_, "AreaFgSearchFar.dxil");
    pipe(moveMask_, "AreaFgMoveMask.dxil"); pipe(moveSearch_, "AreaFgMoveSearch.dxil"); pipe(movePick_, "AreaFgMovePick.dxil");
    return ok;
}

bool AreaFgEye::network(ID3D12GraphicsCommandList* list, int64_t n, bool first)
{
    auto& g = *gpu_;
    if (!g.dispatch(list, { netInput_.Get(), { luma(n - 3), luma(n - 2), luma(n - 1), luma(n), luma(n + 1), luma(n + 2), luma(n + 3), colour(n), colour(n + 1) },
            { input_.Get() }, nullptr, 0, 0, 120, 68 })) return false;
    auto convolve = [&](unsigned layer, unsigned level, ID3D12Resource* a, ID3D12Resource* b, ID3D12Resource* out) {
        const auto& l = layers_[layer]; const UINT w = 960 >> level, h = 544 >> level; bool barriers = true;
        for (uint32_t o = 0; o < l.out; ++o, barriers = false) {
            const uint32_t c[6] = { w, h, o, l.a, l.b, l.relu };
            const auto cbv = weights_->GetGPUVirtualAddress() + l.at + UINT64((l.floats * 4 + 255) & ~255u) * o;
            AreaFgGpu::Dispatch d{ conv_[l.kind == 3 ? 0 : l.kind].Get(), { a }, { out }, c, 6, cbv, groups(w, 16), groups(h, 16) };
            if (b) d.read = { a, b };
            if (!g.dispatch(list, d, barriers)) return false;
        }
        return true;
    };
    unsigned layer = 0;
    ID3D12Resource* x = input_.Get();
    for (unsigned l = 0; l < kLevels; ++l) {
        if (!convolve(layer++, l, x, nullptr, work_[l].Get()) || !convolve(layer++, l, work_[l].Get(), nullptr, down_[l].Get())) return false;
        x = down_[l].Get();
    }
    for (int l = kLevels - 2; l >= 0; --l) {
        if (!convolve(layer++, l, down_[l].Get(), x, work_[l].Get()) || !convolve(layer++, l, work_[l].Get(), nullptr, up_[l].Get())) return false;
        x = up_[l].Get();
    }
    if (!convolve(layer++, 0, x, nullptr, values_.Get())) return false;
    // Shares, 9x9 average, with the answer before, average for the next picture.
    struct { float sure, stay; uint32_t first; } c{ kSure, kStay, first ? 1u : 0u };
    auto step = [&](int i, ID3D12Resource* in, ID3D12Resource* out) { return g.dispatch(list, { answers_[i].Get(), { in }, { out }, nullptr, 0, 0, 120, 68 }); };
    return step(0, values_.Get(), shares_[0].Get()) && step(1, shares_[0].Get(), swap_.Get()) && step(2, swap_.Get(), average_.Get()) &&
        g.dispatch(list, { answers_[3].Get(), { average_.Get(), averageBefore_.Get() }, { shares_[1].Get(), answer_.Get() }, &c, 3, 0, 120, 68 }) &&
        step(1, shares_[1].Get(), swap_.Get()) && step(2, swap_.Get(), averageBefore_.Get());
}

bool AreaFgEye::measure(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, unsigned w, unsigned h, bool hdr, bool first)
{
    auto& g = *gpu_;
    if (!uploaded_) {
        g.states().transition(list, weights_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(weights_.Get(), upload_.Get());
        g.states().transition(list, weights_.Get(), D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        uploaded_ = true;
    }
    if (first) next_ = taken_ = 0;
    const int64_t n = next_;
    if (n - taken_ >= int64_t(kReadbacks)) { log::error("area-fg", "measurements were not taken in time"); return false; }
    // The small pictures.
    auto shrink = [&](UINT ow, UINT oh, UINT mode, ID3D12Resource* out) {
        const uint32_t c[6] = { ow, oh, w, h, mode, hdr ? 1u : 0u };
        return g.dispatch(list, { shrink_.Get(), { picture }, { out, gray_.Get() }, c, 6, 0, groups(ow, 8), groups(oh, 8) });
    };
    if (!shrink(960, 540, 0, luma(n)) || !shrink(480, 270, 1, colour(n)) || !shrink(240, 135, 2, tiny(n))) return false;
    // Changes to the pictures before.
    const uint32_t near_[2] = { 480, 270 }, wide[2] = { 240, 135 };
    if (!g.dispatch(list, { searchNear_.Get(), { colour(n - 1), colour(n) }, { search_.Get() }, near_, 2, 0, 20, 12 })) return false;
    for (int gap = 1; gap <= 3; ++gap)
        if (!g.dispatch(list, { searchFar_.Get(), { tiny(n - gap), tiny(n) }, { far_[size_t(gap - 1)].Get() }, wide, 2, 0, 10, 6 })) return false;
    // The network and the movements for the interval 3 pictures ago.
    const int64_t c = n - kAhead;
    if (c >= 0) {
        if (!network(list, c, c == 0)) return false;
        if (!g.dispatch(list, { moveMask_.Get(), { luma(c), luma(c + 1), answer_.Get() }, { mask_.Get() }, nullptr, 0, 0, 60, 34 }) ||
            !g.dispatch(list, { moveSearch_.Get(), { luma(c), luma(c + 1), mask_.Get() }, { moveErrors_.Get() }, nullptr, 0, 0, 33, 5 }) ||
            !g.dispatch(list, { movePick_.Get(), { luma(c), luma(c + 1), mask_.Get(), moveErrors_.Get() }, { moves_.Get() }, nullptr, 0, 0, 1, 1 })) return false;
    }
    ID3D12Resource* parts[kParts] = { answer_.Get(), gray_.Get(), tiny(n), search_.Get(), far_[0].Get(), far_[1].Get(), far_[2].Get(), moves_.Get() };
    for (auto* r : parts) g.states().queueTransition(list, r, D3D12_RESOURCE_STATE_COPY_SOURCE);
    g.states().flushBarriers(list);
    recorded_ = int(n % kReadbacks);
    for (int i = 0; i < kParts; ++i) {
        const auto& p = kLayout.p[i];
        D3D12_TEXTURE_COPY_LOCATION to{}, from{};
        to.pResource = readback_[size_t(recorded_)].Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint = { p.at, { p.format, p.w, p.h, 1, p.pitch } };
        from.pResource = parts[i];
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    ++next_;
    return true;
}

void AreaFgEye::submitted(uint64_t fenceValue)
{
    if (recorded_ >= 0) fences_[size_t(recorded_)] = fenceValue;
    recorded_ = -1;
}

bool AreaFgEye::take(AreaFgMeasured& m)
{
    if (taken_ >= next_) return false;
    auto* buffer = readback_[size_t(taken_ % kReadbacks)].Get();
    const uint8_t* map = nullptr;
    const D3D12_RANGE range{ 0, SIZE_T(kLayout.size) }, none{ 0, 0 };
    if (FAILED(buffer->Map(0, &range, reinterpret_cast<void**>(const_cast<uint8_t**>(&map))))) return false;
    auto rows = [&](int part, void* to, size_t bytes) { const auto& p = kLayout.p[part]; for (UINT y = 0; y < p.h; ++y) std::memcpy(static_cast<uint8_t*>(to) + y * bytes, map + p.at + size_t(y) * p.pitch, bytes); };
    m.picture = taken_;
    m.gray.resize(480 * 270); rows(kGray, m.gray.data(), 480);
    m.rgb.resize(240 * 135 * 4); rows(kRgb, m.rgb.data(), 960);
    m.search.resize(480 * 270 * 4); rows(kSearch, m.search.data(), 1920);
    for (int g = 0; g < 3; ++g) {
        m.gone[size_t(g)].resize(240 * 135 * 2); const auto& p = kLayout.p[kFar1 + g];
        for (UINT y = 0; y < p.h; ++y) DirectX::PackedVector::XMConvertHalfToFloatStream(m.gone[size_t(g)].data() + y * 480, 4,
            reinterpret_cast<const DirectX::PackedVector::HALF*>(map + p.at + size_t(y) * p.pitch), 2, 480);
    }
    if (taken_ >= int64_t(kAhead)) {
        m.answer.resize(960 * 540); rows(kAnswer, m.answer.data(), 960);
        rows(kMoves, m.moves.data(), 8 * 16);
    } else m.answer.clear();
    buffer->Unmap(0, &none);
    ++taken_;
    return true;
}

} // namespace veyra::pipeline
