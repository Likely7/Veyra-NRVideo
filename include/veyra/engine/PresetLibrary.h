#pragma once
#include "veyra/engine/ColorSettings.h"
#include "veyra/engine/EffectChain.h"
#include "veyra/engine/EnhancementSettings.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace veyra::engine {
// One preset library for everything the user can save: the processing chain,
// the colour grade, frame generation and the audio offset. Which of those a
// preset carries is the user's choice at save time (the UI shows checkboxes),
// so an old "NR preset" is simply a preset whose contents are the chain only.
//
// Two kinds are kept apart: list presets describe the fixed product order, node
// presets a hand-built graph. They are never mixed, because switching modes
// rebuilds the pipeline.
enum class PresetContent : uint32_t {
    None = 0,
    Chain = 1u << 0,          // stages + their parameters
    Color = 1u << 1,          // colour grade
    FrameGeneration = 1u << 2, // multiplier and backend
    Audio = 1u << 3,          // sync mode and offset
    Flow = 1u << 4,           // shared optical flow and content cadence
};
constexpr uint32_t presetContentMask(PresetContent value) { return uint32_t(value); }
inline constexpr uint32_t kPresetLegacyContent =
    presetContentMask(PresetContent::Chain) | presetContentMask(PresetContent::Color) |
    presetContentMask(PresetContent::FrameGeneration) | presetContentMask(PresetContent::Audio);
inline constexpr uint32_t kPresetAllContent = kPresetLegacyContent | presetContentMask(PresetContent::Flow);

struct PresetFlowSettings {
    OpticalFlowBackend backend = OpticalFlowBackend::Nvidia;
    FlowQuality quality = FlowQuality::Balanced;
    bool amdHalfResolution = false;
    ContentRate content = ContentRate::Transport;
    uint32_t nvidiaGrid = kDefaultNvidiaFlowGrid;
    static PresetFlowSettings capture(const EnhancementSettings& s) {
        return {s.opticalFlowBackend, s.flow, s.amdFlowHalfResolution, currentContentRate(s.content), s.nvidiaFlowGrid};
    }
    void apply(EnhancementSettings& s) const {
        s.opticalFlowBackend = backend; s.flow = quality;
        s.amdFlowHalfResolution = amdHalfResolution; s.content = currentContentRate(content);
        s.nvidiaFlowGrid = nvidiaGrid;
    }
    bool operator==(const PresetFlowSettings&) const = default;
};

// The frame-generation pair a preset can carry. Deliberately smaller than the
// full EnhancementSettings: a preset must never smuggle in capture or export
// fields.
struct PresetFrameGeneration {
    uint32_t multiplier = 1;
    FrameGenerationBackend backend = FrameGenerationBackend::Dlss;
    uint32_t vfgQuality = 1;
    bool operator==(const PresetFrameGeneration&) const = default;
};

// Controls formerly stored only as the last manual UI choices. Omitted by
// legacy presets, which must leave the user's current choices intact.
struct PresetTuning {
    NrReuseMode nrReuse = NrReuseMode::Off;
    bool amdFlowPyramid = false, amdFlowObject = false;
    bool fgMotionRefine = true, fgBorderGuard = false, fgAntiFlicker = false;
    bool dlssgLite = false, vfgAutoRegulate = false, fgSmooth = false;
    bool fgAdaptive = false, pacingRepair = false;
    HudProtectMode hudProtect = HudProtectMode::Off;
    bool hudAllEffects = false, hudLock = false, subtitleHold = false, dynamicHud = false;

    static PresetTuning capture(const EnhancementSettings&);
    void apply(EnhancementSettings&, uint32_t contents) const;
    bool operator==(const PresetTuning&) const = default;
};

struct PresetEntry {
    std::wstring name;
    std::wstring note;
    ChainMode kind = ChainMode::List;
    bool builtin = false;        // read-only: can be copied, never renamed or erased
    uint32_t contents = kPresetLegacyContent;
    EffectChain chain{};
    ColorSettings color{};
    PresetFrameGeneration fg{};
    AudioSyncMode audioSync = AudioSyncMode::Automatic;
    int32_t audioOffsetMs = 0;
    // Version 4 node presets retain the complete draft and last accepted chain.
    // Optional so legacy/list presets keep their original representation.
    std::optional<ChainConfiguration> nodeConfiguration;
    // v6: chain rendering choices also travel with list presets. No capture,
    // audio or export configuration is carried by this optional snapshot.
    std::optional<ChainGlobalSettings> globals;
    // v10 explicitly scopes shared flow, including when its checkbox is off.
    // Absent on v1-v9 entries, which retain their existing chain semantics.
    std::optional<PresetFlowSettings> flow;
    // A pre-v36 VFG preset never specified the resolutions or provider switch.
    // Preserve that distinction when a library also contains newer presets.
    bool inheritVfgOptions = false;
    std::optional<PresetTuning> tuning;
    bool operator==(const PresetEntry&) const = default;
};

class PresetLibrary {
public:
    explicit PresetLibrary(std::filesystem::path path);
    // Missing file is not an error: the library starts with the built-ins.
    bool load();
    bool save();
    bool put(const PresetEntry& entry, bool replace = false);
    bool rename(size_t index, std::wstring name);
    bool duplicate(size_t index);
    bool erase(size_t index);
    bool setDefault(size_t index);
    bool clearDefault();
    const std::optional<size_t> defaultIndex() const;
    // Applies the parts the preset carries onto `settings`, leaving everything
    // else (capture, export, resolution policy) untouched.
    static void apply(const PresetEntry& entry, EnhancementSettings& settings);
    // Editor variant: retain topology/layout unless Chain is selected. Colour
    // grades replace colour slots by ordinal (extras follow the last slot);
    // all unrelated nodes remain intact. Failure changes neither argument.
    static bool matchesChain(const EffectChain& saved,const EffectChain& current);
    static ChainValidation applyToChain(const PresetEntry& entry, EffectChain& chain,
                                        EnhancementSettings& settings);
    // Partial presets retain stable IDs, detached nodes and wires.
    static ChainValidation applyToEditor(const PresetEntry&, NodeEditorDocument&,
                                         EnhancementSettings& settings);
    // True when the preset can be applied to a settings struct of this kind.
    static bool matchesKind(const PresetEntry& entry, ChainMode kind) { return entry.kind == kind; }
    const std::vector<PresetEntry>& entries() const { return entries_; }
    const std::wstring& error() const { return error_; }
    bool corrupt() const { return corrupt_; }
    // The 2.0 interface ships no built-in presets (user decision 2026-09-29):
    // with this off, none are added and any built-in entries a file still
    // carries are dropped on load. Other callers keep the default.
    void setIncludeBuiltins(bool include) { includeBuiltins_ = include; }
    // One preset to / from a standalone file in the library's own format. An
    // import never replaces an existing name: it gets a numbered suffix.
    bool exportEntry(size_t index, const std::filesystem::path& target);
    bool importFile(const std::filesystem::path& source, std::wstring& nameOut);
    // Imports an existing single-purpose store (the old VEYRA_PRESETS files)
    // as chain-only or colour-only presets. Never overwrites an existing name.
    bool importLegacy(const std::vector<PresetEntry>& entries);
private:
    friend class ChainSessionStore;
    // `maxVersion` is separate from `preserveLegacy` on purpose: the chain session
    // needs the legacy chain handling (no migration) but must still accept the
    // library versions that carry settings the session itself writes. 0 keeps the
    // original per-context cap.
    static bool parse(const std::string& data, std::vector<PresetEntry>& out, std::wstring& def, std::wstring& error,
                      bool* migrated = nullptr, bool preserveLegacy = false, int maxVersion = 0);
    std::string serialize() const;
    static std::string encodeEntries(const std::vector<PresetEntry>& entries, const std::wstring& defaultName, int minimumVersion = 1);
    void addBuiltins();
    std::filesystem::path path_,base_,xessSrPath_,fsrRcasPath_,smartSrPath_,nrEditingPath_,legacyNrStackPath_,amdVfgPath_;
    std::vector<PresetEntry> entries_;
    std::wstring defaultName_, error_;
    bool corrupt_ = false;
    bool includeBuiltins_ = true;
};

// A private editor-session file, not entries in the user's preset library.
// Reuses the versioned chain codec; no second set of per-node serializers.
class ChainSessionStore {
public:
    explicit ChainSessionStore(std::filesystem::path path);
    struct StoredOptions { bool vfg = false, sr = false; };
    bool load(ChainSession& session, StoredOptions* stored = nullptr); // missing: keep the caller's initial state
    bool save(const ChainSession& session);
    const std::wstring& error() const { return error_; }
private:
    friend class PresetLibrary;
    static std::string encode(const ChainSession&, bool forceNrEditing = false, bool forceHdrProtection = false,
                              StoredOptions force = {false, false});
    static bool decode(const std::string&, ChainSession&, StoredOptions* stored = nullptr);
    std::filesystem::path path_,base_,xessSrPath_,fsrRcasPath_,smartSrPath_,nrEditingPath_,legacyNrStackPath_,amdVfgPath_;
    std::wstring error_;
    bool corrupt_ = false;
};
}
