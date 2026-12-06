#pragma once
// Wrap rules for the enhancement hotkeys (preset / frame generation multiplier).
// Pure functions with no Qt or engine dependency so they test without hardware.
#include <vector>

namespace veyra::ui::hotkey {

// The next multiplier after `current` in an ascending choice list, wrapping to
// the first. A stored value the backend no longer offers (6X after the limit
// dropped to 4X) also wraps to the first. 0 when nothing is offered.
inline int nextMultiplier(const std::vector<int>& choices, int current) {
    if (choices.empty()) return 0;
    for (const int choice : choices)
        if (choice > current) return choice;
    return choices.front();
}

// The position `step` away from `anchor` in a list of `count` entries, wrapping
// both ways. With no anchor (-1) a forward step starts at the first entry and a
// backward step at the last. -1 when the list is empty or step is 0.
inline int cycleTarget(int count, int anchor, int step) {
    if (count <= 0 || step == 0) return -1;
    if (anchor < 0 || anchor >= count) return step > 0 ? 0 : count - 1;
    return ((anchor + step) % count + count) % count;
}

}  // namespace veyra::ui::hotkey
