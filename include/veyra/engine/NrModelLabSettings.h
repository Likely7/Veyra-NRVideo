#pragma once

#include "veyra/ngx/NrModelWeights.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace veyra::engine {

// One saved recipe per model, shared by all layers evaluating that model.
// Keep this fixed-size so preset and export snapshots carry values, not pointers.
struct NrModelLabSettings {
    static constexpr uint16_t firstBlockAxisA = 300;
    static constexpr uint16_t firstAxisB = 437;
    static constexpr uint16_t lastAxisB = 522;
    static constexpr size_t capacity = 254;

    uint8_t enabledModels = 0;
    uint16_t count = 0;
    std::array<ngx::NrWeightAxisValue, capacity> axes{};

    static constexpr bool validAxis(uint16_t id) {
        return (id >= 143 && id <= 173) || (id >= firstBlockAxisA && id <= lastAxisB);
    }

    static bool validValue(float value) {
        return std::isfinite(value) && value >= -1024.f && value <= 1024.f;
    }

    std::span<const ngx::NrWeightAxisValue> values() const {
        return std::span(axes).first(std::min<size_t>(count, axes.size()));
    }

    static constexpr uint8_t modelBit(ngx::NrWeightModel model) {
        return static_cast<uint8_t>(model);
    }

    bool enabled(ngx::NrWeightModel model) const {
        return (enabledModels & modelBit(model)) != 0;
    }

    void setEnabled(ngx::NrWeightModel model, bool enabled) {
        const auto bit = modelBit(model);
        enabledModels = uint8_t(enabled ? enabledModels | bit : enabledModels & ~bit);
    }

    std::span<const ngx::NrWeightAxisValue> stored(ngx::NrWeightModel model) const {
        const auto all = values();
        const auto cut = std::ranges::lower_bound(all, firstAxisB, {}, &ngx::NrWeightAxisValue::id);
        const size_t offset = static_cast<size_t>(cut - all.begin());
        return model == ngx::NrWeightModel::A ? all.first(offset) : all.subspan(offset);
    }

    std::span<const ngx::NrWeightAxisValue> active(ngx::NrWeightModel model) const {
        return enabled(model) ? stored(model) : std::span<const ngx::NrWeightAxisValue>{};
    }

    NrModelLabSettings effective(uint8_t mask) const {
        NrModelLabSettings result;
        for (const auto model : {ngx::NrWeightModel::A, ngx::NrWeightModel::B}) {
            if ((mask & modelBit(model)) == 0) continue;
            const auto entries = active(model);
            if (entries.empty()) continue;
            result.setEnabled(model, true);
            std::ranges::copy(entries, result.axes.begin() + result.count);
            result.count += static_cast<uint16_t>(entries.size());
        }
        return result;
    }

    void replaceModel(ngx::NrWeightModel model, const NrModelLabSettings& recipe) {
        const auto a = (model == ngx::NrWeightModel::A ? recipe : *this).stored(ngx::NrWeightModel::A);
        const auto b = (model == ngx::NrWeightModel::B ? recipe : *this).stored(ngx::NrWeightModel::B);
        std::array<ngx::NrWeightAxisValue, capacity> entries{};
        const auto end = std::ranges::copy(a, entries.begin()).out;
        std::ranges::copy(b, end);
        axes = entries;
        count = static_cast<uint16_t>(a.size() + b.size());
        setEnabled(model, recipe.enabled(model));
    }

    bool valid() const {
        if (count > axes.size() || enabledModels > 3) return false;
        uint16_t previous = 0;
        for (const auto& entry : values()) {
            if (entry.id <= previous || !validAxis(entry.id) || !validValue(entry.value))
                return false;
            previous = entry.id;
        }
        return true;
    }

    bool set(uint16_t id, float value, float neutral) {
        if (!validAxis(id) || !validValue(value) || count > axes.size()) return false;
        const auto end = axes.begin() + count;
        const auto slot = std::lower_bound(axes.begin(), end, id,
            [](const auto& axis, uint16_t target) { return axis.id < target; });
        const bool exists = slot != end && slot->id == id;
        if (value == neutral) {
            if (exists) {
                std::move(slot + 1, end, slot);
                axes[--count] = {};
            }
        } else if (exists) {
            slot->value = value;
        } else {
            if (end == axes.end()) return false;
            std::move_backward(slot, end, end + 1);
            *slot = {id, value};
            ++count;
        }
        return true;
    }

    static bool sameValues(std::span<const ngx::NrWeightAxisValue> a,
                           std::span<const ngx::NrWeightAxisValue> b) {
        return std::ranges::equal(a, b, [](const auto& lhs, const auto& rhs) {
            return lhs.id == rhs.id && lhs.value == rhs.value;
        });
    }

    bool operator==(const NrModelLabSettings& other) const {
        return enabledModels == other.enabledModels && sameValues(values(), other.values());
    }
};

} // namespace veyra::engine
