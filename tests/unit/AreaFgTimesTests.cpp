// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/pipeline/AreaFgTimes.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace veyra::pipeline;

static int failures = 0;
static void check(bool ok, const std::string& label)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label.c_str());
    if (!ok) ++failures;
}

struct Run { size_t outputs = 0, most = 0; double shortest = 1e9, longest = 0, offPlace = 0; };

// `seconds` of a film whose pictures come at rate.sourceFps, times rounded to `grain` (100 ns).
static Run play(const AreaFgRate& rate, double seconds, int64_t grain, double trueFps = 0)
{
    const double fps = trueFps > 0 ? trueFps : rate.sourceFps;
    auto at = [&](int64_t n) { return int64_t(std::llround(double(n) * 1e7 / fps / double(grain))) * grain; };
    AreaFgTimes times; times.reset(at(0));
    Run r; double last = -1; size_t before = 0; const auto ratio = rate.ratio();
    for (int64_t n = 0; n < int64_t(seconds * fps); ++n) {
        const auto places = times.between(rate, at(n), at(n + 1));
        const bool on = !places.empty() && places.front() == 0;     // the picture itself ends the row before
        r.most = std::max(r.most, before + on); before = places.size() - on;
        for (const double t : places) {
            const double now = double(n) + t;                    // in pictures: free of the rounded times
            if (last >= 0) { r.shortest = std::min(r.shortest, now - last); r.longest = std::max(r.longest, now - last); }
            if (ratio.den) r.offPlace = std::max(r.offPlace, std::abs(t * ratio.num - std::round(t * ratio.num)));
            last = now; ++r.outputs;
        }
    }
    return r;
}

int main()
{
    constexpr double film = 24000.0 / 1001;
    auto ratio = [](double source, double target, uint32_t num, uint32_t den) {
        const auto r = AreaFgRate{ source, target, 5 }.ratio();
        check(r.num == num && r.den == den, std::to_string(source) + " to " + std::to_string(target) + " is " + std::to_string(r.num) + "/" + std::to_string(r.den));
    };
    ratio(film, 0, 5, 1);                                        // by multiplier
    ratio(film, 120, 5, 1); ratio(film, 72, 3, 1); ratio(film, 240, 10, 1); ratio(24, 144, 6, 1);
    ratio(film, 60, 5, 2); ratio(film, 90, 15, 4); ratio(25, 60, 12, 5); ratio(30000.0 / 1001, 144, 24, 5);
    ratio(film, 165, 0, 0); ratio(25, 144, 0, 0);
    ratio(12, 240, 10, 1);                                       // no more than there is room for
    check(std::abs(AreaFgRate{ film, 60, 5 }.outputFps() - 60000.0 / 1001) < 1e-9, "60 from 23.976 is 59.94");
    check(AreaFgRate{ 25, 144, 5 }.outputFps() == 144, "a target that is no simple ratio stays");
    check(std::abs(AreaFgRate{ 12, 240, 5 }.outputFps() - 120) < 1e-9, "12 pictures a second reach 120 at most");

    for (const double source : { film, 24.0, 25.0, 30000.0 / 1001, 30.0, 12.0, 50.0 })
        for (const double target : { 0.0, 60.0, 72.0, 90.0, 96.0, 120.0, 144.0, 165.0, 180.0, 240.0 }) {
            if (target > 0 && target <= source * 1.05) continue;
            for (const int64_t grain : { int64_t(1), int64_t(10000) }) {
                const AreaFgRate rate{ source, target, 5 };
                const auto r = play(rate, 200, grain); const auto simple = rate.ratio();
                const double step = source / rate.outputFps();       // in pictures
                // Without a simple ratio the output within 1 % of a picture of the source takes that one.
                const double allowed = simple.den ? 1e-6 : 0.0101 + (grain > 1 ? 0.0005 * source * 2 : 0);
                const std::string name = std::to_string(source) + " to " + std::to_string(target) + (grain > 1 ? " in milliseconds" : "");
                check(r.shortest > step - allowed && r.longest < step + allowed, name + ": even steps " + std::to_string(r.shortest) + ".." + std::to_string(r.longest) + " of " + std::to_string(step));
                check(r.offPlace < 1e-6, name + ": exact places");
                check(std::abs(double(r.outputs) - 200 * rate.outputFps()) <= 200 * rate.outputFps() * 0.0005 + rate.most, name + ": " + std::to_string(r.outputs) + " outputs");
                check(r.most <= rate.outputs() && rate.outputs() <= rate.most, name + ": room for " + std::to_string(r.most) + " of " + std::to_string(rate.outputs()));
            }
        }

    // A rate that is stated a little wrong does not run away from the pictures.
    const auto drift = play({ 23.976, 60, 5 }, 3600, 1, film);
    check(drift.longest - drift.shortest < 1e-6, "an hour with a rounded source rate stays even");

    {   // A gap: the picture in front of it gets no more than there is room for, and it goes on evenly after it.
        const AreaFgRate rate{ 24, 144, 5 }; const AreaFgRate odd{ 25, 144, 5 };
        for (const auto& it : { rate, odd }) {
            AreaFgTimes times; times.reset(0); bool ok = true; int64_t at = 0;
            for (int n = 0; n < 100; ++n) {
                const int64_t length = int64_t(1e7 / it.sourceFps) * (n == 50 ? 40 : 1);
                const auto places = times.between(it, at, at + length); at += length;
                ok = ok && places.size() <= it.outputs() && !places.empty();
                for (size_t i = 0; i < places.size(); ++i) ok = ok && places[i] >= 0 && places[i] < 1 && (!i || places[i] > places[i - 1]);
            }
            check(ok, "a long picture keeps to the room there is");
        }
    }
    {   // Files with pictures missing or held: no more than there are textures for, in order, up to a minute.
        struct Case { double source, target; std::vector<double> lengths; };        // in pictures of the source
        const std::vector<Case> cases{
            { 25, 60, { 1, 1, 1, 1, 1, 2, 2 } }, { 30000.0 / 1001, 72, { 1, 1, 2 } }, { 50, 90, { 1, 2, 1, 1, 2 } }, { 50, 120, { 1, 2, 2, 1 } },
            { 25, 240, { 1, 1, 1, 2, 1 } }, { 24, 60, { 1, 14.4, 1, 1 } }, { 25, 60, { 1, 15, 1, 125, 1 } }, { film, 144, { 1, 1440, 1, 0.5, 3 } },
            { film, 0, { 1, 24, 0.2, 1 } }, { 12, 60, { 1, 0.01, 7, 1 } } };
        for (const auto& it : cases) {
            const AreaFgRate rate{ it.source, it.target, 5 }; const size_t textures = rate.outputs() - 1;
            AreaFgTimes times; times.reset(0); std::vector<double> before, now;
            int64_t at = 0, from = 0, length = 0; size_t most = 0; double last = -1, longest = 0; bool ordered = true;
            for (int n = 0; n < 300; ++n) {
                const int64_t next = std::max<int64_t>(1, std::llround(it.lengths[size_t(n) % it.lengths.size()] * 1e7 / it.source));
                now = times.between(rate, at, at + next); if (now.empty()) now.push_back(0);
                if (n) {
                    const auto batch = areaFgBatch(before, now, textures); most = std::max(most, batch.generated.size());
                    const auto shown = [&](double t) { ordered = ordered && t > last; if (last >= 0) longest = std::max(longest, t - last); last = t; };
                    for (const size_t i : batch.generated) shown(double(from) + before[i] * double(length));
                    shown(batch.last ? double(from) + before[*batch.last] * double(length) : double(at));
                }
                before = now; from = at; length = next; at += next;
            }
            const std::string name = std::to_string(it.source) + " to " + std::to_string(it.target) + " with pictures of changing length: ";
            check(most <= textures, name + std::to_string(most) + " of " + std::to_string(textures) + " textures");
            check(ordered, name + "in order");
            const double held = *std::max_element(it.lengths.begin(), it.lengths.end()) * 1e7 / it.source;
            check(longest <= std::max(held / double(textures), 2.05e7 / rate.outputFps()), name + "no gap, " + std::to_string(longest / 1e4) + " ms");
        }
    }
    {   // Pictures of changing length: the target rate goes on across them.
        const AreaFgRate rate{ 26, 165, 5 }; AreaFgTimes times; times.reset(0); int64_t at = 0; double last = -1, shortest = 1e9, longest = 0;
        for (int n = 0; n < 400; ++n) {
            const int64_t length = n % 5 ? 417083 : 333667;
            for (const double t : times.between(rate, at, at + length)) { const double now = double(at) + t * double(length); if (last >= 0) { shortest = std::min(shortest, now - last); longest = std::max(longest, now - last); } last = now; }
            at += length;
        }
        check(shortest > 1e7 / 165 - 4300 && longest < 1e7 / 165 + 4300, "pictures of changing length: steps " + std::to_string(shortest / 1e4) + ".." + std::to_string(longest / 1e4) + " ms");
    }
    {   // A card that needs `cost` of a picture's time for all outputs, half of it for every second one.
        struct Result { uint32_t every; int changes; double late; };
        const auto run = [](auto cost, uint32_t limit, double seconds, double full = 4) {
            veyra::pipeline::AreaFgLoad load; double ahead = 0; int changes = 0, late = 0, n = 0; uint32_t every = 1;
            for (double t = 0; t < seconds; t += 1 / 24.0, ++n) {
                const auto now = load.next(ahead, full, 1000 + t, limit); changes += now != every; every = now;
                ahead = std::min(full, ahead + 1 - cost(t) * (every == 1 ? 1 : 0.15 + 0.85 / every));
                if (ahead < 0) { late += n > 36; ahead = 0; }
            }
            return Result{ every, changes, double(late) / n };
        };
        const auto easy = run([](double) { return 0.8; }, 10, 120);
        check(easy.every == 1 && easy.changes == 0, "a card that keeps up makes all outputs");
        const auto shortPeak = run([](double t) { return t > 20 && t < 20.15 ? 1.5 : 0.8; }, 10, 60);
        check(shortPeak.changes == 0 && shortPeak.late == 0, "a short peak is covered by the pictures made ahead");
        const auto heavy = run([](double) { return 1.4; }, 10, 120);
        check(heavy.every == 2 && heavy.changes <= 11 && heavy.late == 0, "too much work: every second output, " + std::to_string(heavy.changes) + " changes, late " + std::to_string(heavy.late));
        const auto scene = run([](double t) { return t > 20 && t < 40 ? 1.4 : 0.5; }, 10, 80);
        check(scene.every == 1 && scene.changes >= 2 && scene.changes <= 6 && scene.late == 0, "after a heavy scene all outputs come back, " + std::to_string(scene.changes) + " changes");
        // Half a second ahead: stretches that take too long are covered if the ones between make up for it.
        const auto uneven = [](double t) { return t > 10 && std::fmod(t, 1.5) < 0.6 ? 1.35 : 0.7; };
        const auto deep = run(uneven, 10, 120, 12);
        check(deep.every == 1 && deep.changes == 0 && deep.late == 0, "uneven work is covered by twelve pictures, " + std::to_string(deep.changes) + " changes");
        const auto deepHeavy = run([](double) { return 1.4; }, 10, 120, 12);
        check(deepHeavy.changes >= 1 && deepHeavy.changes <= 13 && deepHeavy.late == 0, "too much work, twelve pictures ahead: " + std::to_string(deepHeavy.changes) + " changes, late " + std::to_string(deepHeavy.late));
        const auto deepScene = run([](double t) { return t > 20 && t < 40 ? 1.4 : 0.5; }, 10, 80, 12);
        check(deepScene.every == 1 && deepScene.changes >= 2 && deepScene.changes <= 8 && deepScene.late == 0, "a heavy scene, twelve pictures ahead: " + std::to_string(deepScene.changes) + " changes");
        const auto low = run([](double) { return 3.0; }, 1, 20);
        check(low.every == 1, "never below the rate of the film");
        {   // After a jump and after a pause nothing is ahead; that is no overload.
            veyra::pipeline::AreaFgLoad load; uint32_t most = 1; double t = 1000;
            const auto fill = [&] { for (double ahead = 1; ahead < 4; ahead += 0.4, t += 1 / 24.0) most = std::max(most, load.next(ahead, 4, t, 10)); };
            const auto play = [&] { for (int n = 0; n < 48; ++n, t += 1 / 24.0) most = std::max(most, load.next(4, 4, t, 10)); };
            fill(); play(); load.restart(); fill(); play(); t += 3; fill(); play();
            check(most == 1, "filling up again is no overload");
        }
        {   // Measured at 4K: the fall that did not stop, and one of 144 fps that did.
            const auto after = [](const std::vector<double>& values) {
                veyra::pipeline::AreaFgLoad load; double t = 1000; uint32_t every = 1;
                for (int n = 0; n < 24; ++n, t += 1 / 24.0) load.next(4, 4, t, 5);
                for (const double ahead : values) { every = load.next(ahead, 4, t, 5); t += 1 / 24.0; }
                return every;
            };
            check(after({ 3.96, 3.31, 2.40 }) == 2, "a steep fall is answered early");
            check(after({ 3.71, 3.23, 2.59, 3.20, 2.75 }) == 1, "a slow fall is left alone");
            std::vector<double> recovery{ 3.96, 3.31, 2.40, 1.0, -0.5 };
            for (double ahead = -0.4; ahead < 4; ahead += 0.09) recovery.push_back(ahead);
            check(after(recovery) == 2, "while it recovers nothing more is left out");
            std::vector<double> none{ 3.96, 3.31, 2.40, 1.0 }; none.insert(none.end(), 30, 0.2);
            check(after(none) == 4, "without a recovery the next step comes");
            // 144 fps at 1080p after a jump: a card with little to spare, and one with nothing.
            const auto start = [](double each) {
                veyra::pipeline::AreaFgLoad load; double t = 1000, ahead = 0.3; uint32_t most = 1;
                for (int n = 0; n < 144; ++n, t += 1 / 24.0) { most = std::max(most, load.next(ahead, 4, t, 6)); ahead = std::min(4.0, ahead + each); }
                return most;
            };
            check(start(0.04) == 1, "a slow start that gets there keeps all outputs");
            check(start(0.0) > 1, "a start that gets nowhere does not");
            // A heavy scene right after the jump: 1.4 pictures ahead and no more until it is over.
            const auto held = [](double lasts) {
                veyra::pipeline::AreaFgLoad load; double ahead = 0.3; uint32_t most = 1;
                for (double t = 0; t < 8; t += 1 / 24.0) { most = std::max(most, load.next(ahead, 4, 1000 + t, 6)); ahead = std::min(t < lasts ? 1.4 : 4.0, ahead + 0.1); }
                return most;
            };
            check(held(3.5) == 1, "a start that holds its place in a heavy scene keeps all outputs");
            check(held(8) > 1, "but not for good");
            // A changed setting: less may wait from here on for some seconds, with or without a pause before.
            for (const double pause : { 0.0, 2.0 }) {
                veyra::pipeline::AreaFgLoad load; uint32_t most = 1; double t = 1000;
                for (int n = 0; n < 72; ++n, t += 1 / 24.0) most = std::max(most, load.next(11.0, 12, t, 5));
                t += pause;
                for (int n = 0; n < 72; ++n, t += 1 / 24.0) most = std::max(most, load.next(3.9, 4, t, 5));
                for (int n = 0; n < 72; ++n, t += 1 / 24.0) most = std::max(most, load.next(std::min(11.0, 3.9 + 0.2 * n), 12, t, 5));
                check(most == 1, "a shorter queue is no slow card");
            }
        }
        const auto quarter = run([](double) { return 2.2; }, 4, 60);
        check(quarter.every >= 2 && quarter.late < 0.03, "far too much work: every fourth output, late " + std::to_string(quarter.late));
    }
    {
        using Rate = veyra::pipeline::AreaFgRate;
        check(Rate::ofFile(240, 26.92) == 26.92 && Rate::ofFile(60, 23.976) == 23.976, "an uneven file goes by its average");
        check(!Rate::evenFile(29.97, 23.976) && !Rate::evenFile(240, 26.92) && Rate::evenFile(23.976, 23.9) && Rate::evenFile(25, 0), "which files are even");
        // 24 pictures a second at the times of a 29.97 file: 60 outputs a second all the same.
        Rate stated30{29.97, 60, 5, 5}; stated30.even = false; veyra::pipeline::AreaFgTimes byTime; byTime.reset(0); size_t made = 0;
        for (int k = 0; k < 240; ++k) { const auto due = [](int i) { return int64_t(std::llround(std::floor(i * 1.25) * 1e7 / 29.97)); }; made += byTime.between(stated30, due(k), due(k + 1)).size(); }
        check(stated30.outputFps() == 60 && made >= 599 && made <= 603, "uneven pictures: the target by time");
        check(Rate::ofFile(23.976, 23.9) == 23.976 && Rate::ofFile(23.976, 23.97) == 23.976 && Rate::ofFile(59.94, 59.9) == 59.94 && Rate::ofFile(60, 0) == 60, "all others by what they state");
    }
    std::printf("%s\n", failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
