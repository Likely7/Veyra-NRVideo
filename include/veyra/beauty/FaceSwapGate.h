#pragma once
#include "veyra/beauty/FaceSwapPack.h"

#include <array>
#include <cstdint>
#include <vector>

namespace veyra::beauty {

// One tracked face as the gate sees it (built by the runtime from the tracker
// faces buffer plus, when available, the mesh outlines and an identity score).
// Fractions are of the source frame, matching BeautyFace.box.
struct FaceSwapTrack {
    uint32_t id = 0;         // BeautyTrack face id: stable while the face is tracked
    float cx = 0, cy = 0;    // box centre
    float hw = 0, hh = 0;    // box half extents
    float score = 0;         // recent peak YuNet score
    float presence = 0;      // tracker presence 0..1 (fades in/out)
    float yaw = 0;           // pose proxies, same definition the enrollment tool uses:
    float pitch = 0;         //   yaw   = (eyeMid - contourCentre).x / contourWidth
    float identity = -1;     //   pitch = (lipsCentre - eyeLine).y / contourHeight (0 front)
    bool identityKnown = false;  // identity = best cosine vs the pack's target embeddings
};

// The gate output for one evaluation: which track slot (index into the tracks
// vector, i.e. the BeautyFace slot) is the locked target, if any.
struct FaceSwapDecision {
    int slot = -1;           // -1: no locked target this evaluation
    uint32_t id = 0;         // locked track id (valid when slot >= 0)
    float identity = -1;     // last known identity cosine of the locked track
};

// Picks the enrolled target: with identity embeddings a track must match the
// pack's target identity; without them the largest eligible face is the target
// (the UI and logs label that mode). Locking needs two consecutive candidate
// evaluations; a lock survives missing/unknown evaluations and identity dips
// with hysteresis, then drops after three misses. Pure CPU logic, unit tested.
class FaceSwapGate {
public:
    void configure(float matchThreshold, bool packHasEmbeddings) {
        threshold_ = matchThreshold;
        embeddings_ = packHasEmbeddings;
    }
    void reset() { const float t = threshold_; const bool e = embeddings_; *this = FaceSwapGate{}; threshold_ = t; embeddings_ = e; }
    FaceSwapDecision update(const std::vector<FaceSwapTrack>& tracks, float minConfidence);
    int lockedSlot() const { return lockedSlot_; }
    bool locked() const { return lockedSlot_ >= 0; }
    float lockedIdentity() const { return lockedIdentity_; }

private:
    static bool eligible(const FaceSwapTrack& track, float minConfidence);
    bool candidate(const FaceSwapTrack& track, float minConfidence) const;
    float threshold_ = 0.45f;
    bool embeddings_ = false;
    uint32_t candidateId_ = 0;
    int candidateHits_ = 0;
    uint32_t lockedId_ = 0;
    int lockedSlot_ = -1;
    float lockedIdentity_ = -1.0f;
    int misses_ = 0;
};

// Nearest enrolled entry to a pose, and its distance (0 = exact pose match).
int pickFaceSwapEntry(const FaceSwapPack& pack, float yaw, float pitch, float& distanceOut);

// 1 at distance 0, fading linearly to 0 at maxPose (and 0 beyond).
float faceSwapPoseFade(float distance, float maxPose);

// Affine (m00, m01, m10, m11, tx, ty) mapping a node pixel to pack-crop UV:
// uv = M * p + t. The crop is the kFaceSwapCropScale square around the box
// centre with the eye line levelled; (cosRoll, sinRoll) is the tracker's eye
// line direction. Pure function, unit tested against enroll.py's crop.
std::array<float, 6> faceSwapAffine(float cx, float cy, float hw, float hh, float cosRoll, float sinRoll,
                                    float nodeWidth, float nodeHeight);

// Landmark-fitted affine: the exact 3-point fit (image-left eye, image-right
// eye, mouth centre) from live node pixels to enrolled crop UV, in the same
// output convention as faceSwapAffine. False when the live points are
// degenerate (collinear); the caller falls back to the box affine.
bool faceSwapLandmarkAffine(const std::array<std::array<float, 2>, 3>& livePx,
                            const std::array<std::array<float, 2>, 3>& srcUv,
                            std::array<float, 6>& out);

// Similarity warp from the two eyes (rotation + uniform scale + translation):
// preserves the source face's proportions instead of stretching it onto the
// target's, at the cost of the mouth landing by proportion rather than exactly.
// Same output convention. False for degenerate eye segments.
bool faceSwapSimilarityAffine(const std::array<float, 2>& liveLeft, const std::array<float, 2>& liveRight,
                              const std::array<float, 2>& srcLeft, const std::array<float, 2>& srcRight,
                              std::array<float, 6>& out);

// Central-face ellipse (centre x/y, radii x/y) in crop UV from the enrolled
// landmarks: eyes and mouth corners plus the nose position.
std::array<float, 4> faceSwapEllipse(const std::array<float, 10>& landmarks);

// MediaPipe 468 outline subset in runtime shapes order (contour, outer lips,
// left eye, right eye, left brow, right brow) - must match kOutline in
// shaders/BeautyMeshDecode.hlsl and K_OUTLINE in scripts/face-swap/enroll.py.
inline constexpr std::array<uint16_t, 108> kFaceSwapOutline = {
    10, 338, 297, 332, 284, 251, 389, 356, 454, 323, 361, 288, 397, 365, 379, 378, 400, 377, 152, 148, 176, 149,
    150, 136, 172, 58, 132, 93, 234, 127, 162, 21, 54, 103, 67, 109,
    61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 409, 270, 269, 267, 0, 37, 39, 40, 185,
    263, 249, 390, 373, 374, 380, 381, 382, 362, 398, 384, 385, 386, 387, 388, 466,
    33, 7, 163, 144, 145, 153, 154, 155, 133, 173, 157, 158, 159, 160, 161, 246,
    276, 283, 282, 295, 285, 336, 296, 334, 293, 300,
    46, 53, 52, 65, 55, 107, 66, 105, 63, 70,
};

// Least-squares affine (same output convention) over corresponding point sets
// (live node pixels -> enrolled crop UV). Robust to per-point detector noise
// and centroid bias, unlike an exact 3-point fit. False when degenerate.
bool faceSwapFitAffine(const std::vector<std::array<float, 2>>& livePx,
                       const std::vector<std::array<float, 2>>& srcUv,
                       std::array<float, 6>& out);

// InsightFace arcface_dst (utils/face_align.py): the canonical alignment
// template both the buffalo_l recognition embeddings and the GAN swapper were
// trained with. Order: image-left eye, image-right eye, nose tip, image-left
// mouth corner, image-right mouth corner. Scaled to `size` (112 or 128; the
// 128 template adds the 8px-ratioshift of estimate_norm).
std::array<std::array<float, 2>, 5> faceSwapTemplate(float size);

// FaceFusion FFHQ template (normalized fractions) scaled to `size` - the
// alignment UniFace was trained with.
std::array<std::array<float, 2>, 5> faceSwapFfhqTemplate(float size);

// Least-squares similarity (rotation + uniform scale + translation, no shear)
// mapping live pixels to destination pixels, Procrustes fit. Same output
// convention. False for degenerate point sets.
bool faceSwapFitSimilarity(const std::vector<std::array<float, 2>>& livePx,
                           const std::vector<std::array<float, 2>>& dstPx,
                           std::array<float, 6>& out);

// The five template landmarks in node pixels from a 468-point snapshot:
// eye centres from the eye-ring extremes (subject-right ring = image-left
// eye), canonical nose tip (1) and mouth corners (61 image-left, 291 image-right).
bool faceSwapLiveFive(const std::vector<std::array<float, 2>>& landmarks468, float nodeWidth, float nodeHeight,
                      std::array<std::array<float, 2>, 5>& out);

} // namespace veyra::beauty
