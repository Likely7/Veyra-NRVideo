#pragma once
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace veyra::ui::gpu_adapters {
// One DXGI hardware adapter, in Windows' high-performance order.
struct Candidate {
    uint32_t vendor = 0, device = 0, subsys = 0;
    uint64_t luid = 0;
    uint64_t dedicatedBytes = 0;
};
// The adapters Veyra lists (GPU usage orb, compute GPU choice). A virtual display
// driver such as GameViewer's (UU remote) exposes a second adapter with the real
// GPU's own name, ids and memory size (563e18a3, 2026-10-02); only the real adapter
// has "GPU Engine" counter instances. `engines` is that LUID set, empty while it is
// not known yet: the list is then provisional and only drops software adapters and
// zero-memory adapters of other vendors (the 2.2.3 startup rule). Ids are
// vendor:device:subsystem with "#n" for a second identical card, assigned after
// filtering so the real card keeps its plain id.
struct Listed { std::string id; size_t index = 0; };
inline std::vector<Listed> filter(const std::vector<Candidate>& all, const std::set<uint64_t>& engines) {
    std::vector<Listed> out;
    for (size_t i = 0; i < all.size(); ++i) {
        const auto& c = all[i];
        if (!engines.empty() && !engines.count(c.luid)) continue;
        if (engines.empty() && c.dedicatedBytes == 0 && c.vendor != 0x8086 && c.vendor != 0x1002 && c.vendor != 0x10DE) continue;
        char base[32]{};
        std::snprintf(base, sizeof(base), "%04x:%04x:%08x", c.vendor, c.device, c.subsys);
        int same = 0;
        for (const auto& l : out) if (l.id.substr(0, l.id.find('#')) == base) ++same;
        out.push_back({same ? std::string(base) + "#" + std::to_string(same) : std::string(base), i});
    }
    return out;
}
}
