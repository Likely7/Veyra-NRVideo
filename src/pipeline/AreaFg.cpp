#include "AreaFg.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <utility>

namespace veyra::pipeline {
namespace {

bool place(double t, int count, double tolerance, int& index)
{
    index = int(std::lround(t * count));
    return std::fabs(t * count - index) <= tolerance * count;
}

constexpr UINT kUploadBeside = 1024 * 540, kUploadHoles = kUploadBeside + 256 * 135 + 512 - (256 * 135) % 512,
    kUploadMarks = kUploadHoles + 3 * 512 * 270, kUploadAround = kUploadMarks + 512 * 270;

// The classes of the figures (2 .. 6) with the nearest one around them, up to 48 points away, 0 beyond: DLSS
// gets a figure with what is beside it from the same picture. An edge at the figure itself would move with it.
std::vector<uint8_t> around(const std::vector<uint8_t>& classes)
{
    constexpr int w = 240, h = 135; constexpr uint8_t kFar = 12;     // blocks of 4x4 points
    std::vector<uint8_t> own(size_t(w * h), 0), away(size_t(w * h), 255), out(classes.size());
    for (int y = 0; y < 4 * h; ++y) { const uint8_t* c = classes.data() + y * 4 * w; uint8_t* o = own.data() + y / 4 * w; for (int x = 0; x < 4 * w; ++x) if (c[x] > 1) o[x / 4] = c[x]; }
    for (size_t i = 0; i < own.size(); ++i) if (own[i]) away[i] = 0;
    auto from = [&](int i, int j) { if (away[size_t(j)] < kFar && away[size_t(j)] + 1 < away[size_t(i)]) { away[size_t(i)] = uint8_t(away[size_t(j)] + 1); own[size_t(i)] = own[size_t(j)]; } };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const int i = y * w + x; if (x) from(i, i - 1); if (y) { from(i, i - w); if (x) from(i, i - w - 1); if (x < w - 1) from(i, i - w + 1); } }
    for (int y = h - 1; y >= 0; --y) for (int x = w - 1; x >= 0; --x) { const int i = y * w + x; if (x < w - 1) from(i, i + 1); if (y < h - 1) { from(i, i + w); if (x) from(i, i + w - 1); if (x < w - 1) from(i, i + w + 1); } }
    for (int y = 0; y < 4 * h; ++y) { const uint8_t *c = classes.data() + y * 4 * w, *o = own.data() + y / 4 * w; uint8_t* to = out.data() + y * 4 * w; for (int x = 0; x < 4 * w; ++x) to[x] = c[x] > 1 ? c[x] : o[x / 4]; }
    return out;
}

} // namespace

// A step of two or three pictures at the source picture `p` in it. A step of two is made at its quarters, where
// some tears show that are not in the middle; with more than 6 outputs per picture the time is better spent on those.
AreaFg::Route AreaFg::inStep(int gap, int p) const { return p % gap == 0 ? Route{ 1, p / gap } : gap == 2 && desc_.most <= 6 ? Route{ 4, 2 } : Route{ gap, p }; }

AreaFg::Route AreaFg::route(double t)
{
    int k = 0;                                                   // DLSS places at most 5 pictures between two
    for (int n = 1; n <= 6; ++n) if (place(t, n, 1e-3, k)) return { n, k };
    for (int n = 2; n <= 6; ++n) {
        const int i = int(std::floor(t * n)); const double x = t * n - i;
        for (int f = 2; f <= 6; ++f) if (place(x, f, 1e-3 * n, k) && k > 0 && k < f) return { n, i, f, k };
    }
    // No such place: the nearest twelfth of a source interval (at 24 pictures a second under 2 ms off).
    k = int(std::lround(t * 12));
    if (k % 6 == 0) return { 2, k / 6 };
    return { 2, k / 6, 6, k % 6 };
}

// For all times of an interval, the same way if there is one: a pair that is begun has to be finished, and
// every further one, or the same with another number of places, costs more than a further picture of it.
// VFG reaches every time directly.
std::vector<AreaFg::Route> AreaFg::routes(const std::vector<double>& times) const
{
    std::vector<Route> ways;
    if (desc_.vfg) {
        for (const double t : times) {
            int k = 0, n = 1; while (n <= 10 && !place(t, n, 1e-3, k)) ++n;
            ways.push_back(n <= 10 ? Route{ n, k } : Route{ 960, int(std::lround(t * 960)) });
        }
        return ways;
    }
    for (int n = 1; n <= 6; ++n, ways.clear()) {
        for (int k = 0; const double t : times) if (place(t, n, 1e-3, k)) ways.push_back({ n, k });
        if (ways.size() == times.size()) return ways;
    }
    for (const double t : times) ways.push_back(route(t));
    const auto two = std::find_if(ways.begin(), ways.end(), [](const Route& w) { return w.fine != 0; });
    if (two == ways.end()) return ways;
    const int n = two->count, f = two->fine; int k = 0;
    for (size_t i = 0; i < ways.size(); ++i) if (place(times[i], n * f, 1e-3, k)) ways[i] = k % f ? Route{ n, k / f, f, k % f } : Route{ n, k / f };
    return ways;
}

AreaFg::~AreaFg() { stop(); if (event_) CloseHandle(event_); }

void AreaFg::stop()
{
    { std::lock_guard lock(mutex_); quit_ = true; }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

bool AreaFg::create(ID3D12Device* device, const Desc& desc, const Run& run)
{
    desc_ = desc;
    if (!gpu_.create(device) || !eye_.create(gpu_, desc.model)) return false;
    bool ok = true;
    auto make = [&](ComPtr<ID3D12Resource>& r, UINT w, UINT h, DXGI_FORMAT f) { r = gpu_.texture(w, h, f); ok = ok && r; };
    for (auto& r : pictures_) make(r, desc.width, desc.height, desc.format);
    // All of an interval for the original, the cleaned one and the figures, and places of figures (see ahead()).
    cache_.resize(std::clamp<size_t>(8 + 3 * size_t(desc.most), 16, desc.width * desc.height > 2560 * 1440 ? 20 : 40));
    for (auto& r : cache_) make(r.texture, desc.width, desc.height, desc.format);
    for (auto& r : clean_) make(r, desc.width, desc.height, desc.format);
    for (auto& r : holes_) make(r, 480, 270, DXGI_FORMAT_R8_UNORM);
    for (UINT w = 960, h = 540;; w = (w + 1) / 2, h = (h + 1) / 2) {
        make(down_.emplace_back(), w, h, DXGI_FORMAT_R16G16B16A16_FLOAT);
        if (w <= 4) break;
        make(up_.emplace_back(), w, h, DXGI_FORMAT_R16G16B16A16_FLOAT);
    }
    make(beside_, 240, 135, DXGI_FORMAT_R8_UNORM); make(share_, 960, 540, DXGI_FORMAT_R8_UNORM);
    for (auto& r : stray_) make(r, 960, 540, DXGI_FORMAT_R16G16_FLOAT);
    if (!desc.vfg) {
        make(depth_, desc.width, desc.height, DXGI_FORMAT_R32_FLOAT); make(motion_, desc.width, desc.height, DXGI_FORMAT_R16G16_FLOAT);
        make(scratch_, desc.width, desc.height, desc.format);
    }
    make(classes_, 960, 540, DXGI_FORMAT_R8_UINT);
    make(around_, 960, 540, DXGI_FORMAT_R8_UINT); for (auto& r : figures_) make(r, desc.width, desc.height, desc.format);
    for (auto& r : upload_) { r = gpu_.buffer(kUploadAround + 1024 * 540, D3D12_HEAP_TYPE_UPLOAD); ok = ok && r; }
    for (auto& r : middle_) make(r, 480, 270, DXGI_FORMAT_R8G8B8A8_UNORM);
    make(finished_, desc.width, desc.height, desc.format); make(middleGray_, 480, 270, DXGI_FORMAT_R8_UNORM); make(marks_, 480, 270, DXGI_FORMAT_R8_UINT);
    for (auto& r : spots_) make(r, 480, 270, DXGI_FORMAT_R8_UINT);
    for (auto& r : spotsBack_) { r = gpu_.buffer(kLooks * 512 * 270, D3D12_HEAP_TYPE_READBACK); ok = ok && r; }
    auto load = [&](ComPtr<ID3D12PipelineState>& state, const char* name) { state = gpu_.pipeline(name); ok = ok && state != nullptr; };
    load(shrink_, "AreaFgShrink.dxil"); load(spot_, "AreaFgSpotStep.dxil"); load(spotFinished_, "AreaFgSpotFinished.dxil");
    load(mix_, "AreaFgMix.dxil"); load(cleanSmall_, "AreaFgCleanSmall.dxil"); load(cleanFull_, "AreaFgCleanFull.dxil");
    load(fillDown_, "AreaFgFillDown.dxil"); load(fillUp_, "AreaFgFillUp.dxil");
    load(strayFirst_, "AreaFgStrayFirst.dxil"); load(strayAcross_, "AreaFgStrayAcross.dxil"); load(strayDown_, "AreaFgStrayDown.dxil");
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!ok || !event_) return false;
    const AreaFgDlss::Shared shared{ desc.core, depth_.Get(), motion_.Get(), scratch_.Get(), desc.width, desc.height, desc.format, desc.hdr };
    // One of VFG: whatever is needed of a pair is made at once, and it has nothing to prepare.
    if (desc.vfg) lanes_.push_back(std::make_unique<AreaFgVfg>(*desc.vfg));
    else for (int i = 0; i < std::max(1, desc.lanes); ++i) {
        auto lane = std::make_unique<AreaFgDlss>();
        if (!run([&](auto* list) { return lane->create(list, shared); })) return false;
        lanes_.push_back(std::move(lane));
    }
    laneEnd_.assign(lanes_.size(), -1.);
    // The first pairs of DLSS after creation are not reliable: use them up here.
    if (!desc.vfg) for (auto& lane : lanes_) for (int i = 0; i < 3; ++i) if (!run([&](ID3D12GraphicsCommandList* now) {
        AreaFgList list{ now, {}, {} };
        return lane->between(list, gpu_, pictures_[0].Get(), uint64_t(1) << 60 | uint64_t(2 * i), pictures_[1].Get(), uint64_t(1) << 60 | uint64_t(2 * i + 1), 1, 1, cache_[0].texture.Get()); })) return false;
    worker_ = std::thread([this] { work(); });
    log::info("area-fg", std::format("ready {}x{} hdr={} delay={} pictures, {} instances of {}", desc.width, desc.height, desc.hdr, kDelay, lanes_.size(), desc.vfg ? "VFG" : "DLSS"));
    return true;
}

void AreaFg::work()
{
    SetThreadDescription(GetCurrentThread(), L"area-fg rules");
    // Every picture waits for it, and it needs a fraction of one core: other programs must not hold it up.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    auto last = std::chrono::steady_clock::now();
    auto lap = [&] { const auto now = std::chrono::steady_clock::now(); const double ms = std::chrono::duration<double, std::milli>(now - last).count(); last = now; return ms; };
    for (;;) {
        Job job;
        { std::unique_lock lock(mutex_); wake_.wait(lock, [&] { return quit_ || !jobs_.empty(); }); if (quit_) return; job = jobs_.front(); jobs_.pop_front(); busy_ = true; }
        bool ok = true;
        if (job.fence->GetCompletedValue() < job.value)
            ok = SUCCEEDED(job.fence->SetEventOnCompletion(job.value, event_)) && WaitForSingleObject(event_, 10000) == WAIT_OBJECT_0;
        lap(); double add = 0, settle = 0, decide = 0;
        int64_t next = -1;                                       // interval to decide
        if (ok && job.measured) {
            AreaFgMeasured m; ok = eye_.take(m);
            if (ok && m.picture == AreaFgRules::kDelay) next = 0;
            if (ok) rules_.add(std::move(m));
            { std::lock_guard lock(mutex_); --measuring_; }
            done_.notify_all(); add = lap();
        }
        if (ok && job.checked >= 0) {
            // The step after this one is only decided when it is known what is left of this one.
            auto* back = spotsBack_[size_t(job.checked % 2)].Get(); const uint8_t* map = nullptr; std::vector<uint8_t> spots;
            if (job.looked && SUCCEEDED(back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&map))))) {
                spots.resize(size_t(job.looked) * 480 * 270); for (size_t y = 0; y < size_t(job.looked) * 270; ++y) std::memcpy(spots.data() + y * 480, map + y * 512, 480);
                const D3D12_RANGE none{ 0, 0 }; back->Unmap(0, &none);
            }
            const bool changed = rules_.settle(spots.empty() ? nullptr : spots.data(), job.looked, job.finished, open_);
            if (changed) ++givenBack_;
            { std::lock_guard lock(mutex_); settled_ = job.checked; if (changed) left_ = open_; }
            done_.notify_all(); settle = lap();
            next = job.checked + 1;
        }
        if (ok && next >= 0) { rules_.decide(next, open_); decide = lap(); }
        const double ms = add + settle + decide;
        { std::lock_guard lock(mutex_); busy_ = false; spent_.add += add; spent_.settle += settle; spent_.decide += decide; failed_ = failed_ || !ok; workMs_ += ms; if (ok && next >= 0) { decided_.push_back(open_); decideMs_ = decideMs_ ? .95 * decideMs_ + .05 * workMs_ : workMs_; workMs_ = 0; } }
        done_.notify_all();
    }
}

bool AreaFg::wait(std::unique_lock<std::mutex>& lock, const std::function<bool()>& done, double* spent)
{
    const auto start = std::chrono::steady_clock::now();
    const bool ok = done_.wait_for(lock, std::chrono::seconds(12), [&] { return failed_ || done(); }) && !failed_;
    if (spent) *spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return ok;
}

// About every ten seconds: which part holds things up, should the card not keep up.
void AreaFg::tell()
{
    Spent s; { std::lock_guard lock(mutex_); if (++spent_.pictures < 240) return; s = std::exchange(spent_, Spent{ .runs = generated() }); }
    const double n = double(s.pictures);
    log::info("area-fg", std::format("per picture: {} {:.1f} times; rules {:.1f} ms (taking over {:.1f}, deciding {:.1f}, checking {:.1f}); waited {:.1f} ms for the check, {:.1f} ms for the decision",
        desc_.vfg ? "VFG" : "DLSS", double(generated() - s.runs) / n, (s.add + s.decide + s.settle) / n, s.add / n, s.decide / n, s.settle / n, s.check / n, s.decision / n));
}

bool AreaFg::push(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, bool first)
{
    {   // The worker is at most a few pictures behind; for a new start it has to be done with everything.
        std::unique_lock lock(mutex_);
        if (!wait(lock, [&] { return first ? jobs_.empty() && !busy_ : measuring_ < 3; })) { log::error("area-fg", "measurements did not arrive"); return false; }
        if (first) { decided_.clear(); left_.interval = settled_ = -1; }
    }
    if (first) { rules_.reset(); laneEnd_.assign(lanes_.size(), -1.); pushed_ = 0; ++generation_; for (auto& c : cache_) c.what = {}; cleanOf_.fill(-1); figuresOf_ = -1; decision_ = {}; confirmed_ = true; }
    auto* to = pictures_[size_t(pushed_ % kPictures)].Get();
    gpu_.states().transition(list, to, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(to, picture);
    gpu_.states().transition(list, to, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    gpu_.begin(list);
    if (!eye_.measure(list, to, desc_.width, desc_.height, desc_.hdr, first)) return false;
    ++pushed_; pushedNow_ = true; tell();
    return true;
}

void AreaFg::submitted(ID3D12Fence* fence, uint64_t value)
{
    if (!pushedNow_ && !preparedNow_) return;
    { std::lock_guard lock(mutex_); measuring_ += pushedNow_; jobs_.push_back({ fence, value, pushedNow_, preparedNow_ ? decision_.interval : -1, lookedNow_, finishedNow_ }); }
    pushedNow_ = preparedNow_ = false; lookedNow_ = 0; finishedNow_ = false;
    wake_.notify_one();
}

bool AreaFg::prepare(AreaFgList& list, const std::vector<double>& times, bool check)
{
    const int64_t m = interval();
    if (m < 0) return false;
    {
        std::unique_lock lock(mutex_);
        if (!wait(lock, [&] { return !decided_.empty() && decided_.back().interval >= m; }, &spent_.decision)) { log::error("area-fg", std::format("interval {} was not decided", m)); return false; }
        while (!decided_.empty() && decided_.front().interval < m) decided_.pop_front();
        if (decided_.empty() || decided_.front().interval != m) return false;
        decision_ = std::move(decided_.front()); decided_.pop_front();
    }
    confirmed_ = false; preparedNow_ = true;
    return upload(list) && (!check || look(list, times));
}

bool AreaFg::confirm(ID3D12GraphicsCommandList* list)
{
    {
        std::unique_lock lock(mutex_);
        if (!wait(lock, [&] { return settled_ >= decision_.interval; }, &spent_.check)) { log::error("area-fg", std::format("interval {} was not checked", decision_.interval)); return false; }
        confirmed_ = true;
        if (left_.interval != decision_.interval) return true;
        decision_ = std::move(left_); left_.interval = -1;
    }
    return upload(list);
}

bool AreaFg::upload(ID3D12GraphicsCommandList* list)
{
    auto* upload = upload_[size_t(uploads_++ % upload_.size())].Get(); uint8_t* map = nullptr;
    if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&map)))) return false;
    auto put = [&](ID3D12Resource* t, DXGI_FORMAT f, UINT w, UINT h, UINT pitch, UINT offset, const uint8_t* data) {
        for (UINT y = 0; y < h; ++y) std::memcpy(map + offset + y * pitch, data + y * w, w);
        gpu_.states().transition(list, t, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION to{}, from{}; to.pResource = t; from.pResource = upload; from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint.Offset = offset; from.PlacedFootprint.Footprint = { f, w, h, 1, pitch };
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    };
    put(classes_.Get(), DXGI_FORMAT_R8_UINT, 960, 540, 1024, 0, decision_.figures.data());
    if (decision_.clean) put(beside_.Get(), DXGI_FORMAT_R8_UNORM, 240, 135, 256, kUploadBeside, decision_.beside.data());
    for (UINT i = 0; const auto& [n, hole] : decision_.holes) put(holes_[size_t(n % 5)].Get(), DXGI_FORMAT_R8_UNORM, 480, 270, 512, kUploadHoles + 512 * 270 * i++, hole.data());
    if (!decision_.check.empty()) put(marks_.Get(), DXGI_FORMAT_R8_UINT, 480, 270, 512, kUploadMarks, decision_.check.data());
    // After the check some figures keep the original. What was made of the others stays good, unless one of them
    // now reaches where another one was.
    const auto& c = decision_.figures; const bool made = figuresOf_ == decision_.interval;
    bool same = made; for (size_t i = 0; same && i < c.size(); i += 960) { uint8_t other = 0; for (size_t x = i; x < i + 960; ++x) other |= uint8_t(c[x] > 1 && c[x] != spread_[x]); same = !other; }
    if (hasFigures() && !same) {
        spread_ = around(c); put(around_.Get(), DXGI_FORMAT_R8_UINT, 960, 540, 1024, kUploadAround, spread_.data());
        if (made) { figuresOf_ = -1; for (auto& e : cache_) if (!e.what.gap) e.what = {}; }
    }
    upload->Unmap(0, nullptr);
    return true;
}

// The figures filled from this interval on: some of the pictures of every step, early, in the middle and late.
bool AreaFg::look(AreaFgList& list, const std::vector<double>& times)
{
    const int64_t m = decision_.interval; std::array<std::vector<Route>, 3> ways; size_t rounds = 0, first = 0; uint32_t gaps = 0;
    const auto own = routes(times); while (first < times.size() && times[first] <= 0) ++first;
    for (const uint8_t v : decision_.check) gaps |= 1u << v;
    for (int gap = 1; gap <= 3; ++gap) {
        if (!(gaps >> gap & 1)) continue;
        auto& w = ways[size_t(gap - 1)];
        // Of a longer step the source pictures in it (everything else is made from them), of one of two often its quarters too.
        if (gap == 2 && inStep(2, 1).count == 4) w = { { 4, 1 }, { 4, 2 }, { 4, 3 } };
        else for (int i = 1; i < gap; ++i) w.push_back({ gap, i });
        if (gap == 1) for (const double wanted : { .2, .5, .8 }) {
            size_t best = first; for (size_t i = first; i < times.size(); ++i) if (std::fabs(times[i] - wanted) < std::fabs(times[best] - wanted) - 1e-6) best = i;
            if (best < times.size() && std::find(w.begin(), w.end(), own[best]) == w.end()) w.push_back(own[best]);
        }
        rounds = std::max(rounds, w.size());
    }
    // Every picture of this interval's own pair in order: DLSS leaves a pair with its last one.
    if ((gaps >> 1 & 1) && first < times.size() && !at(list, 1, false, own, first, times.size())) return false;
    // VFG does most of its work anew for every change of the pair.
    if (desc_.vfg) for (int gap = 1; gap <= 3; ++gap) for (const auto& way : ways[size_t(gap - 1)]) if (uint64_t key = 0; !between(list, { m, false, gap, way }, key)) return false;
    for (size_t round = 0; round < rounds; ++round) {
        uint32_t there = 0;
        for (int gap = 1; gap <= 3; ++gap) {
            if (round >= ways[size_t(gap - 1)].size()) continue;
            uint64_t key = 0; auto* made = between(list, { m, false, gap, ways[size_t(gap - 1)][round] }, key);
            if (!made) return false;
            gpu_.begin(list);
            const uint32_t shrunk[6] = { 480, 270, desc_.width, desc_.height, 1, desc_.hdr ? 1u : 0u };
            if (!gpu_.dispatch(list, { shrink_.Get(), { made }, { middle_[size_t(gap - 1)].Get(), middleGray_.Get() }, shrunk, 6, 0, 60, 34 })) return false;
            there |= 1u << gap;
        }
        struct { uint32_t around, gaps; float limit; } c{ decision_.around, there, 22 };
        if (!gpu_.dispatch(list, { spot_.Get(), { middle_[0].Get(), middle_[1].Get(), middle_[2].Get(), marks_.Get(), eye_.colour(m - 2), eye_.colour(m - 1), eye_.colour(m),
                eye_.colour(m + 1), eye_.colour(m + 2), eye_.colour(m + 3) }, { spots_[round].Get() }, &c, 3, 0, 60, 34 })) return false;
    }
    // The finished picture shortly before the next one: there parts that do not fit together show most.
    if (first < times.size() && decision_.used[0] != 960u * 540u) {
        const size_t last = std::min(times.size(), first + ahead(own)) - 1; Parts p;
        for (size_t i = first; i <= last; ++i) if (!parts(list, own, i, p)) return false;
        if (!draw(list, p, finished_.Get())) return false;
        const uint32_t shrunk[6] = { 480, 270, desc_.width, desc_.height, 1, desc_.hdr ? 1u : 0u };
        struct { uint32_t around, gaps; float limit; } c{ decision_.around, 2, 22 };
        if (!gpu_.dispatch(list, { shrink_.Get(), { finished_.Get() }, { middle_[0].Get(), middleGray_.Get() }, shrunk, 6, 0, 60, 34 }) ||
            !gpu_.dispatch(list, { spotFinished_.Get(), { middle_[0].Get(), middle_[0].Get(), middle_[0].Get(), classes_.Get(), eye_.colour(m - 2), eye_.colour(m - 1), eye_.colour(m),
                eye_.colour(m + 1), eye_.colour(m + 2), eye_.colour(m + 3) }, { spots_[rounds].Get() }, &c, 3, 0, 60, 34 })) return false;
        ++rounds; finishedNow_ = true;
    }
    if (!rounds) return true;
    auto* back = spotsBack_[size_t(m % 2)].Get();
    for (size_t round = 0; round < rounds; ++round) gpu_.states().queueTransition(list, spots_[round].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE);
    gpu_.states().flushBarriers(list);
    for (size_t round = 0; round < rounds; ++round) {
        D3D12_TEXTURE_COPY_LOCATION to{}, from{}; to.pResource = back; to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint = { UINT64(round) * 512 * 270, { DXGI_FORMAT_R8_UINT, 480, 270, 1, 512 } }; from.pResource = spots_[round].Get();
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    lookedNow_ = int(rounds);
    return true;
}

// The picture without the figures that keep the original.
ID3D12Resource* AreaFg::cleaned(ID3D12GraphicsCommandList* list, int64_t n)
{
    auto* out = clean_[size_t(n % 3)].Get();
    if (cleanOf_[size_t(n % 3)] == n) return out;
    const int64_t m = decision_.interval;                        // n is m or m + 1
    auto jump = [&](int64_t interval) { return decision_.jump[size_t(interval - m + 2)]; };
    const bool before = n >= 1 && !jump(n - 1), after = !jump(n), before2 = before && n >= 2 && !jump(n - 2);
    auto hole = [&](int64_t k) { return holes_[size_t(std::max<int64_t>(k, 0) % 5)].Get(); };
    auto picture = [&](int64_t k) { return original(std::max<int64_t>(k, 0)); };
    gpu_.begin(list); bool ok = true;
    auto fill = [&](ID3D12PipelineState* state, ID3D12Resource* target, UINT w, UINT h, ID3D12Resource* filled) {
        const uint32_t c[5] = { w, h, before, after, before2 };
        ok = ok && gpu_.dispatch(list, { state, { picture(n), picture(n - 1), picture(n + 1), picture(n - 2), hole(n), hole(n - 1), hole(n + 1), hole(n - 2), filled }, { target }, c, 5, 0, (w + 7) / 8, (h + 7) / 8 });
    };
    fill(cleanSmall_.Get(), down_[0].Get(), 960, 540, beside_.Get());
    std::vector<std::pair<UINT, UINT>> sizes{ { 960u, 540u } };
    for (size_t i = 1; i < down_.size(); ++i) {
        const auto [w, h] = sizes.emplace_back((sizes.back().first + 1) / 2, (sizes.back().second + 1) / 2); const uint32_t c[2] = { w, h };
        ok = ok && gpu_.dispatch(list, { fillDown_.Get(), { down_[i - 1].Get(), down_[i - 1].Get() }, { down_[i].Get() }, c, 2, 0, (w + 7) / 8, (h + 7) / 8 });
    }
    for (size_t i = up_.size(); i-- > 0;) {
        const auto [w, h] = sizes[i]; const uint32_t c[2] = { w, h };
        ok = ok && gpu_.dispatch(list, { fillUp_.Get(), { down_[i].Get(), i + 1 < up_.size() ? up_[i + 1].Get() : down_[i + 1].Get() }, { up_[i].Get() }, c, 2, 0, (w + 7) / 8, (h + 7) / 8 });
    }
    fill(cleanFull_.Get(), out, desc_.width, desc_.height, up_[0].Get());
    cleanOf_[size_t(n % 3)] = ok ? n : -1;
    return ok ? out : nullptr;
}

bool AreaFg::generate(AreaFgList& list, ID3D12Resource* a, uint64_t ka, ID3D12Resource* b, uint64_t kb, double end, unsigned count, unsigned index, ID3D12Resource* out)
{
    // Going on from the picture an instance has reached is a third cheaper than switching it. So:
    // one that fits, else for the figures the one that had them before, else one whose rhythm has ended,
    // else the one that is wanted again last.
    const double now = double(decision_.interval);
    size_t best = 0; double bestScore = -1;
    for (size_t i = 0; i < lanes_.size(); ++i) {
        const int fit = lanes_[i]->fits(ka, kb);
        const bool before = ka == figuresKey_[0] && figuresBefore_ && lanes_[i]->last() == figuresBefore_;
        const double score = fit ? 4e9 + fit : before ? 3e9 : laneEnd_[i] < now - 1e-6 ? 2e9 - laneEnd_[i] : laneEnd_[i] - now;
        if (score > bestScore) { best = i; bestScore = score; }
    }
    laneEnd_[best] = end;
    return lanes_[best]->between(list, gpu_, a, ka, b, kb, count, index, out);
}

ID3D12Resource* AreaFg::between(AreaFgList& list, const Between& what, uint64_t& key)
{
    const auto& w = what.way;
    if (!w.fine && w.index % w.count == 0) {
        if (!what.gap) { const size_t end = w.index ? 1 : 0; key = figuresKey_[end]; return figures_[end].Get(); }
        const int64_t n = what.a + (w.index ? what.gap : 0); key = keyOf(n, what.clean); return source(list, n, what.clean);
    }
    for (auto& c : cache_) if (c.what == what) { c.used = ++clock_; key = c.key; return c.texture.Get(); }
    uint64_t ka = 0, kb = 0;
    auto end = [&](int count, int index, uint64_t& k) { return between(list, { what.a, what.clean, what.gap, { count, index } }, k); };
    auto* a = w.fine ? end(w.count, w.index, ka) : end(1, 0, ka);
    auto* b = w.fine ? end(w.count, w.index + 1, kb) : end(1, 1, kb);
    if (!a || !b) return nullptr;
    // Never one of the two ends, they were just used, none that waits to be drawn, no place of a figure that is
    // needed for a later interval.
    auto waits = [&](const Cached& c) { return (c.what.gap > 1 && c.what.a + c.what.gap > decision_.interval && (c.what.gap > 2 || c.what.way == inStep(2, 1))) || (gathering_ && std::find(gathering_->from.begin(), gathering_->from.end(), c.texture.Get()) != gathering_->from.end()); };
    Cached* oldest = nullptr;
    for (auto& c : cache_) if (!waits(c) && (!oldest || c.used < oldest->used)) oldest = &c;
    if (!oldest) return nullptr;
    oldest->what = {};
    if (!generate(list, a, ka, b, kb, double(what.a) + std::max(what.gap, 1) * (w.fine ? double(w.index + 1) / w.count : 1.), unsigned((w.fine ? w.fine : w.count) - 1), unsigned(w.fine ? w.fineIndex : w.index), oldest->texture.Get())) return nullptr;
    oldest->what = what; oldest->used = ++clock_; key = oldest->key = (uint64_t(1) << 62) + nextKey_++;
    return oldest->texture.Get();
}

ID3D12Resource* AreaFg::at(AreaFgList& list, int gap, bool clean, const std::vector<Route>& ways, size_t i, size_t ahead)
{
    uint64_t key = 0; const size_t end = std::min(ways.size(), i + ahead);
    auto what = [&](size_t j) { return Between{ decision_.interval, clean, gap, ways[j] }; };
    if (std::none_of(cache_.begin(), cache_.end(), [&](const Cached& c) { return c.what == what(i); })) {
        // The first rounds together, then the second ones: fewer switches between pairs.
        for (size_t j = i; j < end; ++j) { auto w = what(j); const bool fine = w.way.fine != 0; w.way.fine = w.way.fineIndex = 0;
            if (!between(list, w, key)) return nullptr;
            if (fine) { ++w.way.index; if (!between(list, w, key)) return nullptr; } }
        for (size_t j = i; j < end; ++j) if (!between(list, what(j), key)) return nullptr;
    }
    return between(list, what(i), key);
}

bool AreaFg::hasFigures() const
{
    for (size_t c = 2; c < 7; ++c) if (decision_.used[c] && decision_.interval >= kAreaFgRhythms[c].place) return true;
    return false;
}

bool AreaFg::figures(AreaFgList& list)
{
    const int64_t m = decision_.interval;
    if (figuresOf_ == m) return true;
    std::array<std::array<ID3D12Resource*, 7>, 2> from; for (auto& f : from) f.fill(original(m));
    for (size_t c = 2; c < 7; ++c) {
        const auto r = kAreaFgRhythms[c]; uint64_t key = 0;
        if (!decision_.used[c] || m < r.place) continue;
        auto place = [&](int p) { return between(list, { m - r.place, false, r.gap, inStep(r.gap, p) }, key); };
        // The one for the interval after this too, as long as an instance is on this pair.
        for (int p = r.place; p < r.gap; ++p) if (!place(p)) return false;
        if (!(from[0][c] = place(r.place)) || !(from[1][c] = place(r.place + 1))) return false;
    }
    gpu_.begin(list);
    const uint32_t constants[3] = { desc_.width, desc_.height, 0 };
    for (size_t e = 0; e < 2; ++e) {
        const auto& f = from[e];
        if (!gpu_.dispatch(list, { mix_.Get(), { f[0], f[1], f[2], f[3], f[4], f[5], f[6], around_.Get(), f[0], share_.Get() }, { figures_[e].Get() },
                constants, 3, 0, (desc_.width + 7) / 8, (desc_.height + 7) / 8 })) return false;
    }
    figuresBefore_ = figuresKey_[1]; figuresOf_ = m;
    for (auto& k : figuresKey_) k = (uint64_t(1) << 62) + nextKey_++;
    return true;
}

bool AreaFg::plain(ID3D12GraphicsCommandList* list, ID3D12Resource* target)
{
    if (decision_.interval < 0) return false;
    auto* from = original(decision_.interval);
    gpu_.states().transition(list, from, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(target, from);
    gpu_.states().transition(list, from, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return true;
}

// As many pictures ahead as the store holds for every kind, beside the first rounds and up to eight
// places of figures that are kept for the next intervals.
size_t AreaFg::ahead(const std::vector<Route>& ways) const
{
    const size_t each = (cache_.size() - 8) / std::max<size_t>(kinds(), 1); size_t first = 0;
    for (const auto& w : ways) if (w.fine) first = size_t(w.count) - 1;
    return each > first ? each - first : 1;
}

bool AreaFg::compose(AreaFgList& list, const std::vector<double>& times, size_t i, ID3D12Resource* target)
{
    const int64_t m = decision_.interval;
    if (m < 0 || i >= times.size() || (times[i] > 0 && !confirmed_ && !confirm(list))) return false;
    Parts p;
    return parts(list, routes(times), i, p) && draw(list, p, target);
}

bool AreaFg::parts(AreaFgList& list, const std::vector<Route>& ways, size_t i, Parts& out)
{
    const int64_t m = decision_.interval; const size_t ahead = this->ahead(ways);
    auto& from = out.from; from.fill(original(m)); out.clean = nullptr;
    gathering_ = &out;
    struct Done { const Parts*& p; ~Done() { p = nullptr; } } done{ gathering_ };
    if (hasFigures()) {
        if (!figures(list)) return false;
        auto* p = at(list, 0, false, ways, i, ahead); if (!p) return false;
        for (size_t c = 2; c < 7; ++c) from[c] = p;
    }
    if (decision_.used[1] && !(from[1] = at(list, 1, false, ways, i, ahead))) return false;
    // What slides past a figure that stays: the better one of two.
    if (decision_.clean && from[1] != original(m) && from[1] != original(m + 1) && !(out.clean = at(list, 1, true, ways, i, ahead))) return false;
    return true;
}

bool AreaFg::draw(ID3D12GraphicsCommandList* list, const Parts& p, ID3D12Resource* target)
{
    const int64_t m = decision_.interval; const auto& from = p.from; auto* clean = p.clean;
    if (clean) {
        gpu_.begin(list);
        if (!gpu_.dispatch(list, { strayFirst_.Get(), { original(m), from[1], clean }, { stray_[0].Get() }, nullptr, 0, 0, 120, 68 }) ||
            !gpu_.dispatch(list, { strayAcross_.Get(), { original(m), from[1], clean, stray_[0].Get() }, { stray_[1].Get() }, nullptr, 0, 0, 120, 68 }) ||
            !gpu_.dispatch(list, { strayDown_.Get(), { original(m), from[1], clean, stray_[1].Get(), beside_.Get() }, { share_.Get() }, nullptr, 0, 0, 120, 68 })) return false;
    }
    gpu_.begin(list);
    const uint32_t constants[3] = { desc_.width, desc_.height, clean != nullptr };
    return gpu_.dispatch(list, { mix_.Get(), { from[0], from[1], from[2], from[3], from[4], from[5], from[6], classes_.Get(), clean ? clean : from[0], share_.Get() }, { target },
        constants, 3, 0, (desc_.width + 7) / 8, (desc_.height + 7) / 8 });
}

} // namespace veyra::pipeline
