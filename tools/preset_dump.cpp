// Dev utility: dump every preset in a library with its decoded settings.
// Not shipped in the patch; used to understand and tune presets.
#include "veyra/engine/PresetLibrary.h"
#include <iostream>
#include <string>
#include <windows.h>

static std::string u8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), n, nullptr, nullptr);
    return r;
}
static const char* tn(int t) {
    switch (t) {
    case 0: return "Color"; case 1: return "SuperResolution"; case 2: return "NrEnhance";
    case 3: return "Protection"; case 4: return "VideoHdr"; case 5: return "FrameGeneration";
    case 6: return "AntiAliasing"; case 7: return "Beauty"; case 8: return "NrStabilizer";
    case 9: return "Exclusion"; case 10: return "VideoDenoise"; default: return "?";
    }
}
int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: preset_dump <library>\n"; return 2; }
    veyra::engine::PresetLibrary lib(std::filesystem::path(argv[1]));
    lib.setIncludeBuiltins(false);
    if (!lib.load()) { std::cerr << "load failed: " << u8(lib.error()) << "\n"; return 1; }
    for (const auto& e : lib.entries()) {
        std::cout << "=== " << u8(e.name) << "  |  note: " << u8(e.note) << "\n";
        std::cout << "  fg: mult=" << e.fg.multiplier << " backend=" << (int)e.fg.backend
                  << " vfgQ=" << e.fg.vfgQuality << "  contents=" << e.contents << "\n";
        std::cout << "  nodes:";
        for (uint32_t i = 0; i < e.chain.nodeCount; ++i)
            std::cout << " " << tn((int)e.chain.nodes[i].type) << (e.chain.nodes[i].enabled ? "" : "(off)");
        std::cout << "\n";
        if (e.globals) {
            const auto& g = e.globals.value();
            std::cout << "  globals: srTarget=" << (int)g.srTarget << " videoSrQ=" << g.videoSrQuality
                      << " dlssModel=" << g.dlssSrModel << " srPrescale=" << uint32_t(g.srPrescale)
                      << " srOutput=" << uint32_t(g.srOutput) << " fgBackend=" << (int)g.fgBackend
                      << " vfgQ=" << g.vfgQuality << " flow=" << (int)g.flow
                      << " nrPolicy=" << (int)g.nrPolicy << " hdrOut=" << (int)g.hdrOutputMode
                      << " fgMotion=" << (int)g.fgMotion << " srMotion=" << (int)g.srMotion
                      << " nrMotion=" << (int)g.nrMotion << "\n";
        }
    }
    return 0;
}