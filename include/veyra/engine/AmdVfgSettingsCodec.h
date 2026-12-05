// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "veyra/engine/EnhancementSettings.h"
#include <istream>
#include <ostream>

namespace veyra::engine {

// The original AMD VFG schemas had no flow resolution field. An optional
// tagged value keeps those files readable with the 540p default.
inline void writeAmdVfgFlowResolution(std::ostream& out, uint32_t resolution) {
    if (resolution != kDefaultVfgFlowResolution)
        out << " @amdvfg-flow " << resolution;
}

inline bool readAmdVfgFlowResolution(std::istream& in, uint32_t& resolution) {
    in >> std::ws;
    if (in.peek() != '@') return true;
    std::string field;
    return bool(in >> field >> resolution) && field == "@amdvfg-flow" &&
        validVfgHighFlowResolution(resolution);
}

} // namespace veyra::engine
