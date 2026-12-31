// SPDX-License-Identifier: GPL-3.0-only
// The rules (RhythmTimes.h) and the stage that applies them (PictureRhythm.h), on the processor only: hardware pictures
// are compared and made by the WARP device. With a video file as argument: its times as they are and evened, one line a
// picture. With "warp" or "card" behind it: compared by that device instead of the processor. With a folder behind it:
// the pictures made for lost ones, and those they were made from, as raw files into it.
#include "../../src/source/RhythmEye.h"
#include "veyra/media/DemuxSession.h"
#include "veyra/source/MediaFileSource.h"
#include "veyra/source/PictureRhythm.h"
#include "veyra/source/RhythmTimes.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include <libavutil/buffer.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

using namespace veyra;
using namespace veyra::source;
using Microsoft::WRL::ComPtr;

static int failures = 0;
static void check(bool ok, const std::string& label)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label.c_str());
    if (!ok) ++failures;
}

struct Shown { double seconds; int film, shot; };                    // a picture of the file: which one of the film it shows
struct Result { int leftOut = 0, own = 0, given = 0, lost = 0, wrong = 0; double shortest = 1e9, longest = 0, off = 0; };   // ms per picture of the film

// The rules alone: repeats are left out, the times are known 8 pictures ahead.
// `drawing`: what the film's picture n shows, for films that hold their drawings.
static Result play(const std::vector<Shown>& file, double fps, const std::function<int(int)>& drawing = [](int n) { return n; }, bool pan = true, double skip = 3)
{
    std::vector<PictureChange> changes{ {} }; std::vector<float> moved{ 0 };
    for (size_t i = 1; i < file.size(); ++i) {
        const int by = drawing(file[i].film) - drawing(file[i - 1].film); const bool cut = file[i].shot != file[i - 1].shot;
        changes.push_back(cut ? PictureChange{ 255, 60, 1 } : by ? PictureChange{ 40, 8, pan ? 0.9f : 0.2f } : PictureChange{ 0.4f, 0.05f, 0 }); moved.push_back(cut ? 0.f : 6.f * float(by));
    }
    Result r; RepeatedPictures repeats; repeats.reset(fps); std::vector<EvenTimes::Picture> kept; std::vector<Shown> what; int64_t out = -1;
    for (size_t i = 0; i < file.size(); ++i) {
        const auto pts = int64_t(std::llround(file[i].seconds * 1e7));
        if (i && i + 1 < file.size() && repeats.surplus(changes[i], changes[i + 1])) { out = pts; ++r.leftOut; continue; }
        EvenTimes::Picture p; p.pts = pts; p.spare = out < 0 ? 0 : pts - out; p.slid = pan && i && file[i].shot == file[i - 1].shot; p.x = moved[i];
        kept.push_back(p); what.push_back(file[i]); out = -1;
    }
    EvenTimes even; even.reset(kept[0].pts); int64_t before = kept[0].pts;
    for (size_t i = 0; i + 8 < kept.size(); ++i) {
        std::vector<EvenTimes::Picture> after(kept.begin() + ptrdiff_t(i) + 1, kept.begin() + ptrdiff_t(i) + 9);
        const int64_t at = even.next(kept[i], after); ++r.given; r.own += at == kept[i + 1].pts;
        r.off = std::max(r.off, std::abs(double(at - kept[i + 1].pts)) / 1e4);
        const int films = what[i + 1].film - what[i].film; r.lost += even.lost(); r.wrong += even.lost() && (even.lost() != films - 1 || what[i + 1].shot != what[i].shot); const double step = double(at - before) / 1e4 / std::max(1, films); before = at;
        if (what[i].seconds < skip || what[i + 1].shot != what[i].shot) continue;
        r.shortest = std::min(r.shortest, step); r.longest = std::max(r.longest, step);
    }
    return r;
}

static std::string text(const Result& r)
{
    char s[200]; std::snprintf(s, sizeof s, " (%d left out, %d of %d at their own time, %.1f..%.1f ms, %.0f ms off)", r.leftOut, r.own, r.given, r.shortest, r.longest, r.off); return s;
}

static void rules()
{
    constexpr double film = 24000 / 1001., video = 30000 / 1001.;
    const auto regular = [](double fps, int count, double grain) { std::vector<Shown> f; for (int i = 0; i < count; ++i) f.push_back({ grain > 0 ? std::round(i / fps / grain) * grain : i / fps, i, i / 131 }); return f; };
    const auto ones = [](int n) { return n; };
    const auto twos = [](int n) { return n / 2; };
    const auto threes = [](int n) { return n / 3; };
    const auto still = [](int n) { return n < 100 ? n : n < 260 ? 100 : n - 160; };
    using Kinds = std::vector<std::pair<const char*, std::function<int(int)>>>;

    // Even films keep every time to the last digit, and every picture.
    for (const double fps : { 12., film, 24., 25., video, 30., 50., 60., 120. })
        for (const double grain : { 0., 0.001 })
            for (const auto& [name, drawing] : Kinds{ { "ones", ones }, { "twos", twos }, { "threes", threes }, { "a still", still } })
                for (const bool pan : { true, false }) {
                    const auto r = play(regular(fps, 600, grain), fps, drawing, pan);
                    if (r.leftOut || r.own != r.given) check(false, std::to_string(fps) + " on " + name + text(r));
                }
    check(!failures, "even films are left alone");
    {   // Files that change their rate or hold single pictures longer.
        std::vector<Shown> changing, held, paused; double a = 0, b = 0, c = 0;
        for (int i = 0; i < 700; ++i) {
            changing.push_back({ a, i, 0 }); held.push_back({ b, i, 0 }); paused.push_back({ c, i, 0 });
            a += 1 / ((i / 100) % 2 ? video : film); b += (i % 37 == 5 ? 5 : 1) / film; c += (i % 60 == 5 ? 14.4 : 1) / film;
        }
        auto r = play(changing, 26.9); check(!r.leftOut && r.own == r.given, "another rate every 100 pictures" + text(r));
        r = play(held, 21.6); check(!r.leftOut && r.own == r.given, "pictures held 5 times as long" + text(r));
        // The same drawings, each once: held for one, two or three pictures of the film.
        std::vector<Shown> once; std::mt19937 dice(3); for (int i = 0, n = 0; i < 600; ++i) { once.push_back({ std::round(n / film * 1000) / 1000, i, i / 40 }); const auto d = dice() % 20; n += d < 3 ? 1 : d < 15 ? 2 : 3; }
        r = play(once, 11); check(!r.leftOut && r.own == r.given, "a file without its repeated pictures" + text(r));
        r = play(paused, 19.5); check(!r.leftOut && r.own == r.given, "pictures held 14 times as long" + text(r));
    }
    {   // Drawings held for one, two or three pictures of the film, by turns, each once, with times that are not exact.
        std::vector<int> at; std::mt19937 dice(9); for (int n = 0; at.size() < 600;) { const int hold = 1 + int(dice() % 3), count = 10 + int(dice() % 20); for (int i = 0; i < count; ++i, n += hold) at.push_back(n); }
        const auto once = [&](const std::function<double(double, size_t)>& time) { std::vector<Shown> f; for (size_t i = 0; i < at.size(); ++i) f.push_back({ time(at[i] / film, i), at[i], 0 }); return f; };
        for (const bool pan : { true, false }) {
            auto r = play(once([](double t, size_t) { return std::ceil(t * 60 - 1e-6) / 60; }), 12, ones, pan); check(!r.leftOut && r.off < 20 && r.shortest > 38 && r.longest < 46, "drawings of different lengths, recorded at 60 a second" + text(r));
            r = play(once([&](double t, size_t) { return t + double(dice() % 3000) / 1e6; }), 12, ones, pan); check(!r.leftOut && r.off < 5, "the same, times up to 3 ms late" + text(r));
            r = play(once([](double t, size_t i) { return t + (i < 300 ? 0 : 0.012); }), 12, ones, pan); check(!r.leftOut && r.off < 15 && r.own > r.given * 4 / 5, "the same, with one joint" + text(r));
        }
        std::vector<Shown> desktop; double t = 0; for (int i = 0; i < 1200; ++i) { desktop.push_back({ t / 60, i, 0 }); t += std::array{ 1, 1, 1, 1, 2, 2, 2, 3, 3, 6, 12 }[dice() % 11]; }
        const auto r = play(desktop, 24); check(!r.leftOut && r.off < 110 && r.own > r.given * 3 / 4, "a recording of something that is no film" + text(r));
    }
    {   // A recording with a rough start, whose first 1.4 seconds are played again and again.
        std::vector<EvenTimes::Picture> all; for (int i = 0; i < 100; ++i) { EvenTimes::Picture p; p.pts = std::llround((i / film + (i < 36 ? i * 3 % 7 * 0.010 : i * 7 % 5 * 0.003)) * 1e7); p.slid = i > 0; p.x = 3; all.push_back(p); }
        EvenTimes even; int own = 0;
        for (int turn = 0; turn < 8; ++turn) { even.reset(all[0].pts); for (size_t i = 0; all[i].pts < 14000000; ++i) { even.next(all[i], std::span(all).subspan(i + 1, std::min<size_t>(8, 2 * (i + 1)))); own += i > 0 && !even.even(); } }
        check(!own, "the start of a recording played again and again: " + std::to_string(own) + " pictures at their own time");
    }
    // 24 pictures a second in a file of 30: every 5th is a repeat, across cuts and whatever the drawings do.
    const auto pulled = [&](int count, bool cuts) { std::vector<Shown> f; for (int i = 0; i < count; ++i) { const int n = i * 4 / 5; f.push_back({ i / video, n, cuts ? n / 71 : 0 }); } return f; };
    for (const auto& [name, drawing] : Kinds{ { "", ones },
            { ", then on twos", [](int n) { return n < 60 ? n : 60 + (n - 60) / 2; } }, { ", on threes", threes }, { ", a still", still },
            { ", on ones, twos and threes", [](int n) { return n / 24 * 6 + (n % 24 < 6 ? 0 : n % 24 < 12 ? 1 + (n % 24 - 6) / 3 : n % 24 < 20 ? 3 + (n % 24 - 12) / 4 : 5); } } })
        for (const bool pan : { true, false }) {
            const auto r = play(pulled(1200, true), video, drawing, pan, 12);
            check(r.leftOut >= 190 && r.shortest > 41 && r.longest < 42.4 && r.off < 45, std::string("24 in 30") + name + (pan ? "" : ", only a part moves") + text(r));
        }
    {   // From one to the other and back.
        std::vector<Shown> f; for (int i = 0, n = 0; i < 1200; ++i) { f.push_back({ i / video, n, 0 }); n += (i / 300) % 2 ? 1 : i % 5 != 4; }
        const auto r = play(f, video); check(r.shortest > 31 && r.longest < 44 && r.off < 50, "24 in 30 and 30 by turns" + text(r));
    }
    // Recordings of the screen: some pictures twice, some not at all, times that jump about.
    std::mt19937 random(7);
    for (const auto& [fps, jitter] : std::vector<std::pair<double, double>>{ { 26.9, 0.005 }, { 30., 0.004 }, { 28., 0.006 }, { 25.5, 0.005 } }) {
        std::vector<Shown> f; std::normal_distribution<double> gap(1 / fps, jitter); std::uniform_real_distribution<double> chance(0, 1);
        for (double t = 0; t < 60; t += std::max(0.008, gap(random)) + (chance(random) < 0.02 ? 0.03 : 0)) f.push_back({ std::round(t * 1000) / 1000, int(t * film), 0 });
        // How much the film's speed on screen strays, as it is and evened.
        RepeatedPictures repeats; repeats.reset(fps); std::vector<EvenTimes::Picture> kept; std::vector<int> what; int64_t out = -1;
        for (size_t i = 0; i < f.size(); ++i) {
            const auto change = [&](size_t j) { return j == 0 ? PictureChange{} : f[j].film == f[j - 1].film ? PictureChange{ 0.5f, 0.1f, 0 } : PictureChange{ 40, 8, 0.9f }; };
            const auto pts = int64_t(std::llround(f[i].seconds * 1e7));
            if (i && i + 1 < f.size() && repeats.surplus(change(i), change(i + 1))) { out = pts; continue; }
            EvenTimes::Picture p; p.pts = pts; p.spare = out < 0 ? 0 : pts - out; p.slid = i > 0; p.x = i ? 6.f * float(f[i].film - f[i - 1].film) : 0; kept.push_back(p); what.push_back(f[i].film); out = -1;
        }
        EvenTimes even; even.reset(kept[0].pts); int64_t last = kept[0].pts; int good = 0, bad = 0, wasBad = 0; double off = 0;
        for (size_t i = 0; i + 8 < kept.size(); ++i) {
            std::vector<EvenTimes::Picture> after(kept.begin() + ptrdiff_t(i) + 1, kept.begin() + ptrdiff_t(i) + 9);
            const int64_t at = even.next(kept[i], after); const double films = what[i + 1] - what[i], step = double(at - last) / 1e7 * film, own = double(kept[i + 1].pts - kept[i].pts) / 1e7 * film;
            ++(std::abs(step - films) < 0.15 * std::max(1., films) ? good : bad); wasBad += std::abs(own - films) >= 0.15 * std::max(1., films); last = at; off = std::max(off, std::abs(double(at - kept[i + 1].pts)) / 1e4);
        }
        check(bad * 15 < wasBad && off < 70, "recorded at " + std::to_string(fps) + ": " + std::to_string(wasBad) + " of " + std::to_string(good + bad) + " steps uneven, evened " + std::to_string(bad) + ", " + std::to_string(off) + " ms off");
    }
    {   // What was lost: only the movement tells, and a pan drawn on twos has lost nothing.
        std::mt19937 dice(21); const auto recorded = [&](const std::function<int(int)>& next, bool cuts) { std::vector<Shown> f; for (int n = 0; n < 900; n = next(n)) f.push_back({ std::round((n / film + double(dice() % 14) / 1000) * 1000) / 1000, n, cuts ? n / 97 : 0 }); return f; };
        const auto some = [](int n) { return n + (n % 50 == 40 ? 2 : n % 50 == 45 ? 3 : 1); }; int gone = 0; for (int n = 120; n < 870; n = some(n)) gone += some(n) - n - 1;
        auto r = play(recorded(some, false), 22); check(r.lost >= gone - 2 && !r.wrong, "lost pictures in a pan: " + std::to_string(r.lost) + ", " + std::to_string(r.wrong) + " of them wrong" + text(r));
        r = play(recorded(some, true), 22); check(r.lost > gone / 2 && !r.wrong, "the same with cuts: " + std::to_string(r.lost) + ", " + std::to_string(r.wrong) + " wrong");
        r = play(recorded(some, false), 22, ones, false); check(!r.lost, "nothing where not everything moves");
        r = play(recorded([](int n) { return n + 2; }, false), 12); check(!r.lost, "nothing in a pan on twos");
        r = play(recorded([](int n) { return n + 1 + (n / 60) % 2; }, false), 16); check(r.lost <= 2, "nothing in a pan on ones and twos by turns: " + std::to_string(r.lost));
    }
    {   // What is a repeat: not a slow change that hardly shows, not a held drawing, but a still picture under a mouse pointer.
        const auto count = [](const std::function<PictureChange(int)>& at, double fps = 24000 / 1001.) { RepeatedPictures r; r.reset(fps); int out = 0; for (int i = 0; i < 200; ++i) out += r.surplus(at(i), at(i + 1)); return out; };
        const PictureChange moving{ 90, 4, 0.9f }, same{ 0.3f, 0.02f, 0 };
        check(count([&](int i) { return i % 5 == 4 ? PictureChange{ 1.2f, 0.2f, 0.1f } : PictureChange{ 2, 0.35f, 0.8f }; }) == 0, "a slow change stays");
        check(count([&](int i) { return i % 2 ? same : moving; }) == 0, "a pan on twos stays");
        check(count([&](int i) { return i % 2 ? PictureChange{ 9, 0.03f, 0.02f } : moving; }) == 0, "a mouth between the steps of a pan on twos stays");
        check(count([&](int i) { return i % 7 == 6 ? same : PictureChange{ 90, 4, 0.4f }; }) == 0, "a drawing held in front of a still background stays");
        check(count([&](int i) { return i == 9 ? same : i == 10 ? PictureChange{ 255, 60, 1 } : moving; }) == 0, "the last picture of a shot stays");
        check(count([&](int i) { return i % 7 == 6 ? same : moving; }) == 28, "a repeat in a pan goes");
        check(count([&](int i) { return i % 7 == 6 ? PictureChange{ 7, 0.02f, 0.01f } : moving; }) == 28, "a repeat under a mouse pointer goes");
        const auto fifth = [&](int from, int to) { return count([&](int i) { if (i >= from && i < to) { PictureChange none; none.known = false; return none; } return i % 5 == 4 ? same : moving; }, 30000 / 1001.); };
        check(fifth(0, 0) > 25 && fifth(101, 104) == fifth(0, 0) && fifth(103, 106) == fifth(0, 0) - 1, "pictures nobody could compare in time change nothing for the others: " + std::to_string(fifth(0, 0)));
    }
    {   // Recordings that stall and catch up: the times never go back.
        bool forward = true; std::mt19937 dice(11);
        for (const double fps : { 8., 12., 15., 24., 30. }) for (int run = 0; run < 40; ++run) {
            std::vector<EvenTimes::Picture> all; double at = 0; int late = 0;
            for (int i = 0; i < 400; ++i) {
                EvenTimes::Picture p; p.pts = std::llround(at * 1000) * 10000; if (!all.empty()) p.pts = std::max(p.pts, all.back().pts + 10000); p.slid = run % 2 == 1; p.x = 6; all.push_back(p);
                if (dice() % 40 == 0) { late = 6; at += 6.5 / fps; } else if (late) { --late; at += 0.002 + 0.001 * double(dice() % 6); } else at += (0.8 + 0.05 * double(dice() % 9)) / fps;
            }
            EvenTimes even; even.reset(0); int64_t last = 0;
            for (size_t i = 0; i + 1 < all.size(); ++i) { const int64_t now = even.next(all[i], std::span(all).subspan(i + 1, std::min<size_t>(8, all.size() - i - 1))); forward = forward && now > last; last = now; }
        }
        check(forward, "times go forward in recordings that stall");
    }
    {   // An unusual rate, which no one of the usual ones replaces: what is told about it does not change with every picture.
        std::vector<EvenTimes::Picture> all; std::mt19937 dice(3); for (int i = 0; i < 600; ++i) { EvenTimes::Picture p; p.pts = std::llround(i / 20. * 1e7 + double(dice() % 200000)); p.slid = i > 0; p.x = 6; all.push_back(p); }
        EvenTimes even; even.reset(all[0].pts); int changes = 0; double told = 0; bool near20 = true;
        for (size_t i = 0; i + 8 < all.size(); ++i) { even.next(all[i], std::span(all).subspan(i + 1, 8)); if (i > 40) { changes += even.fps() != told; near20 = near20 && even.even() && std::abs(even.fps() / 20 - 1) < 0.03; } told = even.fps(); }
        check(near20 && changes < 10, "20 a second: the rate that is told changes " + std::to_string(changes) + " times in 550 pictures");
    }
}

// ---- the stage ----

using rhythm::FramePtr;
constexpr int kW = 640, kH = 360;

// A drawing that slides by 6 points with every picture of the film, another one in every shot.
static uint8_t drawn(int x, int y, const Shown& p)
{
    static const auto dots = [] { std::vector<uint8_t> v(256 * 64); std::mt19937 random(5); for (auto& d : v) d = uint8_t(40 + random() % 60); return v; }();
    const int across = (x + 6 * p.film + 4096) / 8, down = (y + 97 * p.shot) / 8;
    return dots[size_t((down % 64) * 256 + across % 256)];
}

static FramePtr software(const Shown& p, AVPixelFormat format)
{
    FramePtr f(av_frame_alloc()); f->format = format; f->width = kW; f->height = kH;
    if (av_frame_get_buffer(f.get(), 0) < 0) return {};
    const auto* d = av_pix_fmt_desc_get(format); const auto& c = d->comp[d->flags & AV_PIX_FMT_FLAG_RGB ? 1 : 0];
    for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x) {
        uint8_t* at = f->data[c.plane] + y * f->linesize[c.plane] + x * c.step + c.offset; const int v = drawn(x, y, p);
        if (c.depth == 8) *at = uint8_t(v); else { const auto wide = uint16_t((v << (c.depth - 8)) << c.shift); std::memcpy(at, &wide, 2); }
    }
    return f;
}

// A pan as a recording has it: every now and then one or two pictures are missing, and a line of text stays in place.
static bool text(int x, int y) { return y >= 300 && y < 324 && x >= 200 && x < 440 && (x / 6 + y / 6) % 2 == 0; }
static bool besideText(int x, int y) { return y > 280 && y < 344 && x > 180 && x < 460; }
static std::vector<Shown> panned(int count)
{
    std::vector<Shown> f; for (int i = 0; i < count; ++i) if (i < 40 || (i % 25 != 7 && i % 50 != 20 && i % 50 != 21)) f.push_back({ i * 1001 / 24000. + (i * 7 % 5) * 0.003, i, 0 });
    return f;
}
// Smooth, so that points between points can be made, and nowhere the same. `part` 0: brightness, 1 and 2: the two colours.
struct Scene {
    struct Place { int cell; float share; }; std::vector<Place> across, down; int part;
    Scene(int film, int part, int speed = 1) : part(part)
    {
        const auto place = [&](double at) { at /= part ? 26 : 7; const double cell = std::floor(at), t = at - cell; return Place{ int(cell), float(t * t * (3 - 2 * t)) }; };
        for (int x = 0; x < kW; ++x) across.push_back(place(x + 5.4 * film * speed + 1000));
        for (int y = 0; y < kH; ++y) down.push_back(place(y + 1.2 * film * speed + 1000 + 500 * part));
    }
    uint8_t at(int x, int y) const
    {
        if (!part && text(x, y)) return 235;
        static const auto random = [] { std::vector<float> v(256 * 256); std::mt19937 dice(17); for (auto& d : v) d = float(dice() % 1000) / 1000; return v; }();
        const auto [cx, sx] = across[size_t(x)]; const auto [cy, sy] = down[size_t(y)];
        const auto dot = [&](int u, int v) { return random[size_t(((cy + v) & 255) * 256 + ((cx + u) & 255))]; };
        const float v = (1 - sy) * ((1 - sx) * dot(0, 0) + sx * dot(1, 0)) + sy * ((1 - sx) * dot(0, 1) + sx * dot(1, 1));
        return uint8_t(part ? 88.5f + 80 * v : 40.5f + 160 * v);
    }
};

// Pictures the way the hardware decoder gives them.
struct Card {
    struct Surface { AVD3D12VAFrame frame; ComPtr<ID3D12Resource> texture, upload; ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list; };
    ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12Fence> fence; uint64_t value = 0; bool deep = false;    // P010
    std::vector<std::unique_ptr<Surface>> copies;
    bool open(bool real = false)
    {
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> warp; ComPtr<IDXGIAdapter1> first; D3D12_COMMAND_QUEUE_DESC desc{};
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{ DXGI_FORMAT_NV12 };
        return SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) && SUCCEEDED(real ? factory->EnumAdapters1(0, &first) : factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
            SUCCEEDED(D3D12CreateDevice(real ? static_cast<IUnknown*>(first.Get()) : warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))) && SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))) &&
            SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) && (support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D);
    }
    bool has(DXGI_FORMAT format) const { D3D12_FEATURE_DATA_FORMAT_SUPPORT s{ format }; return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &s, sizeof s)) && (s.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D); }
    using Put = std::function<void(int, int, int, unsigned)>;       // plane, row, column, value as it is stored
    FramePtr picture(const Shown& p, int poolSize, bool colours = false)
    {
        const Scene light(p.film, 0), first(p.film, 1), second(p.film, 2); const int up = deep ? 8 : 0;
        return picture(kW, kH, poolSize, colours, [&](const Put& put) {
            for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x) put(0, y, x, unsigned(colours ? light.at(x, y) : drawn(x, y, p)) << up);
            if (colours) for (int y = 0; y < kH / 2; ++y) for (int x = 0; x < kW; ++x) put(1, y, x, unsigned((x % 2 ? second : first).at(x / 2 * 2, y * 2)) << up);
        });
    }
    // One from a software decoder, sent to the card.
    FramePtr sent(const AVFrame& f)
    {
        const auto* d = av_pix_fmt_desc_get(AVPixelFormat(f.format)); deep = d->comp[0].depth > 8;
        auto r = picture(f.width, f.height, 0, true, [&](const Put& put) {
            for (int i = 0; i < 3; ++i) {
                const auto& c = d->comp[i]; const int up = deep ? 16 - c.depth - c.shift : 0;
                for (int y = 0; y < (i ? f.height / 2 : f.height); ++y) for (int x = 0; x < (i ? f.width / 2 : f.width); ++x) {
                    const uint8_t* at = f.data[c.plane] + y * f.linesize[c.plane] + x * c.step + c.offset; uint16_t v = *at; if (deep) std::memcpy(&v, at, 2);
                    put(i ? 1 : 0, y, i ? 2 * x + i - 1 : x, unsigned(v) << up);
                }
            }
        });
        if (r) r->pts = f.pts;
        return r;
    }
    FramePtr picture(int width, int height, int poolSize, bool colours, const std::function<void(const Put&)>& draw)
    {
        auto* s = new Surface{};
        FramePtr f(av_frame_alloc()); f->format = AV_PIX_FMT_D3D12; f->width = width; f->height = height; f->data[0] = reinterpret_cast<uint8_t*>(&s->frame);
        f->buf[0] = av_buffer_create(f->data[0], sizeof s->frame, [](void* own, uint8_t*) { delete static_cast<Surface*>(own); }, s, 0);
        f->hw_frames_ctx = av_buffer_allocz(sizeof(AVHWFramesContext)); reinterpret_cast<AVHWFramesContext*>(f->hw_frames_ctx->data)->initial_pool_size = poolSize;
        D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width = UINT64(width); desc.Height = UINT(height + 8); desc.DepthOrArraySize = 1; desc.MipLevels = 1; desc.Format = deep ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12; desc.SampleDesc.Count = 1;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s->texture)))) return {};
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT both[2]{}; const auto& at = both[0]; UINT64 size = 0; device->GetCopyableFootprints(&desc, 0, 2, 0, both, nullptr, nullptr, &size);
        heap.Type = D3D12_HEAP_TYPE_UPLOAD; D3D12_RESOURCE_DESC buffer{}; buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; buffer.Width = size; buffer.Height = 1; buffer.DepthOrArraySize = 1; buffer.MipLevels = 1; buffer.SampleDesc.Count = 1; buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        void* map = nullptr;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&s->upload))) || FAILED(s->upload->Map(0, nullptr, &map))) return {};
        draw([&](int plane, int y, int x, unsigned v) {
            uint8_t* row = static_cast<uint8_t*>(map) + both[plane].Offset + size_t(y) * both[plane].Footprint.RowPitch;
            if (deep) reinterpret_cast<uint16_t*>(row)[x] = uint16_t(v); else row[x] = uint8_t(v);
        });
        s->upload->Unmap(0, nullptr);
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s->allocator))) || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s->allocator.Get(), nullptr, IID_PPV_ARGS(&s->list)))) return {};
        D3D12_TEXTURE_COPY_LOCATION to{}, from{}; to.pResource = s->texture.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.pResource = s->upload.Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; from.PlacedFootprint = at;
        s->list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        if (colours) { to.SubresourceIndex = 1; from.PlacedFootprint = both[1]; s->list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr); }
        D3D12_RESOURCE_BARRIER back{}; back.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; back.Transition = { s->texture.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON };
        s->list->ResourceBarrier(1, &back); s->list->Close();
        ID3D12CommandList* lists[]{ s->list.Get() }; queue->ExecuteCommandLists(1, lists); queue->Signal(fence.Get(), ++value);
        s->frame.texture = s->texture.Get(); s->frame.sync_ctx.fence = fence.Get(); s->frame.sync_ctx.fence_value = value;
        return f;
    }
    // The other way: a frame that says nothing, with a copy of the picture next to it.
    FramePtr copied(const Shown& p, pipeline::FramePacket& packet, bool colours = false)
    {
        auto f = picture(p, 0, colours); if (!f) return f;
        copies.push_back(std::make_unique<Surface>(*reinterpret_cast<Surface*>(f->data[0])));
        packet.hardwareSurface.texture = copies.back()->texture.Get(); packet.hardwareSurface.waitFence = fence.Get(); packet.hardwareSurface.waitValue = value;
        packet.hardwareSurface.textureWidth = kW; packet.hardwareSurface.textureHeight = kH + 8;
        FramePtr plain(av_frame_alloc()); plain->format = AV_PIX_FMT_D3D11; plain->width = kW; plain->height = kH; plain->buf[0] = av_buffer_alloc(1); plain->data[0] = plain->buf[0]->data;
        return plain;
    }
    void finish() const { while (fence && fence->GetCompletedValue() < value) Sleep(1); }
};

// A file. What it hands out is only valid until the next call, like a decoder's.
struct File {
    std::vector<Shown> pictures; std::function<FramePtr(const Shown&, pipeline::FramePacket&)> make; double fps = 24; SourceReadStatus end = SourceReadStatus::Eos;
    size_t next = 0, arrived = SIZE_MAX; int reads = 0; FramePtr lent;      // arrived: over the network so far
    uint64_t sequence = 0; pipeline::FrameFlags nextFlags = 0;
    SourceReadStatus read(pipeline::FramePacket& out, const AVFrame** frame)
    {
        ++reads; lent.reset(); if (next == pictures.size()) return end; if (next >= arrived) return SourceReadStatus::Waiting;
        out = {}; out.sequence = ++sequence; out.flags = std::exchange(nextFlags, pipeline::FrameFlags{}); out.pts = { std::llround(pictures[next].seconds * 1e6), 1000000 }; out.duration = { std::llround(1e6 / fps), 1000000 };
        lent = make(pictures[next], out); lent->pts = int64_t(next++); *frame = lent.get();
        return SourceReadStatus::Frame;
    }
};

struct Given { double seconds, length; uint64_t sequence; size_t picture; bool same; };     // same: time and length as the file has them
struct Player {
    bool patient = true;                                            // gives the card the time it has when a film is played
    File file; PictureRhythm rhythm; std::vector<Given> given; SourceReadStatus end = SourceReadStatus::Frame;
    std::vector<ID3D12Resource*> surfaces; std::function<void(const AVFrame&, const pipeline::FramePacket&)> look;
    Player(std::vector<Shown> pictures, double fps, std::function<FramePtr(const Shown&)> make) : Player(std::move(pictures), fps, [make](const Shown& p, pipeline::FramePacket&) { return make(p); }) {}
    Player(std::vector<Shown> pictures, double fps, std::function<FramePtr(const Shown&, pipeline::FramePacket&)> make) { file.pictures = std::move(pictures); file.fps = fps; file.make = std::move(make); rhythm.open(fps); rhythm.setEnabled(true); }
    void settle() const { while (patient && !rhythm.settled()) Sleep(1); }
    bool step()
    {
        pipeline::FramePacket p; const AVFrame* f = nullptr; settle();
        end = rhythm.read([&](pipeline::FramePacket& out, const AVFrame** frame) { settle(); return file.read(out, frame); }, p, &f);
        if (end != SourceReadStatus::Frame || !f) return false;
        surfaces.push_back(p.hardwareSurface.texture); if (look) look(*f, p);
        const auto n = size_t(f->pts); const pipeline::Rational own{ std::llround(file.pictures[n].seconds * 1e6), 1000000 }, length{ std::llround(1e6 / file.fps), 1000000 };
        given.push_back({ p.pts.toDouble(), p.duration.toDouble(), p.sequence, n, p.pts.num == own.num && p.pts.den == own.den && p.duration.num == length.num && p.duration.den == length.den });
        return true;
    }
    void all() { while (step()) {} }
};

static FramePtr pan(const Shown& p, AVPixelFormat format, int speed = 1)
{
    FramePtr f(av_frame_alloc()); f->format = format; f->width = kW; f->height = kH; if (av_frame_get_buffer(f.get(), 0) < 0) return {};
    const auto* d = av_pix_fmt_desc_get(format);
    for (int i = 0; i < 3; ++i) {
        const auto& c = d->comp[i]; const int across = i ? 1 << d->log2_chroma_w : 1, down = i ? 1 << d->log2_chroma_h : 1;
        const Scene scene(p.film, i, speed);
        for (int y = 0; y < kH / down; ++y) for (int x = 0; x < kW / across; ++x) {
            uint8_t* at = f->data[c.plane] + y * f->linesize[c.plane] + x * c.step + c.offset; const int v = scene.at(x * across, y * down);
            if (c.depth == 8) *at = uint8_t(v); else { const auto wide = uint16_t((v << (c.depth - 8)) << c.shift); std::memcpy(at, &wide, 2); }
        }
    }
    return f;
}
// How far a picture is from the film's picture n, 0..255: the part of 8x8 points that is furthest off. Around the text
// only the text counts, since what both pictures hide there cannot be known; nor can two corners in a pan aslant.
static double apart(const AVFrame& f, int film)
{
    const auto* d = av_pix_fmt_desc_get(AVPixelFormat(f.format)); double most = 0;
    for (int i = 0; i < 3; ++i) {
        const auto& c = d->comp[i]; const int across = i ? 1 << d->log2_chroma_w : 1, down = i ? 1 << d->log2_chroma_h : 1;
        const Scene scene(film, i);
        for (int y = 0; y + 8 <= kH / down; y += 8) for (int x = 0; x + 8 <= kW / across; x += 8) {
            double sum = 0;
            for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) {
                const uint8_t* at = f.data[c.plane] + (y + v) * f.linesize[c.plane] + (x + u) * c.step + c.offset; uint16_t wide = *at; if (c.depth > 8) std::memcpy(&wide, at, 2);
                const int px = (x + u) * across, py = (y + v) * down; if (besideText(px, py) && (i || !text(px, py))) continue;
                if ((px < 16 && py >= kH - 16) || (px >= kW - 16 && py < 16)) continue;
                sum += std::abs(double(wide >> c.shift) / (1 << (c.depth - 8)) - scene.at(px, py));
            }
            most = std::max(most, sum / 64);
        }
    }
    return most;
}

static FramePtr plain(const Shown& p) { return software(p, AV_PIX_FMT_YUV420P); }

// Where a picture was left out, the one before it lasts until the next one.
static bool bridged(const std::vector<Given>& g)
{
    bool ok = true;
    for (size_t i = 1; i < g.size(); ++i) if (g[i].picture > g[i - 1].picture + 1) ok = ok && std::abs(g[i - 1].seconds + g[i - 1].length - g[i].seconds) < 1e-6;
    return ok;
}

// Every picture once and in order, times forward, sequence without gaps, each length up to the next time.
static bool sound(const std::vector<Given>& g, bool lengths = true)
{
    bool ok = !g.empty();
    for (size_t i = 1; i < g.size(); ++i) {
        ok = ok && g[i].seconds > g[i - 1].seconds && g[i].sequence == g[i - 1].sequence + 1 && g[i].picture > g[i - 1].picture;
        if (lengths && !g[i - 1].same) ok = ok && std::abs(g[i - 1].seconds + g[i - 1].length - g[i].seconds) < 1e-6;
    }
    return ok;
}

static void stage()
{
    constexpr double film = 24000 / 1001., video = 30000 / 1001.;
    const auto regular = [](int count, double fps, double from = 0) { std::vector<Shown> f; for (int i = 0; i < count; ++i) f.push_back({ from + i / fps, i, 0 }); return f; };
    const auto pulled = [&](int count) { std::vector<Shown> f; for (int i = 0; i < count; ++i) f.push_back({ i / video, i * 4 / 5, 0 }); return f; };
    const auto even = [&](const std::vector<Given>& g, double after, double step, double within) {
        int bad = 0; for (size_t i = 1; i < g.size(); ++i) if (g[i - 1].seconds > after && std::abs(g[i].seconds - g[i - 1].seconds - step) > within) ++bad; return bad;
    };
    {
        Player p(regular(80, film), film, plain); p.step(); const int first = p.file.reads; p.step(); const int second = p.file.reads; p.all();
        bool same = p.given.size() == 80; for (const auto& g : p.given) same = same && g.same;
        check(same && sound(p.given) && p.end == SourceReadStatus::Eos && p.rhythm.evenFps() == 0, "an even film passes to the last digit");
        check(first == 1 && second <= 8, "the first picture at once, the second after " + std::to_string(second) + " reads");
        check(!p.step() && p.end == SourceReadStatus::Eos, "the end stays the end");
    }
    std::vector<Given> known;
    {
        Player p(pulled(300), video, plain); double fps = 0; while (p.step()) if (p.rhythm.evenFps() > 0) fps = p.rhythm.evenFps(); known = p.given;
        const int bad = even(p.given, 3, 1 / film, 0.0009);
        check(p.given.size() >= 238 && p.given.size() <= 246 && !bad && sound(p.given) && std::abs(fps - film) < 0.01,
            "24 in 30: " + std::to_string(p.given.size()) + " of 300 pictures, " + std::to_string(bad) + " uneven steps after 3 s, " + std::to_string(fps) + " a second");
    }
    for (const auto format : { AV_PIX_FMT_NV12, AV_PIX_FMT_YUV420P10LE, AV_PIX_FMT_P010LE, AV_PIX_FMT_GBRP, AV_PIX_FMT_YUYV422 }) {
        Player p(pulled(120), video, [format](const Shown& s) { return software(s, format); }); p.all(); bool same = !p.given.empty();
        for (size_t i = 0; i + 12 < p.given.size(); ++i) same = same && p.given[i].picture == known[i].picture && std::abs(p.given[i].seconds - known[i].seconds) < 1e-6;
        check(same, std::string("the same with ") + av_get_pix_fmt_name(format));
    }
    Card card;
    if (!card.open()) std::printf("SKIP hardware pictures: no WARP device with NV12\n");
    else {
        Player p(pulled(80), video, [&](const Shown& s) { return card.picture(s, 0); }); p.all(); bool same = !p.given.empty() && sound(p.given); size_t moved = 0;
        for (size_t i = 0; i + 12 < p.given.size(); ++i) { same = same && p.given[i].picture == known[i].picture && std::abs(p.given[i].seconds - known[i].seconds) < 1e-6; moved += !p.given[i].same; }
        check(same && moved > 15, "the same with hardware pictures");
        Player fixed(pulled(60), video, [&](const Shown& s) { return card.picture(s, 20); }); fixed.all(); bool own = fixed.given.size() == 60; for (const auto& g : fixed.given) own = own && g.same;
        check(own && fixed.file.reads == 61 && fixed.rhythm.leftAlone() && !p.rhythm.leftAlone(), "a decoder with a fixed number of surfaces is left alone");
        const auto copied = [&](const Shown& s, pipeline::FramePacket& packet) { return card.copied(s, packet); };
        Player shared(pulled(60), video, copied); shared.rhythm.setSurfacesReserved(true); shared.all(); same = !shared.given.empty() && sound(shared.given);
        for (size_t i = 0; i + 12 < shared.given.size(); ++i) same = same && shared.given[i].picture == known[i].picture && std::abs(shared.given[i].seconds - known[i].seconds) < 1e-6;
        for (size_t i = 0; i < shared.given.size(); ++i) same = same && shared.surfaces[i] == card.copies[shared.given[i].picture]->texture.Get();
        check(same, "the same with copies next to the frames");
        Player few(pulled(60), video, copied); few.all(); own = few.given.size() == 60; for (const auto& g : few.given) own = own && g.same;
        check(own && few.file.reads == 61, "a short ring of copies is left alone");
        {   // What follows only clones the frame. The copy must live on in it once the decoder and this stage are gone.
            Player last(pulled(60), video, copied); last.rhythm.setSurfacesReserved(true); for (int i = 0; i < 10; ++i) last.step();
            pipeline::FramePacket packet; const AVFrame* f = nullptr; last.rhythm.read([&](pipeline::FramePacket& out, const AVFrame** frame) { return last.file.read(out, frame); }, packet, &f);
            FramePtr clone(f ? av_frame_clone(f) : nullptr); auto* texture = packet.hardwareSurface.texture;
            const auto owners = [&] { texture->AddRef(); return texture->Release(); };
            last.rhythm.close(); const auto with = texture ? owners() : 0; clone.reset(); const auto without = texture ? owners() : 0;
            check(texture && with == without + 1, "a clone of the frame keeps the copy alive");
        }
        fixed.rhythm.close(); p.rhythm.close(); shared.rhythm.close(); card.finish();
        {   // The numbers themselves: a still picture, a pan, a cut, another pan.
            const auto one = rhythm::makeCardEye(), two = rhythm::makeProcessorEye(true); bool alike = true; int slid = 0; double most = 0, off = 0;
            for (int n = 1; n <= 24; ++n) {
                const Shown s{ 0, n < 5 ? 1 : n < 14 ? n : 60 - n, 0 }; const auto a = card.picture(s, 0, true), b = pan(s, AV_PIX_FMT_NV12); rhythm::RhythmEye::Found x, y; uint64_t work = 0;
                alike = alike && one->add(n, *a, rhythm::surfaceOf({}, *a), n == 1, 1, work) && two->add(n, *b, {}, n == 1, 1, work);
                while (!one->failed() && !one->idle()) Sleep(1);
                alike = alike && one->find(n, x) == rhythm::RhythmEye::Answer::Yes && two->find(n, y) == rhythm::RhythmEye::Answer::Yes && x.slide.known == y.slide.known;
                most = std::max({ most, std::abs(double(x.change.most - y.change.most)), std::abs(double(x.change.mean - y.change.mean)), std::abs(double(x.change.share - y.change.share)) });
                if (x.slide.known) { ++slid; off = std::max({ off, std::abs(double(x.slide.y - y.slide.y)), std::abs(double(x.slide.x - y.slide.x)) }); }
            }
            card.finish(); check(alike && slid > 14 && most < 0.1 && off < 0.02, "the graphics card finds what the processor finds: " + std::to_string(slid) + " slides, " + std::to_string(most) + " and " + std::to_string(off) + " apart");
        }
        {   // The card is stuck: nothing waits for it, everything comes as it is and says what to wait for. Then it goes on.
            ComPtr<ID3D12Fence> gate; card.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)); card.queue->Wait(gate.Get(), 1);
            std::vector<FramePtr> alive;                            // the card still has to fill them
            Player stuck(pulled(180), video, [&](const Shown& s) { auto f = card.picture(s, 0); alive.emplace_back(av_frame_clone(f.get())); return f; }); stuck.patient = false; bool waits = true;
            stuck.look = [&](const AVFrame& f, const pipeline::FramePacket&) { const auto* d = reinterpret_cast<const AVD3D12VAFrame*>(f.data[0]); waits = waits && d->texture && d->sync_ctx.fence && d->sync_ctx.fence->GetCompletedValue() < d->sync_ctx.fence_value; };
            while (stuck.given.size() < 40) stuck.step();
            bool own = stuck.given.back().picture == 39; for (const auto& g : stuck.given) own = own && g.same;
            check(own && waits && !stuck.rhythm.leftAlone(), "a stuck graphics card: nothing waits, nothing changes");
            gate->Signal(1); stuck.look = {}; stuck.patient = true; stuck.all();
            check(sound(stuck.given, false) && stuck.given.size() < 165 && !even(stuck.given, 4.5, 1 / film, 0.0009), "it goes on: " + std::to_string(stuck.given.size()) + " of 180 pictures");
            stuck.rhythm.close(); card.finish();
        }
        {   // Switched off, nothing of the film is held any more, though the file goes on.
            std::vector<FramePtr> seen; Player off(pulled(60), video, [&](const Shown& s) { auto f = card.picture(s, 0); seen.emplace_back(av_frame_clone(f.get())); return f; });
            while (off.given.size() < 20) off.step(); const auto held = std::count_if(seen.begin(), seen.end(), [](const FramePtr& f) { return av_buffer_get_ref_count(f->buf[0]) > 1; });
            off.rhythm.setEnabled(false); while (off.given.size() < 40) off.step();
            const auto left = std::count_if(seen.begin(), seen.end(), [](const FramePtr& f) { return av_buffer_get_ref_count(f->buf[0]) > 1; });
            check(held > 8 && held <= PictureRhythm::kHeld + 13 && left <= 1 && off.rhythm.empty(), "switched off it holds nothing: " + std::to_string(held) + " pictures, then " + std::to_string(left)); off.rhythm.close(); card.finish();
        }
    }
    // Pictures that were lost in a pan are put back: all of the film are there again, one step apart.
    struct Filled { int pictures = 0, made = 0, uneven = 0, order = 0; double off = 0; std::string text() const { char t[160]; std::snprintf(t, sizeof t, " (%d pictures, %d made, %d uneven, %d out of order, off by %.1f)", pictures, made, uneven, order, off); return t; } };
    const auto filled = [&](Player& p, const std::vector<Shown>& file, const std::function<double(const AVFrame&, const pipeline::FramePacket&, int)>& off) {
        Filled r; std::vector<std::pair<int, double>> all;
        p.look = [&](const AVFrame& f, const pipeline::FramePacket& packet) {
            const auto n = size_t(f.pts); const double at = packet.pts.toDouble(); int now = int(std::lround((at - (all.empty() ? 0 : all.back().second)) * 24000 / 1001));
            now = all.empty() ? file[n].film : all.back().first + std::max(1, now); r.made += file[n].film != now;
            r.off = std::max(r.off, off(f, packet, now)); all.push_back({ now, at });
        };
        p.all(); r.pictures = int(p.given.size());
        for (size_t i = 1; i < p.given.size(); ++i) {
            r.order += p.given[i].sequence != p.given[i - 1].sequence + 1 || p.given[i].seconds <= p.given[i - 1].seconds || (!p.given[i - 1].same && std::abs(p.given[i - 1].seconds + p.given[i - 1].length - p.given[i].seconds) > 1e-6);
            r.uneven += p.given[i - 1].seconds > 2.5 && i + 12 < p.given.size() && std::abs(p.given[i].seconds - p.given[i - 1].seconds - 1 / film) > 0.0015;
        }
        return r;
    };
    const auto file = panned(200); const int gone = 200 - int(file.size());
    for (const auto format : { AV_PIX_FMT_YUV420P, AV_PIX_FMT_NV12, AV_PIX_FMT_P010LE, AV_PIX_FMT_YUV444P10LE, AV_PIX_FMT_YUYV422 }) {
        Player p(file, 22, [format](const Shown& s) { return pan(s, format); }); const auto r = filled(p, file, [](const AVFrame& f, const pipeline::FramePacket&, int n) { return apart(f, n); });
        check(r.made >= gone - 3 && r.made <= gone && !r.uneven && !r.order && r.off < 6, std::string("lost pictures are put back, ") + av_get_pix_fmt_name(format) + ": " + std::to_string(gone) + " lost" + r.text());
    }
    {   // A quicker pan between black bars: they stay black, and nothing of them comes into the picture. Two points next to them may stay as they were, and
        // two corners cannot be known.
        const auto bar = [](int x) { return x < 80 || x >= kW - 80; };
        Player p(file, 22, [&](const Shown& s) { auto f = pan(s, AV_PIX_FMT_YUV420P, 2); for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x) if (bar(x)) { f->data[0][y * f->linesize[0] + x] = 16; f->data[1][y / 2 * f->linesize[1] + x / 2] = f->data[2][y / 2 * f->linesize[2] + x / 2] = 128; } return f; });
        const auto r = filled(p, file, [&](const AVFrame& f, const pipeline::FramePacket&, int n) {
            const Scene scene(n, 0, 2); double most = 0;
            for (int y = 16; y + 24 <= kH; y += 8) for (int x = 0; x < kW; x += 8) if (y < 264 || y >= 352 || x < 144 || x >= 496) {
                double sum = 0; for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) if (bar(x) || (!bar(x + u - 2) && !bar(x + u + 2))) sum += std::abs(double(f.data[0][(y + v) * f.linesize[0] + x + u]) - (bar(x) ? 16 : scene.at(x + u, y + v)));
                most = std::max(most, sum / 64);
            }
            return most;
        });
        check(r.made >= gone - 3 && r.made <= gone && !r.uneven && !r.order && r.off < 6, "black bars stay out of the pictures that are put back" + r.text());
    }
    {   // Left as it is: half of the picture moves at another speed; and switched off or jumped just before a lost one.
        Player p(file, 22, [](const Shown& s) { auto f = pan(s, AV_PIX_FMT_YUV420P); const Scene other(s.film, 0, -1); for (int y = 0; y < kH; ++y) for (int x = 0; x < kW; ++x) if ((x / 60 + y / 40) % 3 == 0) f->data[0][y * f->linesize[0] + x] = other.at(x, y); return f; });
        p.all(); check(p.given.size() == file.size() && sound(p.given), "nothing is made where parts move in their own way");
        const auto file = panned(110); bool good = true; int least = 1000, most = 0;
        for (int stop = 52; stop < 85; stop += 3) {
            Player q(file, 22, [](const Shown& s) { return pan(s, AV_PIX_FMT_YUV420P); }); while (int(q.given.size()) < stop) q.step(); q.rhythm.setEnabled(false); q.all();
            for (size_t i = 1; i < q.given.size(); ++i) good = good && q.given[i].sequence == q.given[i - 1].sequence + 1 && q.given[i].seconds > q.given[i - 1].seconds;
            good = good && q.given.back().picture + 1 == file.size(); least = std::min(least, int(q.given.size())); most = std::max(most, int(q.given.size()));
            Player j(file, 22, [](const Shown& s) { return pan(s, AV_PIX_FMT_YUV420P); }); while (int(j.given.size()) < stop) j.step(); const auto sequence = j.given.back().sequence;
            j.given.clear(); j.file.next = 30; j.file.nextFlags = uint32_t(pipeline::FrameFlagBits::Seek); j.rhythm.restart({ std::llround(file[30].seconds * 1e6), 1000000 }); j.all();
            good = good && j.given.front().picture == 30 && j.given.front().sequence > sequence && j.given.back().picture + 1 == file.size();
            for (size_t i = 1; i < j.given.size(); ++i) good = good && j.given[i].sequence == j.given[i - 1].sequence + 1 && j.given[i].seconds > j.given[i - 1].seconds;
        }
        check(good && least > int(file.size()) - 1 && most <= 110, "switched off or jumped around lost pictures: " + std::to_string(least) + " to " + std::to_string(most) + " pictures");
    }
    if (card.device) {
        // The film's picture as it came from the card, compared on the processor.
        ComPtr<ID3D12CommandQueue> queue; ComPtr<ID3D12CommandAllocator> allocator; ComPtr<ID3D12GraphicsCommandList> list; ComPtr<ID3D12Fence> fence; D3D12_COMMAND_QUEUE_DESC desc{}; uint64_t value = 0;
        card.device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)); card.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)); card.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
        card.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)); list->Close();
        const auto back = [&](const AVFrame& f, const pipeline::FramePacket& packet, int n) {
            const bool inside = f.format == AV_PIX_FMT_D3D12; const auto* own = reinterpret_cast<const AVD3D12VAFrame*>(f.data[0]); ID3D12Resource* texture = inside ? own->texture : packet.hardwareSurface.texture;
            queue->Wait(inside ? own->sync_ctx.fence : packet.hardwareSurface.waitFence, inside ? own->sync_ctx.fence_value : packet.hardwareSurface.waitValue);
            const auto like = texture->GetDesc(); D3D12_PLACED_SUBRESOURCE_FOOTPRINT at[2]{}; UINT64 size = 0; card.device->GetCopyableFootprints(&like, 0, 2, 0, at, nullptr, nullptr, &size);
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_READBACK; D3D12_RESOURCE_DESC b{}; b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; b.Width = size; b.Height = 1; b.DepthOrArraySize = 1; b.MipLevels = 1; b.SampleDesc.Count = 1; b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            ComPtr<ID3D12Resource> buffer; void* map = nullptr; if (FAILED(card.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buffer)))) return 255.;
            allocator->Reset(); list->Reset(allocator.Get(), nullptr);
            for (UINT i = 0; i < 2; ++i) { D3D12_TEXTURE_COPY_LOCATION to{}, from{}; to.pResource = buffer.Get(); to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint = at[i]; from.pResource = texture; from.SubresourceIndex = i; list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr); }
            list->Close(); ID3D12CommandList* lists[]{ list.Get() }; queue->ExecuteCommandLists(1, lists); queue->Signal(fence.Get(), ++value); while (fence->GetCompletedValue() < value) Sleep(0);
            if (FAILED(buffer->Map(0, nullptr, &map))) return 255.;
            FramePtr copy(av_frame_alloc()); copy->format = card.deep ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12; copy->width = kW; copy->height = kH;
            for (int i = 0; i < 2; ++i) { copy->data[i] = static_cast<uint8_t*>(map) + at[i].Offset; copy->linesize[i] = int(at[i].Footprint.RowPitch); }
            return apart(*copy, n);
        };
        const auto less = panned(100); const int lost = 100 - int(less.size());     // the software device takes its time
        Player p(less, 22, [&](const Shown& s) { return card.picture(s, 0, true); }); auto r = filled(p, less, back);
        check(r.made >= lost - 3 && r.made <= lost && !r.uneven && !r.order && r.off < 6, "lost pictures are put back on the graphics card" + r.text());
        Player shared(less, 22, [&](const Shown& s, pipeline::FramePacket& packet) { return card.copied(s, packet, true); }); shared.rhythm.setSurfacesReserved(true); r = filled(shared, less, back);
        check(r.made >= lost - 3 && r.made <= lost && !r.uneven && !r.order && r.off < 6, "the same with copies next to the frames" + r.text());
        p.rhythm.close(); shared.rhythm.close(); card.finish();
        if (!card.has(DXGI_FORMAT_P010)) std::printf("SKIP 10-bit hardware pictures: no P010\n");
        else {
            card.deep = true; Player ten(less, 22, [&](const Shown& s) { return card.picture(s, 0, true); }); r = filled(ten, less, back);
            check(r.made >= lost - 3 && r.made <= lost && !r.uneven && !r.order && r.off < 6, "the same with 10 bits" + r.text());
            ten.rhythm.close(); card.finish(); card.deep = false;
        }
    }
    {
        Player p(pulled(150), video, plain); p.rhythm.setEnabled(false); p.all(); bool same = p.given.size() == 150; for (const auto& g : p.given) same = same && g.same;
        check(same && p.file.reads == 151, "switched off nothing changes and nothing is read ahead");
    }
    {
        Player p(pulled(300), video, plain); while (p.given.size() < 120) p.step();
        const size_t before = p.file.next; p.rhythm.setEnabled(false); p.all(); bool every = true; size_t out = 0;
        for (size_t i = 1; i < p.given.size(); ++i) { if (p.given[i].picture > before) every = every && p.given[i].picture == p.given[i - 1].picture + 1 && p.given[i].same; else out += p.given[i].picture - p.given[i - 1].picture - 1; }
        check(every && sound(p.given, false) && bridged(p.given) && p.given.back().picture == 299 && out > 20 && out < 32, "switched off while playing: the rest comes as it is");
        Player q(pulled(300), video, plain); q.rhythm.setEnabled(false); while (q.given.size() < 60) q.step(); q.rhythm.setEnabled(true); q.all();
        check(sound(q.given, false) && q.given.size() > 240 && q.given.size() < 270 && !even(q.given, 6, 1 / film, 0.0009) && !q.rhythm.leftAlone(), "switched on while playing");
        Player r(pulled(300), video, plain); int n = 0; do r.rhythm.setEnabled(++n / 7 % 2 == 0); while (r.step());
        check(sound(r.given, false) && r.given.back().picture == 299, "switched to and fro");
    }
    {   // Read faster than the thread compares, and nothing waits for it. A picture may go out before the next one is known: its length is the file's.
        Player p(pulled(300), video, plain); p.rhythm.open(video, true); p.rhythm.setEnabled(true); p.all();
        check(sound(p.given, false) && p.given.back().picture == 299 && !p.rhythm.leftAlone(), "faster than the thread: " + std::to_string(p.given.size()) + " of 300 pictures");
    }
    {   // A jump: the decoder starts before the place that was asked for.
        Player p(pulled(300), video, plain); while (p.given.size() < 50) p.step(); const auto sequence = p.given.back().sequence;
        p.given.clear(); p.file.next = 150; p.file.nextFlags = uint32_t(pipeline::FrameFlagBits::Seek); p.rhythm.restart({ std::llround(p.file.pictures[163].seconds * 1e6), 1000000 }); const int reads = p.file.reads;
        for (int i = 0; i < 14; ++i) p.step(); bool same = p.file.reads == reads + 14; for (const auto& g : p.given) same = same && g.same;
        check(same && p.given.back().picture == 163, "up to the place of a jump nothing is read ahead");
        p.all(); check(sound(p.given) && p.given.front().sequence > sequence && p.given.back().picture == 299, "after a jump");
        p.given.clear(); p.file.next = 0; p.rhythm.restart({ 0, 1 }); p.all(); check(sound(p.given) && p.given.front().picture == 0 && p.given.back().picture == 299, "back to the start after the end");
    }
    {   // Over the network: it stops for a while, comes in lumps, and hardly keeps up at all.
        Player p(pulled(300), video, plain); p.file.arrived = 0; check(!p.step() && p.end == SourceReadStatus::Waiting, "nothing has arrived yet");
        p.file.arrived = 150; p.all(); const bool dry = p.end == SourceReadStatus::Waiting; const size_t before = p.given.back().picture;
        const bool again = !p.step() && p.end == SourceReadStatus::Waiting; p.file.arrived = 300; int most = 0;
        do { const int reads = p.file.reads; if (!p.step()) break; most = std::max(most, p.file.reads - reads); } while (true);
        check(dry && again && before == 148 && sound(p.given, false) && p.given.size() == known.size() && p.given.back().picture == known.back().picture && most <= 8 && p.end == SourceReadStatus::Eos,
            "the network stops: " + std::to_string(before) + " of 149 were out, then at most " + std::to_string(most) + " reads at once");
        for (const size_t lump : { size_t(1), size_t(4), size_t(30) }) {
            Player q(pulled(300), video, plain); int bad = 0; q.file.arrived = 0;
            while (q.end != SourceReadStatus::Eos) { q.step(); if (q.end == SourceReadStatus::Waiting) q.file.arrived += lump; }
            bad = even(q.given, 3, 1 / film, 0.003);
            check(sound(q.given, false) && q.given.size() == known.size() && q.given.back().picture == known.back().picture && bad < 5, std::to_string(lump) + " at a time: " + std::to_string(q.given.size()) + " pictures, " + std::to_string(bad) + " uneven steps");
        }
    }
    {   // Times that step back, a break the source knows about, an error.
        auto f = regular(60, film); const auto g = regular(60, film, 0.5); f.insert(f.end(), g.begin(), g.end());
        Player p(f, film, plain); p.all(); bool same = p.given.size() == 120; for (const auto& x : p.given) same = same && x.same; check(same, "times that step back");
        // Two recordings in one file, the times of the second start at 0 again: evened as well, also after a jump into the first.
        f = pulled(300); const auto again = pulled(300); f.insert(f.end(), again.begin(), again.end());
        Player j(f, video, plain); j.file.next = 150; j.rhythm.restart({ std::llround(f[150].seconds * 1e6), 1000000 }); j.all();
        std::vector<Given> rest; for (const auto& x : j.given) if (x.picture >= 300) rest.push_back(x);
        check(rest.size() < 250 && !even(rest, 3, 1 / film, 0.0009), "a second recording after a jump into the first: " + std::to_string(rest.size()) + " of 300 pictures");
        // Two pictures at the same time, now and then.
        f = pulled(300); for (size_t i = 45; i < f.size(); i += 31) f[i].seconds = f[i - 1].seconds;
        Player t(f, video, plain); t.all(); const int bad = even(t.given, 3, 1 / film, 0.003);
        check(sound(t.given) && t.given.size() < 250 && bad < 5, "two at the same time: " + std::to_string(t.given.size()) + " of 300 pictures, " + std::to_string(bad) + " uneven steps");
        Player q(pulled(200), video, plain); q.file.end = SourceReadStatus::Error; q.all(); check(sound(q.given) && q.given.back().picture == 199 && q.end == SourceReadStatus::Error, "what was read before an error still comes");
        Player r(regular(40, film), film, [](const Shown& s) { return software(s, s.film == 20 ? AV_PIX_FMT_MONOBLACK : AV_PIX_FMT_YUV420P); }); r.all(); same = r.given.size() == 40; for (const auto& x : r.given) same = same && x.same;
        check(same, "a picture that cannot be read passes");
        // Comparing fails once, after more pictures than the thread keeps: a jump makes it work again, without a wait.
        bool broken = true;
        Player s(pulled(300), video, [&](const Shown& x) { auto f = plain(x); if (broken && x.film == 40) { f->data[0] = nullptr; broken = false; } return f; }); s.all();
        check(!broken && sound(s.given, false) && bridged(s.given) && s.given.back().picture == 299 && s.rhythm.leftAlone(), "comparing fails: the rest comes as it is");
        s.given.clear(); s.file.next = 0; const auto start = std::chrono::steady_clock::now(); s.rhythm.restart({ 0, 1 }); s.step(); s.step();
        const bool soon = std::chrono::steady_clock::now() - start < std::chrono::seconds(3); s.all();
        check(soon && sound(s.given) && s.given.size() < 250 && !even(s.given, 3, 1 / film, 0.0009) && !s.rhythm.leftAlone(), "after a jump it works again");
    }
}

// Reads as the player does: a tenth of a second ahead of a clock that stands still while the network buffer fills.
struct Clock {
    std::shared_ptr<media::DemuxSession> session; std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now(); double seconds = 0, waited = 0, most = 0; int late = 0;
    void upTo(double due)
    {
        for (;; Sleep(1)) {
            const auto now = std::chrono::steady_clock::now(); const double by = std::chrono::duration<double>(now - last).count(); last = now;
            if (session && session->holding()) waited += by; else seconds += by;
            if (session) session->setPlaybackPositionUs(int64_t(seconds * 1e6));
            if (due <= seconds + 0.1) return;
        }
    }
};

static void store(const AVFrame& f, const std::filesystem::path& file)
{
    std::ofstream out(file, std::ios::binary); const auto* d = av_pix_fmt_desc_get(AVPixelFormat(f.format));
    for (int i = 0; i < av_pix_fmt_count_planes(AVPixelFormat(f.format)); ++i) for (int y = 0; y < (i == 1 || i == 2 ? AV_CEIL_RSHIFT(f.height, d->log2_chroma_h) : f.height); ++y)
        out.write(reinterpret_cast<const char*>(f.data[i] + y * f.linesize[i]), av_image_get_linesize(AVPixelFormat(f.format), f.width, i));
}

static int list(const wchar_t* path, const std::wstring& how)
{
    const bool player = how == L"player", device = how == L"warp" || how == L"card"; FramePtr previous, sent; int stored = 0;
    Card card; if (device && !card.open(how == L"card")) { std::printf("no such device\n"); return 2; }
    std::vector<std::pair<double, double>> own, evened;
    for (const bool on : { false, true }) {
        MediaFileSource file; SourceOpenDesc desc; desc.path = path; desc.preferHardwareDecode = false; desc.evenRhythm = on && !device; desc.nonBlocking = player;
        if (!file.open(desc)) { std::printf("cannot open the file\n"); return 2; }
        if (!on) std::printf("average %.3f, stated %d/%d\n", file.info().averageFps, file.info().nominalRateNum, file.info().nominalRateDen);
        const auto start = std::chrono::steady_clock::now(); pipeline::FramePacket p; const AVFrame* f = nullptr; auto& out = on ? evened : own;
        Clock clock{ player ? file.sharedSession() : nullptr }; auto status = SourceReadStatus::Frame;
        PictureRhythm rhythm; rhythm.open(file.info().averageFps); rhythm.setEnabled(true); const auto settle = [&] { while (!rhythm.settled()) Sleep(0); };
        const auto next = [&](pipeline::FramePacket& packet, const AVFrame** frame) {
            settle(); const auto r = file.read(packet, frame); if (r != SourceReadStatus::Frame || !*frame) return r;
            sent = card.sent(**frame); *frame = sent.get(); return sent ? r : SourceReadStatus::Error;
        };
        for (;;) {
            if (player) clock.upTo(out.empty() ? 0 : out.back().first / 1000);
            if (device && on) { settle(); status = rhythm.read(next, p, &f); } else status = file.read(p, &f);
            if (player && status == SourceReadStatus::Waiting) continue;
            if (status != SourceReadStatus::Frame) break;
            if (out.empty()) clock.seconds = p.pts.toDouble(); else if (const double by = clock.seconds - p.pts.toDouble(); by > 0) { ++clock.late; clock.most = std::max(clock.most, by); }
            if (on && !how.empty() && !player && !device) {
                if (previous && previous->pts == f->pts) for (const AVFrame* one : { static_cast<const AVFrame*>(previous.get()), f }) store(*one, std::filesystem::path(how) / std::format(L"{:04}-{}-{}x{}.raw", out.size() - (one != f), stored++, one->width, one->height));
                previous.reset(av_frame_clone(f));
            }
            out.push_back({ p.pts.toDouble() * 1000, device ? rhythm.evenFps() : file.evenRhythmFps() });
        }
        rhythm.close(); card.finish();
        if (player) std::printf("waited %.1f s for the network, %d stops, %d pictures came late, by at most %.1f ms\n", clock.waited, clock.session ? int(clock.session->stats().stalls) : 0, clock.late, clock.most * 1000);
        std::printf("%s: %zu pictures in %.2f s\n", on ? "evened" : "own times", out.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
    double before = 0; for (const auto& [ms, fps] : own) { std::printf("own %.3f %.3f\n", ms, ms - before); before = ms; }
    before = 0; for (const auto& [ms, fps] : evened) { std::printf("even %.3f %.3f %.3f\n", ms, ms - before, fps); before = ms; }
    return 0;
}

int wmain(int count, wchar_t** arguments)
{
    if (count > 1) return list(arguments[1], count > 2 ? arguments[2] : L"");
    rules(); stage();
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
