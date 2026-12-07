#include "veyra/ngx/NgxCoreCache.h"
#include "veyra/Log.h"
#include <format>
#include <utility>
#if VEYRA_NATIVE_WINDOWS_ARM64
#include <dxgi.h>
#include <mutex>
#endif

namespace veyra::ngx {
#if VEYRA_NATIVE_WINDOWS_ARM64
namespace {
// All NGX hosts in this process use the same D3D12 private-data slot. Its
// lifetime is the device's, even if an unsuccessful shutdown outlives a graph.
constexpr GUID sessionSlot{0x0d625fb2,0x628a,0x4c0a,{0x9b,0x03,0x44,0x1e,0x7d,0x0a,0x04,0xc0}};
std::mutex sessionMutex;
HRESULT deviceSession(ID3D12Object* device, NgxCoreCache::DeviceSession& owner) {
    UINT bytes = sizeof(owner);
    return device->GetPrivateData(sessionSlot, &bytes, &owner);
}
}

bool NgxCoreCache::reserveDevice(ID3D12Object* device, DeviceSession owner) {
    if (!device) return false;
    std::lock_guard lock(sessionMutex);
    DeviceSession existing{};
    if (deviceSession(device, existing) != DXGI_ERROR_NOT_FOUND) return false;
    return SUCCEEDED(device->SetPrivateData(sessionSlot, sizeof(owner), &owner));
}

bool NgxCoreCache::releaseDevice(ID3D12Object* device, DeviceSession owner) {
    if (!device) return false;
    std::lock_guard lock(sessionMutex);
    DeviceSession existing{};
    return SUCCEEDED(deviceSession(device, existing)) && existing == owner
        && SUCCEEDED(device->SetPrivateData(sessionSlot, 0, nullptr));
}

bool NgxCoreCache::nativeNrActive(ID3D12Object* device) {
    if (!device) return false;
    std::lock_guard lock(sessionMutex);
    DeviceSession existing{};
    return SUCCEEDED(deviceSession(device, existing)) && existing == DeviceSession::NativeNr;
}
#endif
NgxCoreCache::~NgxCoreCache() { (void)close(); }

bool NgxCoreCache::close(const char* reason) {
    if (!core_) return true;
    if (core_.use_count() != 1) {
        log::error("ngx-core-cache", std::format("event=refused-close reason={} borrowers={}", reason, core_.use_count()-1));
        return false;
    }
    log::info("ngx-core-cache", std::format("event=close reason={} liveParameters={}", reason, core_->liveParameterBlockCount()));
    core_->shutdown();
    core_.reset();
    return true;
}

bool NgxCoreCache::prepare(Key key, bool enabled) {
    // Prevent a second NGX Init on this device while a graph still uses it.
#if VEYRA_NATIVE_WINDOWS_ARM64
    if (nativeNrActive(key.device)) {
        log::error("ngx-core-cache", "active native NR session must release this device first");
        return false;
    }
#endif
    if (core_ && core_.use_count() != 1) {
        log::error("ngx-core-cache", "event=refused-prepare active graph must release its core first");
        return false;
    }
    if ((!enabled || !(key == key_)) && !close(enabled ? "key-changed" : "disabled-or-compatibility")) return false;
    key_ = std::move(key);
    enabled_ = enabled;
    return true;
}

std::shared_ptr<NgxCoreHost> NgxCoreCache::borrow() {
    if (!enabled_ || !core_) return {};
    if (!core_->healthy() || core_->liveParameterBlockCount() != 0 ||
        !key_.device || FAILED(key_.device->GetDeviceRemovedReason())) {
        (void)close("invalid-core-or-parameters");
        return {};
    }
    log::info("ngx-core-cache", "event=hit liveParameters=0");
    return core_;
}

void NgxCoreCache::publish(const std::shared_ptr<NgxCoreHost>& core) {
    if (!enabled_ || !core || !core->healthy()) return;
    if (core_ && core_ != core) {
        log::error("ngx-core-cache", "event=refused-publish different core already retained");
        return;
    }
    if (!core_) log::info("ngx-core-cache", "event=publish initialized graph owns all live parameters");
    core_ = core;
}

bool NgxCoreCache::owns(const std::shared_ptr<NgxCoreHost>& core) const {
    return enabled_ && core && core_ == core;
}
}
