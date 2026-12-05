#include "veyra/gfx/XessMfgUnlock.h"
namespace veyra::gfx {
XessMfgUnlock::State XessMfgUnlock::apply(HMODULE, uint32_t) { return {}; }
void XessMfgUnlock::reportRuntimeCeiling(uint32_t) {}
void XessMfgUnlock::release() {}
XessMfgUnlock::State XessMfgUnlock::snapshot() { return {}; }
bool XessMfgUnlock::applied() { return false; }
bool XessMfgUnlock::providerIsAudited(const std::wstring&) { return false; }
}
