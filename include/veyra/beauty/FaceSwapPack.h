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
    std::array<float, 3> sourceMeanLinear{};   // mean of the centre face ellipse, sRGB-decoded (gain matching)
    // Source face landmarks in crop UV (right eye, left eye, nose, right mouth
    // corner, left mouth corner - image-left first), the runtime's landmark
    // affine targets. Zero when the pack predates them (box affine fallback).
    std::array<float, 10> sourceLandmarks{};
    bool hasLandmarks = false;
    // Delaunay warp: the 468 mesh points in crop UV and the enrolled triangulation
    // over them (corresponding runtime points come from the mesh landmarks buffer).
    std::vector<std::array<float, 2>> points;
    std::vector<std::array<uint32_t, 3>> triangles;
    bool hasTriangles() const { return !triangles.empty(); }
    std::array<float, 512> embedding{};     // target identity embedding (ArcFace w600k_mbf), L2-normalized
    bool hasEmbedding = false;
    std::array<float, 512> sourceEmbedding{};   // replacement-face embedding for the GAN swapper
    bool hasSourceEmbedding = false;
    std::vector<uint8_t> sourceFfhqRgba;        // 256x256 FFHQ-aligned source frame (UniFace conditioning)
    bool hasSourceFfhq = false;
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
