#include "veyra/ngx/NrModelWeights.h"

#include "veyra/FileIdentity.h"

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <exception>
#include <string_view>

namespace veyra::ngx {
namespace {

using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;

struct StockLayout {
    NrWeightModel model;
    size_t bytes;
    size_t tensorCount;
    std::string_view sha256;
};

constexpr std::array kKnownLayouts{
    StockLayout{NrWeightModel::A, 147695410, 153,
        "836F445D06ECD2E59BB9F17B84B91C143396FD76CCDA1C9DC7FE81D5EDD548F4"},
    StockLayout{NrWeightModel::B, 113893343, 77,
        "F743E8EB320F42BC9BDC992EE2BF51F7BB7C8688CED4ECF5CE6807EC4EEF7962"},
};

struct Tensor {
    size_t offset = 0;
    size_t bytes = 0;
};

using TensorList = std::array<Tensor, kKnownLayouts.front().tensorCount>;

enum class WeightOperation : uint8_t { F16Gain, F16Residual, F32Gain, E4M3Gain };

struct WeightRegion {
    uint32_t offset;
    uint32_t count;
    uint16_t stride;
    uint8_t tensor;
    WeightOperation operation;
};

struct AxisRange {
    uint16_t start;
    uint16_t count;
    int8_t direction;
};

struct WeightDirection {
    std::array<float, 32> conditioningDelta;
};

#include "NrModelWeightLayout.inc"

static_assert(kAxes.size() == kAxisRanges.size());
static_assert(kAxes.size() == 254);
static_assert(kAxes[167].id == 436 && kAxes[168].id == 437);

const StockLayout* stockLayout(std::span<const uint8_t> stock)
{
    for (const auto& layout : kKnownLayouts) {
        if (stock.size() == layout.bytes && veyra::sha256Hex(stock.data(), stock.size()) == layout.sha256)
            return &layout;
    }
    return nullptr;
}

template <typename T>
T readScalar(const uint8_t* address)
{
    static_assert(std::endian::native == std::endian::little);
    T value;
    std::memcpy(&value, address, sizeof(value));
    return value;
}

template <typename T>
void writeScalar(uint8_t* address, T value)
{
    std::memcpy(address, &value, sizeof(value));
}

bool readTensorList(std::span<const uint8_t> stock, size_t tensorCount, TensorList& tensors)
{
    constexpr size_t kPrefixSize = sizeof(uint64_t);
    constexpr size_t kRecordHeaderSize = 28;
    constexpr size_t kTailSize = 20;
    constexpr size_t kEnvelopeSize = 40;

    if (stock.size() < kPrefixSize || readScalar<uint64_t>(stock.data()) != stock.size())
        return false;

    size_t cursor = kPrefixSize;
    for (size_t index = 0; index < tensorCount; ++index) {
        constexpr size_t kMinimumHeaderSize = kPrefixSize + kRecordHeaderSize + kTailSize;
        if (stock.size() - cursor < kMinimumHeaderSize)
            return false;
        const uint64_t nameLength = readScalar<uint64_t>(stock.data() + cursor);
        if (nameLength == 0 || nameLength > stock.size() - cursor - kMinimumHeaderSize)
            return false;

        const size_t header = cursor + kPrefixSize + static_cast<size_t>(nameLength);
        const size_t payload = header + kRecordHeaderSize;
        const uint64_t envelopeLength = readScalar<uint64_t>(stock.data() + header);
        const uint64_t payloadLength = readScalar<uint64_t>(stock.data() + header + 16);
        if (payloadLength > stock.size() - payload - kTailSize ||
            envelopeLength != payloadLength + kEnvelopeSize ||
            readScalar<uint64_t>(stock.data() + header + 8) != envelopeLength ||
            readScalar<uint32_t>(stock.data() + header + 24) != 1)
            return false;

        const size_t tail = payload + static_cast<size_t>(payloadLength);
        if (readScalar<uint64_t>(stock.data() + tail) != 0 ||
            readScalar<uint64_t>(stock.data() + tail + 8) != 1 ||
            readScalar<uint32_t>(stock.data() + tail + 16) != payloadLength / 2)
            return false;

        tensors[index] = {payload, static_cast<size_t>(payloadLength)};
        cursor = tail + kTailSize;
    }
    return cursor == stock.size();
}

constexpr std::array<float, 127> e4m3Magnitudes()
{
    std::array<float, 127> magnitudes{};
    for (size_t code = 0; code < magnitudes.size(); ++code) {
        const auto exponent = code >> 3;
        const auto mantissa = code & 7;
        const float subnormalUnit = 1.f / 512.f;
        magnitudes[code] = exponent == 0
            ? static_cast<float>(mantissa) * subnormalUnit
            : static_cast<float>((8 + mantissa) << (exponent - 1)) * subnormalUnit;
    }
    return magnitudes;
}

constexpr auto kE4m3Magnitudes = e4m3Magnitudes();

std::array<uint8_t, 256> e4m3GainTable(float gain)
{
    std::array<uint8_t, 256> lut{};
    for (size_t code = 0; code < kE4m3Magnitudes.size(); ++code) {
        const float value = kE4m3Magnitudes[code] * gain;
        const auto firstUpper = std::lower_bound(kE4m3Magnitudes.begin(), kE4m3Magnitudes.end(), value);
        size_t rounded = kE4m3Magnitudes.size() - 1;
        if (firstUpper != kE4m3Magnitudes.end()) {
            rounded = static_cast<size_t>(firstUpper - kE4m3Magnitudes.begin());
            if (rounded != 0) {
                const float midpoint = (kE4m3Magnitudes[rounded - 1] + *firstUpper) * 0.5f;
                if (value < midpoint || (value == midpoint && (rounded & 1) != 0))
                    --rounded;
            }
        }
        lut[code] = static_cast<uint8_t>(rounded);
        lut[code | 0x80] = static_cast<uint8_t>(rounded | 0x80);
    }
    lut[0x7f] = 0x7f;
    lut[0xff] = 0xff;
    return lut;
}

constexpr size_t scalarSize(WeightOperation operation)
{
    switch (operation) {
    case WeightOperation::F16Gain:
    case WeightOperation::F16Residual:
        return sizeof(uint16_t);
    case WeightOperation::F32Gain:
        return sizeof(float);
    case WeightOperation::E4M3Gain:
        return sizeof(uint8_t);
    }
    return 0;
}

bool regionFits(const WeightRegion& region, const Tensor& tensor)
{
    const auto elementSize = scalarSize(region.operation);
    return region.count > 0 && region.stride >= elementSize && elementSize > 0 &&
        region.offset + static_cast<size_t>(region.count - 1) * region.stride + elementSize <= tensor.bytes;
}

void storeHalf(uint8_t* address, float value)
{
    constexpr float kLargestHalf = 65504.f;
    writeScalar(address, XMConvertFloatToHalf(std::clamp(value, -kLargestHalf, kLargestHalf)));
}

void applyRegion(uint8_t* address, const WeightRegion& region, float value,
    const std::array<uint8_t, 256>& quantized)
{
    switch (region.operation) {
    case WeightOperation::F16Gain:
    case WeightOperation::F16Residual:
        // The residual's full contribution is encoded as 1 in the stored gate.
        for (size_t i = 0; i < region.count; ++i, address += region.stride) {
            const float original = XMConvertHalfToFloat(readScalar<uint16_t>(address));
            if (std::isfinite(original)) {
                const float adjusted = region.operation == WeightOperation::F16Gain
                    ? original * value
                    : original * value + (1.f - value);
                storeHalf(address, adjusted);
            }
        }
        break;
    case WeightOperation::F32Gain:
        for (size_t i = 0; i < region.count; ++i, address += region.stride) {
            const float original = readScalar<float>(address);
            if (std::isfinite(original))
                writeScalar(address, original * value);
        }
        break;
    case WeightOperation::E4M3Gain:
        // All 256 values use a per-axis table. Large matrices require just one byte lookup per weight.
        for (size_t i = 0; i < region.count; ++i, address += region.stride)
            *address = quantized[*address];
        break;
    }
}

constexpr std::array kConditioningColumns{
    WeightRegion{0x2022, 16, 64, 0, WeightOperation::F16Gain},
    WeightRegion{0x202a, 16, 64, 0, WeightOperation::F16Gain},
};

bool applyDirections(uint8_t* bytes, const TensorList& tensors,
    std::span<const float, 32> delta)
{
    for (size_t column = 0; column < kConditioningColumns.size(); ++column) {
        const auto& region = kConditioningColumns[column];
        const auto& tensor = tensors[region.tensor];
        if (!regionFits(region, tensor))
            return false;
        auto* address = bytes + tensor.offset + region.offset;
        for (size_t row = 0; row < region.count; ++row, address += region.stride) {
            const float change = delta[row * kConditioningColumns.size() + column];
            if (change == 0)
                continue;
            const float original = XMConvertHalfToFloat(readScalar<uint16_t>(address));
            if (std::isfinite(original))
                storeHalf(address, original + change);
        }
    }
    return true;
}

void restoreRegion(uint8_t* dst, const uint8_t* stock, const WeightRegion& region)
{
    const auto elem = scalarSize(region.operation);
    if (region.stride == elem) {
        std::memcpy(dst, stock, static_cast<size_t>(region.count) * elem);
        return;
    }
    for (size_t i = 0; i < region.count; ++i, dst += region.stride, stock += region.stride)
        std::memcpy(dst, stock, elem);
}

void restoreDirections(uint8_t* dst, const uint8_t* stock, const TensorList& tensors)
{
    for (const auto& region : kConditioningColumns) {
        const auto& tensor = tensors[region.tensor];
        if (!regionFits(region, tensor)) continue;
        const size_t off = tensor.offset + region.offset;
        restoreRegion(dst + off, stock + off, region);
    }
}

const StockLayout* stockLayoutBySize(std::span<const uint8_t> stock, NrWeightModel model)
{
    for (const auto& layout : kKnownLayouts) {
        if (layout.model == model && stock.size() == layout.bytes)
            return &layout;
    }
    return nullptr;
}

}  // namespace

std::span<const NrWeightAxisSpec> nrWeightAxes(NrWeightModel model) noexcept
{
    constexpr size_t kModelASize = 168;
    const std::span axes{kAxes};
    switch (model) {
    case NrWeightModel::A:
        return axes.first(kModelASize);
    case NrWeightModel::B:
        return axes.subspan(kModelASize);
    }
    return {};
}

std::optional<NrWeightModel> identifyNrWeightModel(std::span<const uint8_t> stock)
{
    const auto* layout = stockLayout(stock);
    if (layout)
        return layout->model;
    return std::nullopt;
}

NrWeightEditResult editNrModelWeights(std::span<const uint8_t> stock,
    NrWeightModel model, std::span<const NrWeightAxisValue> values)
{
    if (values.empty())
        return {};

    const auto specs = nrWeightAxes(model);
    if (specs.empty())
        return {nullptr, "Invalid NR weight model"};

    constexpr size_t kLargestModel = 168;
    std::array<std::optional<float>, kLargestModel> edits{};
    bool changed = false;
    for (const auto& entry : values) {
        const auto spec = std::ranges::lower_bound(specs, entry.id, {}, &NrWeightAxisSpec::id);
        if (spec == specs.end() || spec->id != entry.id || !spec->supported)
            return {nullptr, "Axis " + std::to_string(entry.id) + " is unavailable for this NR model"};
        if (!std::isfinite(entry.value) || entry.value < spec->minimum || entry.value > spec->maximum)
            return {nullptr, "Invalid value for NR axis " + std::string(spec->key)};
        auto& edit = edits[static_cast<size_t>(spec - specs.begin())];
        if (edit)
            return {nullptr, "Duplicate NR axis " + std::string(spec->key)};
        edit = entry.value;
        changed |= entry.value != spec->neutral;
    }
    if (!changed)
        return {};

    const auto* layout = stockLayout(stock);
    TensorList tensors{};
    if (!layout || layout->model != model || !readTensorList(stock, layout->tensorCount, tensors))
        return {nullptr, "Unknown NR weight archive for the selected model"};

    try {
        auto storage = std::make_shared<std::vector<uint8_t>>(stock.begin(), stock.end());
        const size_t firstAxis = static_cast<size_t>(specs.data() - kAxes.data());
        std::array<float, 32> conditioning{};
        for (size_t index = 0; index < specs.size(); ++index) {
            if (!edits[index] || *edits[index] == specs[index].neutral)
                continue;
            const auto& axis = kAxisRanges[firstAxis + index];
            if (axis.direction >= 0) {
                const auto& basis = kDirections[static_cast<size_t>(axis.direction)].conditioningDelta;
                for (size_t channel = 0; channel < conditioning.size(); ++channel)
                    conditioning[channel] += *edits[index] * basis[channel];
                continue;
            }
            const auto ranges = std::span{kRegions}.subspan(axis.start, axis.count);
            std::array<uint8_t, 256> quantized{};
            if (std::ranges::any_of(ranges, [](const WeightRegion& region) {
                    return region.operation == WeightOperation::E4M3Gain;
                }))
                quantized = e4m3GainTable(*edits[index]);
            for (const auto& region : ranges) {
                if (region.tensor >= layout->tensorCount || !regionFits(region, tensors[region.tensor]))
                    return {nullptr, "Unexpected tensor extent for NR axis " + std::string(specs[index].key)};
                const auto& tensor = tensors[region.tensor];
                applyRegion(storage->data() + tensor.offset + region.offset, region, *edits[index], quantized);
            }
        }
        if (!applyDirections(storage->data(), tensors, conditioning))
            return {nullptr, "Unexpected NR conditioning tensor extent"};
        return {std::move(storage), {}};
    } catch (const std::bad_alloc&) {
        return {nullptr, "Could not allocate an NR model weight snapshot"};
    }
}

bool applyNrModelWeightDelta(uint8_t* dst, std::span<const uint8_t> stock,
    NrWeightModel model, std::span<const NrWeightAxisValue> previousValues,
    std::span<const NrWeightAxisValue> nextValues, bool dstInitialized, std::string& error)
{
    error.clear();
    if (!dst || stock.empty()) {
        error = "Missing weight buffer";
        return false;
    }
    const auto specs = nrWeightAxes(model);
    if (specs.empty()) {
        error = "Invalid NR weight model";
        return false;
    }
    constexpr size_t kLargestModel = 168;
    std::array<std::optional<float>, kLargestModel> edits{};
    for (const auto& entry : nextValues) {
        const auto spec = std::ranges::lower_bound(specs, entry.id, {}, &NrWeightAxisSpec::id);
        if (spec == specs.end() || spec->id != entry.id || !spec->supported) {
            error = "Axis " + std::to_string(entry.id) + " is unavailable for this NR model";
            return false;
        }
        if (!std::isfinite(entry.value) || entry.value < spec->minimum || entry.value > spec->maximum) {
            error = "Invalid value for NR axis " + std::string(spec->key);
            return false;
        }
        auto& edit = edits[static_cast<size_t>(spec - specs.begin())];
        if (edit) {
            error = "Duplicate NR axis " + std::string(spec->key);
            return false;
        }
        edit = entry.value;
    }

    const auto* layout = stockLayoutBySize(stock, model);
    TensorList tensors{};
    if (!layout || !readTensorList(stock, layout->tensorCount, tensors)) {
        error = "Unknown NR weight archive for the selected model";
        return false;
    }

    const size_t firstAxis = static_cast<size_t>(specs.data() - kAxes.data());
    if (!dstInitialized) {
        std::memcpy(dst, stock.data(), stock.size());
    } else {
        // Restore only the byte spans touched by the previous edit set.
        bool restoreCond = false;
        for (const auto& entry : previousValues) {
            const auto spec = std::ranges::lower_bound(specs, entry.id, {}, &NrWeightAxisSpec::id);
            if (spec == specs.end() || spec->id != entry.id || !spec->supported) continue;
            if (entry.value == spec->neutral) continue;
            const auto& axis = kAxisRanges[firstAxis + static_cast<size_t>(spec - specs.begin())];
            if (axis.direction >= 0) {
                restoreCond = true;
                continue;
            }
            const auto ranges = std::span{kRegions}.subspan(axis.start, axis.count);
            for (const auto& region : ranges) {
                if (region.tensor >= layout->tensorCount || !regionFits(region, tensors[region.tensor])) continue;
                const size_t off = tensors[region.tensor].offset + region.offset;
                restoreRegion(dst + off, stock.data() + off, region);
            }
        }
        if (restoreCond) restoreDirections(dst, stock.data(), tensors);
    }

    std::array<float, 32> conditioning{};
    bool hasConditioning = false;
    for (size_t index = 0; index < specs.size(); ++index) {
        if (!edits[index] || *edits[index] == specs[index].neutral)
            continue;
        const auto& axis = kAxisRanges[firstAxis + index];
        if (axis.direction >= 0) {
            const auto& basis = kDirections[static_cast<size_t>(axis.direction)].conditioningDelta;
            for (size_t channel = 0; channel < conditioning.size(); ++channel)
                conditioning[channel] += *edits[index] * basis[channel];
            hasConditioning = true;
            continue;
        }
        const auto ranges = std::span{kRegions}.subspan(axis.start, axis.count);
        std::array<uint8_t, 256> quantized{};
        if (std::ranges::any_of(ranges, [](const WeightRegion& region) {
                return region.operation == WeightOperation::E4M3Gain;
            }))
            quantized = e4m3GainTable(*edits[index]);
        for (const auto& region : ranges) {
            if (region.tensor >= layout->tensorCount || !regionFits(region, tensors[region.tensor])) {
                error = "Unexpected tensor extent for NR axis " + std::string(specs[index].key);
                return false;
            }
            const auto& tensor = tensors[region.tensor];
            applyRegion(dst + tensor.offset + region.offset, region, *edits[index], quantized);
        }
    }
    if (hasConditioning && !applyDirections(dst, tensors, conditioning)) {
        error = "Unexpected NR conditioning tensor extent";
        return false;
    }
    return true;
}

}  // namespace veyra::ngx
