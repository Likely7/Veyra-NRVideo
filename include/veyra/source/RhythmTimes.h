// SPDX-License-Identifier: GPL-3.0-only
// Films whose pictures do not come evenly: a recording of the screen, or a film of 24 pictures a second in a file
// of 30. What is repeated in the middle of a movement is left out, the others are shown at one pace. A film with even
// times and no such repeats keeps its own times to the last digit. Only the rules; PictureRhythm.h applies them.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <span>
#include <vector>

namespace veyra::source {

struct PictureChange {                               // from one picture to the next, brightness 0..255
    float most = 255, mean = 255;                   // in the part of the picture that changes most (60 x 33 parts), in all
    float share = 1;                                // of the parts with something in them: how many changed
    bool known = true;                              // false: they could not be compared in time
    bool cut() const { return mean > 25; }
};

// Which pictures only repeat the one before for the sake of the file's rate. One call per picture, in order.
// A held drawing looks the same, so there are just two signs of it: nearly the whole picture moves with every picture
// except this one; or, in a file of 30 a second, every fifth never brings anything new.
class RepeatedPictures {
public:
    // `fps`: of the file.
    void reset(double fps) { const bool known = fifth_ >= 0; *this = {}; thirty_ = std::abs(fps / (30000 / 1001.) - 1) < 0.01; enough_ = known ? 20 : 40; }
    // `change`: to this picture, `next`: from it to the one after it. True: the picture is to be left out.
    bool surplus(const PictureChange& change, const PictureChange& next)
    {
        if (!change.known) { place_ = (place_ + 1) % 5; return false; }     // says nothing about the others
        // Something small, a mouse pointer, may move on while the film stands.
        const auto held = [&](const PictureChange& c) { return c.mean < 0.3f && (c.most < 1.5f || c.mean < 0.01f * usual_); };
        const auto whole = [&](const PictureChange& c) { return !held(c) && !c.cut() && c.share >= 0.7f; };
        bool out = held(change) && change.mean < 0.2f * usual_ && whole(next) && std::popcount(whole_ & 15u) >= 3;
        if (thirty_) {
            const int place = place_; place_ = (place_ + 1) % 5;
            if (change.most >= 4 || change.mean >= 0.3f) for (int i = 0; i < 5; ++i) without_[size_t(i)] = i == place ? 0 : without_[size_t(i)] + 1;
            const auto never = [&](int i) { return without_[size_t(i)] >= enough_; };
            int count = 0, last = -1; for (int i = 0; i < 5; ++i) if (never(i)) { ++count; last = i; }
            if (count == 1) fifth_ = last; else if (fifth_ >= 0 && !never(fifth_)) fifth_ = -1;     // on twos several seem to
            if (fifth_ >= 0) out = place == fifth_;
        }
        const bool moves = whole(change);
        if (change.cut()) usual_ = kNone; else if (!held(change)) usual_ = std::min(change.mean, 1.5f * usual_);
        whole_ = change.cut() ? 0 : whole_ << 1 | uint32_t(moves);
        return out;
    }

private:
    static constexpr float kNone = 1e9f;
    float usual_ = kNone;                           // change of the new pictures of late, rather the smallest
    uint32_t whole_ = 0;                            // did nearly everything move, the last one in bit 0
    std::array<uint32_t, 5> without_{};             // new pictures since the last one at this place of five
    uint32_t enough_ = 40;                          // of them to be sure; fewer after a jump in such a file
    int place_ = 0, fifth_ = -1;
    bool thirty_ = false;
};

// When each picture that is left is shown. Times in 100 ns.
class EvenTimes {
public:
    struct Picture {
        int64_t pts = 0;
        int64_t spare = 0;                          // of the time since the one before: that of pictures left out
        bool slid = false; float y = 0, x = 0;      // how far everything went since the one before, if it did as a whole
    };
    static constexpr size_t kPast = 48, kNear = 8, kEarly = 3;

    void reset(int64_t pts) { if (!loose_) misfit_ = kMisfit; past_.clear(); shown_ = double(pts); even_ = false; period_ = mean_ = told_ = 0; lost_ = {}; }

    // The time of the picture after `now`; `after`: that one and those that follow it, as many as are known.
    int64_t next(const Picture& now, std::span<const Picture> after)
    {
        lost_ = {};
        if (after.empty()) return now.pts;
        std::vector<Picture> all(past_.begin(), past_.end()); const size_t at = all.size();
        all.push_back(now); all.insert(all.end(), after.begin(), after.end());
        // Without what lies beyond a pause.
        std::vector<double> gaps; for (size_t i = 1; i < all.size(); ++i) gaps.push_back(own(all[i - 1], all[i]));
        const double usual = middle(gaps);
        size_t first = at, last = at;
        while (first > 0 && gaps[first - 1] < 8 * usual) --first;
        while (last + 1 < all.size() && gaps[last] < 8 * usual) ++last;
        past_.push_back(now); if (past_.size() > kPast) past_.pop_front();
        const int64_t raw = after.front().pts; const double length = double(raw - now.pts);
        if (last == at || length <= 0 || std::abs(shown_ - double(now.pts)) > 2.5e6) { even_ = false; shown_ = std::max(double(raw), shown_ + 10000); return std::llround(shown_); }

        // Uneven: a picture was left out, or a time fits neither the usual one nor those beside it. A file without its
        // repeated pictures is not: there every time is a whole number of pictures of the film.
        bool odd = false; std::array<bool, 3> whole{ true, true, true };
        for (size_t i = first + 1; i <= last; ++i) for (size_t k = 0; k < 3; ++k) {
            const double pictures = double(all[i].pts - all[i - 1].pts) * kFilm[k] / 1e7;
            whole[k] = whole[k] && all[i].spare == 0 && std::abs(pictures - std::max(1., std::round(pictures))) * 1e7 / kFilm[k] < 11000;
        }
        const bool regular = whole[0] || whole[1] || whole[2];
        for (size_t i = first + 1; i <= last && !odd && !regular; ++i) {
            const double g = gaps[i - 1], within = std::max(0.1 * usual, 11000.);
            const auto like = [&](double other) { return std::abs(g - other) <= within; };
            odd = all[i].spare > 0 || !(like(std::max(1., std::round(g / usual)) * usual) || i == first + 1 || i == last || like(gaps[i - 2]) || like(gaps[i]));
        }
        // The pace: a second's worth around it, which follows soon when the film changes its rate.
        std::vector<int> steps(all.size(), 1), lost(all.size(), 0); double period = usual;
        first = std::max(first, at > 2 * kNear ? at - 2 * kNear : 0); last = std::min(last, at + kNear);
        if (odd) {
            // The usual time may be that of drawings held for two pictures of the film: from the films' own rates as well.
            Pace best = pace(all, gaps, first, last, usual);
            for (const double fps : kFilm) if (Pace other = pace(all, gaps, first, last, 1e7 / fps); other.misfit * other.period < 0.7 * best.misfit * best.period) best = std::move(other);
            // Where no pace fits for long, a desktop or a game was recorded and no film: that keeps its own times, like
            // whatever would get too far from its sound.
            misfit_ += (std::min(best.misfit, 0.6) - misfit_) / 48; loose_ = misfit_ > (loose_ ? 0.32 : 0.37);
            odd = !loose_ && std::abs(shown_ - double(now.pts)) < 8e5;
            if (odd) { steps = std::move(best.steps); lost = std::move(best.lost); period = best.period; }
        }
        period_ = period;
        tell(period);
        if (!odd && std::abs(shown_ - double(now.pts)) < 1) { even_ = false; shown_ = double(raw); return raw; }
        // Along with the source on average, never faster or slower than can be seen.
        double step = length, behind = double(now.pts) - shown_;
        even_ = odd;
        if (even_) {
            for (size_t i = 0; i < lost_.size() && at + 1 + i <= last; ++i) lost_[i] = lost[at + 1 + i];
            step = steps[at + 1] * period; behind = 0; int n = 0, k = 0;
            for (size_t i = at + 1; i <= last; ++i) { k += steps[i]; behind += double(all[i].pts) - shown_ - k * period; ++n; }
            k = 0; for (size_t i = at + 1; i-- > first && at - i <= kNear;) { behind += double(all[i].pts) - shown_ + k * period; ++n; k += steps[i]; }
            behind /= n;
        }
        const double most = 0.02 * step;
        shown_ += step + std::clamp(even_ ? 0.1 * behind : behind, -most, most);
        return std::llround(shown_);
    }

    // Whether the last time was made by next(), and the pictures of the film a second, without the smallest changes.
    bool even() const { return even_; }
    double fps() const { return told_; }
    // How many pictures the source lost in the middle of a pan, just before the picture whose time was asked for; with
    // `ahead` just before a later one, up to kEarly: that may still change. Only the movement tells: elsewhere a longer time may be a held drawing.
    int lost(size_t ahead = 0) const { return lost_[ahead]; }

private:
    static double own(const Picture& a, const Picture& b) { return std::max(1., double(b.pts - a.pts - b.spare)); }
    static double middle(std::vector<double> v) { std::sort(v.begin(), v.end()); return v.empty() ? 1 : v[v.size() / 2]; }
    // The usual rates, if it is about one of them.
    static constexpr std::array<double, 3> kFilm{ 24000 / 1001., 25., 30000 / 1001. };
    // For the status and the choice of a multiplier: a mean, and only when it has changed by a hundredth.
    void tell(double period)
    {
        const double fps = 1e7 / period;
        if (mean_ <= 0 || usualRate(period) || std::abs(fps / mean_ - 1) > 0.05) mean_ = fps; else mean_ += (fps - mean_) / 32;
        if (told_ <= 0 || mean_ == fps || std::abs(mean_ / told_ - 1) > 0.01) told_ = mean_;
    }
    static bool usualRate(double period) { return std::any_of(kFilm.begin(), kFilm.end(), [&](double fps) { return period == 1e7 / fps; }); }
    double film(double period) const
    {
        if (usualRate(period_) && std::abs(period / period_ - 1) < 0.03) return period_;
        for (const double fps : kFilm) if (std::abs(period * fps / 1e7 - 1) < 0.02) return 1e7 / fps;
        return period;
    }
    // How many pictures of the film every step from `first` to `last` stands for, the time of one, and how far the
    // pictures' own times are from that pace: a mean, in pictures.
    struct Pace { std::vector<int> steps, lost; double period = 0, misfit = 0; };
    Pace pace(const std::vector<Picture>& all, const std::vector<double>& gaps, size_t first, size_t last, double period) const
    {
        Pace p{ std::vector<int>(all.size(), 1), std::vector<int>(all.size(), 0), period }; std::vector<int> timed(all.size(), 1);
        for (int round = 0; round < 2; ++round) {
            for (size_t i = first + 1; i <= last; ++i) timed[i] = std::max(1, int(std::floor(gaps[i - 1] / p.period + 0.4)));
            int count = 0;
            for (size_t i = first + 1; i <= last; ++i) {
                const int moved = byMovement(all, timed, i, first + 1, last);
                const bool seen = moved && std::abs(moved - timed[i]) <= 1;
                p.steps[i] = seen ? moved : timed[i]; p.lost[i] = seen ? moved : 0;
                count += p.steps[i];
            }
            p.period = film(double(all[last].pts - all[first].pts) / count);
        }
        for (size_t i = first + 1; i <= last; ++i) if (p.lost[i]) {     // a pan may be drawn on twos all along
            const auto around = beside(all, i, first + 1, last); int each = 1;
            for (const auto& side : around) { std::vector<int> v; for (const size_t j : side) v.push_back(p.steps[j]); std::sort(v.begin(), v.end()); each = std::max(each, v[(v.size() - 1) / 2]); }
            p.lost[i] = p.steps[i] % each ? 0 : p.steps[i] / each - 1;
        }
        std::vector<double> off{ 0 }; int k = 0; double sum = 0;
        for (size_t i = first + 1; i <= last; ++i) { k += p.steps[i]; off.push_back(double(all[i].pts - all[first].pts) - k * p.period); sum += off.back(); }
        for (const double o : off) p.misfit += std::abs(o - sum / double(off.size())) / double(off.size()) / p.period;
        return p;
    }
    static double size(const Picture& p) { return std::hypot(double(p.y), double(p.x)); }
    // Up to three pictures before and three after `i` that slid in its direction.
    static std::array<std::vector<size_t>, 2> beside(const std::vector<Picture>& all, size_t i, size_t first, size_t last)
    {
        std::array<std::vector<size_t>, 2> r;
        const auto take = [&](size_t j, std::vector<size_t>& side) {
            if (side.size() < 3 && all[j].slid && size(all[j]) >= 0.3 && all[j].y * all[i].y + all[j].x * all[i].x > 0.8 * size(all[i]) * size(all[j])) side.push_back(j);
        };
        for (size_t d = 1; d <= 5; ++d) { if (i >= first + d) take(i - d, r[0]); if (i + d <= last) take(i + d, r[1]); }
        return r;
    }
    // 0: not known. A step that went two or three times as far as the pace of those around it, whose times give
    // `timed` pictures each: the pictures between were lost.
    static int byMovement(const std::vector<Picture>& all, const std::vector<int>& timed, size_t i, size_t first, size_t last)
    {
        if (!all[i].slid || size(all[i]) < 0.3) return 0;
        const auto around = beside(all, i, first, last);
        if (around[0].size() < 2 || around[1].size() < 2) return 0;
        const auto speed = [&](const std::vector<size_t>& side) { std::vector<double> v; for (const size_t j : side) v.push_back(size(all[j]) / timed[j]); return middle(v); };
        const double a = speed(around[0]), b = speed(around[1]), times = size(all[i]) / (0.5 * (a + b));
        const int n = int(std::lround(times));
        return std::max(a, b) <= 1.6 * std::min(a, b) && n >= 1 && n <= 4 && std::abs(times - n) < 0.3 ? n : 0;
    }

    std::deque<Picture> past_;
    double shown_ = 0, period_ = 0, mean_ = 0, told_ = 0;
    static constexpr double kMisfit = 0.2;          // to begin with
    double misfit_ = kMisfit;                       // of late. Over a jump only the judgement lasts that no pace fits:
                                                    // the start of a recording, seen again and again, must not add up
    bool even_ = false, loose_ = false;
    std::array<int, 1 + kEarly> lost_{};
};

} // namespace veyra::source
