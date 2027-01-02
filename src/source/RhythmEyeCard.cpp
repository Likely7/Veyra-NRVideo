// SPDX-License-Identifier: GPL-3.0-only
// RhythmEye.h for pictures on the graphics card. They are compared there, on a compute queue of its own, and what was
// lost is made there. 64 bytes a picture come back; the fence is only looked at, never waited for. A picture is
// handed on with that fence, so a queue that takes it over too early waits on the card itself.
#include "RhythmEye.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <future>
#include <numbers>

#include "../gfx/FenceEventWait.h"
#include "veyra/Log.h"
#include "veyra/pipeline/GpuPassUtils.h"

namespace veyra::source::rhythm {
namespace {

using Microsoft::WRL::ComPtr;
constexpr int kWidth = PictureFill::kWidth, kHeight = PictureFill::kHeight;

class CardEye final : public RhythmEye {
public:
    ~CardEye() override
    {
        closing_ = true;
        if (making_.valid()) making_.wait();
        // The card may still be busy with the pictures and with everything below: only when the file is closed.
        if (HANDLE event = fence_ && submitted_ > done() ? CreateEventW(nullptr, FALSE, FALSE, nullptr) : nullptr) {
            if (SUCCEEDED(fence_->SetEventOnCompletion(submitted_, event))) gfx::detail::waitForFenceEvent(device_.Get(), fence_.Get(), event, submitted_, 5000);
            CloseHandle(event);
        }
    }

    bool add(int64_t number, const AVFrame& picture, const Surface& surface, bool fresh, float gain, uint64_t& work) override
    {
        work = 0;
        if (!surface.texture || failed()) return false;
        if (!ready(surface.texture.Get())) return !failed_;
        letGo();
        const size_t index = size_t(number % kPictures); auto& slot = slots_[index];
        if (slot.work > done()) return true;                        // twelve pictures behind: this one is not compared
        const bool compared = !fresh && last_ == number - 1;
        auto hold = FramePtr(av_frame_clone(&picture));
        if (!hold || !open(slot, find_)) { failed_ = true; return false; }
        auto* list = slot.list.Get();
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = surface.texture->GetDesc().Format == DXGI_FORMAT_P010 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2DArray.MipLevels = 1; view.Texture2DArray.FirstArraySlice = surface.slice; view.Texture2DArray.ArraySize = 1;
        findViews_.stageSrv(surface.texture.Get(), &view, find_.heap.Get(), UINT(kBuffers + index));
        if (!std::exchange(tabled_, true)) {
            list->CopyBufferRegion(room_.Get(), 0, tables_.Get(), 0, kTables * sizeof(float));
            const auto b = change(room_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); list->ResourceBarrier(1, &b);
        }
        struct { uint32_t todo, now, before, turn, width, height; float gain; uint32_t found; } constants{ 0, uint32_t(number % kKept), uint32_t((number - 1) % kKept), uint32_t(number & 1),
            uint32_t(picture.width), uint32_t(picture.height), gain, uint32_t(index * kFound) };
        static_assert(sizeof constants == 32);
        // The picture stays in COMMON: reading it in a shader promotes it implicitly.
        const auto gpu = find_.heap->GetGPUDescriptorHandleForHeapStart().ptr;
        find_.bindPipelineAndTables(list, gpu + UINT64(kBuffers + index) * find_.increment, gpu);
        const auto run = [&](uint32_t todo, UINT x, UINT y = 1) { constants.todo = todo; find_.setConstants(list, reinterpret_cast<const float*>(&constants)); list->Dispatch(x, y, 1); ordered(list); };
        run(0, 4, 540);                                             // the steps of PictureRhythmFind.hlsl
        if (compared) run(1, 31);
        run(2, 34); run(3, 38); run(4, 128); run(5, 128); run(6, 129);
        if (compared) {
            run(7, 129); run(8, 128); run(9, 1); run(10, 128); run(11, 1); run(12, 20, 11);
            for (int round = 0; round < 3; ++round) { run(13, 238); run(14, 1); }
        }
        const auto b = change(found_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->ResourceBarrier(1, &b);
        list->CopyBufferRegion(back_.Get(), index * kFound, found_.Get(), index * kFound, 36);
        if (!submit(slot, index, { &surface })) { failed_ = true; return false; }
        slot.number = number; slot.fresh = fresh; slot.compared = compared; slot.told = false; last_ = lumas_[size_t(number % kKept)] = number; work = slot.work;
        slot.hold.push_back(std::move(hold)); slot.use.push_back(surface.texture);
        return true;
    }

    Answer find(int64_t number, Found& out) override
    {
        const size_t index = size_t(number % kPictures); auto& slot = slots_[index];
        if (failed()) return Answer::Failed;
        out = {};
        if (slot.number != number) { out.change.known = false; return Answer::Yes; }     // too many waited
        if (slot.work > done()) return Answer::NotYet;
        struct { uint32_t most, sum, drawn, changed, kind; float y, x; uint32_t tiles, stay; } f; std::memcpy(&f, back(index), sizeof f);
        if (!std::exchange(slot.told, true)) measure(index);
        if (!slot.compared) { out.change.known = slot.fresh; return Answer::Yes; }
        out.change = { float(f.most) / 256, float(f.sum) / (256.f * 60 * 33), f.drawn ? float(f.changed) / float(f.drawn) : 0.f };
        out.slide = { f.kind == 2 || (f.kind == 1 && 2 * f.stay >= f.tiles), f.y, f.x };
        return Answer::Yes;
    }

    void fill(const std::shared_ptr<Gap>& order) override
    {
        Gap& gap = *order; gap.done = !make(gap);
        if (gap.done) { gap.made.clear(); gap.before.reset(); gap.after.reset(); }
    }

    Answer finish(Gap& gap) override
    {
        if (failed()) return Answer::Failed;
        if (gap.done) return Answer::Yes;
        if (gap.work > done()) return Answer::NotYet;
        const auto slot = std::find_if(slots_.begin() + kPictures, slots_.end(), [&](const Slot& s) { return s.work == gap.work; });
        std::array<uint32_t, 2> parts{}; if (slot != slots_.end()) std::memcpy(parts.data(), back(size_t(slot - slots_.begin())), sizeof parts);
        if (!parts[0] || float(parts[1]) > PictureFill::kStrange * float(parts[0])) gap.made.clear();    // too much moves in its own way
        gap.done = true;
        return Answer::Yes;
    }

    Surface busy(uint64_t work) override { return work > done() ? Surface{ nullptr, fence_, work } : Surface{}; }
    bool failed() override { failed_ = failed_ || (ready_ && fence_->GetCompletedValue() == UINT64_MAX); return failed_; }
    bool idle() override { return made() && submitted_ <= done(); }
    bool onCard() const override { return true; }
    double milliseconds() const override { return measured_ ? spent_ / double(measured_) : 0; }

private:
    static constexpr size_t kPictures = 12, kGaps = 4, kAll = kPictures + kGaps, kBuffers = 3;
    static constexpr UINT64 kFound = 64, kLuma = UINT64(kWidth) * kHeight;
    static constexpr UINT kTables = 624, kRoom = 522656;            // floats, as in PictureRhythmFind.hlsl
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list; uint64_t work = 0;
        int64_t number = 0; bool fresh = false, compared = false, told = false;
        std::vector<FramePtr> hold; std::vector<ComPtr<ID3D12Resource>> use;    // until the work is done
    };

    uint64_t done() const { return ready_ ? fence_->GetCompletedValue() : 0; }
    const uint8_t* back(size_t index) const { return static_cast<const uint8_t*>(map_) + index * kFound; }
    void letGo() { for (auto& s : slots_) if (!s.use.empty() && s.work <= done()) { s.hold.clear(); s.use.clear(); } }
    bool has(int64_t number) const { return number > 0 && lumas_[size_t(number % kKept)] == number; }

    static D3D12_RESOURCE_BARRIER change(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
    {
        D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to }; return b;
    }
    static void ordered(ID3D12GraphicsCommandList* list) { D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; list->ResourceBarrier(1, &b); }

    void measure(size_t index)
    {
        std::array<uint64_t, 2> at{}; std::memcpy(at.data(), static_cast<const uint8_t*>(map_) + kAll * kFound + index * sizeof at, sizeof at);
        if (frequency_ && at[1] > at[0]) { spent_ += double(at[1] - at[0]) * 1000 / double(frequency_); ++measured_; }
    }

    bool open(Slot& slot, const pipeline::ComputePass& pass)
    {
        if (FAILED(slot.allocator->Reset()) || FAILED(slot.list->Reset(slot.allocator.Get(), pass.pso.Get()))) return false;
        slot.list->EndQuery(times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * (&slot - slots_.data())));
        ordered(slot.list.Get());                                   // what the lists before it wrote
        return true;
    }
    bool submit(Slot& slot, size_t index, std::initializer_list<const Surface*> after)
    {
        auto* list = slot.list.Get();
        list->EndQuery(times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * index + 1));
        list->ResolveQueryData(times_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(2 * index), 2, back_.Get(), kAll * kFound + index * 16);
        if (FAILED(list->Close())) return false;
        for (const Surface* s : after) if (s->ready && FAILED(queue_->Wait(s->ready.Get(), s->value))) return false;
        ID3D12CommandList* lists[]{ list };
        queue_->ExecuteCommandLists(1, lists);
        if (FAILED(queue_->Signal(fence_.Get(), submitted_ + 1))) return false;
        slot.work = ++submitted_;
        return true;
    }

    ComPtr<ID3D12Resource> buffer(UINT64 bytes, bool readBack = false)
    {
        D3D12_HEAP_PROPERTIES heap{}; heap.Type = readBack ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = bytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (!readBack) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> r;
        device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, readBack ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&r));
        return r;
    }
    void view(const pipeline::ComputePass& pass, UINT at, ID3D12Resource* buffer)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC v{}; v.Format = DXGI_FORMAT_R32_TYPELESS; v.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; v.Buffer.NumElements = UINT(buffer->GetDesc().Width / 4); v.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        device_->CreateUnorderedAccessView(buffer, nullptr, &v, place(pass, at));
    }
    static D3D12_CPU_DESCRIPTOR_HANDLE place(const pipeline::ComputePass& pass, UINT at) { return { pass.heap->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(at) * pass.increment }; }

    // The driver may compile the shaders for a second when they are new to it, later for some 40 ms. The film waits
    // for the latter only: until all is there its pictures go by without being compared.
    bool ready(ID3D12Resource* picture)
    {
        if (ready_) return true;
        if (!making_.valid()) {
            if (FAILED(picture->GetDevice(IID_PPV_ARGS(&device_)))) { failed_ = true; return false; }
            making_ = std::async(std::launch::async, [this] { return create(); });
            making_.wait_for(std::chrono::milliseconds(100));
        }
        if (!made()) return false;
        ready_ = making_.get(); failed_ = !ready_;
        if (failed_) log::error("source-rhythm", "setup on the graphics card failed");
        return ready_;
    }
    bool made() const { return !making_.valid() || making_.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
    bool create()
    {
        const auto start = std::chrono::steady_clock::now(); constexpr auto type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        D3D12_COMMAND_QUEUE_DESC queue{}; queue.Type = type;
        D3D12_QUERY_HEAP_DESC times{}; times.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; times.Count = UINT(2 * kAll);
        std::vector<uint8_t> find, still, fill; void* map = nullptr;
        if (FAILED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))) || FAILED(device_->CreateQueryHeap(&times, IID_PPV_ARGS(&times_))) ||
            !pipeline::loadShaderBytes("PictureRhythmFind.dxil", find) || !pipeline::loadShaderBytes("PictureRhythmStill.dxil", still) || !pipeline::loadShaderBytes("PictureRhythmFill.dxil", fill) ||
            !find_.create(device_.Get(), find, UINT(kBuffers + kPictures), 1, kBuffers) || closing_ || !still_.create(device_.Get(), still, kBuffers, 1, kBuffers) || closing_ || !fill_.create(device_.Get(), fill, UINT(kGaps * 8), 2, 2) ||
            !findViews_.initialize(device_.Get(), UINT(kPictures)) || !fillViews_.initialize(device_.Get(), UINT(kGaps * 4)) ||
            !(luma_ = buffer(kLuma * kKept)) || !(room_ = buffer(UINT64(kRoom) * 4)) || !(found_ = buffer(kPictures * kFound)) || !(stillRoom_ = buffer(kLuma * 4 * 3)) || !(stands_ = buffer(64 + kLuma * 4 * 2)) ||
            !(back_ = buffer(kAll * (kFound + 16), true)) || FAILED(back_->Map(0, nullptr, &map_)) ||
            !(tables_ = pipeline::makeUploadBuffer(device_.Get(), kTables * sizeof(float))) || FAILED(tables_->Map(0, nullptr, &map))) return false;
        auto* t = static_cast<float*>(map); constexpr double pi = std::numbers::pi;
        for (int i = 0; i < 128; ++i) { t[i] = float(std::cos(pi * i / 128)); t[128 + i] = float(std::sin(pi * i / 128)); }
        for (int i = 0; i < 240; ++i) t[256 + i] = float(.5 - .5 * std::cos(2 * pi * i / 239));
        for (int i = 0; i < 128; ++i) t[496 + i] = float(.5 - .5 * std::cos(2 * pi * i / 127));
        tables_->Unmap(0, nullptr);
        for (auto& slot : slots_)
            if (FAILED(device_->CreateCommandAllocator(type, IID_PPV_ARGS(&slot.allocator))) || FAILED(device_->CreateCommandList(0, type, slot.allocator.Get(), nullptr, IID_PPV_ARGS(&slot.list))) || FAILED(slot.list->Close())) return false;
        UINT i = 0; for (auto* b : { luma_.Get(), room_.Get(), found_.Get() }) view(find_, i++, b);
        i = 0; for (auto* b : { luma_.Get(), stillRoom_.Get(), stands_.Get() }) view(still_, i++, b);
        if (FAILED(queue_->GetTimestampFrequency(&frequency_))) frequency_ = 0;
        if (FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) return false;
        log::info("source-rhythm", std::format("pictures are compared on the graphics card, set up in {:.1f} ms", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()));
        return true;
    }

    // Whether the card is making them: finish() says if they are of use. Whatever may fail comes before the list is opened.
    bool make(Gap& gap)
    {
        const auto& numbers = gap.numbers; const AVFrame& frame = *gap.before;
        if (failed() || !has(numbers[1]) || !has(numbers[2]) || !gap.beforeAt.texture || !gap.afterAt.texture) return false;
        const auto desc = gap.beforeAt.texture->GetDesc(), other = gap.afterAt.texture->GetDesc();
        if (desc.Width != other.Width || desc.Height != other.Height || desc.Format != other.Format || frame.width != gap.after->width || frame.height != gap.after->height) return false;
        letGo();
        const size_t turn = turns_ % kGaps, index = kPictures + turn; auto& slot = slots_[index];
        if (slot.work > done()) return false;
        const bool deep = desc.Format == DXGI_FORMAT_P010;
        const std::array formats{ deep ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM, deep ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM };
        if (!planes_[1] || size_.Width != desc.Width || size_.Height != desc.Height || size_.Format != desc.Format) {
            planes_ = {}; size_ = desc;
            for (UINT i = 0; i < 2; ++i) if (!(planes_[i] = pipeline::makeTexture(device_.Get(), uint32_t(desc.Width) >> i, desc.Height >> i, formats[i], true))) return false;
        }
        for (int n = 1; n <= gap.lost; ++n) {
            Surface s; s.ready = fence_; s.value = submitted_ + 1;
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; auto like = desc; like.DepthOrArraySize = 1; like.MipLevels = 1; like.Alignment = 0; like.Flags = D3D12_RESOURCE_FLAG_NONE;
            if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &like, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&s.texture)))) return false;
            auto picture = with(2 * n > gap.lost + 1 ? *gap.after : frame, s, false);
            if (!picture) return false;
            gap.made.emplace_back(std::move(picture), std::move(s));
        }
        if (!open(slot, still_)) { failed_ = true; return false; }
        ++turns_;
        judge(slot.list.Get(), gap);
        auto* list = slot.list.Get(); const UINT first = UINT(turn * 8);        // per plane: before, after; the plane, what stands
        for (UINT i = 0; i < 2; ++i) {
            for (UINT k = 0; k < 2; ++k) {
                const Surface& s = k ? gap.afterAt : gap.beforeAt;
                D3D12_SHADER_RESOURCE_VIEW_DESC v{}; v.Format = formats[i]; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                v.Texture2DArray.MipLevels = 1; v.Texture2DArray.FirstArraySlice = s.slice; v.Texture2DArray.ArraySize = 1; v.Texture2DArray.PlaneSlice = i;
                fillViews_.stageSrv(s.texture.Get(), &v, fill_.heap.Get(), first + i * 4 + k);
            }
            pipeline::makeUav(device_.Get(), planes_[i].Get(), formats[i], place(fill_, first + i * 4 + 2)); view(fill_, first + i * 4 + 3, stands_.Get());
        }
        const auto barrier = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) { const auto b = change(r, from, to); list->ResourceBarrier(1, &b); };
        const auto whole = [](ID3D12Resource* texture, UINT plane) { D3D12_TEXTURE_COPY_LOCATION r{}; r.pResource = texture; r.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; r.SubresourceIndex = plane; return r; };
        const Shift way = gap.way(1, frame.width, frame.height);
        for (int n = 1; n <= gap.lost; ++n) {
            const float share = float(n) / float(gap.lost + 1); const bool second = share > .5f;
            const Shift one = way * share, two = way * (share - 1);
            ID3D12Resource* texture = gap.made[size_t(n - 1)].second.texture.Get();
            for (UINT i = 0; i < 2; ++i) {
                const float part = i ? .5f : 1.f; const Shift nearer = (second ? two : one) * part, farther = (second ? one : two) * part;
                struct { int32_t width, height; uint32_t second, unused; float nearer[2], farther[2]; } constants{ (frame.width + int(i)) >> i, (frame.height + int(i)) >> i, second, 0, { nearer.x, nearer.y }, { farther.x, farther.y } };
                const auto gpu = fill_.heap->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(first + i * 4) * fill_.increment;
                barrier(planes_[i].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                fill_.bind(list, reinterpret_cast<const float*>(&constants), gpu, gpu + UINT64(2) * fill_.increment);
                list->Dispatch(((UINT(desc.Width) >> i) + 7) / 8, ((desc.Height >> i) + 7) / 8, 1);
                barrier(planes_[i].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
                const auto in = whole(planes_[i].Get(), 0), out = whole(texture, i);
                list->CopyTextureRegion(&out, 0, 0, 0, &in, nullptr);
                barrier(planes_[i].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
            }
            barrier(texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
        }
        barrier(stands_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(back_.Get(), index * kFound, stands_.Get(), 16, 8);
        slot.use = { gap.beforeAt.texture, gap.afterAt.texture, planes_[0], planes_[1] }; for (const auto& m : gap.made) slot.use.push_back(m.second.texture);
        slot.hold.push_back(std::move(gap.before)); slot.hold.push_back(std::move(gap.after));
        if (!submit(slot, index, { &gap.beforeAt, &gap.afterAt })) { failed_ = true; return false; }
        gap.work = slot.work;
        return true;
    }

    // The steps of PictureRhythmStill.hlsl; the same as PictureFill::judge().
    void judge(ID3D12GraphicsCommandList* list, const Gap& gap)
    {
        const std::array<Shift, 3> ways{ gap.way(0, kWidth, kHeight), gap.way(1, kWidth, kHeight), gap.way(2, kWidth, kHeight) };
        const auto place = [&](size_t i) { return uint32_t(gap.numbers[i] % kKept); };
        struct { uint32_t todo, a, b, mark; float x, y; int32_t reach; uint32_t more; } constants{ 0, place(1), place(2), 0, 0, 0, 0, uint32_t(PictureFill::border(gap.before->width, gap.before->height)) };
        static_assert(sizeof constants == 32);
        const auto gpu = still_.heap->GetGPUDescriptorHandleForHeapStart().ptr;
        still_.bindPipelineAndTables(list, gpu, gpu);
        const auto run = [&](uint32_t todo, UINT x = 15, UINT y = kHeight) { constants.todo = todo; still_.setConstants(list, reinterpret_cast<const float*>(&constants)); list->Dispatch(x, y, 1); ordered(list); };
        run(0, 1, 1); run(1, 2); run(2, 1, 1);
        for (const size_t i : { size_t(0), size_t(2), size_t(1) }) {            // the middle ones last: they are needed below
            if (i != 1 && !(has(gap.numbers[i]) && has(gap.numbers[i + 1]) && PictureFill::alike(ways[i], ways[1], gap.lost))) continue;
            constants.a = place(i); constants.b = place(i + 1); constants.mark = i == 1 ? 2 : i ? 1 : 0; constants.x = ways[i].x; constants.y = ways[i].y;
            const bool goes = ways[i].size() >= PictureFill::kGoes;
            if (goes || i == 1) run(3);
            if (goes) run(4);
        }
        constants.reach = 10; run(5); run(6);
        for (const auto& [reach, less] : { std::pair{ 4, 0u }, std::pair{ 4, 1u }, std::pair{ 3, 0u } }) { constants.reach = reach; constants.mark = less; run(7); run(8); }
        run(9); run(10, 60, 33);
    }

    ComPtr<ID3D12Device> device_; ComPtr<ID3D12CommandQueue> queue_; ComPtr<ID3D12Fence> fence_; uint64_t submitted_ = 0; bool ready_ = false, failed_ = false, tabled_ = false;
    pipeline::ComputePass find_, still_, fill_; pipeline::DescriptorStager findViews_, fillViews_;
    ComPtr<ID3D12Resource> luma_, room_, found_, stillRoom_, stands_, back_, tables_; void* map_ = nullptr;
    std::array<int64_t, size_t(kKept)> lumas_{}; int64_t last_ = 0;     // whose brightness is where; the last one added
    std::array<ComPtr<ID3D12Resource>, 2> planes_; D3D12_RESOURCE_DESC size_{}; size_t turns_ = 0;
    std::array<Slot, kAll> slots_;                                  // those of the pictures, then those for lost ones
    ComPtr<ID3D12QueryHeap> times_; UINT64 frequency_ = 0; double spent_ = 0; uint64_t measured_ = 0;
    std::future<bool> making_;                                      // create(), until ready() has seen its end
    std::atomic<bool> closing_ = false;                             // the shaders not yet begun are not needed any more
};

} // namespace

std::unique_ptr<RhythmEye> makeCardEye() { return std::make_unique<CardEye>(); }

} // namespace veyra::source::rhythm
