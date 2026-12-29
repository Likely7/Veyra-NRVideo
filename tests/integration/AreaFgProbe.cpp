// Diagnostics of the area frame generation (src/pipeline/AreaFg*):
//   veyra_area_fg_probe lanes <film> <width> <height> <lanes>   several DLSS instances in one process
//   veyra_area_fg_probe eye <film> <model> <out>                what is measured of every picture (<out>-answer.raw, ...)
//                                                               and decided (<out>-areas.raw, <out>-figures.raw)
//   veyra_area_fg_probe film <film> <model> <out.h264> <multiplier> [height] [fps]   the finished film
#include "../../src/pipeline/AreaFg.h"
#include "veyra/RuntimePaths.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/ngx/NgxCoreHost.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace veyra;
using pipeline::AreaFgGpu;
using pipeline::AreaFgDlss;
using pipeline::AreaFgList;
using Microsoft::WRL::ComPtr;

struct Lane : AreaFgDlss { void forget() { first_ = last_ = 0; } };   // the next pair is prepared anew

struct Film {                       // RGBA pictures of a film, through ffmpeg
    unsigned w, h; FILE* pipe = nullptr; std::vector<uint8_t> data;
    Film(const std::string& path, unsigned w_, unsigned h_) : w(w_), h(h_), data(size_t(w_) * h_ * 4) {
        pipe = _popen(("ffmpeg -v error -i \"" + path + "\" -vf scale=" + std::to_string(w) + ":" + std::to_string(h) +
            ":flags=bicubic,format=rgba -fps_mode passthrough -f rawvideo -").c_str(), "rb");
    }
    ~Film() { if (pipe) _pclose(pipe); }
    bool next() { return pipe && fread(data.data(), 1, data.size(), pipe) == data.size(); }
};

struct Host {
    gfx::D3D12DeviceContext ctx; gfx::CommandSlotRing ring; ngx::NgxCoreHost core; AreaFgGpu gpu;
    ComPtr<ID3D12Resource> upload, readback; UINT pitch = 0; unsigned w = 0, h = 0;
    uint32_t slot = 0;
    bool open(unsigned width, unsigned height, bool ngxCore) {
        w = width; h = height; pitch = (w * 4 + 255) & ~255u;
        Status st = Status::Ok; gfx::DeviceContextDesc d{}; d.enableDebugLayer = GetEnvironmentVariableW(L"VEYRA_AREAFG_DEBUG", nullptr, 0) > 0;
        if (!ctx.initialize(d, st) || !ring.initialize(ctx.device(), ctx.directQueue(), ctx.fence(), ctx.fenceEvent(), 4, st) || !gpu.create(ctx.device())) return false;
        upload = gpu.buffer(uint64_t(pitch) * h, D3D12_HEAP_TYPE_UPLOAD); readback = gpu.buffer(uint64_t(pitch) * h, D3D12_HEAP_TYPE_READBACK);
        if (!ngxCore) return upload && readback;
        const auto runtime = runtime::localRuntimeDirectory();
        std::ifstream f(runtime / ".." / "config" / "ngx-local.json"); const std::string text((std::istreambuf_iterator<char>(f)), {});
        auto value = [&](const char* key) { auto p = text.find(key); p = text.find(':', p); p = text.find('"', p) + 1; return text.substr(p, text.find('"', p) - p); };
        return core.initialize(ctx.device(), runtime.wstring(), value("ngxProjectId").c_str(), value("engineVersion").c_str(), st);
    }
    ~Host() { ring.waitIdle(); }
    bool run(const std::function<bool(ID3D12GraphicsCommandList*)>& f, bool wait = true) {
        Status st = Status::Ok; auto* list = ring.acquireNext(slot, st);
        return list && f(list) && ring.submitAndSignal(slot) && (!wait || ring.waitIdle());
    }
    bool put(const std::vector<uint8_t>& p, ID3D12Resource* t) {
        uint8_t* m = nullptr; if (FAILED(upload->Map(0, nullptr, reinterpret_cast<void**>(&m)))) return false;
        for (unsigned y = 0; y < h; ++y) std::memcpy(m + size_t(y) * pitch, p.data() + size_t(y) * w * 4, w * 4);
        upload->Unmap(0, nullptr);
        return run([&](auto* list) {
            gpu.states().transition(list, t, D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION a{}, b{}; a.pResource = t; b.pResource = upload.Get(); b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            b.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch }; list->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); return true; });
    }
    std::vector<uint8_t> get(ID3D12Resource* t) {
        std::vector<uint8_t> r(size_t(w) * h * 4);
        run([&](auto* list) {
            gpu.states().transition(list, t, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION a{}, b{}; b.pResource = t; a.pResource = readback.Get(); a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            a.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, w, h, 1, pitch }; list->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr); return true; });
        uint8_t* m = nullptr; if (FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(&m)))) return {};
        for (unsigned y = 0; y < h; ++y) std::memcpy(r.data() + size_t(y) * w * 4, m + size_t(y) * pitch, w * 4);
        readback->Unmap(0, nullptr); return r;
    }
    double memory() { uint64_t budget = 0, usage = 0; ctx.videoMemoryInfo(budget, usage); return double(usage) / 1048576; }
    double took() {                 // graphics card time of the last submission: read when its slot comes round again
        for (unsigned i = 0; i < ring.slotCount(); ++i) run([](auto*) { return true; });
        const auto& t = ring.gpuCommandTimesMs(); double m = 0; for (size_t i = t.size() < 4 ? 0 : t.size() - 4; i < t.size(); ++i) m = std::max(m, t[i]); return m; }
};

double difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, unsigned& worst) {
    double s = 0; worst = 0; for (size_t i = 0; i < a.size(); ++i) if (i % 4 != 3) { const unsigned d = unsigned(std::abs(int(a[i]) - int(b[i]))); s += d; worst = std::max(worst, d); } return s / (double(a.size()) * .75);
}

int lanes(const std::string& film, unsigned w, unsigned h, unsigned count) {
    Host o; if (!o.open(w, h, true)) return std::printf("host failed\n"), 1;
    constexpr unsigned kPictures = 10;
    Film f(film, w, h); std::vector<ComPtr<ID3D12Resource>> pics;
    const auto format = DXGI_FORMAT_R8G8B8A8_UNORM;
    auto depth = o.gpu.texture(w, h, DXGI_FORMAT_R32_FLOAT), motion = o.gpu.texture(w, h, DXGI_FORMAT_R16G16_FLOAT), scratch = o.gpu.texture(w, h, format), out = o.gpu.texture(w, h, format);
    for (unsigned i = 0; i < kPictures; ++i) { if (!f.next()) return 1; pics.push_back(o.gpu.texture(w, h, format)); if (!o.put(f.data, pics.back().Get())) return 1; }
    AreaFgDlss::Shared s{ &o.core, depth.Get(), motion.Get(), scratch.Get(), w, h, format, false };
    std::vector<std::unique_ptr<Lane>> l; std::printf("memory before %.0f MB\n", o.memory());
    for (unsigned i = 0; i < count; ++i) {
        l.push_back(std::make_unique<Lane>());
        if (!o.run([&](auto* list) { return l.back()->create(list, s); })) return std::printf("lane %u could not be created\n", i), 1;
        if (!o.run([&](auto* list) { AreaFgList now{list, {}, {}}; return l.back()->between(now, o.gpu, pics[0].Get(), 1, pics[1].Get(), 2, 4, 1, out.Get()); })) return std::printf("lane %u could not run\n", i), 1;
        std::printf("lane %u: memory %.0f MB\n", i, o.memory()); l.back()->forget();
    }
    auto one = [&](unsigned lane, unsigned a, unsigned b, unsigned n, unsigned i) {
        if (!o.run([&](auto* list) { AreaFgList now{list, {}, {}}; return l[lane]->between(now, o.gpu, pics[a].Get(), a + 1, pics[b].Get(), b + 1, n, i, out.Get()); })) std::printf("evaluate failed\n");
        return o.get(out.Get()); };
    // reference: one lane, picture by picture, every index in order
    std::vector<std::vector<uint8_t>> ref; std::vector<double> ms[2];
    for (unsigned k = 0; k + 1 < kPictures; ++k) for (unsigned i = 1; i <= 4; ++i) ref.push_back(one(0, k, k + 1, 4, i));
    unsigned worst; double sum = 0, m = 0; unsigned n = 0;
    auto line = [&](const char* name) { std::printf("%-60s mean difference %.4f, most %.4f\n", name, n ? sum / n : 0., m); sum = m = 0; n = 0; };
    auto add = [&](const std::vector<uint8_t>& x, const std::vector<uint8_t>& y) { const double d = difference(x, y, worst); sum += d; m = std::max(m, d); ++n; };
    for (unsigned k = 1; k + 1 < kPictures; ++k) { l[0]->forget(); for (unsigned i = 1; i <= 4; ++i) add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]); } line("primed for every pair, against running on");
    for (const std::vector<unsigned>& order : std::vector<std::vector<unsigned>>{ { 1, 4 }, { 1, 3 }, { 1, 2, 4 }, { 1, 1 }, { 1, 2, 1 }, { 1, 2, 3, 2 }, { 2 }, { 2, 3 }, { 4, 1 }, { 4, 2 }, { 1, 4, 3 }, { 4, 4 } }) {
        std::string name = "last of"; for (unsigned i : order) name += " " + std::to_string(i);
        for (unsigned k = 0; k + 1 < kPictures; ++k) { l[0]->forget(); std::vector<uint8_t> r; for (unsigned i : order) r = one(0, k, k + 1, 4, i); add(r, ref[4 * k + order.back() - 1]); }
        line(name.c_str());
    }
    if (count > 2) {
        l[0]->forget();
        for (unsigned k = 0; k + 3 < kPictures; ++k) for (unsigned i = 1; i <= 4; ++i) { add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]); one(1 + k % (count - 1), k, k + 2 + k % 2, 4, i); } line("other lanes in between");
        l[0]->forget();
        for (unsigned k = 0; k + 3 < kPictures; ++k) { for (unsigned i = 1; i <= 4; ++i) add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]); for (unsigned i = 1; i <= 4; ++i) one(1 + k % (count - 1), k, k + 2 + k % 2, 4, i); } line("other lanes between the pairs");
    }
    // Going on to the next pair after only a part of the one before, or after another number of places.
    for (const auto& [name, before, places] : std::vector<std::tuple<const char*, unsigned, unsigned>>{
             { "going on after all of 4", 0, 4 }, { "going on after the second of 4 only", 2, 4 }, { "going on after the last of 4 only", 4, 4 },
             { "going on after the only one of 1", 1, 1 }, { "going on after the first of 2", 1, 2 }, { "going on after the last of 5", 5, 5 } }) {
        for (unsigned k = 1; k + 1 < kPictures; ++k) {
            l[0]->forget();
            if (before) one(0, k - 1, k, places, before); else for (unsigned i = 1; i <= places; ++i) one(0, k - 1, k, places, i);
            for (unsigned i = 1; i <= 4; ++i) add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]);
        }
        line(name);
    }
    // The same pair again with another number of places.
    for (const auto& [name, places, index] : std::vector<std::tuple<const char*, unsigned, unsigned>>{
             { "same pair, after the first of 2", 2, 1 }, { "same pair, after the last of 2", 2, 2 }, { "same pair, after the only one of 1", 1, 1 }, { "same pair, after the second of 5", 5, 2 } }) {
        for (unsigned k = 1; k + 1 < kPictures; ++k) for (unsigned i = 1; i <= 4; ++i) { l[0]->forget(); one(0, k, k + 1, places, index); add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]); }
        line(name);
    }
    // Another pair before, finished or not.
    for (const unsigned made : { 4u, 2u }) {
        for (unsigned k = 0; k + 1 < kPictures; ++k) {
            const unsigned other = (k + 4) % (kPictures - 1);
            for (unsigned i = 1; i <= made; ++i) one(0, other, other + 1, 4, i);
            for (unsigned i = 1; i <= 4; ++i) add(one(0, k, k + 1, 4, i), ref[4 * k + i - 1]);
        }
        line(made == 4 ? "after another pair" : "after half of another pair");
    }
    // two pairs in turn: does the one show through in the other?
    {
        struct Step { unsigned a, b, i; }; auto other = o.gpu.texture(w, h, format);
        auto play = [&](const char* name, const std::vector<std::vector<Step>>& lists) {
            l[0]->forget(); double worstOf = 0; std::string which;
            for (const auto& steps : lists) {
                // The last step of a list is looked at, and the first one through a second texture.
                if (!o.run([&](auto* list) { AreaFgList now{list, {}, {}}; for (size_t q = 0; q < steps.size(); ++q) if (!l[0]->between(now, o.gpu, pics[steps[q].a].Get(), steps[q].a + 1, pics[steps[q].b].Get(), steps[q].b + 1, 4, steps[q].i, q ? out.Get() : other.Get())) return false; return true; })) std::printf("evaluate failed\n");
                for (size_t q = 0; q < steps.size(); q += std::max<size_t>(1, steps.size() - 1)) { const auto& t = steps[q]; if (t.b != t.a + 1) continue; const double d = difference(o.get(q ? out.Get() : other.Get()), ref[4 * t.a + t.i - 1], worst); which += " " + std::to_string(d).substr(0, 5); worstOf = std::max(worstOf, d); }
            }
            std::printf("%-60s most %.4f:%s\n", name, worstOf, which.c_str());
        };
        play("in turn, own lists", { { { 1, 2, 1 } }, { { 5, 6, 1 } }, { { 1, 2, 2 } }, { { 5, 6, 2 } }, { { 1, 2, 3 } }, { { 5, 6, 3 } }, { { 1, 2, 4 } }, { { 5, 6, 4 } } });
        play("in turn, two pairs in one list", { { { 1, 2, 1 }, { 5, 6, 1 } }, { { 1, 2, 2 }, { 5, 6, 2 } }, { { 1, 2, 3 }, { 5, 6, 3 } } });
        play("only second pictures, in turn", { { { 1, 2, 2 } }, { { 5, 6, 2 } }, { { 1, 2, 2 } }, { { 5, 6, 2 } } });
        play("all of one pair, then the other", { { { 1, 2, 1 }, { 1, 2, 2 }, { 1, 2, 3 } }, { { 5, 6, 1 }, { 5, 6, 2 }, { 5, 6, 3 } } });
    }
    // time: everything of one pair in one submission, repeated
    for (int mode = 0; mode < 3; ++mode) {
        std::vector<double> t; l[0]->forget();
        for (int r = 0; r < 4; ++r) for (unsigned k = 0; k + 1 < kPictures; ++k) {
            if (mode == 2) l[0]->forget();
            o.run([&](auto* list) { AreaFgList now{list, {}, {}}; for (unsigned i = 1; i <= (mode == 1 ? 1u : 4u); ++i) if (!l[0]->between(now, o.gpu, pics[k].Get(), k + 1, pics[k + 1].Get(), k + 2, 4, i, out.Get())) return false; return true; });
            t.push_back(o.took());
        }
        std::sort(t.begin(), t.end()); std::printf("%s: %.2f ms (middle), %.2f (slow tenth)\n", mode == 0 ? "4 pictures of a pair" : mode == 1 ? "1 picture of a pair" : "4 pictures with priming", t[t.size() / 2], t[t.size() * 9 / 10]);
    }
    l.clear(); return 0;
}

int eye(const std::string& film, const std::string& model, const std::string& out) {
    Host o; if (!o.open(1920, 1080, false)) return std::printf("host failed\n"), 1;
    pipeline::AreaFgEye e; if (!e.create(o.gpu, model)) return std::printf("no model\n"), 1;
    Film f(film, 1920, 1080); auto picture = o.gpu.texture(1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM);
    std::map<std::string, std::ofstream> files; auto save = [&](const char* name, const void* p, size_t bytes) { auto& s = files[name]; if (!s.is_open()) s.open(out + "-" + name + ".raw", std::ios::binary); s.write(static_cast<const char*>(p), std::streamsize(bytes)); };
    pipeline::AreaFgRules rules; pipeline::AreaFgDecision d;
    bool first = true; std::vector<double> ms, cpu; pipeline::AreaFgMeasured m; int64_t pictures = 0;
    auto step = [&] {
        if (!o.put(f.data, picture.Get())) return false;
        if (!o.run([&](auto* list) { o.gpu.begin(list); return e.measure(list, picture.Get(), 1920, 1080, false, first); })) return false;
        e.submitted(1); first = false; ms.push_back(o.took());
        if (!e.take(m)) return false;
        save("gray", m.gray.data(), m.gray.size()); save("rgb", m.rgb.data(), m.rgb.size()); save("search", m.search.data(), m.search.size());
        for (int g = 0; g < 3; ++g) save(("far" + std::to_string(g + 1)).c_str(), m.gone[size_t(g)].data(), m.gone[size_t(g)].size() * 4);
        if (!m.answer.empty()) { save("answer", m.answer.data(), m.answer.size()); save("moves", m.moves.data(), sizeof(m.moves)); }
        const auto t0 = std::chrono::steady_clock::now(); const int64_t decides = m.picture - pipeline::AreaFgRules::kDelay; const bool have = decides >= 0; rules.add(std::move(m)); if (have) rules.decide(decides, d); cpu.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        if (have) { save("areas", d.areas.data(), d.areas.size()); save("figures", d.figures.data(), d.figures.size()); if (d.cut) std::printf("new shot after %lld\n", static_cast<long long>(d.interval)); }
        ++pictures; return true; };
    while (f.next()) if (!step()) return std::printf("failed at picture %lld\n", static_cast<long long>(pictures)), 1;
    for (int i = 0; i < 7; ++i) if (!step()) return 1;          // the last picture stands for the ones after it
    std::sort(cpu.begin(), cpu.end()); std::printf("rules %.1f ms per picture (middle), %.1f (slow tenth)\n", cpu[cpu.size() / 2], cpu[cpu.size() * 9 / 10]);
    std::sort(ms.begin(), ms.end()); std::printf("%lld pictures, graphics card %.2f ms per picture (middle), %.2f (slow tenth), memory %.0f MB\n", static_cast<long long>(pictures), ms[ms.size() / 2], ms[ms.size() * 9 / 10], o.memory());
    return 0;
}

int film(const std::string& in, const std::string& model, const std::string& out, double multiplier, unsigned h, double fps) {
    const unsigned w = h * 16 / 9; Host o; if (!o.open(w, h, true)) return std::printf("host failed\n"), 1;
    pipeline::AreaFg fg; pipeline::AreaFg::Desc d; d.core = &o.core; d.width = w; d.height = h; d.format = DXGI_FORMAT_R8G8B8A8_UNORM; d.model = model; d.most = unsigned(std::ceil(multiplier)); if (const char* v = getenv("AREAFG_LANES")) d.lanes = atoi(v);
    if (!fg.create(o.ctx.device(), d, [&](const auto& f) { return o.run(f); })) return std::printf("could not be created\n"), 1;
    auto picture = o.gpu.texture(w, h, d.format), target = o.gpu.texture(w, h, d.format);
    char command[600]; std::snprintf(command, sizeof command, "ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s %ux%u -r %f -i - -vf scale=out_color_matrix=bt709:out_range=tv,format=yuv420p -c:v libx264 -threads 4 -preset veryfast -crf 12 -bf 0 -colorspace bt709 -color_primaries bt709 -color_trc bt709 \"%s\"", w, h, fps, out.c_str());
    const bool keep = out != "none"; FILE* pipe = keep ? _popen(command, "wb") : nullptr;
    Film f(in, w, h); int64_t n = 0, made = 0; std::vector<double> feed, make, all; bool ok = true, more = true;
    for (int extra = 0; ok; ) {
        if (more && !(more = f.next())) {}
        if (!more && ++extra > pipeline::AreaFg::kDelay) break;
        ok = o.put(f.data, picture.Get()) && o.run([&](auto* list) { o.gpu.states().transition(list, picture.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE); return fg.push(list, picture.Get(), n == 0); });
        fg.submitted(o.ring.fence(), o.ring.lastSignaledValue()); ++n; if (!ok) break;
        feed.push_back(o.took()); double sum = feed.back();
        const int64_t m = fg.interval(); if (m < 0) continue;
        std::vector<double> times; for (int64_t q = made; double(q) / multiplier < double(m + 1) - 1e-6; ++q) times.push_back(std::max(0., double(q) / multiplier - double(m)));
        ok = o.run([&](auto* list) { AreaFgList now{list, {}, {}}; return fg.prepare(now, times, true); }); fg.submitted(o.ring.fence(), o.ring.lastSignaledValue()); sum += o.took();
        for (size_t i = 0; ok && i < times.size(); ++i, ++made) {
            ok = o.run([&](auto* list) { o.gpu.states().transition(list, target.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS); AreaFgList now{list, {}, {}}; return fg.compose(now, times, i, target.Get()); });
            make.push_back(o.took()); sum += make.back();
            if (ok && keep) { const auto p = o.get(target.Get()); fwrite(p.data(), 1, p.size(), pipe); }
        }
        all.push_back(sum);
    }
    if (pipe) _pclose(pipe);
    auto show = [](const char* name, std::vector<double>& v) { if (v.empty()) return; std::sort(v.begin(), v.end()); std::printf("%s: %.2f ms (middle), %.2f (slow tenth), %.2f (most)\n", name, v[v.size() / 2], v[v.size() * 9 / 10], v.back()); };
    show("measuring one picture", feed); show("one finished picture", make); show("everything per source picture", all);
    std::printf("%s: %lld pictures in, %lld out, DLSS ran %llu times (%llu primings), %llu steps given back, rules %.1f ms, memory %.0f MB\n", ok ? "done" : "FAILED", static_cast<long long>(n), static_cast<long long>(made), static_cast<unsigned long long>(fg.generated()), static_cast<unsigned long long>(fg.primings()), static_cast<unsigned long long>(fg.givenBack()), fg.decideMilliseconds(), o.memory());
    return ok ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    if (argc >= 6 && !std::strcmp(argv[1], "lanes")) return lanes(argv[2], unsigned(atoi(argv[3])), unsigned(atoi(argv[4])), unsigned(atoi(argv[5])));
    if (argc >= 5 && !std::strcmp(argv[1], "eye")) return eye(argv[2], argv[3], argv[4]);
    if (argc >= 6 && !std::strcmp(argv[1], "film")) return film(argv[2], argv[3], argv[4], atof(argv[5]), argc > 6 ? unsigned(atoi(argv[6])) : 1080, argc > 7 ? atof(argv[7]) : 120);
    std::printf("usage: see the head of AreaFgProbe.cpp\n"); return 2;
}
