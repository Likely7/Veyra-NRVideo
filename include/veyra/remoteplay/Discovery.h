#pragma once
#include "ChiakiBackend.h"
#include <functional>
#include <vector>
namespace veyra::remoteplay {
struct DiscoveredConsole {std::string host;bool standby=false;std::string consoleId;};
struct DiscoveryReport {
    std::vector<DiscoveredConsole> hosts;
    std::vector<std::string> diagnostics;
    int error=0;
};
DiscoveryReport discoverLocalPs5(std::stop_token);
BackendResult wakeLocalPs5(const NativeConnectRequest&);
enum class LocalPs5Preparation { Ready, Undiscovered, WakeFailed, WakeTimedOut, Canceled };
// Only a confirmed standby response triggers a wake. If discovery is
// unavailable, leave the outcome to the usual Remote Play handshake.
LocalPs5Preparation prepareLocalPs5(const NativeConnectRequest&, std::stop_token,
                                   const std::function<void()>& onWaking);
}
