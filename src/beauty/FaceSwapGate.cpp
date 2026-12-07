#include "veyra/beauty/FaceSwapGate.h"

#include <algorithm>
#include <cmath>

namespace veyra::beauty {
namespace {
constexpr float kLockHysteresis = 0.12f;   // identity may dip this far below the threshold while locked
constexpr int kLockHits = 2;               // consecutive candidate evaluations to lock
constexpr int kLockMisses = 3;             // consecutive non-candidate evaluations to unlock
}

bool FaceSwapGate::eligible(const FaceSwapTrack& track, float minConfidence) {
    return track.presence >= 0.5f && track.score >= minConfidence && track.hw > 0.004f && track.hh > 0.004f &&
           track.hw < 0.6f && track.hh < 0.6f && std::isfinite(track.cx) && std::isfinite(track.cy);
}

bool FaceSwapGate::candidate(const FaceSwapTrack& track, float minConfidence) const {
    if (!eligible(track, minConfidence)) return false;
    // With embeddings the identity decides. An unknown score never starts a
    // lock in embedding mode (the face may simply not be measurable yet).
    return !embeddings_ || (track.identityKnown && track.identity >= threshold_);
}

FaceSwapDecision FaceSwapGate::update(const std::vector<FaceSwapTrack>& tracks, float minConfidence) {
    FaceSwapDecision decision;
    // The locked track keeps its lock while present and not contradicted.
    int lockedIndex = -1;
    if (lockedSlot_ >= 0) {
        for (int i = 0; i < int(tracks.size()); ++i) {
            const FaceSwapTrack& track = tracks[size_t(i)];
            if (track.id != lockedId_) continue;
            const bool contradicted = embeddings_ && track.identityKnown && track.identity < threshold_ - kLockHysteresis;
            if (eligible(track, minConfidence) && !contradicted) {
                lockedIndex = i;
                if (track.identityKnown) lockedIdentity_ = track.identity;
            }
            break;
        }
    }
    if (lockedIndex >= 0) {
        misses_ = 0;
        lockedSlot_ = lockedIndex;
    } else {
        ++misses_;
        lockedSlot_ = -1;
        if (misses_ >= kLockMisses) {
            lockedId_ = 0;
            candidateId_ = 0;
            candidateHits_ = 0;
            lockedIdentity_ = -1.0f;
        }
    }
    if (lockedSlot_ < 0) {
        // Pick this evaluation's candidate: identity mode takes the best score,
        // fallback mode the largest face.
        int best = -1;
        float bestRank = -1.0f;
        for (int i = 0; i < int(tracks.size()); ++i) {
            const FaceSwapTrack& track = tracks[size_t(i)];
            if (!candidate(track, minConfidence)) continue;
            const float rank = embeddings_ ? track.identity : track.hw * track.hh;
            if (rank > bestRank) { bestRank = rank; best = i; }
        }
        if (best >= 0) {
            const uint32_t id = tracks[size_t(best)].id;
            if (id == candidateId_) ++candidateHits_;
            else { candidateId_ = id; candidateHits_ = 1; }
            if (candidateHits_ >= kLockHits) {
                lockedId_ = id;
                lockedSlot_ = best;
                misses_ = 0;
                lockedIdentity_ = tracks[size_t(best)].identityKnown ? tracks[size_t(best)].identity : -1.0f;
                candidateId_ = 0;
                candidateHits_ = 0;
            }
        } else {
            candidateId_ = 0;
            candidateHits_ = 0;
        }
    }
    decision.slot = lockedSlot_;
    decision.id = lockedId_;
    decision.identity = lockedIdentity_;
    return decision;
}

int pickFaceSwapEntry(const FaceSwapPack& pack, float yaw, float pitch, float& distanceOut) {
    int best = -1;
    float bestDistance = 1e30f;
    for (int i = 0; i < int(pack.entries.size()); ++i) {
        const float dy = pack.entries[size_t(i)].yaw - yaw;
        const float dp = pack.entries[size_t(i)].pitch - pitch;
        const float distance = std::sqrt(dy * dy + dp * dp);
        if (distance < bestDistance) { bestDistance = distance; best = i; }
    }
    distanceOut = bestDistance;
    return best;
}

float faceSwapPoseFade(float distance, float maxPose) {
    if (!(maxPose > 0.0f)) return 0.0f;
    const float t = 1.0f - distance / maxPose;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

std::array<float, 6> faceSwapAffine(float cx, float cy, float hw, float hh, float cosRoll, float sinRoll,
                                    float nodeWidth, float nodeHeight) {
    const float centreX = cx * nodeWidth, centreY = cy * nodeHeight;
    const float side = std::max(2.0f * hw * nodeWidth, 2.0f * hh * nodeHeight) * kFaceSwapCropScale;
    const float m00 = cosRoll / side, m01 = sinRoll / side;
    const float m10 = -sinRoll / side, m11 = cosRoll / side;
    return {m00, m01, m10, m11, 0.5f - (m00 * centreX + m01 * centreY), 0.5f - (m10 * centreX + m11 * centreY)};
}

} // namespace veyra::beauty
