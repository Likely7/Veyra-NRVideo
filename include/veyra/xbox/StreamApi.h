// SPDX-License-Identifier: GPL-3.0-only
// The Xbox home-streaming (xHome) session API on the region host the streaming sign-in returned.
// Ported from Greenlight (unknownskl/greenlight, MIT): xcloudapi.ts and streammanager.ts. The signalling
// goes through Microsoft's servers even when the console is on the same network; the media then flows
// over WebRTC (V1 XboxSessionSource or V2 XboxWebSource).
#pragma once
#include "veyra/xbox/StreamProfile.h"
#include "veyra/xbox/StreamResolution.h"
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "veyra/xbox/Https.h"

namespace veyra::xbox {

struct Console {
    std::string serverId;       // "F4001234ABCD5678"
    std::string name;
    std::string powerState;     // "On", "ConnectedStandby", "Off" ...
    std::string consoleType;    // "XboxSeriesX", "XboxOne" ...
    bool outOfHomeWarning = false;
};

struct SessionState {
    std::string state;          // Provisioning, ReadyToConnect, Provisioned, WaitingForResources, Failed
    std::string errorCode, errorMessage;
};

struct IceCandidate {
    std::string candidate;      // "a=candidate:..." as the service sends it
    std::string sdpMid;
    int sdpMLineIndex = 0;
};

class StreamApi {
public:
    StreamApi(std::shared_ptr<HttpsTransport> transport, std::string host, std::string gsToken);

    std::vector<Console> consoles();
    // Starts a session on a console; returns the session id.
    std::string play(const std::string& serverId, const std::string& locale = "zh-CN", bool controlOnly = false,
        StreamResolution resolution = StreamResolution::Auto);
    // Profile-driven play (HQ/tier browser client identity, optional 1440p display dimensions).
    std::string play(const std::string& serverId, const std::string& locale, const StreamProfile& profile,
        StreamResolution resolution = StreamResolution::Auto);
    SessionState state(const std::string& sessionId);
    void connect(const std::string& sessionId, const std::string& transferToken);
    // Sends the local offer, returns the console's answer SDP.
    std::string exchangeSdp(const std::string& sessionId, const std::string& offerSdp);
    // Sends local candidates, returns the console's (plus the IPv4 ones hidden in Teredo addresses).
    // The session profile's fullTeredo adds the server4/3074 combinations the reference clients use.
    std::vector<IceCandidate> exchangeIce(const std::string& sessionId, const std::vector<IceCandidate>& local);
    // The session's keep-alive pulse from /configuration; 0 when the service does not send one.
    int keepAlivePulseInSeconds(const std::string& sessionId);
    using RenewToken = std::function<std::string()>;
    void keepalive(const std::string& sessionId, const RenewToken& renew = {});
    // The owner hands this API to the keepalive thread after negotiation.
    void setToken(std::string token) { std::lock_guard lock(tokenMutex_); token_ = std::move(token); }
    void stop(const std::string& sessionId);

    // Exposed for tests.
    static std::vector<Console> parseConsoles(const std::string& body);
    static std::vector<IceCandidate> parseIce(const std::string& exchangeResponse, bool fullTeredo = false);
    // A Teredo address (2001:0:...) carries the client's public IPv4 and port, obfuscated.
    // serverIpv4, when given, receives the Teredo server's IPv4 (bytes 4..7, not obfuscated).
    static bool teredoIpv4(const std::string& ipv6, std::string* ipv4, int* port, std::string* serverIpv4 = nullptr);

    void setRetryDelayMs(int ms) { retryDelayMs_ = ms; }
    // The quality/ICE profile of this session (play tier, Teredo expansion).
    void setProfile(const StreamProfile& profile) { profile_ = profile; }
    // Called once per request when the service answers 401/403; returns a fresh gsToken.
    void setTokenRefresh(std::function<std::string()> refresh) {
        std::lock_guard lock(tokenMutex_);
        tokenRefresh_ = std::move(refresh);
    }

    // The streaming token lasts about four hours and a session can run longer. When a request
    // is answered with HTTP 401, `renew` receives the rejected token and returns a new one; the
    // request is then repeated once. Set it before other threads use this object.
    using TokenRenewal = std::function<std::string(const std::string& rejectedToken)>;
    void setTokenRenewal(TokenRenewal renew) { renew_ = std::move(renew); }
    std::string token() const;

private:
    HttpsResponse call(const std::string& method, const std::string& path, const std::string& body,
                       const std::map<std::string, std::string>& extraHeaders = {});
    std::string getExchange(const std::string& path);

    std::shared_ptr<HttpsTransport> http_;
    std::string host_;
    mutable std::mutex tokenMutex_;
    std::string token_;
    StreamProfile profile_;
    std::function<std::string()> tokenRefresh_;
    int retryDelayMs_ = 750;
};

} // namespace veyra::xbox
