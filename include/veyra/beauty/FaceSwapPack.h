#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace veyra::beauty {

// One enrolled pose pair of a targeted face-swap pack: the target face (who is
// replaced, e.g. Lucia) and the source face (who replaces her), already aligned
// and colour-matched to each other by scripts/face-swap/enroll.py. Pixels are
// raw RGBA8 (sRGB), size x size, row-major top-down.
struct FaceSwapEntry {
    std::string name;                       // angle label from the enrollment tool (front, left45, ...)
    float yaw = 0.0f;                       // pose proxies of the target crop (see FaceSwapGate.h)
    float pitch = 0.0f;
    std::vector<uint8_t> targetRgba;
    std::vector<uint8_t> sourceRgba;
    std::array<float, 512> embedding{};     // target identity embedding (ArcFace w600k_mbf), L2-normalized
    bool hasEmbedding = false;
};

// A pack directory as written by enroll.py:
//   pack.txt       token manifest (magic, size, default match, entries)
//   <entry files>  raw RGBA crops named in the manifest
// Packs live under runtime_local/face-swap/<name>/ and never enter the source tree.
struct FaceSwapPack {
    uint32_t size = 256;
    float defaultMatch = 0.45f;             // enrollment-measured identity threshold suggestion
    std::vector<FaceSwapEntry> entries;
    bool hasEmbeddings() const {
        return !entries.empty() && entries.front().hasEmbedding;
    }
};

// Strict load: every malformation is an error naming the file. Embeddings are
// re-normalized; a zero or non-finite embedding rejects the whole pack.
bool loadFaceSwapPack(const std::filesystem::path& directory, FaceSwapPack& out, std::string& error);

// Cosine of two L2-normalized 512-d embeddings (inputs are normalized on load /
// by the scorer; the dot is clamped for display purposes).
float faceSwapCosine(const std::array<float, 512>& a, const std::array<float, 512>& b);

// Crop geometry shared by the enrollment tool and the runtime warp: the aligned
// crop is a square of this fraction of the detector box's long side, centred on
// the box centre and rotated so the eye line is level.
inline constexpr float kFaceSwapCropScale = 1.30f;

} // namespace veyra::beauty
