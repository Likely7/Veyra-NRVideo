#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace veyra::beauty {

struct FaceIdReferenceConfig {
    std::filesystem::path positiveDir;
    std::filesystem::path excludeDir;
    std::filesystem::path swapSourceImage;
    bool operator==(const FaceIdReferenceConfig&) const = default;
};

// Persists positive / negative reference folders in userDataDirectory()/beauty-faceid.json
// without altering the trivially-copyable EffectChain ABI.
class BeautyFaceIdStore {
public:
    static FaceIdReferenceConfig load();
    static bool save(const FaceIdReferenceConfig& config);
    static void setConfig(const FaceIdReferenceConfig& config);
    static void bumpRevision();
    static uint64_t revision();

    // Lists supported image files in `folder` sorted by name.
    static std::vector<std::filesystem::path> listImages(const std::filesystem::path& folder);
    // Resolves `excludeDir` explicitly, or falls back to `<positiveDir>/exclude_refs` when present.
    static std::filesystem::path effectiveExcludeDir(const FaceIdReferenceConfig& config);
};

} // namespace veyra::beauty
