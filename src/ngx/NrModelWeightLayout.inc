// Axis controls for the SF A and B weight archives.
// Regions use the tensor record order and byte positions within its payload.

constexpr std::array<NrWeightAxisSpec, 254> kAxes{{
    {143, NrWeightModel::A, NrWeightGroup::Tone, "NRModelStyleOffset", "Style conditioning offset", -2.f, 2.f, 0.f, true},
    {144, NrWeightModel::A, NrWeightGroup::Tone, "NRModelToneOffset", "Tone conditioning offset", -2.f, 2.f, 0.f, true},
    {145, NrWeightModel::A, NrWeightGroup::Tone, "NRModelStructureOffset", "Structure conditioning offset", -2.f, 2.f, 0.f, true},
    {146, NrWeightModel::A, NrWeightGroup::Tone, "NRModelChromaDirection", "Chroma direction", -2.f, 2.f, 0.f, true},
    {147, NrWeightModel::A, NrWeightGroup::Tone, "NRModelLumaDirection", "Luma direction", -2.f, 2.f, 0.f, true},
    {148, NrWeightModel::A, NrWeightGroup::Tone, "NRModelNoiseDirection", "Noise direction", -2.f, 2.f, 0.f, true},
    {149, NrWeightModel::A, NrWeightGroup::Attention, "NRModelMidAttentionGain", "Mid attention gain", 0.f, 2.f, 1.f, true},
    {150, NrWeightModel::A, NrWeightGroup::Attention, "NRModelLateAttentionGain", "Late attention gain", 0.f, 2.f, 1.f, true},
    {151, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelDecoderSkipGain", "Decoder skip gain", 0.f, 2.f, 1.f, true},
    {152, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelRgbHeadGain", "RGB output gain", 0.f, 2.f, 1.f, true},
    {153, NrWeightModel::A, NrWeightGroup::Input, "NRModelStyleSensitivity", "Style sensitivity", 0.f, 2.f, 1.f, true},
    {154, NrWeightModel::A, NrWeightGroup::Input, "NRModelToneSensitivity", "Tone sensitivity", 0.f, 2.f, 1.f, true},
    {155, NrWeightModel::A, NrWeightGroup::Input, "NRModelStructureSensitivity", "Structure sensitivity", 0.f, 2.f, 1.f, true},
    {156, NrWeightModel::A, NrWeightGroup::Input, "NRModelSkinSensitivity", "Skin sensitivity", 0.f, 2.f, 1.f, true},
    {157, NrWeightModel::A, NrWeightGroup::Input, "NRModelMaskSensitivity", "Mask sensitivity", 0.f, 2.f, 1.f, true},
    {158, NrWeightModel::A, NrWeightGroup::Attention, "NRModelEncoderShallowQGain", "Encoder shallow Q gain", 0.f, 2.f, 1.f, true},
    {159, NrWeightModel::A, NrWeightGroup::Attention, "NRModelEncoderDeepQGain", "Encoder deep Q gain", 0.f, 2.f, 1.f, true},
    {160, NrWeightModel::A, NrWeightGroup::Attention, "NRModelGlobalAttentionQGain", "Global attention Q gain", 0.f, 2.f, 1.f, true},
    {161, NrWeightModel::A, NrWeightGroup::Attention, "NRModelDecoderBroadQGain", "Decoder broad Q gain", 0.f, 2.f, 1.f, true},
    {162, NrWeightModel::A, NrWeightGroup::Attention, "NRModelDecoderMediumQGain", "Decoder medium Q gain", 0.f, 2.f, 1.f, true},
    {163, NrWeightModel::A, NrWeightGroup::Attention, "NRModelDecoderEntryQGain", "Decoder entry Q gain", 0.f, 2.f, 1.f, true},
    {164, NrWeightModel::A, NrWeightGroup::Attention, "NRModelDecoderFineQGain", "Decoder fine Q gain", 0.f, 2.f, 1.f, true},
    {165, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelSkip512Gain", "Skip 512 gain", 0.f, 2.f, 1.f, true},
    {166, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelSkip256Gain", "Skip 256 gain", 0.f, 2.f, 1.f, true},
    {167, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelSkip128Gain", "Skip 128 gain", 0.f, 2.f, 1.f, true},
    {168, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelSkip64Gain", "Skip 64 gain", 0.f, 2.f, 1.f, true},
    {169, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelFullLowGain", "Full-resolution low-band gain", 0.f, 2.f, 1.f, true},
    {170, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelFullSourceGain", "Full-resolution source gain", 0.f, 2.f, 1.f, true},
    {171, NrWeightModel::A, NrWeightGroup::Decoder, "NRModelHistoryHeadGain", "History output gain", 0.f, 2.f, 1.f, true},
    {172, NrWeightModel::A, NrWeightGroup::Attention, "NRModelVitFfnResidualGain", "ViT FFN residual gain", 0.f, 2.f, 1.f, true},
    {173, NrWeightModel::A, NrWeightGroup::Attention, "NRModelVitAttentionResidualGain", "ViT attention residual gain", 0.f, 2.f, 1.f, true},
    {300, NrWeightModel::A, NrWeightGroup::Input, "NRModelNoiseInput", "Noise input gain", 0.f, 2.f, 1.f, true},
    {301, NrWeightModel::A, NrWeightGroup::Input, "NRModelGameInput", "Source input gain", 0.f, 2.f, 1.f, true},
    {302, NrWeightModel::A, NrWeightGroup::Input, "NRModelHistoryInput", "History input gain", 0.f, 2.f, 1.f, true},
    {303, NrWeightModel::A, NrWeightGroup::Input, "NRModelKeepCap", "Keep-cap conditioning", 0.f, 2.f, 1.f, true},
    {304, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock0Strength", "Block 0 strength", 0.f, 2.f, 1.f, true},
    {305, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock1Strength", "Block 1 strength", 0.f, 2.f, 1.f, true},
    {306, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock2Strength", "Block 2 strength", 0.f, 2.f, 1.f, true},
    {307, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock3Strength", "Block 3 strength", 0.f, 2.f, 1.f, true},
    {308, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock4Strength", "Block 4 strength", 0.f, 2.f, 1.f, true},
    {309, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock5Strength", "Block 5 strength", 0.f, 2.f, 1.f, true},
    {310, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock6Strength", "Block 6 strength", 0.f, 2.f, 1.f, true},
    {311, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock7Strength", "Block 7 strength", 0.f, 2.f, 1.f, true},
    {312, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock8Strength", "Block 8 strength", 0.f, 2.f, 1.f, true},
    {313, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock9Strength", "Block 9 strength", 0.f, 2.f, 1.f, true},
    {314, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock10Strength", "Block 10 strength", 0.f, 2.f, 1.f, true},
    {315, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock11Strength", "Block 11 strength", 0.f, 2.f, 1.f, true},
    {316, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock12Strength", "Block 12 strength", 0.f, 2.f, 1.f, true},
    {317, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock13Strength", "Block 13 strength", 0.f, 2.f, 1.f, true},
    {318, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock14Strength", "Block 14 strength", 0.f, 2.f, 1.f, true},
    {319, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock15Strength", "Block 15 strength", 0.f, 2.f, 1.f, true},
    {320, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock16Strength", "Block 16 strength", 0.f, 2.f, 1.f, true},
    {321, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock17Strength", "Block 17 strength", 0.f, 2.f, 1.f, true},
    {322, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock18Strength", "Block 18 strength", 0.f, 2.f, 1.f, true},
    {323, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock19Strength", "Block 19 strength", 0.f, 2.f, 1.f, true},
    {324, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock20Strength", "Block 20 strength", 0.f, 2.f, 1.f, true},
    {325, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock21Strength", "Block 21 strength", 0.f, 2.f, 1.f, true},
    {326, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock22Strength", "Block 22 strength", 0.f, 2.f, 1.f, true},
    {327, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock23Strength", "Block 23 strength", 0.f, 2.f, 1.f, true},
    {328, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock24Strength", "Block 24 strength", 0.f, 2.f, 1.f, true},
    {329, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock25Strength", "Block 25 strength", 0.f, 2.f, 1.f, true},
    {330, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock26Strength", "Block 26 strength", 0.f, 2.f, 1.f, true},
    {331, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock27Strength", "Block 27 strength", 0.f, 2.f, 1.f, true},
    {332, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock28Strength", "Block 28 strength", 0.f, 2.f, 1.f, true},
    {333, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock29Strength", "Block 29 strength", 0.f, 2.f, 1.f, true},
    {334, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock30Strength", "Block 30 strength", 0.f, 2.f, 1.f, true},
    {335, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock31Strength", "Block 31 strength", 0.f, 2.f, 1.f, true},
    {336, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock32Strength", "Block 32 strength", 0.f, 2.f, 1.f, true},
    {337, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock33Strength", "Block 33 strength", 0.f, 2.f, 1.f, true},
    {338, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock34Strength", "Block 34 strength", 0.f, 2.f, 1.f, true},
    {339, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock35Strength", "Block 35 strength", 0.f, 2.f, 1.f, true},
    {340, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock36Strength", "Block 36 strength", 0.f, 2.f, 1.f, true},
    {341, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock37Strength", "Block 37 strength", 0.f, 2.f, 1.f, true},
    {342, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock38Strength", "Block 38 strength", 0.f, 2.f, 1.f, true},
    {343, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock40Strength", "Block 40 strength", 0.f, 2.f, 1.f, true},
    {344, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock41Strength", "Block 41 strength", 0.f, 2.f, 1.f, true},
    {345, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock42Strength", "Block 42 strength", 0.f, 2.f, 1.f, true},
    {346, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock43Strength", "Block 43 strength", 0.f, 2.f, 1.f, true},
    {347, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock44Strength", "Block 44 strength", 0.f, 2.f, 1.f, true},
    {348, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock45Strength", "Block 45 strength", 0.f, 2.f, 1.f, true},
    {349, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock46Strength", "Block 46 strength", 0.f, 2.f, 1.f, true},
    {350, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock47Strength", "Block 47 strength", 0.f, 2.f, 1.f, true},
    {351, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock48Strength", "Block 48 strength", 0.f, 2.f, 1.f, true},
    {352, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock49Strength", "Block 49 strength", 0.f, 2.f, 1.f, true},
    {353, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock50Strength", "Block 50 strength", 0.f, 2.f, 1.f, true},
    {354, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock51Strength", "Block 51 strength", 0.f, 2.f, 1.f, true},
    {355, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock52Strength", "Block 52 strength", 0.f, 2.f, 1.f, true},
    {356, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock53Strength", "Block 53 strength", 0.f, 2.f, 1.f, true},
    {357, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock54Strength", "Block 54 strength", 0.f, 2.f, 1.f, true},
    {358, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock55Strength", "Block 55 strength", 0.f, 2.f, 1.f, true},
    {359, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock56Strength", "Block 56 strength", 0.f, 2.f, 1.f, true},
    {360, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock57Strength", "Block 57 strength", 0.f, 2.f, 1.f, true},
    {361, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock58Strength", "Block 58 strength", 0.f, 2.f, 1.f, true},
    {362, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock59Strength", "Block 59 strength", 0.f, 2.f, 1.f, true},
    {363, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock60Strength", "Block 60 strength", 0.f, 2.f, 1.f, true},
    {364, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock61Strength", "Block 61 strength", 0.f, 2.f, 1.f, true},
    {365, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock62Strength", "Block 62 strength", 0.f, 2.f, 1.f, true},
    {366, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock63Strength", "Block 63 strength", 0.f, 2.f, 1.f, true},
    {367, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock64Strength", "Block 64 strength", 0.f, 2.f, 1.f, true},
    {368, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock65Strength", "Block 65 strength", 0.f, 2.f, 1.f, true},
    {369, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock66Strength", "Block 66 strength", 0.f, 2.f, 1.f, true},
    {370, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock67Strength", "Block 67 strength", 0.f, 2.f, 1.f, true},
    {371, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock68Strength", "Block 68 strength", 0.f, 2.f, 1.f, true},
    {372, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock69Strength", "Block 69 strength", 0.f, 2.f, 1.f, true},
    {373, NrWeightModel::A, NrWeightGroup::BlockStrength, "NRModelBlock70Strength", "Block 70 strength", 0.f, 2.f, 1.f, true},
    {374, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock0PositionBias", "Block 0 position bias", 0.f, 2.f, 1.f, true},
    {375, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock1PositionBias", "Block 1 position bias", 0.f, 2.f, 1.f, true},
    {376, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock2PositionBias", "Block 2 position bias", 0.f, 2.f, 1.f, true},
    {377, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock3PositionBias", "Block 3 position bias", 0.f, 2.f, 1.f, true},
    {378, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock4PositionBias", "Block 4 position bias", 0.f, 2.f, 1.f, true},
    {379, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock5PositionBias", "Block 5 position bias", 0.f, 2.f, 1.f, true},
    {380, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock6PositionBias", "Block 6 position bias", 0.f, 2.f, 1.f, true},
    {381, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock7PositionBias", "Block 7 position bias", 0.f, 2.f, 1.f, true},
    {382, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock8PositionBias", "Block 8 position bias", 0.f, 2.f, 1.f, true},
    {383, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock9PositionBias", "Block 9 position bias", 0.f, 2.f, 1.f, true},
    {384, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock10PositionBias", "Block 10 position bias", 0.f, 2.f, 1.f, true},
    {385, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock11PositionBias", "Block 11 position bias", 0.f, 2.f, 1.f, true},
    {386, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock12PositionBias", "Block 12 position bias", 0.f, 2.f, 1.f, true},
    {387, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock13PositionBias", "Block 13 position bias", 0.f, 2.f, 1.f, true},
    {388, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock14PositionBias", "Block 14 position bias", 0.f, 2.f, 1.f, true},
    {389, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock15PositionBias", "Block 15 position bias", 0.f, 2.f, 1.f, true},
    {390, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock16PositionBias", "Block 16 position bias", 0.f, 2.f, 1.f, true},
    {391, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock17PositionBias", "Block 17 position bias", 0.f, 2.f, 1.f, true},
    {392, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock18PositionBias", "Block 18 position bias", 0.f, 2.f, 1.f, true},
    {393, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock19PositionBias", "Block 19 position bias", 0.f, 2.f, 1.f, true},
    {394, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock20PositionBias", "Block 20 position bias", 0.f, 2.f, 1.f, true},
    {395, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock21PositionBias", "Block 21 position bias", 0.f, 2.f, 1.f, true},
    {396, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock22PositionBias", "Block 22 position bias", 0.f, 2.f, 1.f, true},
    {397, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock23PositionBias", "Block 23 position bias", 0.f, 2.f, 1.f, true},
    {398, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock24PositionBias", "Block 24 position bias", 0.f, 2.f, 1.f, true},
    {399, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock25PositionBias", "Block 25 position bias", 0.f, 2.f, 1.f, true},
    {400, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock26PositionBias", "Block 26 position bias", 0.f, 2.f, 1.f, true},
    {401, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock27PositionBias", "Block 27 position bias", 0.f, 2.f, 1.f, true},
    {402, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock28PositionBias", "Block 28 position bias", 0.f, 2.f, 1.f, true},
    {403, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock29PositionBias", "Block 29 position bias", 0.f, 2.f, 1.f, true},
    {404, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock30PositionBias", "Block 30 position bias", 0.f, 2.f, 1.f, true},
    {405, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock40PositionBias", "Block 40 position bias", 0.f, 2.f, 1.f, true},
    {406, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock41PositionBias", "Block 41 position bias", 0.f, 2.f, 1.f, true},
    {407, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock42PositionBias", "Block 42 position bias", 0.f, 2.f, 1.f, true},
    {408, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock43PositionBias", "Block 43 position bias", 0.f, 2.f, 1.f, true},
    {409, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock44PositionBias", "Block 44 position bias", 0.f, 2.f, 1.f, true},
    {410, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock45PositionBias", "Block 45 position bias", 0.f, 2.f, 1.f, true},
    {411, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock46PositionBias", "Block 46 position bias", 0.f, 2.f, 1.f, true},
    {412, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock47PositionBias", "Block 47 position bias", 0.f, 2.f, 1.f, true},
    {413, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock48PositionBias", "Block 48 position bias", 0.f, 2.f, 1.f, true},
    {414, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock49PositionBias", "Block 49 position bias", 0.f, 2.f, 1.f, true},
    {415, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock50PositionBias", "Block 50 position bias", 0.f, 2.f, 1.f, true},
    {416, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock51PositionBias", "Block 51 position bias", 0.f, 2.f, 1.f, true},
    {417, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock52PositionBias", "Block 52 position bias", 0.f, 2.f, 1.f, true},
    {418, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock53PositionBias", "Block 53 position bias", 0.f, 2.f, 1.f, true},
    {419, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock54PositionBias", "Block 54 position bias", 0.f, 2.f, 1.f, true},
    {420, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock55PositionBias", "Block 55 position bias", 0.f, 2.f, 1.f, true},
    {421, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock56PositionBias", "Block 56 position bias", 0.f, 2.f, 1.f, true},
    {422, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock57PositionBias", "Block 57 position bias", 0.f, 2.f, 1.f, true},
    {423, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock58PositionBias", "Block 58 position bias", 0.f, 2.f, 1.f, true},
    {424, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock59PositionBias", "Block 59 position bias", 0.f, 2.f, 1.f, true},
    {425, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock60PositionBias", "Block 60 position bias", 0.f, 2.f, 1.f, true},
    {426, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock61PositionBias", "Block 61 position bias", 0.f, 2.f, 1.f, true},
    {427, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock62PositionBias", "Block 62 position bias", 0.f, 2.f, 1.f, true},
    {428, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock63PositionBias", "Block 63 position bias", 0.f, 2.f, 1.f, true},
    {429, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock64PositionBias", "Block 64 position bias", 0.f, 2.f, 1.f, true},
    {430, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock65PositionBias", "Block 65 position bias", 0.f, 2.f, 1.f, true},
    {431, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock66PositionBias", "Block 66 position bias", 0.f, 2.f, 1.f, true},
    {432, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock67PositionBias", "Block 67 position bias", 0.f, 2.f, 1.f, true},
    {433, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock68PositionBias", "Block 68 position bias", 0.f, 2.f, 1.f, true},
    {434, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock69PositionBias", "Block 69 position bias", 0.f, 2.f, 1.f, true},
    {435, NrWeightModel::A, NrWeightGroup::BlockPosition, "NRModelBlock70PositionBias", "Block 70 position bias", 0.f, 2.f, 1.f, true},
    {436, NrWeightModel::A, NrWeightGroup::BlockTemperature, "NRModelBlock70Temperature", "Block 70 temperature", 0.5f, 2.f, 1.f, true},
    {437, NrWeightModel::B, NrWeightGroup::Tone, "NRModelNewToneOffset", "Tone conditioning offset", -2.f, 2.f, 0.f, true},
    {438, NrWeightModel::B, NrWeightGroup::Tone, "NRModelNewStructureOffset", "Structure conditioning offset", -2.f, 2.f, 0.f, true},
    {439, NrWeightModel::B, NrWeightGroup::Tone, "NRModelNewChromaDirection", "Chroma direction", -2.f, 2.f, 0.f, true},
    {440, NrWeightModel::B, NrWeightGroup::Tone, "NRModelNewLumaDirection", "Luma direction", -2.f, 2.f, 0.f, true},
    {441, NrWeightModel::B, NrWeightGroup::Tone, "NRModelNewNoiseDirection", "Noise direction", -2.f, 2.f, 0.f, true},
    {442, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewMidAttentionGain", "Mid attention gain", 0.f, 2.f, 1.f, true},
    {443, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewLateAttentionGain", "Late attention gain", 0.f, 2.f, 1.f, true},
    {444, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewDecoderSkipGain", "Decoder skip gain", 0.f, 2.f, 1.f, true},
    {445, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewRgbHeadGain", "RGB output gain", 0.f, 2.f, 1.f, true},
    {446, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewToneSensitivity", "Tone sensitivity", 0.f, 2.f, 1.f, true},
    {447, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewStructureSensitivity", "Structure sensitivity", 0.f, 2.f, 1.f, true},
    {448, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewSkinSensitivity", "Skin sensitivity", 0.f, 2.f, 1.f, true},
    {449, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewMaskSensitivity", "Mask sensitivity", 0.f, 2.f, 1.f, true},
    {450, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewEncoderShallowQGain", "Encoder shallow Q gain", 0.f, 2.f, 1.f, true},
    {451, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewEncoderDeepQGain", "Encoder deep Q gain", 0.f, 2.f, 1.f, true},
    {452, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewGlobalAttentionQGain", "Global attention Q gain", 0.f, 2.f, 1.f, true},
    {453, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewDecoderBroadQGain", "Decoder broad Q gain", 0.f, 2.f, 1.f, true},
    {454, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewDecoderMediumQGain", "Decoder medium Q gain", 0.f, 2.f, 1.f, true},
    {455, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewDecoderEntryQGain", "Decoder entry Q gain", 0.f, 2.f, 1.f, true},
    {456, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewDecoderFineQGain", "Decoder fine Q gain", 0.f, 2.f, 1.f, true},
    {457, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewSkip512Gain", "Skip 512 gain", 0.f, 2.f, 1.f, true},
    {458, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewSkip256Gain", "Skip 256 gain", 0.f, 2.f, 1.f, true},
    {459, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewSkip128Gain", "Skip 128 gain", 0.f, 2.f, 1.f, true},
    {460, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewSkip64Gain", "Skip 64 gain", 0.f, 2.f, 1.f, true},
    {461, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewFullLowGain", "Full-resolution low-band gain", 0.f, 2.f, 1.f, true},
    {462, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewFullSourceGain", "Full-resolution source gain", 0.f, 2.f, 1.f, true},
    {463, NrWeightModel::B, NrWeightGroup::Decoder, "NRModelNewHistoryHeadGain", "History output gain", 0.f, 2.f, 1.f, true},
    {464, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewVitFfnResidualGain", "ViT FFN residual gain", 0.f, 2.f, 1.f, true},
    {465, NrWeightModel::B, NrWeightGroup::Attention, "NRModelNewVitAttentionResidualGain", "ViT attention residual gain", 0.f, 2.f, 1.f, true},
    {466, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewNoiseInput", "Noise input gain", 0.f, 2.f, 1.f, true},
    {467, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewGameInput", "Source input gain", 0.f, 2.f, 1.f, true},
    {468, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewHistoryInput", "History input gain", 0.f, 2.f, 1.f, true},
    {469, NrWeightModel::B, NrWeightGroup::Input, "NRModelNewKeepCap", "Keep-cap conditioning", 0.f, 2.f, 1.f, true},
    {470, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock0Strength", "Block 0 strength", 0.f, 2.f, 1.f, true},
    {471, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock1Strength", "Block 1 strength", 0.f, 2.f, 1.f, true},
    {472, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock2Strength", "Block 2 strength", 0.f, 2.f, 1.f, true},
    {473, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock3Strength", "Block 3 strength", 0.f, 2.f, 1.f, true},
    {474, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock4Strength", "Block 4 strength", 0.f, 2.f, 1.f, true},
    {475, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock5Strength", "Block 5 strength", 0.f, 2.f, 1.f, true},
    {476, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock6Strength", "Block 6 strength", 0.f, 2.f, 1.f, true},
    {477, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock7Strength", "Block 7 strength", 0.f, 2.f, 1.f, true},
    {478, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock8Strength", "Block 8 strength", 0.f, 2.f, 1.f, true},
    {479, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock9Strength", "Block 9 strength", 0.f, 2.f, 1.f, true},
    {480, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock10Strength", "Block 10 strength", 0.f, 2.f, 1.f, true},
    {481, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock11Strength", "Block 11 strength", 0.f, 2.f, 1.f, true},
    {482, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock12Strength", "Block 12 strength", 0.f, 2.f, 1.f, true},
    {483, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock13Strength", "Block 13 strength", 0.f, 2.f, 1.f, true},
    {484, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock14Strength", "Block 14 strength", 0.f, 2.f, 1.f, true},
    {485, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock15Strength", "Block 15 strength", 0.f, 2.f, 1.f, true},
    {486, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock16Strength", "Block 16 strength", 0.f, 2.f, 1.f, true},
    {487, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock17Strength", "Block 17 strength", 0.f, 2.f, 1.f, true},
    {488, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock18Strength", "Block 18 strength", 0.f, 2.f, 1.f, true},
    {489, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock20Strength", "Block 20 strength", 0.f, 2.f, 1.f, true},
    {490, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock21Strength", "Block 21 strength", 0.f, 2.f, 1.f, true},
    {491, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock22Strength", "Block 22 strength", 0.f, 2.f, 1.f, true},
    {492, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock23Strength", "Block 23 strength", 0.f, 2.f, 1.f, true},
    {493, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock24Strength", "Block 24 strength", 0.f, 2.f, 1.f, true},
    {494, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock25Strength", "Block 25 strength", 0.f, 2.f, 1.f, true},
    {495, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock26Strength", "Block 26 strength", 0.f, 2.f, 1.f, true},
    {496, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock27Strength", "Block 27 strength", 0.f, 2.f, 1.f, true},
    {497, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock28Strength", "Block 28 strength", 0.f, 2.f, 1.f, true},
    {498, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock29Strength", "Block 29 strength", 0.f, 2.f, 1.f, true},
    {499, NrWeightModel::B, NrWeightGroup::BlockStrength, "NRModelNewBlock30Strength", "Block 30 strength", 0.f, 2.f, 1.f, true},
    {500, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock0PositionBias", "Block 0 position bias", 0.f, 2.f, 1.f, true},
    {501, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock1PositionBias", "Block 1 position bias", 0.f, 2.f, 1.f, true},
    {502, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock2PositionBias", "Block 2 position bias", 0.f, 2.f, 1.f, true},
    {503, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock3PositionBias", "Block 3 position bias", 0.f, 2.f, 1.f, true},
    {504, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock4PositionBias", "Block 4 position bias", 0.f, 2.f, 1.f, true},
    {505, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock5PositionBias", "Block 5 position bias", 0.f, 2.f, 1.f, true},
    {506, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock6PositionBias", "Block 6 position bias", 0.f, 2.f, 1.f, true},
    {507, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock7PositionBias", "Block 7 position bias", 0.f, 2.f, 1.f, true},
    {508, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock8PositionBias", "Block 8 position bias", 0.f, 2.f, 1.f, true},
    {509, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock9PositionBias", "Block 9 position bias", 0.f, 2.f, 1.f, true},
    {510, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock10PositionBias", "Block 10 position bias", 0.f, 2.f, 1.f, true},
    {511, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock20PositionBias", "Block 20 position bias", 0.f, 2.f, 1.f, true},
    {512, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock21PositionBias", "Block 21 position bias", 0.f, 2.f, 1.f, true},
    {513, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock22PositionBias", "Block 22 position bias", 0.f, 2.f, 1.f, true},
    {514, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock23PositionBias", "Block 23 position bias", 0.f, 2.f, 1.f, true},
    {515, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock24PositionBias", "Block 24 position bias", 0.f, 2.f, 1.f, true},
    {516, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock25PositionBias", "Block 25 position bias", 0.f, 2.f, 1.f, true},
    {517, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock26PositionBias", "Block 26 position bias", 0.f, 2.f, 1.f, true},
    {518, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock27PositionBias", "Block 27 position bias", 0.f, 2.f, 1.f, true},
    {519, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock28PositionBias", "Block 28 position bias", 0.f, 2.f, 1.f, true},
    {520, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock29PositionBias", "Block 29 position bias", 0.f, 2.f, 1.f, true},
    {521, NrWeightModel::B, NrWeightGroup::BlockPosition, "NRModelNewBlock30PositionBias", "Block 30 position bias", 0.f, 2.f, 1.f, true},
    {522, NrWeightModel::B, NrWeightGroup::BlockTemperature, "NRModelNewBlock30Temperature", "Block 30 temperature", 0.5f, 2.f, 1.f, true},
}};

constexpr std::array<AxisRange, 254> kAxisRanges{{
    {  0,  0,  0}, // 143
    {  0,  0,  1}, // 144
    {  0,  0,  2}, // 145
    {  0,  0,  3}, // 146
    {  0,  0,  4}, // 147
    {  0,  0,  5}, // 148
    {  0,  5, -1}, // 149
    {  5,  4, -1}, // 150
    {  9,  1, -1}, // 151
    { 10,  8, -1}, // 152
    { 18,  2, -1}, // 153
    { 20,  2, -1}, // 154
    { 22,  2, -1}, // 155
    { 24,  2, -1}, // 156
    { 26,  2, -1}, // 157
    { 28, 15, -1}, // 158
    { 43, 16, -1}, // 159
    { 59,  8, -1}, // 160
    { 67,  8, -1}, // 161
    { 75,  8, -1}, // 162
    { 83,  1, -1}, // 163
    { 84,  4, -1}, // 164
    { 88,  1, -1}, // 165
    { 89,  1, -1}, // 166
    { 90,  1, -1}, // 167
    { 91,  1, -1}, // 168
    { 92,  1, -1}, // 169
    { 93,  1, -1}, // 170
    { 94,  8, -1}, // 171
    {102,  8, -1}, // 172
    {110,  8, -1}, // 173
    {118,  6, -1}, // 300
    {124,  6, -1}, // 301
    {130,  6, -1}, // 302
    {136,  1, -1}, // 303
    {137,  4, -1}, // 304
    {141,  4, -1}, // 305
    {145,  4, -1}, // 306
    {149,  4, -1}, // 307
    {153,  4, -1}, // 308
    {157,  4, -1}, // 309
    {161,  4, -1}, // 310
    {165,  4, -1}, // 311
    {169,  4, -1}, // 312
    {173,  4, -1}, // 313
    {177,  4, -1}, // 314
    {181,  4, -1}, // 315
    {185,  4, -1}, // 316
    {189,  4, -1}, // 317
    {193,  4, -1}, // 318
    {197,  4, -1}, // 319
    {201,  4, -1}, // 320
    {205,  4, -1}, // 321
    {209,  4, -1}, // 322
    {213,  4, -1}, // 323
    {217,  4, -1}, // 324
    {221,  4, -1}, // 325
    {225,  4, -1}, // 326
    {229,  4, -1}, // 327
    {233,  4, -1}, // 328
    {237,  4, -1}, // 329
    {241,  4, -1}, // 330
    {245,  4, -1}, // 331
    {249,  4, -1}, // 332
    {253,  4, -1}, // 333
    {257,  4, -1}, // 334
    {261,  4, -1}, // 335
    {265,  4, -1}, // 336
    {269,  4, -1}, // 337
    {273,  4, -1}, // 338
    {277,  4, -1}, // 339
    {281,  4, -1}, // 340
    {285,  4, -1}, // 341
    {289,  4, -1}, // 342
    {293,  4, -1}, // 343
    {297,  4, -1}, // 344
    {301,  4, -1}, // 345
    {305,  4, -1}, // 346
    {309,  4, -1}, // 347
    {313,  4, -1}, // 348
    {317,  4, -1}, // 349
    {321,  4, -1}, // 350
    {325,  4, -1}, // 351
    {329,  4, -1}, // 352
    {333,  4, -1}, // 353
    {337,  4, -1}, // 354
    {341,  4, -1}, // 355
    {345,  4, -1}, // 356
    {349,  4, -1}, // 357
    {353,  4, -1}, // 358
    {357,  4, -1}, // 359
    {361,  4, -1}, // 360
    {365,  4, -1}, // 361
    {369,  4, -1}, // 362
    {373,  4, -1}, // 363
    {377,  4, -1}, // 364
    {381,  4, -1}, // 365
    {385,  4, -1}, // 366
    {389,  4, -1}, // 367
    {393,  4, -1}, // 368
    {397,  4, -1}, // 369
    {401,  4, -1}, // 370
    {405,  4, -1}, // 371
    {409,  4, -1}, // 372
    {413,  4, -1}, // 373
    {417,  1, -1}, // 374
    {418,  1, -1}, // 375
    {419,  1, -1}, // 376
    {420,  1, -1}, // 377
    {421,  1, -1}, // 378
    {422,  1, -1}, // 379
    {423,  1, -1}, // 380
    {424,  1, -1}, // 381
    {425,  1, -1}, // 382
    {426,  1, -1}, // 383
    {427,  1, -1}, // 384
    {428,  1, -1}, // 385
    {429,  1, -1}, // 386
    {430,  1, -1}, // 387
    {431,  1, -1}, // 388
    {432,  1, -1}, // 389
    {433,  1, -1}, // 390
    {434,  1, -1}, // 391
    {435,  1, -1}, // 392
    {436,  1, -1}, // 393
    {437,  1, -1}, // 394
    {438,  1, -1}, // 395
    {439,  1, -1}, // 396
    {440,  1, -1}, // 397
    {441,  1, -1}, // 398
    {442,  1, -1}, // 399
    {443,  1, -1}, // 400
    {444,  1, -1}, // 401
    {445,  1, -1}, // 402
    {446,  1, -1}, // 403
    {447,  1, -1}, // 404
    {448,  1, -1}, // 405
    {449,  1, -1}, // 406
    {450,  1, -1}, // 407
    {451,  1, -1}, // 408
    {452,  1, -1}, // 409
    {453,  1, -1}, // 410
    {454,  1, -1}, // 411
    {455,  1, -1}, // 412
    {456,  1, -1}, // 413
    {457,  1, -1}, // 414
    {458,  1, -1}, // 415
    {459,  1, -1}, // 416
    {460,  1, -1}, // 417
    {461,  1, -1}, // 418
    {462,  1, -1}, // 419
    {463,  1, -1}, // 420
    {464,  1, -1}, // 421
    {465,  1, -1}, // 422
    {466,  1, -1}, // 423
    {467,  1, -1}, // 424
    {468,  1, -1}, // 425
    {469,  1, -1}, // 426
    {470,  1, -1}, // 427
    {471,  1, -1}, // 428
    {472,  1, -1}, // 429
    {473,  1, -1}, // 430
    {474,  1, -1}, // 431
    {475,  1, -1}, // 432
    {476,  1, -1}, // 433
    {477,  1, -1}, // 434
    {478,  1, -1}, // 435
    {479,  1, -1}, // 436
    {480,  0,  6}, // 437
    {480,  0,  7}, // 438
    {480,  0,  8}, // 439
    {480,  0,  9}, // 440
    {480,  0, 10}, // 441
    {480,  1, -1}, // 442
    {481,  2, -1}, // 443
    {483,  1, -1}, // 444
    {484,  8, -1}, // 445
    {492,  2, -1}, // 446
    {494,  2, -1}, // 447
    {496,  2, -1}, // 448
    {498,  2, -1}, // 449
    {500,  7, -1}, // 450
    {507,  4, -1}, // 451
    {511,  8, -1}, // 452
    {519,  2, -1}, // 453
    {521,  2, -1}, // 454
    {523,  1, -1}, // 455
    {524,  2, -1}, // 456
    {526,  1, -1}, // 457
    {527,  1, -1}, // 458
    {528,  1, -1}, // 459
    {529,  1, -1}, // 460
    {530,  1, -1}, // 461
    {531,  1, -1}, // 462
    {532,  8, -1}, // 463
    {540,  8, -1}, // 464
    {548,  8, -1}, // 465
    {556,  6, -1}, // 466
    {562,  6, -1}, // 467
    {568,  6, -1}, // 468
    {574,  1, -1}, // 469
    {575,  4, -1}, // 470
    {579,  4, -1}, // 471
    {583,  4, -1}, // 472
    {587,  4, -1}, // 473
    {591,  4, -1}, // 474
    {595,  4, -1}, // 475
    {599,  4, -1}, // 476
    {603,  4, -1}, // 477
    {607,  4, -1}, // 478
    {611,  4, -1}, // 479
    {615,  4, -1}, // 480
    {619,  4, -1}, // 481
    {623,  4, -1}, // 482
    {627,  4, -1}, // 483
    {631,  4, -1}, // 484
    {635,  4, -1}, // 485
    {639,  4, -1}, // 486
    {643,  4, -1}, // 487
    {647,  4, -1}, // 488
    {651,  4, -1}, // 489
    {655,  4, -1}, // 490
    {659,  4, -1}, // 491
    {663,  4, -1}, // 492
    {667,  4, -1}, // 493
    {671,  4, -1}, // 494
    {675,  4, -1}, // 495
    {679,  4, -1}, // 496
    {683,  4, -1}, // 497
    {687,  4, -1}, // 498
    {691,  4, -1}, // 499
    {695,  1, -1}, // 500
    {696,  1, -1}, // 501
    {697,  1, -1}, // 502
    {698,  1, -1}, // 503
    {699,  1, -1}, // 504
    {700,  1, -1}, // 505
    {701,  1, -1}, // 506
    {702,  1, -1}, // 507
    {703,  1, -1}, // 508
    {704,  1, -1}, // 509
    {705,  1, -1}, // 510
    {706,  1, -1}, // 511
    {707,  1, -1}, // 512
    {708,  1, -1}, // 513
    {709,  1, -1}, // 514
    {710,  1, -1}, // 515
    {711,  1, -1}, // 516
    {712,  1, -1}, // 517
    {713,  1, -1}, // 518
    {714,  1, -1}, // 519
    {715,  1, -1}, // 520
    {716,  1, -1}, // 521
    {717,  1, -1}, // 522
}};

constexpr std::array<WeightRegion, 718> kRegions{{
    {0x02c120,       4,  4, 134, WeightOperation::F32Gain}, // A block57.layer0
    {0x02c120,       4,  4, 135, WeightOperation::F32Gain}, // A block58.layer0
    {0x02c120,       4,  4, 136, WeightOperation::F32Gain}, // A block59.layer0
    {0x02c120,       4,  4, 138, WeightOperation::F32Gain}, // A block60.layer0
    {0x02c120,       4,  4, 139, WeightOperation::F32Gain}, // A block61.layer0
    {0x0054a0,       1,  4, 144, WeightOperation::F32Gain}, // A block66.layer0
    {0x004c60,       1,  4, 145, WeightOperation::F32Gain}, // A block67.layer0
    {0x004c60,       1,  4, 146, WeightOperation::F32Gain}, // A block68.layer0
    {0x004c60,       1,  4, 147, WeightOperation::F32Gain}, // A block69.layer0
    {0x002860,      32,  2, 144, WeightOperation::F16Gain}, // A block66.layer0
    {0x005130,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005132,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005134,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005136,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005330,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005332,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005334,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005336,      12, 16, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x002024,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00202c,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002026,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00202e,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002034,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00203c,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002036,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00203e,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002044,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00204c,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x005060,       1,  4,   0, WeightOperation::F32Gain}, // A block0.layer0
    {0x004c60,       1,  4,   1, WeightOperation::F32Gain}, // A block1.layer0
    {0x02c120,       4,  4,   2, WeightOperation::F32Gain}, // A block10.layer0
    {0x02c120,       4,  4,   3, WeightOperation::F32Gain}, // A block11.layer0
    {0x02c120,       4,  4,   4, WeightOperation::F32Gain}, // A block12.layer0
    {0x02c120,       4,  4,   5, WeightOperation::F32Gain}, // A block13.layer0
    {0x02c120,       4,  4,   6, WeightOperation::F32Gain}, // A block14.layer0
    {0x004c60,       1,  4,  12, WeightOperation::F32Gain}, // A block2.layer0
    {0x004c60,       1,  4,  44, WeightOperation::F32Gain}, // A block3.layer0
    {0x004c60,       1,  4,  91, WeightOperation::F32Gain}, // A block4.layer0
    {0x00e0a0,       2,  4, 126, WeightOperation::F32Gain}, // A block5.layer0
    {0x00e0a0,       2,  4, 137, WeightOperation::F32Gain}, // A block6.layer0
    {0x00e0a0,       2,  4, 148, WeightOperation::F32Gain}, // A block7.layer0
    {0x00e0a0,       2,  4, 151, WeightOperation::F32Gain}, // A block8.layer0
    {0x02c120,       4,  4, 152, WeightOperation::F32Gain}, // A block9.layer0
    {0x098220,       8,  4,   7, WeightOperation::F32Gain}, // A block15.layer0
    {0x098220,       8,  4,   8, WeightOperation::F32Gain}, // A block16.layer0
    {0x098220,       8,  4,   9, WeightOperation::F32Gain}, // A block17.layer0
    {0x098220,       8,  4,  10, WeightOperation::F32Gain}, // A block18.layer0
    {0x098220,       8,  4,  11, WeightOperation::F32Gain}, // A block19.layer0
    {0x098220,       8,  4,  13, WeightOperation::F32Gain}, // A block20.layer0
    {0x098220,       8,  4,  14, WeightOperation::F32Gain}, // A block21.layer0
    {0x098220,       8,  4,  15, WeightOperation::F32Gain}, // A block22.layer0
    {0x0e0000,      16,  4,  18, WeightOperation::F32Gain}, // A block23.layer2
    {0x0e0000,      16,  4,  22, WeightOperation::F32Gain}, // A block24.layer2
    {0x0e0000,      16,  4,  26, WeightOperation::F32Gain}, // A block25.layer2
    {0x0e0000,      16,  4,  30, WeightOperation::F32Gain}, // A block26.layer2
    {0x0e0000,      16,  4,  34, WeightOperation::F32Gain}, // A block27.layer2
    {0x0e0000,      16,  4,  38, WeightOperation::F32Gain}, // A block28.layer2
    {0x0e0000,      16,  4,  42, WeightOperation::F32Gain}, // A block29.layer2
    {0x0e0000,      16,  4,  47, WeightOperation::F32Gain}, // A block30.layer2
    {0x000000,      32,  4,  52, WeightOperation::F32Gain}, // A block31.layer2
    {0x000000,      32,  4,  57, WeightOperation::F32Gain}, // A block32.layer2
    {0x000000,      32,  4,  62, WeightOperation::F32Gain}, // A block33.layer2
    {0x000000,      32,  4,  67, WeightOperation::F32Gain}, // A block34.layer2
    {0x000000,      32,  4,  72, WeightOperation::F32Gain}, // A block35.layer2
    {0x000000,      32,  4,  77, WeightOperation::F32Gain}, // A block36.layer2
    {0x000000,      32,  4,  82, WeightOperation::F32Gain}, // A block37.layer2
    {0x000000,      32,  4,  87, WeightOperation::F32Gain}, // A block38.layer2
    {0x0e0000,      16,  4,  94, WeightOperation::F32Gain}, // A block40.layer2
    {0x0e0000,      16,  4,  98, WeightOperation::F32Gain}, // A block41.layer2
    {0x0e0000,      16,  4, 102, WeightOperation::F32Gain}, // A block42.layer2
    {0x0e0000,      16,  4, 106, WeightOperation::F32Gain}, // A block43.layer2
    {0x0e0000,      16,  4, 110, WeightOperation::F32Gain}, // A block44.layer2
    {0x0e0000,      16,  4, 114, WeightOperation::F32Gain}, // A block45.layer2
    {0x0e0000,      16,  4, 118, WeightOperation::F32Gain}, // A block46.layer2
    {0x0e0000,      16,  4, 122, WeightOperation::F32Gain}, // A block47.layer2
    {0x0b8400,       8,  4, 124, WeightOperation::F32Gain}, // A block48.layer0
    {0x098220,       8,  4, 125, WeightOperation::F32Gain}, // A block49.layer0
    {0x098220,       8,  4, 127, WeightOperation::F32Gain}, // A block50.layer0
    {0x098220,       8,  4, 128, WeightOperation::F32Gain}, // A block51.layer0
    {0x098220,       8,  4, 129, WeightOperation::F32Gain}, // A block52.layer0
    {0x098220,       8,  4, 130, WeightOperation::F32Gain}, // A block53.layer0
    {0x098220,       8,  4, 131, WeightOperation::F32Gain}, // A block54.layer0
    {0x098220,       8,  4, 132, WeightOperation::F32Gain}, // A block55.layer0
    {0x034200,       4,  4, 133, WeightOperation::F32Gain}, // A block56.layer0
    {0x010100,       2,  4, 140, WeightOperation::F32Gain}, // A block62.layer0
    {0x00e0a0,       2,  4, 141, WeightOperation::F32Gain}, // A block63.layer0
    {0x00e0a0,       2,  4, 142, WeightOperation::F32Gain}, // A block64.layer0
    {0x00e0a0,       2,  4, 143, WeightOperation::F32Gain}, // A block65.layer0
    {0x080000,     512,  2,  90, WeightOperation::F16Gain}, // A block39.layer0
    {0x078200,     256,  2, 124, WeightOperation::F16Gain}, // A block48.layer0
    {0x020100,     128,  2, 133, WeightOperation::F16Gain}, // A block56.layer0
    {0x009080,      64,  2, 140, WeightOperation::F16Gain}, // A block62.layer0
    {0x002050,      32,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x002090,      32,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x0051f0,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005200,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005210,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005220,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x0053f0,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005400,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005410,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x005420,       4,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x400000,    1024,  2,  51, WeightOperation::F16Gain}, // A block31.layer1
    {0x400000,    1024,  2,  56, WeightOperation::F16Gain}, // A block32.layer1
    {0x400000,    1024,  2,  61, WeightOperation::F16Gain}, // A block33.layer1
    {0x400000,    1024,  2,  66, WeightOperation::F16Gain}, // A block34.layer1
    {0x400000,    1024,  2,  71, WeightOperation::F16Gain}, // A block35.layer1
    {0x400000,    1024,  2,  76, WeightOperation::F16Gain}, // A block36.layer1
    {0x400000,    1024,  2,  81, WeightOperation::F16Gain}, // A block37.layer1
    {0x400000,    1024,  2,  86, WeightOperation::F16Gain}, // A block38.layer1
    {0x100000,    1024,  2,  54, WeightOperation::F16Gain}, // A block31.layer4
    {0x100000,    1024,  2,  59, WeightOperation::F16Gain}, // A block32.layer4
    {0x100000,    1024,  2,  64, WeightOperation::F16Gain}, // A block33.layer4
    {0x100000,    1024,  2,  69, WeightOperation::F16Gain}, // A block34.layer4
    {0x100000,    1024,  2,  74, WeightOperation::F16Gain}, // A block35.layer4
    {0x100000,    1024,  2,  79, WeightOperation::F16Gain}, // A block36.layer4
    {0x100000,    1024,  2,  84, WeightOperation::F16Gain}, // A block37.layer4
    {0x100000,    1024,  2,  89, WeightOperation::F16Gain}, // A block38.layer4
    {0x002010,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002012,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002018,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00201a,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002020,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002028,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002030,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002032,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002038,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00203a,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002040,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002048,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002014,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002016,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00201c,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00201e,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002042,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x00204a,      16, 64,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x000000,       1,  2, 149, WeightOperation::F16Gain}, // A block70.layer0.blend_scale
    {0x001000,    4096,  1,   0, WeightOperation::E4M3Gain}, // A block0.layer0
    {0x002410,      32,  2,   0, WeightOperation::F16Residual}, // A block0.layer0
    {0x005070,    1024,  1,   0, WeightOperation::E4M3Gain}, // A block0.layer0
    {0x005470,      32,  2,   0, WeightOperation::F16Residual}, // A block0.layer0
    {0x001000,    4096,  1,   1, WeightOperation::E4M3Gain}, // A block1.layer0
    {0x002010,      32,  2,   1, WeightOperation::F16Residual}, // A block1.layer0
    {0x004c70,    1024,  1,   1, WeightOperation::E4M3Gain}, // A block1.layer0
    {0x005070,      32,  2,   1, WeightOperation::F16Residual}, // A block1.layer0
    {0x001000,    4096,  1,  12, WeightOperation::E4M3Gain}, // A block2.layer0
    {0x002010,      32,  2,  12, WeightOperation::F16Residual}, // A block2.layer0
    {0x004c70,    1024,  1,  12, WeightOperation::E4M3Gain}, // A block2.layer0
    {0x005070,      32,  2,  12, WeightOperation::F16Residual}, // A block2.layer0
    {0x001000,    4096,  1,  44, WeightOperation::E4M3Gain}, // A block3.layer0
    {0x002010,      32,  2,  44, WeightOperation::F16Residual}, // A block3.layer0
    {0x004c70,    1024,  1,  44, WeightOperation::E4M3Gain}, // A block3.layer0
    {0x005070,      32,  2,  44, WeightOperation::F16Residual}, // A block3.layer0
    {0x001000,    4096,  1,  91, WeightOperation::E4M3Gain}, // A block4.layer0
    {0x002010,      32,  2,  91, WeightOperation::F16Residual}, // A block4.layer0
    {0x004c70,    1024,  1,  91, WeightOperation::E4M3Gain}, // A block4.layer0
    {0x005070,      32,  2,  91, WeightOperation::F16Residual}, // A block4.layer0
    {0x006000,    4096,  1, 126, WeightOperation::E4M3Gain}, // A block5.layer0
    {0x007010,      64,  2, 126, WeightOperation::F16Residual}, // A block5.layer0
    {0x00e0b0,    4096,  1, 126, WeightOperation::E4M3Gain}, // A block5.layer0
    {0x00f0b0,      64,  2, 126, WeightOperation::F16Residual}, // A block5.layer0
    {0x006000,    4096,  1, 137, WeightOperation::E4M3Gain}, // A block6.layer0
    {0x007010,      64,  2, 137, WeightOperation::F16Residual}, // A block6.layer0
    {0x00e0b0,    4096,  1, 137, WeightOperation::E4M3Gain}, // A block6.layer0
    {0x00f0b0,      64,  2, 137, WeightOperation::F16Residual}, // A block6.layer0
    {0x006000,    4096,  1, 148, WeightOperation::E4M3Gain}, // A block7.layer0
    {0x007010,      64,  2, 148, WeightOperation::F16Residual}, // A block7.layer0
    {0x00e0b0,    4096,  1, 148, WeightOperation::E4M3Gain}, // A block7.layer0
    {0x00f0b0,      64,  2, 148, WeightOperation::F16Residual}, // A block7.layer0
    {0x006000,    4096,  1, 151, WeightOperation::E4M3Gain}, // A block8.layer0
    {0x007010,      64,  2, 151, WeightOperation::F16Residual}, // A block8.layer0
    {0x00e0b0,    4096,  1, 151, WeightOperation::E4M3Gain}, // A block8.layer0
    {0x00f0b0,      64,  2, 151, WeightOperation::F16Residual}, // A block8.layer0
    {0x014000,   16384,  1, 152, WeightOperation::E4M3Gain}, // A block9.layer0
    {0x018010,     128,  2, 152, WeightOperation::F16Residual}, // A block9.layer0
    {0x02c130,   16384,  1, 152, WeightOperation::E4M3Gain}, // A block9.layer0
    {0x030130,     128,  2, 152, WeightOperation::F16Residual}, // A block9.layer0
    {0x014000,   16384,  1,   2, WeightOperation::E4M3Gain}, // A block10.layer0
    {0x018010,     128,  2,   2, WeightOperation::F16Residual}, // A block10.layer0
    {0x02c130,   16384,  1,   2, WeightOperation::E4M3Gain}, // A block10.layer0
    {0x030130,     128,  2,   2, WeightOperation::F16Residual}, // A block10.layer0
    {0x014000,   16384,  1,   3, WeightOperation::E4M3Gain}, // A block11.layer0
    {0x018010,     128,  2,   3, WeightOperation::F16Residual}, // A block11.layer0
    {0x02c130,   16384,  1,   3, WeightOperation::E4M3Gain}, // A block11.layer0
    {0x030130,     128,  2,   3, WeightOperation::F16Residual}, // A block11.layer0
    {0x014000,   16384,  1,   4, WeightOperation::E4M3Gain}, // A block12.layer0
    {0x018010,     128,  2,   4, WeightOperation::F16Residual}, // A block12.layer0
    {0x02c130,   16384,  1,   4, WeightOperation::E4M3Gain}, // A block12.layer0
    {0x030130,     128,  2,   4, WeightOperation::F16Residual}, // A block12.layer0
    {0x014000,   16384,  1,   5, WeightOperation::E4M3Gain}, // A block13.layer0
    {0x018010,     128,  2,   5, WeightOperation::F16Residual}, // A block13.layer0
    {0x02c130,   16384,  1,   5, WeightOperation::E4M3Gain}, // A block13.layer0
    {0x030130,     128,  2,   5, WeightOperation::F16Residual}, // A block13.layer0
    {0x014000,   16384,  1,   6, WeightOperation::E4M3Gain}, // A block14.layer0
    {0x018010,     128,  2,   6, WeightOperation::F16Residual}, // A block14.layer0
    {0x02c130,   16384,  1,   6, WeightOperation::E4M3Gain}, // A block14.layer0
    {0x030130,     128,  2,   6, WeightOperation::F16Residual}, // A block14.layer0
    {0x048000,   65536,  1,   7, WeightOperation::E4M3Gain}, // A block15.layer0
    {0x058010,     256,  2,   7, WeightOperation::F16Residual}, // A block15.layer0
    {0x098240,   65536,  1,   7, WeightOperation::E4M3Gain}, // A block15.layer0
    {0x0a8240,     256,  2,   7, WeightOperation::F16Residual}, // A block15.layer0
    {0x048000,   65536,  1,   8, WeightOperation::E4M3Gain}, // A block16.layer0
    {0x058010,     256,  2,   8, WeightOperation::F16Residual}, // A block16.layer0
    {0x098240,   65536,  1,   8, WeightOperation::E4M3Gain}, // A block16.layer0
    {0x0a8240,     256,  2,   8, WeightOperation::F16Residual}, // A block16.layer0
    {0x048000,   65536,  1,   9, WeightOperation::E4M3Gain}, // A block17.layer0
    {0x058010,     256,  2,   9, WeightOperation::F16Residual}, // A block17.layer0
    {0x098240,   65536,  1,   9, WeightOperation::E4M3Gain}, // A block17.layer0
    {0x0a8240,     256,  2,   9, WeightOperation::F16Residual}, // A block17.layer0
    {0x048000,   65536,  1,  10, WeightOperation::E4M3Gain}, // A block18.layer0
    {0x058010,     256,  2,  10, WeightOperation::F16Residual}, // A block18.layer0
    {0x098240,   65536,  1,  10, WeightOperation::E4M3Gain}, // A block18.layer0
    {0x0a8240,     256,  2,  10, WeightOperation::F16Residual}, // A block18.layer0
    {0x048000,   65536,  1,  11, WeightOperation::E4M3Gain}, // A block19.layer0
    {0x058010,     256,  2,  11, WeightOperation::F16Residual}, // A block19.layer0
    {0x098240,   65536,  1,  11, WeightOperation::E4M3Gain}, // A block19.layer0
    {0x0a8240,     256,  2,  11, WeightOperation::F16Residual}, // A block19.layer0
    {0x048000,   65536,  1,  13, WeightOperation::E4M3Gain}, // A block20.layer0
    {0x058010,     256,  2,  13, WeightOperation::F16Residual}, // A block20.layer0
    {0x098240,   65536,  1,  13, WeightOperation::E4M3Gain}, // A block20.layer0
    {0x0a8240,     256,  2,  13, WeightOperation::F16Residual}, // A block20.layer0
    {0x048000,   65536,  1,  14, WeightOperation::E4M3Gain}, // A block21.layer0
    {0x058010,     256,  2,  14, WeightOperation::F16Residual}, // A block21.layer0
    {0x098240,   65536,  1,  14, WeightOperation::E4M3Gain}, // A block21.layer0
    {0x0a8240,     256,  2,  14, WeightOperation::F16Residual}, // A block21.layer0
    {0x048000,   65536,  1,  15, WeightOperation::E4M3Gain}, // A block22.layer0
    {0x058010,     256,  2,  15, WeightOperation::F16Residual}, // A block22.layer0
    {0x098240,   65536,  1,  15, WeightOperation::E4M3Gain}, // A block22.layer0
    {0x0a8240,     256,  2,  15, WeightOperation::F16Residual}, // A block22.layer0
    {0x000000,  262144,  1,  17, WeightOperation::E4M3Gain}, // A block23.layer1
    {0x040000,     512,  2,  17, WeightOperation::F16Residual}, // A block23.layer1
    {0x000000,  262144,  1,  19, WeightOperation::E4M3Gain}, // A block23.layer3
    {0x040000,     512,  2,  19, WeightOperation::F16Residual}, // A block23.layer3
    {0x000000,  262144,  1,  21, WeightOperation::E4M3Gain}, // A block24.layer1
    {0x040000,     512,  2,  21, WeightOperation::F16Residual}, // A block24.layer1
    {0x000000,  262144,  1,  23, WeightOperation::E4M3Gain}, // A block24.layer3
    {0x040000,     512,  2,  23, WeightOperation::F16Residual}, // A block24.layer3
    {0x000000,  262144,  1,  25, WeightOperation::E4M3Gain}, // A block25.layer1
    {0x040000,     512,  2,  25, WeightOperation::F16Residual}, // A block25.layer1
    {0x000000,  262144,  1,  27, WeightOperation::E4M3Gain}, // A block25.layer3
    {0x040000,     512,  2,  27, WeightOperation::F16Residual}, // A block25.layer3
    {0x000000,  262144,  1,  29, WeightOperation::E4M3Gain}, // A block26.layer1
    {0x040000,     512,  2,  29, WeightOperation::F16Residual}, // A block26.layer1
    {0x000000,  262144,  1,  31, WeightOperation::E4M3Gain}, // A block26.layer3
    {0x040000,     512,  2,  31, WeightOperation::F16Residual}, // A block26.layer3
    {0x000000,  262144,  1,  33, WeightOperation::E4M3Gain}, // A block27.layer1
    {0x040000,     512,  2,  33, WeightOperation::F16Residual}, // A block27.layer1
    {0x000000,  262144,  1,  35, WeightOperation::E4M3Gain}, // A block27.layer3
    {0x040000,     512,  2,  35, WeightOperation::F16Residual}, // A block27.layer3
    {0x000000,  262144,  1,  37, WeightOperation::E4M3Gain}, // A block28.layer1
    {0x040000,     512,  2,  37, WeightOperation::F16Residual}, // A block28.layer1
    {0x000000,  262144,  1,  39, WeightOperation::E4M3Gain}, // A block28.layer3
    {0x040000,     512,  2,  39, WeightOperation::F16Residual}, // A block28.layer3
    {0x000000,  262144,  1,  41, WeightOperation::E4M3Gain}, // A block29.layer1
    {0x040000,     512,  2,  41, WeightOperation::F16Residual}, // A block29.layer1
    {0x000000,  262144,  1,  43, WeightOperation::E4M3Gain}, // A block29.layer3
    {0x040000,     512,  2,  43, WeightOperation::F16Residual}, // A block29.layer3
    {0x000000,  262144,  1,  46, WeightOperation::E4M3Gain}, // A block30.layer1
    {0x040000,     512,  2,  46, WeightOperation::F16Residual}, // A block30.layer1
    {0x000000,  262144,  1,  48, WeightOperation::E4M3Gain}, // A block30.layer3
    {0x040000,     512,  2,  48, WeightOperation::F16Residual}, // A block30.layer3
    {0x000000, 4194304,  1,  51, WeightOperation::E4M3Gain}, // A block31.layer1
    {0x400000,    1024,  2,  51, WeightOperation::F16Residual}, // A block31.layer1
    {0x000000, 1048576,  1,  54, WeightOperation::E4M3Gain}, // A block31.layer4
    {0x100000,    1024,  2,  54, WeightOperation::F16Residual}, // A block31.layer4
    {0x000000, 4194304,  1,  56, WeightOperation::E4M3Gain}, // A block32.layer1
    {0x400000,    1024,  2,  56, WeightOperation::F16Residual}, // A block32.layer1
    {0x000000, 1048576,  1,  59, WeightOperation::E4M3Gain}, // A block32.layer4
    {0x100000,    1024,  2,  59, WeightOperation::F16Residual}, // A block32.layer4
    {0x000000, 4194304,  1,  61, WeightOperation::E4M3Gain}, // A block33.layer1
    {0x400000,    1024,  2,  61, WeightOperation::F16Residual}, // A block33.layer1
    {0x000000, 1048576,  1,  64, WeightOperation::E4M3Gain}, // A block33.layer4
    {0x100000,    1024,  2,  64, WeightOperation::F16Residual}, // A block33.layer4
    {0x000000, 4194304,  1,  66, WeightOperation::E4M3Gain}, // A block34.layer1
    {0x400000,    1024,  2,  66, WeightOperation::F16Residual}, // A block34.layer1
    {0x000000, 1048576,  1,  69, WeightOperation::E4M3Gain}, // A block34.layer4
    {0x100000,    1024,  2,  69, WeightOperation::F16Residual}, // A block34.layer4
    {0x000000, 4194304,  1,  71, WeightOperation::E4M3Gain}, // A block35.layer1
    {0x400000,    1024,  2,  71, WeightOperation::F16Residual}, // A block35.layer1
    {0x000000, 1048576,  1,  74, WeightOperation::E4M3Gain}, // A block35.layer4
    {0x100000,    1024,  2,  74, WeightOperation::F16Residual}, // A block35.layer4
    {0x000000, 4194304,  1,  76, WeightOperation::E4M3Gain}, // A block36.layer1
    {0x400000,    1024,  2,  76, WeightOperation::F16Residual}, // A block36.layer1
    {0x000000, 1048576,  1,  79, WeightOperation::E4M3Gain}, // A block36.layer4
    {0x100000,    1024,  2,  79, WeightOperation::F16Residual}, // A block36.layer4
    {0x000000, 4194304,  1,  81, WeightOperation::E4M3Gain}, // A block37.layer1
    {0x400000,    1024,  2,  81, WeightOperation::F16Residual}, // A block37.layer1
    {0x000000, 1048576,  1,  84, WeightOperation::E4M3Gain}, // A block37.layer4
    {0x100000,    1024,  2,  84, WeightOperation::F16Residual}, // A block37.layer4
    {0x000000, 4194304,  1,  86, WeightOperation::E4M3Gain}, // A block38.layer1
    {0x400000,    1024,  2,  86, WeightOperation::F16Residual}, // A block38.layer1
    {0x000000, 1048576,  1,  89, WeightOperation::E4M3Gain}, // A block38.layer4
    {0x100000,    1024,  2,  89, WeightOperation::F16Residual}, // A block38.layer4
    {0x000000,  262144,  1,  93, WeightOperation::E4M3Gain}, // A block40.layer1
    {0x040000,     512,  2,  93, WeightOperation::F16Residual}, // A block40.layer1
    {0x000000,  262144,  1,  95, WeightOperation::E4M3Gain}, // A block40.layer3
    {0x040000,     512,  2,  95, WeightOperation::F16Residual}, // A block40.layer3
    {0x000000,  262144,  1,  97, WeightOperation::E4M3Gain}, // A block41.layer1
    {0x040000,     512,  2,  97, WeightOperation::F16Residual}, // A block41.layer1
    {0x000000,  262144,  1,  99, WeightOperation::E4M3Gain}, // A block41.layer3
    {0x040000,     512,  2,  99, WeightOperation::F16Residual}, // A block41.layer3
    {0x000000,  262144,  1, 101, WeightOperation::E4M3Gain}, // A block42.layer1
    {0x040000,     512,  2, 101, WeightOperation::F16Residual}, // A block42.layer1
    {0x000000,  262144,  1, 103, WeightOperation::E4M3Gain}, // A block42.layer3
    {0x040000,     512,  2, 103, WeightOperation::F16Residual}, // A block42.layer3
    {0x000000,  262144,  1, 105, WeightOperation::E4M3Gain}, // A block43.layer1
    {0x040000,     512,  2, 105, WeightOperation::F16Residual}, // A block43.layer1
    {0x000000,  262144,  1, 107, WeightOperation::E4M3Gain}, // A block43.layer3
    {0x040000,     512,  2, 107, WeightOperation::F16Residual}, // A block43.layer3
    {0x000000,  262144,  1, 109, WeightOperation::E4M3Gain}, // A block44.layer1
    {0x040000,     512,  2, 109, WeightOperation::F16Residual}, // A block44.layer1
    {0x000000,  262144,  1, 111, WeightOperation::E4M3Gain}, // A block44.layer3
    {0x040000,     512,  2, 111, WeightOperation::F16Residual}, // A block44.layer3
    {0x000000,  262144,  1, 113, WeightOperation::E4M3Gain}, // A block45.layer1
    {0x040000,     512,  2, 113, WeightOperation::F16Residual}, // A block45.layer1
    {0x000000,  262144,  1, 115, WeightOperation::E4M3Gain}, // A block45.layer3
    {0x040000,     512,  2, 115, WeightOperation::F16Residual}, // A block45.layer3
    {0x000000,  262144,  1, 117, WeightOperation::E4M3Gain}, // A block46.layer1
    {0x040000,     512,  2, 117, WeightOperation::F16Residual}, // A block46.layer1
    {0x000000,  262144,  1, 119, WeightOperation::E4M3Gain}, // A block46.layer3
    {0x040000,     512,  2, 119, WeightOperation::F16Residual}, // A block46.layer3
    {0x000000,  262144,  1, 121, WeightOperation::E4M3Gain}, // A block47.layer1
    {0x040000,     512,  2, 121, WeightOperation::F16Residual}, // A block47.layer1
    {0x000000,  262144,  1, 123, WeightOperation::E4M3Gain}, // A block47.layer3
    {0x040000,     512,  2, 123, WeightOperation::F16Residual}, // A block47.layer3
    {0x048000,   65536,  1, 124, WeightOperation::E4M3Gain}, // A block48.layer0
    {0x078000,     256,  2, 124, WeightOperation::F16Residual}, // A block48.layer0
    {0x0b8420,   65536,  1, 124, WeightOperation::E4M3Gain}, // A block48.layer0
    {0x0c8420,     256,  2, 124, WeightOperation::F16Residual}, // A block48.layer0
    {0x048000,   65536,  1, 125, WeightOperation::E4M3Gain}, // A block49.layer0
    {0x058010,     256,  2, 125, WeightOperation::F16Residual}, // A block49.layer0
    {0x098240,   65536,  1, 125, WeightOperation::E4M3Gain}, // A block49.layer0
    {0x0a8240,     256,  2, 125, WeightOperation::F16Residual}, // A block49.layer0
    {0x048000,   65536,  1, 127, WeightOperation::E4M3Gain}, // A block50.layer0
    {0x058010,     256,  2, 127, WeightOperation::F16Residual}, // A block50.layer0
    {0x098240,   65536,  1, 127, WeightOperation::E4M3Gain}, // A block50.layer0
    {0x0a8240,     256,  2, 127, WeightOperation::F16Residual}, // A block50.layer0
    {0x048000,   65536,  1, 128, WeightOperation::E4M3Gain}, // A block51.layer0
    {0x058010,     256,  2, 128, WeightOperation::F16Residual}, // A block51.layer0
    {0x098240,   65536,  1, 128, WeightOperation::E4M3Gain}, // A block51.layer0
    {0x0a8240,     256,  2, 128, WeightOperation::F16Residual}, // A block51.layer0
    {0x048000,   65536,  1, 129, WeightOperation::E4M3Gain}, // A block52.layer0
    {0x058010,     256,  2, 129, WeightOperation::F16Residual}, // A block52.layer0
    {0x098240,   65536,  1, 129, WeightOperation::E4M3Gain}, // A block52.layer0
    {0x0a8240,     256,  2, 129, WeightOperation::F16Residual}, // A block52.layer0
    {0x048000,   65536,  1, 130, WeightOperation::E4M3Gain}, // A block53.layer0
    {0x058010,     256,  2, 130, WeightOperation::F16Residual}, // A block53.layer0
    {0x098240,   65536,  1, 130, WeightOperation::E4M3Gain}, // A block53.layer0
    {0x0a8240,     256,  2, 130, WeightOperation::F16Residual}, // A block53.layer0
    {0x048000,   65536,  1, 131, WeightOperation::E4M3Gain}, // A block54.layer0
    {0x058010,     256,  2, 131, WeightOperation::F16Residual}, // A block54.layer0
    {0x098240,   65536,  1, 131, WeightOperation::E4M3Gain}, // A block54.layer0
    {0x0a8240,     256,  2, 131, WeightOperation::F16Residual}, // A block54.layer0
    {0x048000,   65536,  1, 132, WeightOperation::E4M3Gain}, // A block55.layer0
    {0x058010,     256,  2, 132, WeightOperation::F16Residual}, // A block55.layer0
    {0x098240,   65536,  1, 132, WeightOperation::E4M3Gain}, // A block55.layer0
    {0x0a8240,     256,  2, 132, WeightOperation::F16Residual}, // A block55.layer0
    {0x014000,   16384,  1, 133, WeightOperation::E4M3Gain}, // A block56.layer0
    {0x020000,     128,  2, 133, WeightOperation::F16Residual}, // A block56.layer0
    {0x034210,   16384,  1, 133, WeightOperation::E4M3Gain}, // A block56.layer0
    {0x038210,     128,  2, 133, WeightOperation::F16Residual}, // A block56.layer0
    {0x014000,   16384,  1, 134, WeightOperation::E4M3Gain}, // A block57.layer0
    {0x018010,     128,  2, 134, WeightOperation::F16Residual}, // A block57.layer0
    {0x02c130,   16384,  1, 134, WeightOperation::E4M3Gain}, // A block57.layer0
    {0x030130,     128,  2, 134, WeightOperation::F16Residual}, // A block57.layer0
    {0x014000,   16384,  1, 135, WeightOperation::E4M3Gain}, // A block58.layer0
    {0x018010,     128,  2, 135, WeightOperation::F16Residual}, // A block58.layer0
    {0x02c130,   16384,  1, 135, WeightOperation::E4M3Gain}, // A block58.layer0
    {0x030130,     128,  2, 135, WeightOperation::F16Residual}, // A block58.layer0
    {0x014000,   16384,  1, 136, WeightOperation::E4M3Gain}, // A block59.layer0
    {0x018010,     128,  2, 136, WeightOperation::F16Residual}, // A block59.layer0
    {0x02c130,   16384,  1, 136, WeightOperation::E4M3Gain}, // A block59.layer0
    {0x030130,     128,  2, 136, WeightOperation::F16Residual}, // A block59.layer0
    {0x014000,   16384,  1, 138, WeightOperation::E4M3Gain}, // A block60.layer0
    {0x018010,     128,  2, 138, WeightOperation::F16Residual}, // A block60.layer0
    {0x02c130,   16384,  1, 138, WeightOperation::E4M3Gain}, // A block60.layer0
    {0x030130,     128,  2, 138, WeightOperation::F16Residual}, // A block60.layer0
    {0x014000,   16384,  1, 139, WeightOperation::E4M3Gain}, // A block61.layer0
    {0x018010,     128,  2, 139, WeightOperation::F16Residual}, // A block61.layer0
    {0x02c130,   16384,  1, 139, WeightOperation::E4M3Gain}, // A block61.layer0
    {0x030130,     128,  2, 139, WeightOperation::F16Residual}, // A block61.layer0
    {0x006000,    4096,  1, 140, WeightOperation::E4M3Gain}, // A block62.layer0
    {0x009000,      64,  2, 140, WeightOperation::F16Residual}, // A block62.layer0
    {0x010110,    4096,  1, 140, WeightOperation::E4M3Gain}, // A block62.layer0
    {0x011110,      64,  2, 140, WeightOperation::F16Residual}, // A block62.layer0
    {0x006000,    4096,  1, 141, WeightOperation::E4M3Gain}, // A block63.layer0
    {0x007010,      64,  2, 141, WeightOperation::F16Residual}, // A block63.layer0
    {0x00e0b0,    4096,  1, 141, WeightOperation::E4M3Gain}, // A block63.layer0
    {0x00f0b0,      64,  2, 141, WeightOperation::F16Residual}, // A block63.layer0
    {0x006000,    4096,  1, 142, WeightOperation::E4M3Gain}, // A block64.layer0
    {0x007010,      64,  2, 142, WeightOperation::F16Residual}, // A block64.layer0
    {0x00e0b0,    4096,  1, 142, WeightOperation::E4M3Gain}, // A block64.layer0
    {0x00f0b0,      64,  2, 142, WeightOperation::F16Residual}, // A block64.layer0
    {0x006000,    4096,  1, 143, WeightOperation::E4M3Gain}, // A block65.layer0
    {0x007010,      64,  2, 143, WeightOperation::F16Residual}, // A block65.layer0
    {0x00e0b0,    4096,  1, 143, WeightOperation::E4M3Gain}, // A block65.layer0
    {0x00f0b0,      64,  2, 143, WeightOperation::F16Residual}, // A block65.layer0
    {0x001000,    4096,  1, 144, WeightOperation::E4M3Gain}, // A block66.layer0
    {0x002810,      32,  2, 144, WeightOperation::F16Residual}, // A block66.layer0
    {0x0054b0,    1024,  1, 144, WeightOperation::E4M3Gain}, // A block66.layer0
    {0x0058b0,      32,  2, 144, WeightOperation::F16Residual}, // A block66.layer0
    {0x001000,    4096,  1, 145, WeightOperation::E4M3Gain}, // A block67.layer0
    {0x002010,      32,  2, 145, WeightOperation::F16Residual}, // A block67.layer0
    {0x004c70,    1024,  1, 145, WeightOperation::E4M3Gain}, // A block67.layer0
    {0x005070,      32,  2, 145, WeightOperation::F16Residual}, // A block67.layer0
    {0x001000,    4096,  1, 146, WeightOperation::E4M3Gain}, // A block68.layer0
    {0x002010,      32,  2, 146, WeightOperation::F16Residual}, // A block68.layer0
    {0x004c70,    1024,  1, 146, WeightOperation::E4M3Gain}, // A block68.layer0
    {0x005070,      32,  2, 146, WeightOperation::F16Residual}, // A block68.layer0
    {0x001000,    4096,  1, 147, WeightOperation::E4M3Gain}, // A block69.layer0
    {0x002010,      32,  2, 147, WeightOperation::F16Residual}, // A block69.layer0
    {0x004c70,    1024,  1, 147, WeightOperation::E4M3Gain}, // A block69.layer0
    {0x005070,      32,  2, 147, WeightOperation::F16Residual}, // A block69.layer0
    {0x001000,    4096,  1, 150, WeightOperation::E4M3Gain}, // A block70.layer0
    {0x002010,      32,  2, 150, WeightOperation::F16Residual}, // A block70.layer0
    {0x004ce0,    1024,  1, 150, WeightOperation::E4M3Gain}, // A block70.layer0
    {0x0050e0,      32,  2, 150, WeightOperation::F16Residual}, // A block70.layer0
    {0x003060,    4096,  2,   0, WeightOperation::F16Gain}, // A block0.layer0
    {0x002c60,    4096,  2,   1, WeightOperation::F16Gain}, // A block1.layer0
    {0x002c60,    4096,  2,  12, WeightOperation::F16Gain}, // A block2.layer0
    {0x002c60,    4096,  2,  44, WeightOperation::F16Gain}, // A block3.layer0
    {0x002c60,    4096,  2,  91, WeightOperation::F16Gain}, // A block4.layer0
    {0x00a0a0,    8192,  2, 126, WeightOperation::F16Gain}, // A block5.layer0
    {0x00a0a0,    8192,  2, 137, WeightOperation::F16Gain}, // A block6.layer0
    {0x00a0a0,    8192,  2, 148, WeightOperation::F16Gain}, // A block7.layer0
    {0x00a0a0,    8192,  2, 151, WeightOperation::F16Gain}, // A block8.layer0
    {0x024120,   16384,  2, 152, WeightOperation::F16Gain}, // A block9.layer0
    {0x024120,   16384,  2,   2, WeightOperation::F16Gain}, // A block10.layer0
    {0x024120,   16384,  2,   3, WeightOperation::F16Gain}, // A block11.layer0
    {0x024120,   16384,  2,   4, WeightOperation::F16Gain}, // A block12.layer0
    {0x024120,   16384,  2,   5, WeightOperation::F16Gain}, // A block13.layer0
    {0x024120,   16384,  2,   6, WeightOperation::F16Gain}, // A block14.layer0
    {0x088220,   32768,  2,   7, WeightOperation::F16Gain}, // A block15.layer0
    {0x088220,   32768,  2,   8, WeightOperation::F16Gain}, // A block16.layer0
    {0x088220,   32768,  2,   9, WeightOperation::F16Gain}, // A block17.layer0
    {0x088220,   32768,  2,  10, WeightOperation::F16Gain}, // A block18.layer0
    {0x088220,   32768,  2,  11, WeightOperation::F16Gain}, // A block19.layer0
    {0x088220,   32768,  2,  13, WeightOperation::F16Gain}, // A block20.layer0
    {0x088220,   32768,  2,  14, WeightOperation::F16Gain}, // A block21.layer0
    {0x088220,   32768,  2,  15, WeightOperation::F16Gain}, // A block22.layer0
    {0x0c0000,   65536,  2,  18, WeightOperation::F16Gain}, // A block23.layer2
    {0x0c0000,   65536,  2,  22, WeightOperation::F16Gain}, // A block24.layer2
    {0x0c0000,   65536,  2,  26, WeightOperation::F16Gain}, // A block25.layer2
    {0x0c0000,   65536,  2,  30, WeightOperation::F16Gain}, // A block26.layer2
    {0x0c0000,   65536,  2,  34, WeightOperation::F16Gain}, // A block27.layer2
    {0x0c0000,   65536,  2,  38, WeightOperation::F16Gain}, // A block28.layer2
    {0x0c0000,   65536,  2,  42, WeightOperation::F16Gain}, // A block29.layer2
    {0x0c0000,   65536,  2,  47, WeightOperation::F16Gain}, // A block30.layer2
    {0x0c0000,   65536,  2,  94, WeightOperation::F16Gain}, // A block40.layer2
    {0x0c0000,   65536,  2,  98, WeightOperation::F16Gain}, // A block41.layer2
    {0x0c0000,   65536,  2, 102, WeightOperation::F16Gain}, // A block42.layer2
    {0x0c0000,   65536,  2, 106, WeightOperation::F16Gain}, // A block43.layer2
    {0x0c0000,   65536,  2, 110, WeightOperation::F16Gain}, // A block44.layer2
    {0x0c0000,   65536,  2, 114, WeightOperation::F16Gain}, // A block45.layer2
    {0x0c0000,   65536,  2, 118, WeightOperation::F16Gain}, // A block46.layer2
    {0x0c0000,   65536,  2, 122, WeightOperation::F16Gain}, // A block47.layer2
    {0x0a8400,   32768,  2, 124, WeightOperation::F16Gain}, // A block48.layer0
    {0x088220,   32768,  2, 125, WeightOperation::F16Gain}, // A block49.layer0
    {0x088220,   32768,  2, 127, WeightOperation::F16Gain}, // A block50.layer0
    {0x088220,   32768,  2, 128, WeightOperation::F16Gain}, // A block51.layer0
    {0x088220,   32768,  2, 129, WeightOperation::F16Gain}, // A block52.layer0
    {0x088220,   32768,  2, 130, WeightOperation::F16Gain}, // A block53.layer0
    {0x088220,   32768,  2, 131, WeightOperation::F16Gain}, // A block54.layer0
    {0x088220,   32768,  2, 132, WeightOperation::F16Gain}, // A block55.layer0
    {0x02c200,   16384,  2, 133, WeightOperation::F16Gain}, // A block56.layer0
    {0x024120,   16384,  2, 134, WeightOperation::F16Gain}, // A block57.layer0
    {0x024120,   16384,  2, 135, WeightOperation::F16Gain}, // A block58.layer0
    {0x024120,   16384,  2, 136, WeightOperation::F16Gain}, // A block59.layer0
    {0x024120,   16384,  2, 138, WeightOperation::F16Gain}, // A block60.layer0
    {0x024120,   16384,  2, 139, WeightOperation::F16Gain}, // A block61.layer0
    {0x00c100,    8192,  2, 140, WeightOperation::F16Gain}, // A block62.layer0
    {0x00a0a0,    8192,  2, 141, WeightOperation::F16Gain}, // A block63.layer0
    {0x00a0a0,    8192,  2, 142, WeightOperation::F16Gain}, // A block64.layer0
    {0x00a0a0,    8192,  2, 143, WeightOperation::F16Gain}, // A block65.layer0
    {0x0034a0,    4096,  2, 144, WeightOperation::F16Gain}, // A block66.layer0
    {0x002c60,    4096,  2, 145, WeightOperation::F16Gain}, // A block67.layer0
    {0x002c60,    4096,  2, 146, WeightOperation::F16Gain}, // A block68.layer0
    {0x002c60,    4096,  2, 147, WeightOperation::F16Gain}, // A block69.layer0
    {0x002cd0,    4096,  2, 150, WeightOperation::F16Gain}, // A block70.layer0
    {0x004cd0,       1,  4, 150, WeightOperation::F32Gain}, // A block70.layer0
    {0x02c120,       4,  4,  60, WeightOperation::F32Gain}, // B block25.layer0
    {0x0054a0,       1,  4,  63, WeightOperation::F32Gain}, // B block28.layer0
    {0x004c60,       1,  4,  64, WeightOperation::F32Gain}, // B block29.layer0
    {0x002860,      32,  2,  63, WeightOperation::F16Gain}, // B block28.layer0
    {0x005130,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005132,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005134,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005136,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005330,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005332,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005334,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005336,      12, 16,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x002026,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00202e,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002034,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00203c,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002036,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00203e,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002044,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00204c,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x005060,       1,  4,   0, WeightOperation::F32Gain}, // B block0.layer0
    {0x004c60,       1,  4,   1, WeightOperation::F32Gain}, // B block1.layer0
    {0x004c60,       1,  4,  48, WeightOperation::F32Gain}, // B block2.layer0
    {0x00e0a0,       2,  4,  65, WeightOperation::F32Gain}, // B block3.layer0
    {0x00e0a0,       2,  4,  68, WeightOperation::F32Gain}, // B block4.layer0
    {0x02c120,       4,  4,  69, WeightOperation::F32Gain}, // B block5.layer0
    {0x02c120,       4,  4,  70, WeightOperation::F32Gain}, // B block6.layer0
    {0x0e0000,      16,  4,   4, WeightOperation::F32Gain}, // B block10.layer2
    {0x098220,       8,  4,  71, WeightOperation::F32Gain}, // B block7.layer0
    {0x098220,       8,  4,  72, WeightOperation::F32Gain}, // B block8.layer0
    {0x0e0000,      16,  4,  75, WeightOperation::F32Gain}, // B block9.layer2
    {0x000000,      32,  4,   9, WeightOperation::F32Gain}, // B block11.layer2
    {0x000000,      32,  4,  14, WeightOperation::F32Gain}, // B block12.layer2
    {0x000000,      32,  4,  19, WeightOperation::F32Gain}, // B block13.layer2
    {0x000000,      32,  4,  24, WeightOperation::F32Gain}, // B block14.layer2
    {0x000000,      32,  4,  29, WeightOperation::F32Gain}, // B block15.layer2
    {0x000000,      32,  4,  34, WeightOperation::F32Gain}, // B block16.layer2
    {0x000000,      32,  4,  39, WeightOperation::F32Gain}, // B block17.layer2
    {0x000000,      32,  4,  44, WeightOperation::F32Gain}, // B block18.layer2
    {0x0e0000,      16,  4,  51, WeightOperation::F32Gain}, // B block20.layer2
    {0x0e0000,      16,  4,  55, WeightOperation::F32Gain}, // B block21.layer2
    {0x0b8400,       8,  4,  57, WeightOperation::F32Gain}, // B block22.layer0
    {0x098220,       8,  4,  58, WeightOperation::F32Gain}, // B block23.layer0
    {0x034200,       4,  4,  59, WeightOperation::F32Gain}, // B block24.layer0
    {0x010100,       2,  4,  61, WeightOperation::F32Gain}, // B block26.layer0
    {0x00e0a0,       2,  4,  62, WeightOperation::F32Gain}, // B block27.layer0
    {0x080000,     512,  2,  47, WeightOperation::F16Gain}, // B block19.layer0
    {0x078200,     256,  2,  57, WeightOperation::F16Gain}, // B block22.layer0
    {0x020100,     128,  2,  59, WeightOperation::F16Gain}, // B block24.layer0
    {0x009080,      64,  2,  61, WeightOperation::F16Gain}, // B block26.layer0
    {0x002050,      32,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x002090,      32,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x0051f0,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005200,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005210,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005220,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x0053f0,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005400,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005410,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x005420,       4,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x400000,    1024,  2,   8, WeightOperation::F16Gain}, // B block11.layer1
    {0x400000,    1024,  2,  13, WeightOperation::F16Gain}, // B block12.layer1
    {0x400000,    1024,  2,  18, WeightOperation::F16Gain}, // B block13.layer1
    {0x400000,    1024,  2,  23, WeightOperation::F16Gain}, // B block14.layer1
    {0x400000,    1024,  2,  28, WeightOperation::F16Gain}, // B block15.layer1
    {0x400000,    1024,  2,  33, WeightOperation::F16Gain}, // B block16.layer1
    {0x400000,    1024,  2,  38, WeightOperation::F16Gain}, // B block17.layer1
    {0x400000,    1024,  2,  43, WeightOperation::F16Gain}, // B block18.layer1
    {0x100000,    1024,  2,  11, WeightOperation::F16Gain}, // B block11.layer4
    {0x100000,    1024,  2,  16, WeightOperation::F16Gain}, // B block12.layer4
    {0x100000,    1024,  2,  21, WeightOperation::F16Gain}, // B block13.layer4
    {0x100000,    1024,  2,  26, WeightOperation::F16Gain}, // B block14.layer4
    {0x100000,    1024,  2,  31, WeightOperation::F16Gain}, // B block15.layer4
    {0x100000,    1024,  2,  36, WeightOperation::F16Gain}, // B block16.layer4
    {0x100000,    1024,  2,  41, WeightOperation::F16Gain}, // B block17.layer4
    {0x100000,    1024,  2,  46, WeightOperation::F16Gain}, // B block18.layer4
    {0x002010,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002012,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002018,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00201a,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002020,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002028,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002030,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002032,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002038,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00203a,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002040,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002048,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002014,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002016,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00201c,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00201e,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002042,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x00204a,      16, 64,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x000000,       1,  2,  66, WeightOperation::F16Gain}, // B block30.layer0.blend_scale
    {0x001000,    4096,  1,   0, WeightOperation::E4M3Gain}, // B block0.layer0
    {0x002410,      32,  2,   0, WeightOperation::F16Residual}, // B block0.layer0
    {0x005070,    1024,  1,   0, WeightOperation::E4M3Gain}, // B block0.layer0
    {0x005470,      32,  2,   0, WeightOperation::F16Residual}, // B block0.layer0
    {0x001000,    4096,  1,   1, WeightOperation::E4M3Gain}, // B block1.layer0
    {0x002010,      32,  2,   1, WeightOperation::F16Residual}, // B block1.layer0
    {0x004c70,    1024,  1,   1, WeightOperation::E4M3Gain}, // B block1.layer0
    {0x005070,      32,  2,   1, WeightOperation::F16Residual}, // B block1.layer0
    {0x001000,    4096,  1,  48, WeightOperation::E4M3Gain}, // B block2.layer0
    {0x002010,      32,  2,  48, WeightOperation::F16Residual}, // B block2.layer0
    {0x004c70,    1024,  1,  48, WeightOperation::E4M3Gain}, // B block2.layer0
    {0x005070,      32,  2,  48, WeightOperation::F16Residual}, // B block2.layer0
    {0x006000,    4096,  1,  65, WeightOperation::E4M3Gain}, // B block3.layer0
    {0x007010,      64,  2,  65, WeightOperation::F16Residual}, // B block3.layer0
    {0x00e0b0,    4096,  1,  65, WeightOperation::E4M3Gain}, // B block3.layer0
    {0x00f0b0,      64,  2,  65, WeightOperation::F16Residual}, // B block3.layer0
    {0x006000,    4096,  1,  68, WeightOperation::E4M3Gain}, // B block4.layer0
    {0x007010,      64,  2,  68, WeightOperation::F16Residual}, // B block4.layer0
    {0x00e0b0,    4096,  1,  68, WeightOperation::E4M3Gain}, // B block4.layer0
    {0x00f0b0,      64,  2,  68, WeightOperation::F16Residual}, // B block4.layer0
    {0x014000,   16384,  1,  69, WeightOperation::E4M3Gain}, // B block5.layer0
    {0x018010,     128,  2,  69, WeightOperation::F16Residual}, // B block5.layer0
    {0x02c130,   16384,  1,  69, WeightOperation::E4M3Gain}, // B block5.layer0
    {0x030130,     128,  2,  69, WeightOperation::F16Residual}, // B block5.layer0
    {0x014000,   16384,  1,  70, WeightOperation::E4M3Gain}, // B block6.layer0
    {0x018010,     128,  2,  70, WeightOperation::F16Residual}, // B block6.layer0
    {0x02c130,   16384,  1,  70, WeightOperation::E4M3Gain}, // B block6.layer0
    {0x030130,     128,  2,  70, WeightOperation::F16Residual}, // B block6.layer0
    {0x048000,   65536,  1,  71, WeightOperation::E4M3Gain}, // B block7.layer0
    {0x058010,     256,  2,  71, WeightOperation::F16Residual}, // B block7.layer0
    {0x098240,   65536,  1,  71, WeightOperation::E4M3Gain}, // B block7.layer0
    {0x0a8240,     256,  2,  71, WeightOperation::F16Residual}, // B block7.layer0
    {0x048000,   65536,  1,  72, WeightOperation::E4M3Gain}, // B block8.layer0
    {0x058010,     256,  2,  72, WeightOperation::F16Residual}, // B block8.layer0
    {0x098240,   65536,  1,  72, WeightOperation::E4M3Gain}, // B block8.layer0
    {0x0a8240,     256,  2,  72, WeightOperation::F16Residual}, // B block8.layer0
    {0x000000,  262144,  1,  74, WeightOperation::E4M3Gain}, // B block9.layer1
    {0x040000,     512,  2,  74, WeightOperation::F16Residual}, // B block9.layer1
    {0x000000,  262144,  1,  76, WeightOperation::E4M3Gain}, // B block9.layer3
    {0x040000,     512,  2,  76, WeightOperation::F16Residual}, // B block9.layer3
    {0x000000,  262144,  1,   3, WeightOperation::E4M3Gain}, // B block10.layer1
    {0x040000,     512,  2,   3, WeightOperation::F16Residual}, // B block10.layer1
    {0x000000,  262144,  1,   5, WeightOperation::E4M3Gain}, // B block10.layer3
    {0x040000,     512,  2,   5, WeightOperation::F16Residual}, // B block10.layer3
    {0x000000, 4194304,  1,   8, WeightOperation::E4M3Gain}, // B block11.layer1
    {0x400000,    1024,  2,   8, WeightOperation::F16Residual}, // B block11.layer1
    {0x000000, 1048576,  1,  11, WeightOperation::E4M3Gain}, // B block11.layer4
    {0x100000,    1024,  2,  11, WeightOperation::F16Residual}, // B block11.layer4
    {0x000000, 4194304,  1,  13, WeightOperation::E4M3Gain}, // B block12.layer1
    {0x400000,    1024,  2,  13, WeightOperation::F16Residual}, // B block12.layer1
    {0x000000, 1048576,  1,  16, WeightOperation::E4M3Gain}, // B block12.layer4
    {0x100000,    1024,  2,  16, WeightOperation::F16Residual}, // B block12.layer4
    {0x000000, 4194304,  1,  18, WeightOperation::E4M3Gain}, // B block13.layer1
    {0x400000,    1024,  2,  18, WeightOperation::F16Residual}, // B block13.layer1
    {0x000000, 1048576,  1,  21, WeightOperation::E4M3Gain}, // B block13.layer4
    {0x100000,    1024,  2,  21, WeightOperation::F16Residual}, // B block13.layer4
    {0x000000, 4194304,  1,  23, WeightOperation::E4M3Gain}, // B block14.layer1
    {0x400000,    1024,  2,  23, WeightOperation::F16Residual}, // B block14.layer1
    {0x000000, 1048576,  1,  26, WeightOperation::E4M3Gain}, // B block14.layer4
    {0x100000,    1024,  2,  26, WeightOperation::F16Residual}, // B block14.layer4
    {0x000000, 4194304,  1,  28, WeightOperation::E4M3Gain}, // B block15.layer1
    {0x400000,    1024,  2,  28, WeightOperation::F16Residual}, // B block15.layer1
    {0x000000, 1048576,  1,  31, WeightOperation::E4M3Gain}, // B block15.layer4
    {0x100000,    1024,  2,  31, WeightOperation::F16Residual}, // B block15.layer4
    {0x000000, 4194304,  1,  33, WeightOperation::E4M3Gain}, // B block16.layer1
    {0x400000,    1024,  2,  33, WeightOperation::F16Residual}, // B block16.layer1
    {0x000000, 1048576,  1,  36, WeightOperation::E4M3Gain}, // B block16.layer4
    {0x100000,    1024,  2,  36, WeightOperation::F16Residual}, // B block16.layer4
    {0x000000, 4194304,  1,  38, WeightOperation::E4M3Gain}, // B block17.layer1
    {0x400000,    1024,  2,  38, WeightOperation::F16Residual}, // B block17.layer1
    {0x000000, 1048576,  1,  41, WeightOperation::E4M3Gain}, // B block17.layer4
    {0x100000,    1024,  2,  41, WeightOperation::F16Residual}, // B block17.layer4
    {0x000000, 4194304,  1,  43, WeightOperation::E4M3Gain}, // B block18.layer1
    {0x400000,    1024,  2,  43, WeightOperation::F16Residual}, // B block18.layer1
    {0x000000, 1048576,  1,  46, WeightOperation::E4M3Gain}, // B block18.layer4
    {0x100000,    1024,  2,  46, WeightOperation::F16Residual}, // B block18.layer4
    {0x000000,  262144,  1,  50, WeightOperation::E4M3Gain}, // B block20.layer1
    {0x040000,     512,  2,  50, WeightOperation::F16Residual}, // B block20.layer1
    {0x000000,  262144,  1,  52, WeightOperation::E4M3Gain}, // B block20.layer3
    {0x040000,     512,  2,  52, WeightOperation::F16Residual}, // B block20.layer3
    {0x000000,  262144,  1,  54, WeightOperation::E4M3Gain}, // B block21.layer1
    {0x040000,     512,  2,  54, WeightOperation::F16Residual}, // B block21.layer1
    {0x000000,  262144,  1,  56, WeightOperation::E4M3Gain}, // B block21.layer3
    {0x040000,     512,  2,  56, WeightOperation::F16Residual}, // B block21.layer3
    {0x048000,   65536,  1,  57, WeightOperation::E4M3Gain}, // B block22.layer0
    {0x078000,     256,  2,  57, WeightOperation::F16Residual}, // B block22.layer0
    {0x0b8420,   65536,  1,  57, WeightOperation::E4M3Gain}, // B block22.layer0
    {0x0c8420,     256,  2,  57, WeightOperation::F16Residual}, // B block22.layer0
    {0x048000,   65536,  1,  58, WeightOperation::E4M3Gain}, // B block23.layer0
    {0x058010,     256,  2,  58, WeightOperation::F16Residual}, // B block23.layer0
    {0x098240,   65536,  1,  58, WeightOperation::E4M3Gain}, // B block23.layer0
    {0x0a8240,     256,  2,  58, WeightOperation::F16Residual}, // B block23.layer0
    {0x014000,   16384,  1,  59, WeightOperation::E4M3Gain}, // B block24.layer0
    {0x020000,     128,  2,  59, WeightOperation::F16Residual}, // B block24.layer0
    {0x034210,   16384,  1,  59, WeightOperation::E4M3Gain}, // B block24.layer0
    {0x038210,     128,  2,  59, WeightOperation::F16Residual}, // B block24.layer0
    {0x014000,   16384,  1,  60, WeightOperation::E4M3Gain}, // B block25.layer0
    {0x018010,     128,  2,  60, WeightOperation::F16Residual}, // B block25.layer0
    {0x02c130,   16384,  1,  60, WeightOperation::E4M3Gain}, // B block25.layer0
    {0x030130,     128,  2,  60, WeightOperation::F16Residual}, // B block25.layer0
    {0x006000,    4096,  1,  61, WeightOperation::E4M3Gain}, // B block26.layer0
    {0x009000,      64,  2,  61, WeightOperation::F16Residual}, // B block26.layer0
    {0x010110,    4096,  1,  61, WeightOperation::E4M3Gain}, // B block26.layer0
    {0x011110,      64,  2,  61, WeightOperation::F16Residual}, // B block26.layer0
    {0x006000,    4096,  1,  62, WeightOperation::E4M3Gain}, // B block27.layer0
    {0x007010,      64,  2,  62, WeightOperation::F16Residual}, // B block27.layer0
    {0x00e0b0,    4096,  1,  62, WeightOperation::E4M3Gain}, // B block27.layer0
    {0x00f0b0,      64,  2,  62, WeightOperation::F16Residual}, // B block27.layer0
    {0x001000,    4096,  1,  63, WeightOperation::E4M3Gain}, // B block28.layer0
    {0x002810,      32,  2,  63, WeightOperation::F16Residual}, // B block28.layer0
    {0x0054b0,    1024,  1,  63, WeightOperation::E4M3Gain}, // B block28.layer0
    {0x0058b0,      32,  2,  63, WeightOperation::F16Residual}, // B block28.layer0
    {0x001000,    4096,  1,  64, WeightOperation::E4M3Gain}, // B block29.layer0
    {0x002010,      32,  2,  64, WeightOperation::F16Residual}, // B block29.layer0
    {0x004c70,    1024,  1,  64, WeightOperation::E4M3Gain}, // B block29.layer0
    {0x005070,      32,  2,  64, WeightOperation::F16Residual}, // B block29.layer0
    {0x001000,    4096,  1,  67, WeightOperation::E4M3Gain}, // B block30.layer0
    {0x002010,      32,  2,  67, WeightOperation::F16Residual}, // B block30.layer0
    {0x004ce0,    1024,  1,  67, WeightOperation::E4M3Gain}, // B block30.layer0
    {0x0050e0,      32,  2,  67, WeightOperation::F16Residual}, // B block30.layer0
    {0x003060,    4096,  2,   0, WeightOperation::F16Gain}, // B block0.layer0
    {0x002c60,    4096,  2,   1, WeightOperation::F16Gain}, // B block1.layer0
    {0x002c60,    4096,  2,  48, WeightOperation::F16Gain}, // B block2.layer0
    {0x00a0a0,    8192,  2,  65, WeightOperation::F16Gain}, // B block3.layer0
    {0x00a0a0,    8192,  2,  68, WeightOperation::F16Gain}, // B block4.layer0
    {0x024120,   16384,  2,  69, WeightOperation::F16Gain}, // B block5.layer0
    {0x024120,   16384,  2,  70, WeightOperation::F16Gain}, // B block6.layer0
    {0x088220,   32768,  2,  71, WeightOperation::F16Gain}, // B block7.layer0
    {0x088220,   32768,  2,  72, WeightOperation::F16Gain}, // B block8.layer0
    {0x0c0000,   65536,  2,  75, WeightOperation::F16Gain}, // B block9.layer2
    {0x0c0000,   65536,  2,   4, WeightOperation::F16Gain}, // B block10.layer2
    {0x0c0000,   65536,  2,  51, WeightOperation::F16Gain}, // B block20.layer2
    {0x0c0000,   65536,  2,  55, WeightOperation::F16Gain}, // B block21.layer2
    {0x0a8400,   32768,  2,  57, WeightOperation::F16Gain}, // B block22.layer0
    {0x088220,   32768,  2,  58, WeightOperation::F16Gain}, // B block23.layer0
    {0x02c200,   16384,  2,  59, WeightOperation::F16Gain}, // B block24.layer0
    {0x024120,   16384,  2,  60, WeightOperation::F16Gain}, // B block25.layer0
    {0x00c100,    8192,  2,  61, WeightOperation::F16Gain}, // B block26.layer0
    {0x00a0a0,    8192,  2,  62, WeightOperation::F16Gain}, // B block27.layer0
    {0x0034a0,    4096,  2,  63, WeightOperation::F16Gain}, // B block28.layer0
    {0x002c60,    4096,  2,  64, WeightOperation::F16Gain}, // B block29.layer0
    {0x002cd0,    4096,  2,  67, WeightOperation::F16Gain}, // B block30.layer0
    {0x004cd0,       1,  4,  67, WeightOperation::F32Gain}, // B block30.layer0
}};

// Per-channel conditioning slopes measured across positive and negative inputs.
constexpr std::array<WeightDirection, 11> kDirections{{
    // Model A, style conditioning offset
    {{
        -0.000676935364f, -0.00018449263f, 0.000704678649f, -0.00310327602f,
        -0.000906032976f, -0.00158309937f, 0.00156496873f, -0.000256340223f,
        0.00015181725f, 0.00067416107f, 0.000141105265f, -0.00200694683f,
        0.00178444607f, 0.000346229179f, 0.00467300415f, -0.000479465059f,
        -0.0010766983f, 0.000403885875f, 0.00220489502f, -0.00012337821f,
        -0.000302559987f, -0.00138708553f, 0.0052947998f, 0.000798724941f,
        -6.99746524e-05f, -8.21200301e-05f, 0.000193647909f, -0.00100231171f,
        -0.00256347656f, 0.000212929459f, -0.00102095166f, 0.00432965765f,
    }},
    // Model A, tone conditioning offset
    {{
        0.00811012369f, -0.0163574219f, -0.256835938f, -0.0149078369f,
        -0.300292969f, 0.0579833984f, -0.0638427734f, -0.00175952911f,
        -0.0159912109f, -0.230102539f, 0.198242188f, 0.0732421875f,
        0.177856445f, -0.0209350586f, -0.0381771438f, -0.012580554f,
        0.0231020842f, 0.0131530762f, 0.0184175968f, 0.0393981934f,
        -0.0102159185f, 0.0199738741f, 0.0118029909f, 0.00525665702f,
        -0.0899045467f, -0.0230261479f, -0.0286712646f, -0.0170440674f,
        0.00370790274f, -0.00934602041f, -0.0635375977f, -0.0390934944f,
    }},
    // Model A, structure conditioning offset
    {{
        -0.061127346f, -0.000393954193f, 0.0991210938f, -0.0241546631f,
        -0.0402832031f, 0.0617078133f, -0.0290226936f, -0.00603866577f,
        -0.106933594f, -0.227661133f, -0.298828125f, 0.101623535f,
        0.00203265576f, -0.0325317383f, -0.00616455078f, -0.00301168417f,
        0.00803375244f, 0.00797271729f, 0.00182825723f, 0.0306854248f,
        -0.00551605225f, -0.0141067104f, -0.000482468371f, 0.0179443359f,
        -0.0343929306f, -0.000437187438f, -0.0250854492f, -0.0141448975f,
        0.00109001726f, -0.00102233887f, -0.033416748f, 0.00695420289f,
    }},
    // Model A, chroma direction
    {{
        0.00430467399f, -0.00863378774f, -0.00259676855f, 0.000971436501f,
        0.00610629003f, -0.0149774551f, 0.00594170904f, -0.0123213129f,
        -0.00586756319f, -0.000621448853f, 0.00110057043f, 0.0117848134f,
        -0.00439730566f, -0.000722989149f, 0.00960463937f, -0.0199612938f,
        -0.00646629604f, 0.00526629575f, -0.0111749647f, 0.000686298707f,
        -0.011669795f, 0.0181202367f, 0.00767526636f, 0.000736236572f,
        -0.0130562922f, -0.0095718326f, 0.00194230012f, 0.00955640711f,
        0.0129233748f, 0.00253064698f, -0.00264267693f, -0.00292520248f,
    }},
    // Model A, luma direction
    {{
        -0.0145645915f, -0.0134152547f, -0.00911472738f, -0.00647956179f,
        0.008359042f, 0.0110025406f, 0.00269808085f, -0.00568799162f,
        -0.00836451817f, 0.00526751904f, 0.00376566104f, -0.000691269408f,
        -0.00801890995f, -0.0113353422f, 0.00208889111f, -0.00285973982f,
        0.0076174736f, -0.0129283015f, -0.00233622454f, 0.0147183416f,
        -0.00734608527f, 0.000114017064f, 0.000142052057f, -0.00698506553f,
        0.0122732976f, -0.0113840578f, -0.0147056878f, -0.00512641249f,
        -0.00583133427f, -0.0144060133f, -0.0108787809f, -0.00137101952f,
    }},
    // Model A, noise direction
    {{
        -0.00554587645f, -0.00607702462f, 0.0192714687f, -0.0173220634f,
        7.0529517e-05f, 0.000422488549f, 0.003307604f, -2.84588532e-06f,
        0.01577227f, -0.00701565202f, 0.00688118953f, -0.0085968636f,
        0.00719598308f, -5.10938225e-05f, -0.00904871337f, -0.000102088568f,
        0.0136544118f, 0.00199997611f, 0.00919081364f, 0.000310443691f,
        -0.000227494675f, 0.0129907923f, -0.00621713232f, 0.000983300153f,
        0.00278436579f, -0.000447459024f, -0.000145652084f, 0.00595856691f,
        0.0208685789f, -0.000641562743f, -0.014055388f, 0.00603434537f,
    }},
    // Model B, tone conditioning offset
    {{
        -0.00126732723f, 0.0209655762f, 0.00939178467f, 0.226318359f,
        0.11517334f, 0.0951533839f, 0.0082321167f, -0.00830841064f,
        0.0715332031f, -0.0336608887f, 0.167354584f, -0.0160675049f,
        -0.0133895874f, 0.0175476074f, 0.00786590576f, -0.03125f,
        0.00684354315f, 0.15441893f, -0.0155563354f, -0.214599609f,
        -0.0116348267f, 0.0246276855f, 0.0618896484f, -0.011932373f,
        0.0199432373f, 0.00377843832f, 0.0141906738f, 0.00366590242f,
        -0.0129547119f, -0.0108947754f, -0.0182495117f, 0.616699219f,
    }},
    // Model B, structure conditioning offset
    {{
        0.0227208138f, 0.000855460996f, 0.0146251256f, -0.345947266f,
        -0.163452148f, 0.190917969f, 0.0160064697f, 0.0161743164f,
        -0.10491848f, 0.0140304565f, 0.0178833008f, -0.0040397644f,
        -0.0207061768f, -0.0204925537f, 0.00754165649f, -0.00118923187f,
        0.0234527588f, -0.0274199564f, -0.0169219971f, 0.000648082409f,
        0.0134658813f, -0.048614502f, 0.140014648f, -0.0135957403f,
        -0.0079498291f, -0.0185701046f, -0.0188447628f, 0.000490218867f,
        -0.0166473389f, -0.0238342285f, -0.0104675293f, 0.108642578f,
    }},
    // Model B, chroma direction
    {{
        0.00430516526f, -0.00863394327f, -0.00259434083f, 0.0009765625f,
        0.00610729167f, -0.0149768833f, 0.00594185526f, -0.0123211546f,
        -0.00586712547f, -0.000611320371f, 0.00110140711f, 0.0117847128f,
        -0.00439866399f, -0.000722989149f, 0.00960506126f, -0.0199614018f,
        -0.00646636216f, 0.00526012061f, -0.0111749629f, 0.00068688771f,
        -0.0116699217f, 0.0181202367f, 0.00767626101f, 0.000736481161f,
        -0.0130570782f, -0.0095718326f, 0.00194258918f, 0.00955666136f,
        0.0129233198f, 0.00253086956f, -0.0026428916f, -0.00291859009f,
    }},
    // Model B, luma direction
    {{
        -0.0145648606f, -0.0134151774f, -0.00911475625f, -0.0064791725f,
        0.00835709367f, 0.0110026319f, 0.00269797351f, -0.00568800513f,
        -0.00836320315f, 0.00526928203f, 0.00376531435f, -0.000691612018f,
        -0.00801889133f, -0.0113350553f, 0.00208899751f, -0.00285954471f,
        0.00761746615f, -0.0129278013f, -0.00233628647f, 0.0147182196f,
        -0.00734623009f, 0.000114017064f, 0.000140565811f, -0.0069850958f,
        0.0122737885f, -0.0113840783f, -0.0147058703f, -0.00512646185f,
        -0.00583138457f, -0.0144059919f, -0.0108787222f, -0.0013718378f,
    }},
    // Model B, noise direction
    {{
        -0.00554828811f, -0.00607708143f, 0.0192715321f, -0.0173224416f,
        6.99746524e-05f, 0.000422014506f, 0.00330768921f, -2.90643607e-06f,
        0.0157719236f, -0.00701558311f, 0.00688155973f, -0.00859735906f,
        0.00719656283f, -5.10938225e-05f, -0.00904865284f, -0.000102332146f,
        0.0136543913f, 0.00199962803f, 0.00919051375f, 0.000310724427f,
        -0.000226646967f, 0.012990634f, -0.0062170648f, 0.000983426347f,
        0.00278398721f, -0.000447227852f, -0.000146775012f, 0.00595856551f,
        0.0208686199f, -0.000641490449f, -0.0140554905f, 0.00603473f,
    }},
}};
