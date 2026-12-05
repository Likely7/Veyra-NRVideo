// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Shared builder for capture-card controller-only (controlOnly) Xbox connection
// requests. Used by XboxModel::controlRequest() and tested directly offline so
// controlOnly sessions keep the same STUN/Teredo/TURN network resilience and
// configured transport engine (V2 by default) as full Xbox streaming.
#include <memory>
#include <string>
#include <utility>

#include "veyra/source/XboxStats.h"

namespace veyra::xbox {

struct ControlRequestSettings {
    int transportEngine = 2; // 1 = V1 native libdatachannel, 2 = V2 Chromium/WebView2
    std::string turnUrl;
    std::string turnUser;
    std::string turnPass;
};

inline source::XboxConnectDesc makeControlConnectDesc(
    std::shared_ptr<Account> account,
    std::string serverId,
    std::string consoleName,
    const ControlRequestSettings& settings) {
    source::XboxConnectDesc request;
    request.account = std::move(account);
    request.serverId = std::move(serverId);
    request.consoleName = std::move(consoleName);
    request.controlOnly = true;
    request.gamepad = true;
    request.transportEngine = settings.transportEngine == 1 ? 1 : 2;
    request.profile.tier = QualityTier::P720;
    request.profile.useStun = true;
    request.profile.fullTeredo = true;
    if (!settings.turnUrl.empty())
        request.profile.iceServers.push_back({settings.turnUrl, settings.turnUser, settings.turnPass});
    return request;
}

} // namespace veyra::xbox
