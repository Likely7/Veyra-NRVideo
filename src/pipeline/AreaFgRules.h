#pragma once

// Decides which area of the picture is drawn on which rhythm, from what
// AreaFgEye measured. Runs on the processor, on small pictures only.
//
// Classes per point (960x540): 0 keeps the original; 1 new in every picture;
// 2, 3 new in every 2nd (this interval is the 1st, 2nd of the hold);
// 4, 5, 6 new in every 3rd.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "AreaFgEye.h"

namespace veyra::pipeline {

struct AreaFgRhythm { int gap, place; };
constexpr std::array<AreaFgRhythm, 7> kAreaFgRhythms{ { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 3, 0 }, { 3, 1 }, { 3, 2 } } };

struct AreaFgDecision {
    int64_t interval = -1;                // between pictures `interval` and `interval` + 1
    std::vector<uint8_t> areas;           // sliding areas only, drawn figures keep the original
    std::vector<uint8_t> figures;         // the figures filled too, each at its own rhythm
    std::array<uint32_t, 7> used{};       // points per class in `figures`
    std::array<uint32_t, 7> usedAreas{};  // points per class in `areas`
    bool cut = false;                     // another shot begins with the next picture
    // For the picture without the figures that keep the original (class 1 beside them):
    bool clean = false;                   // needed in this interval
    std::vector<uint8_t> beside;          // 240x135, 255 beside such a figure
    std::vector<std::pair<int64_t, std::vector<uint8_t>>> holes;    // picture, 480x270: 255 where one is
    std::array<bool, 5> jump{};           // intervals -2 .. +2: nothing in common with the next picture
    // Figures that are filled from here on, to be checked before anything of them is shown:
    std::vector<uint8_t> check;           // 480x270: 1, 2, 3 = the gap to look at, 0 nothing; empty = none
    uint32_t around = 0;                  // bit i: picture interval - 2 + i belongs to the same shot
};

class AreaFgRules {
public:
    static constexpr int kDelay = 7;      // picture n decides interval n - 7
    AreaFgRules();
    ~AreaFgRules();
    void reset();
    // Takes over the next picture's measurements.
    void add(AreaFgMeasured&& measured);
    // Decides interval m, one after the other, each once picture m + kDelay is in.
    void decide(int64_t m, AreaFgDecision& out);
    // The check of that decision: `looks` times 480x270, not 0 where a figure looks like nothing in the drawings around
    // it; nullptr: not checked. Such a figure keeps the original for the whole step. True when `out` changed.
    // `finished`: the last of them is the finished picture; a sliding area that is torn there keeps the original too.
    bool settle(const uint8_t* spots, int looks, bool finished, AreaFgDecision& out);

private:
    struct State;
    std::unique_ptr<State> s_;
};

} // namespace veyra::pipeline
