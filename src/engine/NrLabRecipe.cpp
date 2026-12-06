#include "veyra/engine/NrLabRecipe.h"

#include <array>
#include <bitset>
#include <charconv>
#include <cmath>
#include <optional>
#include <utility>

namespace veyra::engine {
namespace {

using ngx::NrWeightAxisSpec;
using ngx::NrWeightModel;

constexpr std::string_view kHeader = "VEYRA-NR-MODEL-LAB 1";
constexpr std::string_view kFormatTag = "VEYRA-NR-MODEL-LAB";
constexpr size_t kMaxRecipeBytes = 64 * 1024;
constexpr size_t kLegacyAxisCount = 31;

std::string_view trim(std::string_view text)
{
    constexpr std::string_view whitespace = " \t\r\n";
    const size_t first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::string_view nextLine(std::string_view& text)
{
    const size_t end = text.find('\n');
    const auto line = trim(text.substr(0, end));
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    return line;
}

std::pair<std::string_view, std::string_view> splitField(std::string_view line)
{
    const size_t delimiter = line.find('=');
    if (delimiter == std::string_view::npos)
        return {line, {}};
    return {trim(line.substr(0, delimiter)), trim(line.substr(delimiter + 1))};
}

char lowerAscii(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalIni(std::string_view a, std::string_view b)
{
    return std::ranges::equal(a, b, [](char c, char d) { return lowerAscii(c) == lowerAscii(d); });
}

template <typename T>
bool fromText(std::string_view text, T& value)
{
    if (text.empty())
        return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

std::optional<bool> decodeSwitch(std::string_view value)
{
    if (value == "0")
        return false;
    if (value == "1")
        return true;
    return std::nullopt;
}

std::string_view modelName(NrWeightModel model)
{
    switch (model) {
    case NrWeightModel::A: return "A";
    case NrWeightModel::B: return "B";
    }
    return {};
}

const NrWeightAxisSpec* axisForId(std::span<const NrWeightAxisSpec> axes, uint16_t id)
{
    const auto found = std::ranges::lower_bound(axes, id, {}, &NrWeightAxisSpec::id);
    return found != axes.end() && found->id == id && found->supported ? &*found : nullptr;
}

bool isSupportedValue(const NrWeightAxisSpec& axis, float value)
{
    return std::isfinite(value) && value >= axis.minimum && value <= axis.maximum;
}

NrLabRecipeResult invalid(std::string reason)
{
    return {{}, std::move(reason), false};
}

struct AxisReader {
    std::span<const NrWeightAxisSpec> axes;
    std::bitset<NrModelLabSettings::capacity> seen{};
    NrModelLabSettings settings{};
    std::string error;

    bool read(const NrWeightAxisSpec& axis, std::string_view text)
    {
        float value = 0;
        const size_t index = static_cast<size_t>(&axis - axes.data());
        if (seen.test(index)) {
            error = "Duplicate Model Lab axis " + std::string(axis.key);
            return false;
        }
        if (!fromText(text, value) || !isSupportedValue(axis, value)
            || !settings.set(axis.id, value, axis.neutral)) {
            error = "Invalid value for Model Lab axis " + std::string(axis.key);
            return false;
        }
        seen.set(index);
        return true;
    }
};

NrLabRecipeResult decodePortable(std::string_view text, NrWeightModel model,
    std::span<const NrWeightAxisSpec> axes)
{
    AxisReader reader{axes};
    std::optional<bool> enabled;
    std::optional<size_t> expectedAxes;
    bool sawModel = false;
    while (!text.empty()) {
        const auto line = nextLine(text);
        if (line.empty())
            continue;
        const auto [key, value] = splitField(line);
        if (key == "model") {
            if (sawModel || value != modelName(model))
                return invalid("Model Lab recipe has a duplicate or different model");
            sawModel = true;
        } else if (key == "enabled") {
            if (enabled || !(enabled = decodeSwitch(value)))
                return invalid("Invalid or repeated Model Lab enable state");
        } else if (key == "axes") {
            size_t count = 0;
            if (expectedAxes || !fromText(value, count) || count > axes.size())
                return invalid("Invalid or repeated Model Lab axis count");
            expectedAxes = count;
        } else {
            uint16_t id = 0;
            const auto* axis = fromText(key, id) ? axisForId(axes, id) : nullptr;
            if (!axis)
                return invalid("Model Lab recipe contains an unknown or different-model axis");
            if (!reader.read(*axis, value))
                return invalid(std::move(reader.error));
        }
    }
    if (!sawModel || !enabled || !expectedAxes || reader.seen.count() != *expectedAxes)
        return invalid("Incomplete Model Lab recipe");
    reader.settings.setEnabled(model, *enabled);
    return {reader.settings, {}, false};
}

NrLabRecipeResult decodeLegacy(std::string_view text, std::span<const NrWeightAxisSpec> axes, int slot)
{
    AxisReader reader{axes.first(kLegacyAxisCount)};
    std::string slotPrefix;
    if (slot != 0)
        slotPrefix = "NRModelArchetype" + std::to_string(slot) + "_";
    std::optional<bool> enabled;
    std::optional<bool> saved;
    bool readSection = false;
    while (!text.empty()) {
        auto line = nextLine(text);
        line = trim(line.substr(0, line.find_first_of(";#")));
        if (line.empty())
            continue;
        if (line.front() == '[') {
            readSection = equalIni(line, "[RenoDX.DLSS5]");
            continue;
        }
        if (!readSection)
            continue;

        auto [key, value] = splitField(line);
        if (slot != 0) {
            if (key.size() <= slotPrefix.size() || !equalIni(key.substr(0, slotPrefix.size()), slotPrefix))
                continue;
            key.remove_prefix(slotPrefix.size());
            if (equalIni(key, "Saved")) {
                if (saved || !(saved = decodeSwitch(value)))
                    return invalid("Invalid or repeated legacy Model Lab slot marker");
                continue;
            }
        } else if (equalIni(key, "NRModelLabEnabled")) {
            if (enabled || !(enabled = decodeSwitch(value)))
                return invalid("Invalid or repeated legacy Model Lab enable state");
            continue;
        }

        const auto found = std::ranges::find_if(reader.axes, [key](const NrWeightAxisSpec& axis) {
            return axis.supported && equalIni(key, axis.key);
        });
        if (found == reader.axes.end())
            continue;
        if (value.starts_with('+') && value.size() > 1 && value[1] != '-')
            value.remove_prefix(1);
        if (!reader.read(*found, value))
            return invalid(std::move(reader.error));
    }
    if (slot != 0 && !saved.value_or(false))
        return invalid("The selected legacy Model Lab slot is empty");
    if (reader.seen.none())
        return invalid("No supported legacy Model Lab axes were found");
    reader.settings.setEnabled(NrWeightModel::A, enabled.value_or(true));
    return {reader.settings, {}, true};
}

}  // namespace

std::string encodeNrLabRecipe(NrWeightModel model, const NrModelLabSettings& settings)
{
    const auto axes = ngx::nrWeightAxes(model);
    if (axes.empty() || !settings.valid())
        return {};

    std::string entries;
    size_t count = 0;
    for (const auto& entry : settings.stored(model)) {
        const auto* axis = axisForId(axes, entry.id);
        if (!axis || !isSupportedValue(*axis, entry.value))
            return {};
        if (entry.value == axis->neutral)
            continue;
        std::array<char, 32> value{};
        const auto encoded = std::to_chars(value.data(), value.data() + value.size(), entry.value);
        if (encoded.ec != std::errc{})
            return {};
        entries += std::to_string(entry.id);
        entries += '=';
        entries.append(value.data(), encoded.ptr);
        entries += '\n';
        ++count;
    }
    std::string result(kHeader);
    result += "\nmodel=";
    result += modelName(model);
    result += settings.enabled(model) ? "\nenabled=1" : "\nenabled=0";
    result += "\naxes=" + std::to_string(count) + '\n';
    result += entries;
    return result;
}

NrLabRecipeResult decodeNrLabRecipe(std::string_view text, NrWeightModel model, int legacySlot)
{
    const auto axes = ngx::nrWeightAxes(model);
    if (axes.empty())
        return invalid("Unknown Model Lab model");
    if (text.size() > kMaxRecipeBytes || text.find('\0') != std::string_view::npos)
        return invalid("Model Lab recipe is oversized or contains invalid text");
    if (legacySlot < 0 || legacySlot > 8)
        return invalid("Invalid legacy Model Lab slot");
    if (text.starts_with("\xef\xbb\xbf"))
        text.remove_prefix(3);
    text = trim(text);
    if (text.empty())
        return invalid("Model Lab recipe is empty");

    auto portable = text;
    const auto header = nextLine(portable);
    if (header.starts_with(kFormatTag)) {
        if (header != kHeader)
            return invalid("Unsupported Model Lab recipe version");
        if (legacySlot != 0)
            return invalid("Select the current recipe to import Veyra Model Lab text");
        return decodePortable(portable, model, axes);
    }
    if (model != NrWeightModel::A)
        return invalid("Legacy Model Lab recipes require model A");
    return decodeLegacy(text, axes, legacySlot);
}

}  // namespace veyra::engine
