#include "AreaFgRules.h"
#include "AreaFgSlide.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace veyra::pipeline {
namespace {

using namespace areafg;

constexpr int kFull = 960 * 540, kHalfW = 480, kHalfH = 270, kHalf = kHalfW * kHalfH;       // points
constexpr int kBw = 240, kBh = 135, kBlocks = kBw * kBh;                                     // 4x4 points
constexpr int kTw = 80, kTh = 45, kTiles = kTw * kTh;                                         // 12x12 points
constexpr int kFuture = 2;            // decisions look this many intervals ahead
constexpr int kSteady = 5;            // an area has to move this many pictures in a row
constexpr int kEdge = 6;              // blocks from the edge where sliding in counts as steady
constexpr int kVotes = 48;            // pictures of the past that vote for a movement
constexpr int kNear = 12;             // tiles of rhythm history
constexpr float kLeftHigh = 50, kLeftLow = 30;   // % of a change that movement does not explain
constexpr float kLost = .25f;         // share of a figure that may appear out of nowhere
constexpr int kSpread = 10, kMargin = 2;
constexpr int kSpot = 20;             // points of 480x270 that look like nothing
constexpr int kWhole = 150;           // blocks: something that only one of two drawings has
constexpr int kCut = 40;              // points of 480x270 along a border, and their share
constexpr float kCutFigure = .15f, kCutArea = .25f;
constexpr float kBeside = .6f;        // share of what lies beside a sliding area that may move too
constexpr float kTorn = .0015f;       // share of a sliding area

int classOf(int gap, int place) { return gap == 1 ? 1 : gap == 2 ? 2 + place : 4 + place; }

template <class F> std::vector<int> blocksOfHalf(F f)               // how many of a block's 2x2 half size points
{
    std::vector<int> r(size_t(kBlocks), 0);
    for (int y = 0; y < kHalfH; ++y) { int* o = r.data() + y / 2 * kBw; const size_t i = size_t(y) * kHalfW; for (int x = 0; x < kHalfW; ++x) o[x / 2] += f(i + size_t(x)) ? 1 : 0; }
    return r;
}

template <class F> Plane tilesOfHalf(F f)                           // mean over a tile's 6x6 half size points
{
    Plane r(size_t(kTiles), 0);
    for (int y = 0; y < kHalfH; ++y) { size_t i = size_t(y) * kHalfW; for (float *o = r.data() + y / 6 * kTw, *end = o + kTw; o < end; ++o) for (int x = 0; x < 6; ++x) *o += f(i++); }
    for (auto& v : r) v /= 36; return r;
}

// How many of a block's 4x4 points of the full size (960x540) hold `value`.
std::vector<int> blocksOfFull(const std::vector<uint8_t>& p, uint8_t value)
{
    std::vector<int> r(size_t(kBlocks), 0);
    for (int y = 0; y < 540; ++y) { const uint8_t* a = p.data() + y * 960; int* o = r.data() + y / 4 * kBw; for (int x = 0; x < kBw; ++x, a += 4) o[x] += (a[0] == value) + (a[1] == value) + (a[2] == value) + (a[3] == value); }
    return r;
}

// The points of the full size that belong to the ones of the half size, 1 where they hold `value`.
Mask halfOf(const std::vector<uint8_t>& p, uint8_t value)
{
    Mask r(static_cast<size_t>(kHalf)); uint8_t* o = r.data();
    for (int y = 0; y < kHalfH; ++y) { const uint8_t* a = p.data() + y * 1920; for (int x = 0; x < kHalfW; ++x) *o++ = a[2 * x] == value; }
    return r;
}

struct Shift { float y, x; };
float apart(const Shift& a, const Shift& b) { return std::fabs(a.y - b.y) + std::fabs(a.x - b.x); }

} // namespace

struct AreaFgRules::State {
    struct Slot {
        int64_t index = -1;
        Plane gray; std::vector<uint8_t> rgb;                       // picture k
        float mean = 0; Plane change;                               // interval k: change, 5x5 mean, half size
        std::vector<uint8_t> search; std::array<std::vector<float>, 3> gone;
        std::vector<uint8_t> answer, areas; Mask moving; std::vector<Shift> moves;
        Plane keptChange, allChange; bool cut = false;              // tiles
        Plane keptSmooth, allSmooth;                                // the same, 5x5 mean
        std::vector<uint8_t> tiles;                                 // decided classes of the figures
        Mask back;                                                  // given back after the check: nothing spreads into it
        SlidePicture picture; SlideStep slide; bool whole = false;  // interval k: the picture slides as a whole
    };
    std::array<Slot, 64> ring;
    std::vector<int> past = std::vector<int>(size_t(kBlocks), 0);
    Plane doubt = Plane(size_t(kBlocks), 0.f);                      // how much of what lies beside a sliding area moves too, 1 = too much
    int64_t shot = 0;
    Slot& at(int64_t k) { return ring[size_t(k & 63)]; }

    bool slides(int64_t k);
    void decideAreas(int64_t k);
    void prepareFigures(int64_t k);
    void rhythm(int64_t m, bool all, std::array<std::vector<uint8_t>, 3>& classes, Mask& moving);
    struct Step { int gap; Mask where, moving; };
    std::vector<Step> steps;                                        // those that begin with the interval decided last
    std::array<std::vector<uint8_t>, 3> C, A; Mask active;          // its rhythms: figures, everything
    std::vector<uint8_t>& K(int64_t m, int q) { return at(m + q).tiles; }
    void clear(int64_t m, const Step& s) { for (int q = 0; q < s.gap; ++q) for (size_t t = 0; t < size_t(kTiles); ++t) if (s.where[t] && K(m, q)[t] == classOf(s.gap, q)) K(m, q)[t] = 0; }
    void decideFigures(int64_t m, AreaFgDecision& out);
    void together(int64_t m);
    bool seams(int64_t m, const AreaFgDecision& out);
    void put(int64_t m, AreaFgDecision& out);
    void takeOut(int64_t m, AreaFgDecision& out);
    Mask hole(int64_t picture);
};

AreaFgRules::AreaFgRules() : s_(std::make_unique<State>()) {}
AreaFgRules::~AreaFgRules() = default;
void AreaFgRules::reset() { s_ = std::make_unique<State>(); }

void AreaFgRules::add(AreaFgMeasured&& m)
{
    auto& s = *s_; const int64_t n = m.picture;
    auto& now = s.at(n); now.index = n; now.cut = false; now.areas.clear(); now.answer.clear(); now.moves.clear(); now.tiles.assign(size_t(kTiles), 0); now.back.assign(size_t(kTiles), 0); now.whole = false; now.slide = {};
    now.gray.resize(size_t(kHalf)); for (size_t i = 0; i < size_t(kHalf); ++i) now.gray[i] = m.gray[i];
    now.rgb = std::move(m.rgb); now.picture = SlidePicture(now.gray);
    if (n >= 1) {
        auto& k = s.at(n - 1); Plane d; difference(now.gray, k.gray, d); double sum = 0; for (float v : d) sum += v; k.mean = float(sum / kHalf);
        box(d, k.change, kHalfW, kHalfH, 2); k.search = std::move(m.search); k.slide = slideStep(k.picture, now.picture); k.picture = SlidePicture();
    }
    for (int g = 1; g <= 3; ++g) if (n >= g) s.at(n - g).gone[size_t(g - 1)] = std::move(m.gone[size_t(g - 1)]);
    const int64_t a = n - AreaFgEye::kAhead;
    if (a >= 0) {
        auto& k = s.at(a); k.answer = std::move(m.answer); const auto none = blocksOfFull(k.answer, 0);
        Mask some(size_t(kBlocks), 0); for (size_t i = 0; i < some.size(); ++i) some[i] = none[i] <= 8;
        k.moving = grow(some, kBw, kBh, 3);
        for (const auto& v : m.moves) if (k.mean <= 25 && v[3] >= 120 && v[2] <= .5f && std::max(std::fabs(v[0]), std::fabs(v[1])) >= .4f) {
            const Shift q{ std::round(4 * v[0]) / 4, std::round(4 * v[1]) / 4 };
            if (std::none_of(k.moves.begin(), k.moves.end(), [&](const Shift& o) { return apart(o, q) < .01f; })) k.moves.push_back(q);
        }
    }
    const int64_t j = a - kFuture;
    if (j >= 0) { s.decideAreas(j); s.prepareFigures(j); }
}

void AreaFgRules::decide(int64_t m, AreaFgDecision& out) { s_->decideFigures(m, out); }

bool AreaFgRules::settle(const uint8_t* spots, int looks, bool finished, AreaFgDecision& out)
{
    auto& s = *s_; const int64_t m = out.interval; auto& c = s.at(m);
    static const auto tiles = [] { std::vector<uint16_t> t(static_cast<size_t>(kHalf)); for (int i = 0; i < kHalf; ++i) t[size_t(i)] = uint16_t(i / kHalfW / 6 * kTw + i % kHalfW / 6); return t; }();
    auto tile = [](int i) { return size_t(tiles[size_t(i)]); };
    // The spots of one look that are large enough.
    auto found = [&](int look, int value) {
        Mask one(static_cast<size_t>(kHalf)); for (size_t i = 0; i < one.size(); ++i) one[i] = spots[size_t(look * kHalf) + i] == value;
        const auto p = pieces(open(one, kHalfW, kHalfH, true), kHalfW, kHalfH);
        for (size_t i = 0; i < one.size(); ++i) one[i] = p.id[i] && p.size[size_t(p.id[i])] >= kSpot;
        return one;
    };
    bool changed = false; Mask torn(size_t(kTiles), 0);
    if (spots && finished) {
        const Mask one = found(looks - 1, 1); --looks;
        // Sliding areas: the connected one as a whole, when more than a trace of it is torn.
        Mask slides(size_t(kTiles), 0); const Mask slide = halfOf(c.areas, 1); for (int i = 0; i < kHalf; ++i) if (slide[size_t(i)]) slides[tile(i)] = 1;
        const auto area = pieces(grow(slides, kTw, kTh, 1), kTw, kTh); std::vector<int> bad(area.size.size(), 0);
        // Only where it meets what keeps the original: beside something else that is filled it hides or shows a part of that.
        Mask kept = halfOf(out.figures, 0), other = halfOf(out.figures, 1); for (size_t i = 0; i < other.size(); ++i) other[i] = !kept[i] && !other[i];
        kept = grow(kept, kHalfW, kHalfH, 4); other = grow(other, kHalfW, kHalfH, 4);
        for (int i = 0; i < kHalf; ++i) if (one[size_t(i)] && kept[size_t(i)] && !other[size_t(i)]) ++bad[size_t(area.id[tile(i)])];
        for (size_t t = 0; t < size_t(kTiles); ++t) if (const auto q = size_t(area.id[t]); q && float(bad[q]) > kSpot + kTorn * 36 * float(area.size[q])) torn[t] = 1;
        for (int t = 0; t < kTiles; ++t) if (torn[size_t(t)]) for (int y = 0; y < 12; ++y) { uint8_t* o = c.areas.data() + (t / kTw * 12 + y) * 960 + t % kTw * 12; for (int x = 0; x < 12; ++x) if (o[x] == 1) { o[x] = 0; changed = true; } }
        // What is filled beside it does not fit any more, and what is torn itself neither.
        for (int i = 0; i < kHalf; ++i) if (one[size_t(i)]) torn[tile(i)] = 1;
        torn = grow(torn, kTw, kTh, 1);
    }
    std::vector<State::Step> stay;
    if (!s.steps.empty()) {
        Mask hit[4];
        for (int gap = 1; gap <= 3; ++gap) {
            // The whole connected figure goes back, else its parts no longer fit together.
            Mask filled(size_t(kTiles), 0); for (const auto& step : s.steps) if (step.gap == gap) for (size_t t = 0; t < size_t(kTiles); ++t) filled[t] = filled[t] || step.where[t];
            if (!out.check.empty()) for (int i = 0; i < kHalf; ++i) if (out.check[size_t(i)] == gap) filled[tile(i)] = 1;
            const auto figure = pieces(grow(filled, kTw, kTh, 1), kTw, kTh); Mask bad(figure.size.size(), !spots);
            for (int look = 0; spots && look < looks; ++look) { const Mask one = found(look, gap); for (int i = 0; i < kHalf; ++i) if (one[size_t(i)]) bad[size_t(figure.id[tile(i)])] = 1; }
            for (size_t t = 0; t < size_t(kTiles); ++t) if (torn[t]) bad[size_t(figure.id[t])] = 1;
            hit[gap].assign(size_t(kTiles), 0); for (size_t t = 0; t < size_t(kTiles); ++t) hit[gap][t] = figure.id[t] && bad[size_t(figure.id[t])];
            for (int q = 0; q < gap; ++q) for (size_t t = 0; t < size_t(kTiles); ++t) if (hit[gap][t]) s.at(m + q).back[t] = 1;
        }
        for (auto& step : s.steps) {
            bool bad = false; for (size_t t = 0; !bad && t < size_t(kTiles); ++t) bad = step.where[t] && hit[step.gap][t];
            if (bad) s.clear(m, step); else stay.push_back(std::move(step));
        }
        changed = changed || stay.size() != s.steps.size(); s.steps = std::move(stay);
    }
    out.check.clear();
    if (changed) { s.together(m); s.put(m, out); s.takeOut(m, out); }
    return changed;
}

// Whether everything slides, judged by up to four intervals before and after this one, as far as they belong together.
bool AreaFgRules::State::slides(int64_t k)
{
    int64_t first = k, last = k;
    while (first > std::max<int64_t>(0, k - 4) && at(first - 1).slide.known) --first;
    while (last < k + kFuture + 2 && at(last).slide.known && at(last + 1).slide.known) ++last;
    std::vector<SlideStep> steps; for (int64_t j = first; j <= last; ++j) steps.push_back(at(j).slide);
    return slidesAsAWhole(steps, size_t(k - first), k && at(k - 1).whole);
}

// Which points slide, checked against the movements the last pictures agree on.
void AreaFgRules::State::decideAreas(int64_t k)
{
    auto& c = at(k); const Plane &P = c.gray, &Q = at(k + 1).gray;
    const int enough = int(std::min<int64_t>(kSteady, k + 1 + kFuture));      // right after the start there are no more pictures
    // Movements with enough votes.
    struct Vote { Shift v; std::vector<int64_t> when; };
    std::vector<Vote> votes;
    for (int64_t j = std::max<int64_t>(0, k - kVotes); j <= k + kFuture; ++j) for (const auto& v : at(j).moves) {
        auto it = std::find_if(votes.begin(), votes.end(), [&](const Vote& o) { return apart(o.v, v) < .01f; });
        if (it == votes.end()) votes.push_back({ v, { j } }); else it->when.push_back(j);
    }
    std::stable_sort(votes.begin(), votes.end(), [](const Vote& a, const Vote& b) { return a.when.size() > b.when.size(); });
    std::vector<Shift> moves;
    for (const auto& v : votes) {
        std::vector<int64_t> when; for (const auto& o : votes) if (apart(o.v, v.v) <= .5f) when.insert(when.end(), o.when.begin(), o.when.end());
        std::sort(when.begin(), when.end()); when.erase(std::unique(when.begin(), when.end()), when.end());
        const auto close = std::count_if(when.begin(), when.end(), [&](int64_t j) { return std::abs(j - k) <= 12; });
        if ((close >= enough || when.size() >= 20) && std::all_of(moves.begin(), moves.end(), [&](const Shift& o) { return apart(o, v.v) > .3f; })) moves.push_back(v.v);
        if (moves.size() == 4) break;
    }
    // Steady: moving for some pictures in a row; what slides in from outside cannot have moved before.
    Mask steady(static_cast<size_t>(kBlocks));
    for (int i = 0; i < kBlocks; ++i) {
        const auto u = size_t(i); const int y = i / kBw, x = i % kBw; int need = enough;
        for (const auto& v : moves) if ((v.y < 0 && y >= kBh - kEdge) || (v.y > 0 && y < kEdge) || (v.x < 0 && x >= kBw - kEdge) || (v.x > 0 && x < kEdge)) need = kFuture + 1;
        past[u] = c.moving[u] ? past[u] + 1 : 0; int run = past[u]; bool go = c.moving[u];
        for (int q = 1; q <= kFuture; ++q) { go = go && at(k + q).moving[u]; run += go; }
        steady[u] = run >= need;
    }
    // In a pan every picture is new everywhere, whatever else happens in it.
    if ((c.whole = slides(k))) { c.areas.assign(size_t(kFull), 1); std::fill(doubt.begin(), doubt.end(), 0.f); return; }
    // Takes the class away from the blocks where `f` says so.
    auto empty = [&](auto&& f) { for (int b = 0; b < kBlocks; ++b) if (f(size_t(b))) for (int y = 0; y < 4; ++y) { uint8_t* o = c.areas.data() + (b / kBw * 4 + y) * 960 + b % kBw * 4; for (int x = 0; x < 4; ++x) if (o[x] == 1) o[x] = 0; } };
    c.areas = c.answer; for (int y = 0; y < 540; ++y) { const uint8_t* a = steady.data() + y / 4 * kBw; uint8_t* o = c.areas.data() + y * 960; for (int x = 0; x < kBw; ++x) if (!a[x]) std::memset(o + 4 * x, 0, 4); }
    auto ones = blocksOfFull(c.areas, 1); const bool any = std::any_of(ones.begin(), ones.end(), [](int v) { return v > 0; });
    if (c.mean > 25) return;
    Plane d, r1, r2, t; difference(Q, P, t); box(t, d, kHalfW, kHalfH, 2);
    Mask sure(size_t(kHalf), 0), big(static_cast<size_t>(kHalf));
    for (size_t i = 0; i < size_t(kHalf); ++i) big[i] = d[i] > 5;
    if (any && !moves.empty()) {
        Mask some(static_cast<size_t>(kBlocks)); for (size_t i = 0; i < some.size(); ++i) some[i] = ones[i] > 0;
        const Mask close = grow(some, kBw, kBh, 6); Plane look;
        for (const auto& v : moves) {
            moved(P, look, kHalfW, kHalfH, -v.y / 2, -v.x / 2); difference(Q, look, t); box(t, r1, kHalfW, kHalfH, 2);
            moved(Q, look, kHalfW, kHalfH, v.y / 2, v.x / 2); difference(P, look, t); box(t, r2, kHalfW, kHalfH, 2);
            const int my = int(std::ceil(std::fabs(v.y) / 2)) + 2, mx = int(std::ceil(std::fabs(v.x) / 2)) + 2;
            Mask good(static_cast<size_t>(kHalf)), wrong(static_cast<size_t>(kHalf));
            for (int y = 0; y < kHalfH; ++y) {
                const uint8_t* there = close.data() + y / 2 * kBw; const bool edge = v.y != 0 && (y < my || y >= kHalfH - my);
                for (int x = 0; x < kHalfW; ++x) {
                    const auto i = size_t(y * kHalfW + x); if (!big[i]) continue;
                    const float r = edge || (v.x != 0 && (x < mx || x >= kHalfW - mx)) ? 0.f : std::min(r1[i], r2[i]);
                    good[i] = there[x / 2] && r < .3f * d[i]; wrong[i] = r > .8f * d[i];
                }
            }
            good = growCross(open(good, kHalfW, kHalfH, false), kHalfW, kHalfH, std::max(my, mx) - 1); wrong = growCross(wrong, kHalfW, kHalfH, 1);
            for (size_t i = 0; i < size_t(kHalf); ++i) if (good[i] && !wrong[i]) sure[i] = 1;
        }
        for (int y = 0; y < 540; ++y) { const uint8_t* a = sure.data() + y / 2 * kHalfW; uint8_t* o = c.areas.data() + y * 960; for (int x = 0; x < 960; ++x) if (a[x / 2] && !o[x]) o[x] = 1; }
    }
    // Pieces whose change no movement explains are drawn on their own: they keep the original.
    const Mask slide = halfOf(c.areas, 1); auto one = [&](size_t i) { return slide[i] != 0; };
    const auto oneCount = blocksOfHalf(one);
    auto lost = [&](int channel, auto&& where) {
        const uint8_t* s = c.search.data() + channel; Mask seeds(size_t(kHalf), 0), weak(size_t(kHalf), 0);
        for (int y = 6; y < kHalfH - 6; ++y) for (int x = 6; x < kHalfW - 6; ++x) {
            const auto i = size_t(y * kHalfW + x); const int left = s[4 * i], change = s[4 * i + 2];
            if (!where(i) || change <= 20) continue;
            weak[i] = float(left) > kLeftLow; seeds[i] = change > 32 && float(left) > kLeftHigh;
        }
        seeds = open(seeds, kHalfW, kHalfH, false);
        const auto a = blocksOfHalf([&](size_t i) { return seeds[i]; }), b = blocksOfHalf([&](size_t i) { return weak[i]; });
        Mask sa(static_cast<size_t>(kBlocks)), sb(static_cast<size_t>(kBlocks)); for (size_t i = 0; i < sa.size(); ++i) { sa[i] = a[i] > 0; sb[i] = b[i] > 0; }
        Mask g = grow(reach(sa, sb, kBw, kBh), kBw, kBh, 1); const auto p = pieces(g, kBw, kBh);
        for (size_t i = 0; i < g.size(); ++i) g[i] = p.id[i] && p.size[size_t(p.id[i])] >= 15;
        return g;
    };
    Mask g = lost(0, one), rest(static_cast<size_t>(kBlocks)); size_t left = 0;
    for (size_t i = 0; i < rest.size(); ++i) { rest[i] = oneCount[i] > 0 && !g[i]; left += rest[i]; }
    if (left && left < rest.size()) {
        Mask outside(rest.size()); for (size_t i = 0; i < rest.size(); ++i) outside[i] = !rest[i];
        outside = grow(outside, kBw, kBh, 6);
        const Mask more = lost(1, [&](size_t i) { const size_t b = i / size_t(kHalfW) / 2 * size_t(kBw) + i % size_t(kHalfW) / 2; return one(i) && rest[b] && outside[b]; });
        for (size_t i = 0; i < g.size(); ++i) g[i] = g[i] || more[i];
    }
    {   // small islands that touch such a piece belong to it
        Mask f(rest.size()); for (size_t i = 0; i < f.size(); ++i) f[i] = oneCount[i] >= 2 && !g[i];
        const auto p = pieces(f, kBw, kBh); const Mask by = grow(g, kBw, kBh, 1); Mask touch(p.size.size(), 0);
        for (size_t i = 0; i < f.size(); ++i) if (by[i] && f[i]) touch[size_t(p.id[i])] = 1;
        for (size_t i = 0; i < f.size(); ++i) if (p.id[i] && touch[size_t(p.id[i])] && p.size[size_t(p.id[i])] < 125) g[i] = 1;
    }
    Mask z(rest.size()); for (size_t i = 0; i < z.size(); ++i) z[i] = g[i] && oneCount[i] > 0;
    const auto sureCount = blocksOfHalf([&](size_t i) { return sure[i]; });
    {
        const auto all = blocksOfHalf([&](size_t i) { return big[i] && one(i); }), explained = blocksOfHalf([&](size_t i) { return big[i] && one(i) && sure[i]; });
        const auto p = pieces(z, kBw, kBh); std::vector<int> s0(p.size.size(), 0), s1(p.size.size(), 0);
        for (size_t i = 0; i < z.size(); ++i) { s0[size_t(p.id[i])] += all[i]; s1[size_t(p.id[i])] += explained[i]; }
        for (size_t i = 0; i < z.size(); ++i) { const auto q = size_t(p.id[i]); z[i] = q && float(s1[q]) < .5f * float(std::max(s0[q], 1)) && sureCount[i] < 2; }
    }
    {   // crumbs that stay behind go with them
        ones = blocksOfFull(c.areas, 1);
        Mask f(z.size()); for (size_t i = 0; i < f.size(); ++i) f[i] = ones[i] >= 8 && !z[i];
        const auto p = pieces(f, kBw, kBh); const auto change = blocksOfHalf([&](size_t i) { return big[i]; });
        struct Box { int x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1; }; std::vector<Box> where(p.size.size());
        for (int i = 0; i < kBlocks; ++i) if (const int q = p.id[size_t(i)]) { auto& b = where[size_t(q)]; const int x = i % kBw, y = i / kBw; b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y); b.x1 = std::max(b.x1, x); b.y1 = std::max(b.y1, y); }
        for (size_t q = 1; q < p.size.size(); ++q) {
            if (p.size[q] >= 250) continue;
            int around = 0, busy = 0; const auto& b = where[q];
            for (int y = std::max(0, b.y0 - 2); y <= std::min(kBh - 1, b.y1 + 2); ++y) for (int x = std::max(0, b.x0 - 2); x <= std::min(kBw - 1, b.x1 + 2); ++x) {
                if (p.id[size_t(y * kBw + x)]) continue;
                bool touches = false; for (int v = std::max(0, y - 2); !touches && v <= std::min(kBh - 1, y + 2); ++v) for (int u = std::max(0, x - 2); u <= std::min(kBw - 1, x + 2); ++u) if (p.id[size_t(v * kBw + u)] == int(q)) { touches = true; break; }
                if (touches) { ++around; busy += change[size_t(y * kBw + x)]; }
            }
            if (p.size[q] < 8 || (around > 3 && float(busy) / 4 > .4f * float(around)))
                for (int y = b.y0; y <= b.y1; ++y) for (int x = b.x0; x <= b.x1; ++x) if (p.id[size_t(y * kBw + x)] == int(q)) z[size_t(y * kBw + x)] = 1;
        }
    }
    empty([&](size_t b) { return z[b] != 0; });
    // What lies beside a sliding area has to stand still or hold its drawing. Where it moves on in every picture
    // too, only a part of a moving picture was recognised: filled alone, it would tear at its edges.
    if (k && at(k - 1).cut) std::fill(doubt.begin(), doubt.end(), 0.f);
    ones = blocksOfFull(c.areas, 1); Mask slides(size_t(kBlocks), 0); for (size_t i = 0; i < slides.size(); ++i) slides[i] = ones[i] > 0;
    const auto p = pieces(grow(slides, kBw, kBh, 2), kBw, kBh); const size_t many = p.size.size();
    if (many < 2) return;
    std::vector<int> beside(many, 0), moves2(many, 0), restless(size_t(kBlocks), 0); std::vector<float> before(many, 0), size(many, 0);
    const Mask kept = halfOf(c.areas, 0), lines = uneven(P, kHalfW, kHalfH, 2, 12);
    for (int y = 2; y < kHalfH - 2; ++y) for (int x = 2; x < kHalfW - 2; ++x) {
        const auto i = size_t(y * kHalfW + x), b = size_t(y / 2 * kBw + x / 2); const auto q = size_t(p.id[b]);
        if (q && kept[i] && lines[i]) { ++beside[q]; moves2[q] += big[i]; restless[b] += big[i]; }
    }
    for (size_t i = 0; i < size_t(kBlocks); ++i) if (p.id[i]) { before[size_t(p.id[i])] += doubt[i]; ++size[size_t(p.id[i])]; }
    Mask drop(many, 0);
    // The same right at the border, whatever is there: what moves on would be cut in two.
    std::vector<int> border(many, 0), cut2(many, 0);
    {
        Mask filled(static_cast<size_t>(kHalf)); for (size_t i = 0; i < filled.size(); ++i) filled[i] = !kept[i];
        const Mask close = grow(filled, kHalfW, kHalfH, 3);
        for (int i = 0; i < kHalf; ++i) if (close[size_t(i)] && kept[size_t(i)]) if (const auto b = size_t(i / kHalfW / 2 * kBw + i % kHalfW / 2), q = size_t(p.id[b]); q) { const bool changes = std::fabs(P[size_t(i)] - Q[size_t(i)]) > 10; ++border[q]; cut2[q] += changes; restless[b] += changes; }
    }
    for (size_t q = 1; q < many; ++q) {
        const float share = std::max(beside[q] >= 100 ? float(moves2[q]) / float(beside[q]) / kBeside : 0.f, cut2[q] > kCut ? float(cut2[q]) / float(border[q]) / kCutArea : 0.f), old = before[q] / size[q];
        before[q] = old > 0 ? .6f * old + .4f * share : share; drop[q] = before[q] > 1;
    }
    for (size_t i = 0; i < size_t(kBlocks); ++i) if (p.id[i]) doubt[i] = before[size_t(p.id[i])];
    if (std::none_of(drop.begin(), drop.end(), [](uint8_t v) { return v != 0; })) return;
    // A part that stands by itself on a flat ground with nothing moving around it goes on: credits beside a small picture.
    Mask drawn(size_t(kBlocks), 0);
    for (int i = 0; i < kBlocks; ++i) if (slides[size_t(i)]) {
        const int y = i / kBw * 2, x = i % kBw * 2; float low = 255, high = 0;
        for (int v = std::max(0, y - 1); v <= std::min(kHalfH - 1, y + 2); ++v) for (int u = std::max(0, x - 1); u <= std::min(kHalfW - 1, x + 2); ++u) { const auto h = size_t(v * kHalfW + u); low = std::min({ low, P[h], Q[h] }); high = std::max({ high, P[h], Q[h] }); }
        drawn[size_t(i)] = high - low > 12;
    }
    const auto own = pieces(drawn, kBw, kBh); std::vector<int> around(own.size.size(), 0);
    for (int i = 0; i < kBlocks; ++i) if (restless[size_t(i)]) {
        const int y = i / kBw, x = i % kBw; std::vector<int> seen;
        for (int v = std::max(0, y - 2); v <= std::min(kBh - 1, y + 2); ++v) for (int u = std::max(0, x - 2); u <= std::min(kBw - 1, x + 2); ++u)
            if (const int o = own.id[size_t(v * kBw + u)]; o && std::find(seen.begin(), seen.end(), o) == seen.end()) { seen.push_back(o); around[size_t(o)] += restless[size_t(i)]; }
    }
    Mask stays(size_t(kBlocks), 0), goes(size_t(kBlocks), 0);
    for (size_t i = 0; i < size_t(kBlocks); ++i) if (const auto o = size_t(own.id[i])) (around[o] > std::min(kSpot, own.size[o] / 2) ? stays : goes)[i] = 1;
    goes = grow(goes, kBw, kBh, 4); stays = grow(stays, kBw, kBh, 1);
    const auto whole = pieces(goes, kBw, kBh); for (size_t i = 0; i < goes.size(); ++i) goes[i] = goes[i] && whole.size[size_t(whole.id[i])] >= 500;   // no crumbs
    empty([&](size_t b) { return drop[size_t(p.id[b])] && (stays[b] || !goes[b]); });
}

void AreaFgRules::State::prepareFigures(int64_t k)
{
    auto& c = at(k); const auto &now = c.rgb, &next = at(k + 1).rgb;
    const Mask kept = halfOf(c.areas, 0);
    c.keptChange = tilesOfHalf([&](size_t i) { return kept[i] ? c.change[i] : 0.f; }); c.allChange = tilesOfHalf([&](size_t i) { return c.change[i]; });
    box(c.keptChange, c.keptSmooth, kTw, kTh, 2); box(c.allChange, c.allSmooth, kTw, kTh, 2);
    std::array<int, 512> a{}, b{}; int count = 0;
    auto lit = [](const std::vector<uint8_t>& p, size_t i) { return std::max({ p[4 * i], p[4 * i + 1], p[4 * i + 2] }) > 12; };
    auto colour = [](const std::vector<uint8_t>& p, size_t i) { return size_t((p[4 * i] / 32) * 64 + (p[4 * i + 1] / 32) * 8 + p[4 * i + 2] / 32); };
    for (size_t i = 0; i < size_t(kBlocks); ++i) {
        if (c.areas[(i / size_t(kBw)) * 4 * 960 + (i % size_t(kBw)) * 4] || (!lit(now, i) && !lit(next, i))) continue;
        ++a[colour(now, i)]; ++b[colour(next, i)]; ++count;
    }
    int same = 0; for (size_t i = 0; i < 512; ++i) same += std::min(a[i], b[i]);
    c.cut = !c.whole && 1 - float(same) / float(std::max(count, 1)) > .5f;
}

// The rhythm of every tile for intervals m .. m+2: how long its drawing has been and will be held.
void AreaFgRules::State::rhythm(int64_t m, bool all, std::array<std::vector<uint8_t>, 3>& classes, Mask& moving)
{
    for (auto& c : classes) c.assign(size_t(kTiles), 0);
    moving.assign(size_t(kTiles), 0);
    const int64_t lo = std::max(shot, m - kNear); int64_t end = m + kFuture + 1; bool cut = false;
    for (int64_t j = m; j < m + kFuture + 1; ++j) if (at(j).cut) { end = j + 1; cut = true; break; }
    if (end - lo < 2) return;
    const int N = int(end - lo) - (cut ? 1 : 0);          // the change at the cut itself is no drawing of this shot
    auto energy = [&](int64_t j) -> const Plane& { return all ? at(j).allChange : at(j).keptChange; };
    auto smooth = [&](int i) -> const Plane& { return all ? at(lo + i).allSmooth : at(lo + i).keptSmooth; };
    std::vector<Mask> isNew(static_cast<size_t>(N), Mask(size_t(kTiles)));
    for (int i = 0; i < N; ++i) {
        Plane most(size_t(kTiles), 0.f), least(size_t(kTiles), 0.f); for (int q = std::max(0, i - 4); q <= std::min(N - 1, i + 4); ++q) widen(least, most, smooth(q));
        const Plane& s = smooth(i); for (size_t t = 0; t < size_t(kTiles); ++t) isNew[size_t(i)][t] = s[t] > std::max(.6f, .5f * most[t]);
    }
    const int64_t stop = std::min(m + kFuture + 1, lo + N);
    for (size_t t = 0; t < size_t(kTiles); ++t) {
        std::array<int, 24> before{}, after{}; int last = 0; for (int i = 0; i < N; ++i) { before[size_t(i)] = last; if (isNew[size_t(i)][t]) last = i + 1; }
        int next = -1; for (int i = N - 1; i >= 0; --i) { if (isNew[size_t(i)][t]) next = i + 1; after[size_t(i)] = next; }
        for (int64_t j = m; j < stop; ++j) {
            const int i = int(j - lo); int p = before[size_t(i)]; const int e = after[size_t(i)];
            if (e >= 0 && e - p > 3) p = e - 3;
            const int g = e < 0 || p > i ? 0 : e - p, d = i - p;
            if (g >= 1 && g <= 3 && d >= 0 && d < g) classes[size_t(j - m)][t] = uint8_t(classOf(g, d));
        }
    }
    auto value = [&](int64_t j, size_t t) { return j >= lo && j < lo + N ? energy(j)[t] : 0.f; };
    for (int64_t j = m; j < stop; ++j) {
        Plane weight(static_cast<size_t>(kTiles)); Mask seen(static_cast<size_t>(kTiles));
        for (size_t t = 0; t < size_t(kTiles); ++t) {
            seen[t] = std::max({ value(j - 1, t), value(j, t), value(j + 1, t) }) > .8f;
            weight[t] = .05f + std::max({ value(j - 2, t), value(j - 1, t), value(j, t), value(j + 1, t), value(j + 2, t) });
        }
        const Mask act = grow(seen, kTw, kTh, 1); auto& c = classes[size_t(j - m)]; const auto old = c;
        for (int y = 0; y < kTh; ++y) for (int x = 0; x < kTw; ++x) {
            if (!act[size_t(y * kTw + x)]) { c[size_t(y * kTw + x)] = 0; continue; }
            float v[7]{}; for (int q = -1; q <= 1; ++q) for (int r = -1; r <= 1; ++r) { const auto u = size_t(std::clamp(y + q, 0, kTh - 1) * kTw + std::clamp(x + r, 0, kTw - 1)); v[old[u]] += weight[u]; }
            c[size_t(y * kTw + x)] = uint8_t(std::max_element(v, v + 7) - v);
        }
        if (j == m) moving = act;
    }
}

// Figures: a step from one drawing to the next is filled when nothing in it appears out of nowhere.
void AreaFgRules::State::decideFigures(int64_t m, AreaFgDecision& out)
{
    if (m && at(m - 1).cut) shot = m;
    auto& c = at(m); Mask unused; steps.clear();
    rhythm(m, false, C, active); rhythm(m, true, A, unused);
    auto K = [&](int q) -> std::vector<uint8_t>& { return this->K(m, q); };
    for (size_t t = 0; t < size_t(kTiles); ++t) if (K(0)[t]) C[0][t] = K(0)[t];
    auto keptBlock = [&](size_t i) { return c.areas[(i / size_t(kBw)) * 4 * 960 + (i % size_t(kBw)) * 4] == 0; };
    double sum = 0, square = 0, count = 0;
    for (size_t i = 0; i < size_t(kBlocks); ++i) if (keptBlock(i)) {
        const uint8_t* p = c.rgb.data() + 4 * i; if (std::max({ p[0], p[1], p[2] }) <= 12) continue;
        for (int q = 0; q < 3; ++q) { sum += p[q]; square += double(p[q]) * p[q]; ++count; }
    }
    const float contrast = count ? std::max(8.f, float(std::sqrt(std::max(0., square / count - sum / count * sum / count)))) : 8.f;
    for (int gap = 1; gap <= 3; ++gap) {
        bool cut = false; for (int q = 0; q < gap; ++q) cut = cut || at(m + q).cut || at(m + q).whole;      // in a pan nothing is held
        if (cut) continue;
        Mask z(size_t(kTiles), 0); bool any = false;
        for (int q = 0; q < gap; ++q) for (size_t t = 0; t < size_t(kTiles); ++t) if (C[size_t(q)][t] == classOf(gap, q) && !K(q)[t]) { z[t] = 1; any = true; }
        if (!any) continue;
        const auto& gone = c.gone[size_t(gap - 1)]; Mask mo(static_cast<size_t>(kBlocks)), bad(static_cast<size_t>(kBlocks));
        for (size_t i = 0; i < size_t(kBlocks); ++i) { mo[i] = keptBlock(i) && gone[2 * i + 1] > 3; bad[i] = mo[i] && gone[2 * i] > .3f * contrast; }
        bad = open(bad, kBw, kBh, true);
        std::vector<int> M(size_t(kTiles), 0), B(size_t(kTiles), 0);
        for (int i = 0; i < kBlocks; ++i) { const auto t = size_t(i / kBw / 3 * kTw + i % kBw / 3); M[t] += mo[size_t(i)]; B[t] += bad[size_t(i)]; }
        int moving = 0; for (size_t t = 0; t < size_t(kTiles); ++t) if (z[t]) moving += M[t];
        if (moving < 8) continue;
        const auto p = pieces(growCross(z, kTw, kTh, 1), kTw, kTh);
        // Something whole that the other drawing does not have.
        const auto out1 = pieces(bad, kBw, kBh); Mask whole(p.size.size(), 0);
        for (int i = 0; i < kBlocks; ++i) if (const int o = out1.id[size_t(i)]; o && out1.size[size_t(o)] >= kWhole) whole[size_t(p.id[size_t(i / kBw / 3 * kTw + i % kBw / 3)])] = 1;
        std::vector<int> size(p.size.size(), 0), early(p.size.size(), 0), changed(p.size.size(), 0), lostHere(p.size.size(), 0);
        for (size_t t = 0; t < size_t(kTiles); ++t) if (z[t]) {
            const auto q = size_t(p.id[t]); ++size[q]; changed[q] += M[t]; lostHere[q] += B[t]; float most = 0;
            for (int i = 0; i + 1 < gap; ++i) most = std::max(most, at(m + i).keptChange[t]);
            early[q] += gap > 1 && most > std::max(6.f, .5f * at(m + gap - 1).keptChange[t]);
        }
        for (size_t q = 1; q < p.size.size(); ++q) {
            if (whole[q] || float(early[q]) > .25f * float(size[q]) || float(lostHere[q]) > kLost * float(std::max(changed[q], 1))) continue;
            Step s{ gap, Mask(size_t(kTiles), 0), Mask(static_cast<size_t>(kTiles)) };
            for (size_t t = 0; t < size_t(kTiles); ++t) {
                s.moving[t] = M[t] >= 2; if (!z[t] || size_t(p.id[t]) != q) continue;
                s.where[t] = 1; for (int i = 0; i < gap; ++i) if (C[size_t(i)][t] == classOf(gap, i) && !K(i)[t]) K(i)[t] = uint8_t(classOf(gap, i));
            }
            steps.push_back(std::move(s));
        }
    }
    together(m); put(m, out);
    // What has to be checked: everything of the figures that is filled from here on.
    out.check.clear(); out.around = 1u << 2;
    for (int q = 0; q < 3 && !at(m + q).cut; ++q) out.around |= 1u << (3 + q);
    for (int q = 1; q <= 2 && m - q >= 0 && !at(m - q).cut; ++q) out.around |= 1u << (2 - q);
    if (steps.empty()) { takeOut(m, out); return; }
    while (seams(m, out)) { together(m); put(m, out); }
    takeOut(m, out);
    Mask marks(size_t(kHalf), 0); bool any = false;
    for (int gap = 1; gap <= 3; ++gap) {
        const auto k = uint8_t(classOf(gap, 0)); Mask one(static_cast<size_t>(kHalf)); bool some = false;
        for (int y = 0; y < kHalfH; ++y) for (int x = 0; x < kHalfW; ++x) { const auto i = size_t(y * 1920 + x * 2); const bool v = out.figures[i] == k && out.areas[i] != k; one[size_t(y * kHalfW + x)] = v; some = some || v; }
        if (!some) continue;
        one = grow(one, kHalfW, kHalfH, 2); any = true;
        for (size_t i = 0; i < size_t(kHalf); ++i) if (one[i] && !marks[i]) marks[i] = uint8_t(gap);
    }
    if (!any) return;
    out.check = std::move(marks);
}

// Where a filled figure ends, the picture beside it has to stand still during the step: what moves on there
// would be cut in two at the border. Figures with more than a trace of that keep the original.
bool AreaFgRules::State::seams(int64_t m, const AreaFgDecision& out)
{
    bool any = false;
    for (int gap = 1; gap <= 3; ++gap) {
        if (std::none_of(steps.begin(), steps.end(), [&](const Step& s) { return s.gap == gap; })) continue;
        const auto k = uint8_t(classOf(gap, 0)); Mask filled(static_cast<size_t>(kHalf)), kept(static_cast<size_t>(kHalf));
        for (int y = 0; y < kHalfH; ++y) for (int x = 0; x < kHalfW; ++x) { const auto i = size_t(y * 1920 + x * 2), j = size_t(y * kHalfW + x); filled[j] = out.figures[i] == k && out.areas[i] != k; kept[j] = !out.figures[i]; }
        const auto p = pieces(grow(filled, kHalfW, kHalfH, 3), kHalfW, kHalfH); const Plane &a = at(m).gray, &b = at(m + gap).gray;
        std::vector<int> size(p.size.size(), 0), beside(p.size.size(), 0), moves(p.size.size(), 0);
        for (size_t i = 0; i < size_t(kHalf); ++i) if (const auto q = size_t(p.id[i])) { size[q] += filled[i]; if (kept[i]) { ++beside[q]; moves[q] += std::fabs(a[i] - b[i]) > 10; } }
        Mask bad(p.size.size(), 0); bool some = false;
        for (size_t q = 1; q < bad.size(); ++q) { bad[q] = moves[q] > kCut && float(moves[q]) > kCutFigure * float(beside[q]); some = some || bad[q]; }
        if (!some) continue;
        Mask hit(size_t(kTiles), 0); for (int i = 0; i < kHalf; ++i) if (filled[size_t(i)] && bad[size_t(p.id[size_t(i)])]) hit[size_t(i / kHalfW / 6 * kTw + i % kHalfW / 6)] = 1;
        std::vector<Step> stay;
        for (auto& s : steps) {
            bool cut = false; for (size_t t = 0; s.gap == gap && !cut && t < size_t(kTiles); ++t) cut = s.where[t] && hit[t];
            if (!cut) { stay.push_back(std::move(s)); continue; }
            clear(m, s); any = true;
        }
        for (int q = 0; q < gap; ++q) for (size_t t = 0; t < size_t(kTiles); ++t) if (hit[t]) at(m + q).back[t] = 1;
        steps = std::move(stay);
    }
    return any;
}

// A small piece beside a large part of the same figure that is not filled stays with it.
void AreaFgRules::State::together(int64_t m)
{
    auto K = [&](int q) -> std::vector<uint8_t>& { return this->K(m, q); };
    for (bool again = true; again;) {
        again = false; std::vector<Step> stay;
        for (auto& s : steps) {
            const Mask around = grow(s.where, kTw, kTh, 2); int edge = 0, no = 0, all = 0, area = 0; Mask rim(static_cast<size_t>(kTiles)), ref(static_cast<size_t>(kTiles));
            for (size_t t = 0; t < size_t(kTiles); ++t) { const bool e = around[t] && !s.where[t]; edge += e; rim[t] = e && s.moving[t]; ref[t] = s.moving[t] && !s.where[t]; area += s.where[t]; }
            for (int q = 0; q < s.gap; ++q) for (size_t t = 0; t < size_t(kTiles); ++t) {
                if (rim[t] && C[size_t(q)][t]) { ++all; no += !K(q)[t]; }
                ref[t] = ref[t] && C[size_t(q)][t] && !K(q)[t];
            }
            const auto p = pieces(grow(ref, kTw, kTh, 1), kTw, kTh); Mask by(p.size.size(), 0); int size = 0;
            for (size_t t = 0; t < size_t(kTiles); ++t) if (rim[t] && ref[t]) by[size_t(p.id[t])] = 1;
            by[0] = 0; for (size_t t = 0; t < size_t(kTiles); ++t) size += ref[t] && by[size_t(p.id[t])];
            if (float(no) > std::max(.3f * float(all), .15f * float(s.gap * edge)) && float(size) > .5f * float(area)) {
                clear(m, s); again = true;
            } else stay.push_back(std::move(s));
        }
        steps = std::move(stay);
    }
}

void AreaFgRules::State::put(int64_t m, AreaFgDecision& out)
{
    auto& c = at(m); auto K = [&](int q) -> std::vector<uint8_t>& { return this->K(m, q); };
    // Kept tiles around a filled figure that move on the same rhythm join it; a margin around its outline too.
    auto k = K(0); const Mask& back = c.back; const Mask kept = halfOf(c.areas, 0); const Plane share = tilesOfHalf([&](size_t i) { return float(kept[i]); });
    for (int round = 0; round < kSpread; ++round) for (uint8_t q = 2; q < 7; ++q) {
        Mask z(static_cast<size_t>(kTiles)); bool some = false; for (size_t t = 0; t < size_t(kTiles); ++t) { z[t] = k[t] == q; some = some || z[t]; }
        if (!some) continue;
        z = grow(z, kTw, kTh, 1); for (size_t t = 0; t < size_t(kTiles); ++t) if (z[t] && !k[t] && !back[t] && share[t] < .5f && A[0][t] == q) k[t] = q;
    }
    std::vector<uint8_t> margin(size_t(kTiles), 0); const Mask act = grow(active, kTw, kTh, 1);
    for (int y = 0; y < kTh; ++y) for (int x = 0; x < kTw; ++x) {
        const auto t = size_t(y * kTw + x); if (k[t] || !act[t] || back[t]) continue;
        for (int v = std::max(0, y - kMargin); v <= std::min(kTh - 1, y + kMargin); ++v) for (int u = std::max(0, x - kMargin); u <= std::min(kTw - 1, x + kMargin); ++u) margin[t] = std::max(margin[t], k[size_t(v * kTw + u)]);
    }
    out.interval = m; out.cut = c.cut; out.areas = c.areas; out.figures = c.areas; out.used = {}; out.usedAreas = {};
    for (uint8_t a = 0; a < 7; ++a) out.usedAreas[a] = uint32_t(std::count(c.areas.begin(), c.areas.end(), a));
    out.used = out.usedAreas;
    for (int t = 0; t < kTiles; ++t) if (const uint8_t own = k[size_t(t)], beside = margin[size_t(t)]; own || beside) for (int y = 0; y < 12; ++y) {
        uint8_t* o = out.figures.data() + (t / kTw * 12 + y) * 960 + t % kTw * 12;
        for (int x = 0; x < 12; ++x) {
            const uint8_t a = o[x]; --out.used[a];
            if (own && (!a || A[0][size_t(t)] == own)) o[x] = own;
            if (a && beside) o[x] = beside;
            ++out.used[o[x]];
        }
    }
}

// Where a figure that keeps the original is in the picture: kept before or after it, and something moves near by.
Mask AreaFgRules::State::hole(int64_t n)
{
    Mask kept(size_t(kHalf), 0), moves(static_cast<size_t>(kHalf));
    for (int64_t j = std::max<int64_t>(0, n - 1); j <= n; ++j) { uint8_t* o = kept.data(); for (int y = 0; y < kHalfH; ++y) { const uint8_t* p = at(j).areas.data() + y * 1920; for (int x = 0; x < kHalfW; ++x, p += 2) *o++ |= !p[0] | !p[1] | !p[960] | !p[961]; } }
    Plane low = at(n).gray, high = low, range;
    for (int64_t j = std::max<int64_t>(0, n - 6); j <= n + kDelay - 2; ++j) widen(low, high, at(j).gray);
    for (size_t i = 0; i < size_t(kHalf); ++i) high[i] -= low[i];
    box(high, range, kHalfW, kHalfH, 1); for (size_t i = 0; i < size_t(kHalf); ++i) moves[i] = range[i] > 4;
    moves = grow(moves, kHalfW, kHalfH, 20);
    for (size_t i = 0; i < size_t(kHalf); ++i) kept[i] = kept[i] && moves[i];
    kept = grow(kept, kHalfW, kHalfH, 1); for (auto& v : kept) v = v ? 255 : 0;
    return kept;
}

void AreaFgRules::State::takeOut(int64_t m, AreaFgDecision& out)
{
    // A check of this interval changes only its own areas, which count for the first three pictures alone.
    if (!m || out.holes.empty() || out.holes.back().first != m + 2) { out.holes.clear(); for (int64_t n = m ? m + 2 : 0; n <= m + 2; ++n) out.holes.emplace_back(n, hole(n)); }
    for (int q = -2; q <= 2; ++q) out.jump[size_t(q + 2)] = m + q < 0 || at(m + q).cut || at(m + q).mean > 25;
    // Beside a figure: something is drawn there and keeps the original (an empty ground beside letters is no figure).
    const auto &now = at(m).areas, &next = at(m + 1).areas; const auto& g = at(m).gray;
    Mask slides(static_cast<size_t>(kHalf)), some(size_t(kBlocks), 0);
    for (int y = 0; y < kHalfH; ++y) for (int x = 0; x < kHalfW; ++x) { const auto i = size_t(y * 1920 + x * 2); slides[size_t(y * kHalfW + x)] = now[i] && next[i]; }
    slides = grow(slides, kHalfW, kHalfH, 3);
    const Mask lines = uneven(g, kHalfW, kHalfH, 1, 12);
    for (int y = 1; y < kHalfH - 1; ++y) for (int x = 1; x < kHalfW - 1; ++x) if (const auto i = size_t(y * kHalfW + x); lines[i] && !slides[i]) some[size_t(y / 2 * kBw + x / 2)] = 1;
    some = grow(some, kBw, kBh, 10); std::vector<int> slide(size_t(kBlocks), 0);
    for (int y = 0; y < 540; ++y) { const uint8_t *a = out.figures.data() + y * 960, *b = out.areas.data() + y * 960; int* o = slide.data() + y / 4 * kBw; for (int x = 0; x < 960; ++x) if (a[x] == 1) o[x / 4] += b[x] == 1 ? 1 : -100; }
    out.beside.assign(size_t(kBlocks), 0); int count = 0;
    for (size_t i = 0; i < size_t(kBlocks); ++i) { if (some[i] && slide[i] >= 0) out.beside[i] = 255; count += some[i] && slide[i] > 0; }
    out.clean = count >= 4;
}

} // namespace veyra::pipeline
