#pragma once

#include "veyra/engine/NrModelLabSettings.h"

#include <string>
#include <string_view>

namespace veyra::engine {

struct NrLabRecipeResult {
    NrModelLabSettings settings;
    std::string error;
    bool legacy = false;
};

// Encodes the selected model's stored axes and enable state. Empty means validation failed.
[[nodiscard]] std::string encodeNrLabRecipe(ngx::NrWeightModel model, const NrModelLabSettings& settings);

// A result with an empty error contains just the selected model's settings.
// Legacy slot 0 reads the live v11–v13 keys. Slots 1–8 read an explicitly saved A recipe.
[[nodiscard]] NrLabRecipeResult decodeNrLabRecipe(
    std::string_view text, ngx::NrWeightModel model, int legacySlot = 0);

}  // namespace veyra::engine
