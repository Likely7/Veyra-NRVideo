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

} // namespace veyra::beauty
