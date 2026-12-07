// Standalone checks for physical-button remapping. No SDL, console or window.
#include "veyra/remoteplay/GamepadButtonMap.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <utility>

using veyra::remoteplay::ControllerState;
using veyra::remoteplay::GamepadButtonMap;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

constexpr std::uint32_t bit(int source) { return 1u << source; }

// The pairs ControllerInput used to hard-code. Extra SDL buttons stay unbound.
constexpr std::pair<int, std::uint32_t> kHistorical[] = {
    {GamepadButtonMap::South, ControllerState::Cross},
    {GamepadButtonMap::East, ControllerState::Circle},
    {GamepadButtonMap::West, ControllerState::Square},
    {GamepadButtonMap::North, ControllerState::Triangle},
    {GamepadButtonMap::Back, ControllerState::Share},
    {GamepadButtonMap::Guide, ControllerState::PS},
    {GamepadButtonMap::Start, ControllerState::Options},
    {GamepadButtonMap::LeftStick, ControllerState::L3},
    {GamepadButtonMap::RightStick, ControllerState::R3},
    {GamepadButtonMap::LeftShoulder, ControllerState::L1},
    {GamepadButtonMap::RightShoulder, ControllerState::R1},
    {GamepadButtonMap::DpadUp, ControllerState::Up},
    {GamepadButtonMap::DpadDown, ControllerState::Down},
    {GamepadButtonMap::DpadLeft, ControllerState::Left},
    {GamepadButtonMap::DpadRight, ControllerState::Right},
    {GamepadButtonMap::Touchpad, ControllerState::Touchpad},
};
}

int main() {
    const auto identity = GamepadButtonMap::identity();
    check(GamepadButtonMap::Count == 26, "SDL 3.4 button count");
    check(identity.targets().size() == 26, "one target per source");
    for (const auto& [source, output] : kHistorical)
        check(identity.apply(bit(source)) == output, "historical source still maps");
    for (const int extra : {GamepadButtonMap::Misc1, GamepadButtonMap::RightPaddle1,
                            GamepadButtonMap::LeftPaddle1, GamepadButtonMap::RightPaddle2,
                            GamepadButtonMap::LeftPaddle2, GamepadButtonMap::Misc2,
                            GamepadButtonMap::Misc6})
        check(identity.apply(bit(extra)) == 0, "extra key is unbound by default");

    const auto both = bit(GamepadButtonMap::South) | bit(GamepadButtonMap::Touchpad);
    check(identity.apply(both) == (ControllerState::Cross | ControllerState::Touchpad),
          "face and touchpad combine");

    auto touch = identity;
    check(touch.set(GamepadButtonMap::Misc1, ControllerState::Touchpad), "bind extra key to touchpad");
    check(touch.apply(bit(GamepadButtonMap::Misc1)) == ControllerState::Touchpad,
          "extra key clicks the touchpad");
    check(touch.apply(bit(GamepadButtonMap::Touchpad)) == ControllerState::Touchpad,
          "hardware touchpad button stays bound");
    check(touch.apply(bit(GamepadButtonMap::South)) == ControllerState::Cross,
          "face buttons stay put");
    check(touch.set(GamepadButtonMap::RightPaddle1, ControllerState::Share), "bind paddle to share");
    check(touch.apply(bit(GamepadButtonMap::RightPaddle1)) == ControllerState::Share, "paddle clicks share");

    auto swapped = identity;
    check(swapped.set(GamepadButtonMap::South, ControllerState::Circle), "remap south");
    check(swapped.set(GamepadButtonMap::East, ControllerState::Cross), "remap east");
    check(swapped.apply(bit(GamepadButtonMap::South)) == ControllerState::Circle, "south is now circle");
    check(swapped.apply(bit(GamepadButtonMap::East)) == ControllerState::Cross, "east is now cross");
    check(swapped.set(GamepadButtonMap::South, 0), "clear a source");
    check(swapped.apply(bit(GamepadButtonMap::South)) == 0, "cleared source is not forwarded");

    auto rejected = GamepadButtonMap::identity();
    check(!rejected.set(-1, ControllerState::Touchpad), "reject a negative source");
    check(!rejected.set(GamepadButtonMap::Count, ControllerState::Touchpad), "reject a source past the end");
    check(!rejected.set(GamepadButtonMap::Misc1, ControllerState::Cross | ControllerState::Circle),
          "reject two targets on one source");
    check(!rejected.set(GamepadButtonMap::Misc1, 1u << 16), "reject a bit that is not a console button");
    check(rejected == GamepadButtonMap::identity(), "failed edits do not change the map");

    const auto saved = touch.targets();
    const auto loaded = GamepadButtonMap::fromTargets(saved);
    check(loaded && *loaded == touch, "saved targets round-trip");
    check(!GamepadButtonMap::fromTargets(std::span<const std::uint32_t>{}), "reject a short save");
    std::array<std::uint32_t, GamepadButtonMap::Count> broken = identity.targets();
    broken[GamepadButtonMap::Misc1] = ControllerState::Cross | ControllerState::Circle;
    check(!GamepadButtonMap::fromTargets(broken), "reject a corrupt save");

    std::printf("gamepad-button-map failures=%d\n", failures);
    return failures ? 1 : 0;
}
