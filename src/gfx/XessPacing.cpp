#include "veyra/gfx/XessPacing.h"
namespace veyra::gfx {
XessPacing::State XessPacing::install(HMODULE, uint32_t) { return {}; }
void XessPacing::release() {}
XessPacing::State XessPacing::snapshot() { return {}; }
bool XessPacing::installed() { return false; }
bool XessPacing::providerIsAudited(const std::wstring&) { return false; }
}
