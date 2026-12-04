// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/remoteplay/Types.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace veyra::remoteplay {

// Physical gamepad buttons to the console buttons ControllerInput used to
// hard-code. Source indices match SDL_GamepadButton (SDL 3.4), including the
// extra keys and paddles a third-party pad can expose when it has no touchpad.
// Each source has one target. Several sources may share a target, so a paddle
// can click the touchpad without unbinding a real touchpad button.
class GamepadButtonMap {
public:
    enum Source : int {
        South = 0, East, West, North, Back, Guide, Start,
        LeftStick, RightStick, LeftShoulder, RightShoulder,
        DpadUp, DpadDown, DpadLeft, DpadRight,
        Misc1, RightPaddle1, LeftPaddle1, RightPaddle2, LeftPaddle2,
        Touchpad, Misc2, Misc3, Misc4, Misc5, Misc6,
        Count
    };
    static constexpr int SourceCount = Count;

    static constexpr std::uint32_t LegalTargets =
        ControllerState::Cross | ControllerState::Circle | ControllerState::Square | ControllerState::Triangle |
        ControllerState::Left | ControllerState::Right | ControllerState::Up | ControllerState::Down |
        ControllerState::L1 | ControllerState::R1 | ControllerState::L3 | ControllerState::R3 |
        ControllerState::Options | ControllerState::Share | ControllerState::Touchpad | ControllerState::PS;

    static GamepadButtonMap identity() {
        GamepadButtonMap map;
        map.target_ = {
            ControllerState::Cross, ControllerState::Circle, ControllerState::Square, ControllerState::Triangle,
            ControllerState::Share, ControllerState::PS, ControllerState::Options,
            ControllerState::L3, ControllerState::R3, ControllerState::L1, ControllerState::R1,
            ControllerState::Up, ControllerState::Down, ControllerState::Left, ControllerState::Right,
            0, 0, 0, 0, 0,
            ControllerState::Touchpad,
            0, 0, 0, 0, 0
        };
        return map;
    }

    static bool legalTarget(std::uint32_t bit) {
        if (!bit) return true;
        if (bit & (bit - 1)) return false;
        return (bit & LegalTargets) == bit;
    }

    std::uint32_t target(int source) const {
        if (source < 0 || source >= Count) return 0;
        return target_[static_cast<size_t>(source)];
    }
    const std::array<std::uint32_t, Count>& targets() const { return target_; }

    bool set(int source, std::uint32_t targetBit) {
        if (source < 0 || source >= Count || !legalTarget(targetBit)) return false;
        target_[static_cast<size_t>(source)] = targetBit;
        return true;
    }

    // `pressedSources` bit i is set when physical source i is down.
    std::uint32_t apply(std::uint32_t pressedSources) const {
        std::uint32_t buttons = 0;
        for (int i = 0; i < Count; ++i)
            if (pressedSources & (1u << i)) buttons |= target_[static_cast<size_t>(i)];
        return buttons;
    }

    static std::optional<GamepadButtonMap> fromTargets(std::span<const std::uint32_t> targets) {
        if (targets.size() != Count) return std::nullopt;
        GamepadButtonMap map;
        for (int i = 0; i < Count; ++i)
            if (!map.set(i, targets[static_cast<size_t>(i)])) return std::nullopt;
        return map;
    }

    bool operator==(const GamepadButtonMap&) const = default;

private:
    std::array<std::uint32_t, Count> target_{};
};

} // namespace veyra::remoteplay
