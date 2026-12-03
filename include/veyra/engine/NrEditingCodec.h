#pragma once

#include "veyra/engine/EnhancementSettings.h"

#include <istream>
#include <ostream>

namespace veyra::engine {

inline void writeNrFineTune(std::ostream& out, const NrFineTuneSettings& s) {
    out << ' ' << s.enabled << ' ' << s.maxBrighten << ' ' << s.maxDarken
        << ' ' << s.hue << ' ' << s.maxChroma << ' ' << s.shadows << ' '
        << s.midtones << ' ' << s.highlights << ' ' << s.tone << ' '
        << s.texture << ' ' << s.clarity << ' ' << s.radius << ' '
        << s.darkHalo << ' ' << s.brightHalo;
}
inline bool readNrFineTune(std::istream& in, NrFineTuneSettings& settings) {
    NrFineTuneSettings s;
    int enabled = 0;
    if (!(in >> enabled >> s.maxBrighten >> s.maxDarken >> s.hue >> s.maxChroma
          >> s.shadows >> s.midtones >> s.highlights >> s.tone >> s.texture
          >> s.clarity >> s.radius >> s.darkHalo >> s.brightHalo) ||
        enabled < 0 || enabled > 1 || !s.valid()) {
        return false;
    }
    s.enabled = enabled != 0;
    settings = s;
    return true;
}
inline void writeNrEditingGlobals(std::ostream& out, const NrModelLabSettings& lab, uint32_t nvidiaGrid) {
    const bool hasGrid = nvidiaGrid != kDefaultNvidiaFlowGrid;
    out << ' ' << (hasGrid ? 2 : 1) << ' ' << unsigned(lab.enabledModels) << ' ' << lab.count;
    if (hasGrid) out << ' ' << nvidiaGrid;
    for (const auto& axis : lab.values())
        out << ' ' << axis.id << ' ' << axis.value;
}
inline bool readNrEditingGlobals(std::istream& in, NrModelLabSettings& result, uint32_t& nvidiaGrid) {
    NrModelLabSettings lab;
    int layout = 0, enabled = 0;
    unsigned count = 0;
    if (!(in >> layout >> enabled >> count) || (layout != 1 && layout != 2) ||
        enabled < 0 || enabled > 3 || count > lab.axes.size()) return false;
    uint32_t grid = kDefaultNvidiaFlowGrid;
    if (layout == 2 && (!(in >> grid) || !validNvidiaFlowGrid(grid))) return false;
    lab.enabledModels = static_cast<uint8_t>(enabled);
    lab.count = static_cast<uint16_t>(count);
    for (unsigned i = 0; i < count; ++i)
        if (!(in >> lab.axes[i].id >> lab.axes[i].value))
            return false;
    if (!lab.valid()) return false;
    result = lab;
    nvidiaGrid = grid;
    return true;
}

} // namespace veyra::engine
