#include "veyra/engine/NrLabRecipe.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

using veyra::engine::NrLabRecipeResult;
using veyra::engine::NrModelLabSettings;
using veyra::engine::decodeNrLabRecipe;
using veyra::engine::encodeNrLabRecipe;
using veyra::ngx::NrWeightAxisValue;
using veyra::ngx::NrWeightModel;

constexpr auto kModelA = NrWeightModel::A;
constexpr auto kModelB = NrWeightModel::B;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void rejected(std::string_view text, NrWeightModel model = kModelA, int slot = 0)
{
    const auto result = decodeNrLabRecipe(text, model, slot);
    require(!result.error.empty() && result.settings == NrModelLabSettings{} && !result.legacy,
        "Import should reject invalid data atomically");
}

void testPortable()
{
    NrModelLabSettings lab;
    lab.setEnabled(kModelA, false);
    lab.setEnabled(kModelB, true);
    require(lab.set(143, 0.125f, 0.f) && lab.set(152, std::nextafter(1.f, 2.f), 1.f)
        && lab.set(436, 0.5f, 1.f) && lab.set(445, 1.25f, 1.f), "Could not build initial test recipe");

    for (const auto model : {kModelA, kModelB}) {
        const auto text = encodeNrLabRecipe(model, lab);
        require(!text.empty(), "Valid recipe failed to encode");
        const auto decoded = decodeNrLabRecipe(text, model);
        require(decoded.error.empty() && !decoded.legacy, "Portable recipe failed to decode");
        const auto other = model == kModelA ? kModelB : kModelA;
        require(decoded.settings.enabled(model) == lab.enabled(model) && !decoded.settings.enabled(other),
            "Imported enable state was not isolated to one model");
        require(NrModelLabSettings::sameValues(decoded.settings.stored(model), lab.stored(model)) &&
                decoded.settings.stored(other).empty(),
            "Recipe lost precision or contained axes from the other model");
        require(encodeNrLabRecipe(model, decoded.settings) == text, "Encoded recipe is not canonical");
        rejected(text, other);
        rejected(text, model, 1);
    }

    const auto neutral = decodeNrLabRecipe(encodeNrLabRecipe(kModelA, {}), kModelA);
    require(neutral.error.empty() && neutral.settings == NrModelLabSettings{},
        "A declared zero-axis recipe did not restore stock");
    const auto explicitNeutral = decodeNrLabRecipe(
        "\xef\xbb\xbfVEYRA-NR-MODEL-LAB 1\r\nmodel=A\r\nenabled=1\r\naxes=1\r\n152=1\r\n", kModelA);
    require(explicitNeutral.error.empty() && explicitNeutral.settings.enabled(kModelA) &&
            explicitNeutral.settings.values().empty(), "Neutral axis was written into a sparse recipe");
}

void testLegacy()
{
    // Stable fields from the v13 RGB gain example retained by local acceptance.
    constexpr std::string_view current =
        "[GENERAL]\r\nNRModelRgbHeadGain=0.1\r\n"
        "[RenoDX.DLSS5]\r\n"
        "NRModelLabEnabled=1\r\n"
        "NRModelRgbHeadGain=0.95\r\n"
        "NRPreset=2\r\n"
        "NRRuntimePath=C:\\test\\nvngx_dlssnr.dll\r\n";
    const auto legacy = decodeNrLabRecipe(current, kModelA);
    const std::array expected{NrWeightAxisValue{152, 0.95f}};
    require(legacy.error.empty() && legacy.legacy && legacy.settings.enabled(kModelA) &&
        NrModelLabSettings::sameValues(legacy.settings.values(), expected),
        "The v13 active recipe did not migrate to A");
    rejected(current, kModelB);
    rejected(current, kModelA, 2);

    constexpr std::string_view slots =
        "[RenoDX.DLSS5]\n"
        "NRModelLabEnabled=0\n"
        "NRModelToneOffset=0.15\n"
        "NRModelArchetype1_Saved=1\n"
        "NRModelArchetype1_NRModelRgbHeadGain=0.9\n"
        "nrmodelarchetype2_saved=1 ; valid slot\n"
        "NRModelArchetype2_NRModelRgbHeadGain=+1.15\n"
        "NRModelArchetype2_NRModelToneOffset=-0.125\n"
        "NRModelArchetype2_NRModelHistoryHeadGain=1\n"
        "NRModelArchetype8_Saved=0\n"
        "NRModelArchetype8_NRModelRgbHeadGain=1.3\n";
    const auto selected = decodeNrLabRecipe(slots, kModelA, 2);
    const std::array expectedSlot{NrWeightAxisValue{144, -0.125f}, NrWeightAxisValue{152, 1.15f}};
    require(selected.error.empty() && selected.legacy && selected.settings.enabled(kModelA) &&
        NrModelLabSettings::sameValues(selected.settings.values(), expectedSlot),
        "Selected slot did not import just its non-neutral values");
    const auto disabled = decodeNrLabRecipe(slots, kModelA);
    require(disabled.error.empty() && !disabled.settings.enabled(kModelA) &&
        disabled.settings.stored(kModelA).size() == 1, "Legacy enable state lost the stored active keys");
    rejected(slots, kModelA, 8);

    rejected("[RenoDX.DLSS5]\nNRPreset=2\n");
    rejected("[OTHER]\nNRModelRgbHeadGain=0.95\n");
    rejected("[RenoDX.DLSS5]\nNRModelArchetype1_NRModelRgbHeadGain=.95\n", kModelA, 1);
    rejected("[RenoDX.DLSS5]\nNRModelRgbHeadGain=1\nnrmodelrgbheadgain=0.95\n");
    rejected("[RenoDX.DLSS5]\nNRModelLabEnabled=0\nNRModelLabEnabled=1\nNRModelRgbHeadGain=.95\n");
    rejected("[RenoDX.DLSS5]\nNRModelRgbHeadGain=4\n");
}

void testMalformed()
{
    constexpr std::string_view header = "VEYRA-NR-MODEL-LAB 1\nmodel=A\nenabled=1\n";
    const std::string beginning(header);
    for (const auto tail : {
             "axes=1\n152=nan\n",
             "axes=1\n152=inf\n",
             "axes=1\n152=3\n",
             "axes=1\n152=-0.01\n",
             "axes=1\n152=0.9junk\n",
             "axes=1\n445=0.9\n",
             "axes=1\n174=0.9\n",
             "axes=1\n152=1\n152=.9\n",
             "axes=2\n152=.9\n",
             "152=.9\n",
             "axes=0\naxes=0\n",
             "axes=0\nmodel=A\n",
             "axes=0\nenabled=1\n",
             "axes=0\nruntime=C:\\test\\nvngx_dlssnr.dll\n"}) {
        rejected(beginning + tail);
    }
    rejected("VEYRA-NR-MODEL-LAB 2\nmodel=A\nenabled=0\naxes=0\n");
    rejected(beginning + "axes=1000\n");
    rejected(beginning + std::string(65536, ' '));
    rejected(std::string("abc\0xyz", 7));
    rejected("[RenoDX.DLSS5]\nNRModelRgbHeadGain=0.95\n", kModelA, 9);

    NrModelLabSettings invalidLab;
    require(invalidLab.set(152, 3.f, 1.f) && encodeNrLabRecipe(kModelA, invalidLab).empty(),
        "An out-of-range axis was exported");
}

}  // namespace

int main()
{
    try {
        testPortable();
        testLegacy();
        testMalformed();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Model Lab portable recipes and v13 INI import passed\n";
    return 0;
}
