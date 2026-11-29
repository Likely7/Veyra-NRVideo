#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::ngx {

enum class NrWeightModel : uint8_t { A = 1, B = 2 };

enum class NrWeightGroup : uint8_t {
    Input,
    Tone,
    Attention,
    Decoder,
    BlockStrength,
    BlockPosition,
    BlockTemperature,
};

struct NrWeightAxisValue {
    uint16_t id = 0;
    float value = 0;
    bool operator==(const NrWeightAxisValue&) const = default;
};

struct NrWeightAxisSpec {
    uint16_t id;
    NrWeightModel model;
    NrWeightGroup group;
    std::string_view key;
    std::string_view label;
    float minimum;
    float maximum;
    float neutral;
    bool supported;
};

struct NrWeightEditResult {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    std::string error;
};

[[nodiscard]] std::span<const NrWeightAxisSpec> nrWeightAxes(NrWeightModel model) noexcept;
[[nodiscard]] std::optional<NrWeightModel> identifyNrWeightModel(std::span<const uint8_t> stock);

// Empty bytes and error indicate neutral edits that use the stock weights.
[[nodiscard]] NrWeightEditResult editNrModelWeights(std::span<const uint8_t> stock,
    NrWeightModel model, std::span<const NrWeightAxisValue> values);

}  // namespace veyra::ngx
