// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/xbox/StreamApi.h"
#include "veyra/Log.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>

namespace veyra::xbox {
namespace {

using json = nlohmann::json;

// What the session API expects to hear about the client (Greenlight sends the same).
const char* kDeviceInfo = R"({"appInfo":{"env":{"clientAppId":"Microsoft.GamingApp","clientAppType":"native","clientAppVersion":"2203.1001.4.0","clientSdkVersion":"8.5.2","httpEnvironment":"prod","sdkInstallId":""}},"dev":{"hw":{"make":"Microsoft","model":"Surface Pro","sdktype":"native"},"os":{"name":"Windows 11","ver":"22631.2715","platform":"desktop"},"displayInfo":{"dimensions":{"widthInPixels":1920,"heightInPixels":1080},"pixelDensity":{"dpiX":1,"dpiY":1}}}})";

json parse(const HttpsResponse& response, const std::string& what) {
    try {
        return json::parse(response.body);
    } catch (const json::exception&) {
        throw std::runtime_error(what + " returned something that is not JSON");
    }
}

std::string text(const json& object, const char* key) {
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string();
}


struct LocalIceOffer {
    std::vector<std::string> mids;
    std::map<std::string, std::string> ufrags;
};

LocalIceOffer localIceOffer(const std::string& sdp) {
    struct Media { std::string mid, ufrag; };
    std::vector<Media> media;
    std::string globalUfrag;
    std::istringstream input(sdp);
    for (std::string line; std::getline(input, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("m=", 0) == 0)
            media.push_back({std::to_string(media.size()), globalUfrag});
        if (line.rfind("a=mid:", 0) == 0 && !media.empty()) media.back().mid = line.substr(6);
        if (line.rfind("a=ice-ufrag:", 0) == 0) {
            if (media.empty()) globalUfrag = line.substr(12);
            else media.back().ufrag = line.substr(12);
        }
    }
    LocalIceOffer offer;
    for (const auto& section : media) {
        offer.mids.push_back(section.mid);
        if (!section.ufrag.empty()) offer.ufrags[section.mid] = section.ufrag;
    }
    return offer;
}

std::string candidateUfrag(const std::string& candidate) {
    std::istringstream input(candidate);
    for (std::string word; input >> word;) if (word == "ufrag") {
        std::string value;
        if (!(input >> value)) throw std::runtime_error("invalid local ICE candidate");
        return value;
    }
    return {};
}

// Greenlight's SDPResponse defines code as number | null and message as
// string | null. State errors also use string codes. Null is common on success;
// it is not evidence that the console refused the offer.
std::string errorCode(const json& details) {
    const auto it = details.find("code");
    if (it == details.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer()) return *it == 0 ? std::string() : it->dump();
    return {};
}

std::string serviceError(const json& response) {
    const auto it = response.find("errorDetails");
    if (it == response.end() || !it->is_object()) return {};
    const std::string code = errorCode(*it), message = text(*it, "message");
    return message.empty() ? code : code.empty() ? message : code + " / " + message;
}

} // namespace

StreamApi::StreamApi(std::shared_ptr<HttpsTransport> transport, std::string host, std::string gsToken)
    : http_(std::move(transport)), host_(std::move(host)), token_(std::move(gsToken)) {}

HttpsResponse StreamApi::call(const std::string& method, const std::string& path, const std::string& body,
                              const std::map<std::string, std::string>& extraHeaders) {
    HttpsRequest r;
    r.method = method;
    r.host = host_;
    r.path = path;
    if (method == "DELETE") r.timeoutMs = 3500;
    r.headers["Content-Type"] = "application/json";
    std::function<std::string()> refresh;
    {
        std::lock_guard lock(tokenMutex_);
        r.headers["Authorization"] = "Bearer " + token_;
        refresh = tokenRefresh_;
    }
    for (const auto& [k, v] : extraHeaders) r.headers[k] = v;
    if (method == "POST") r.body = body.empty() ? "{}" : body;
    HttpsResponse response = http_->send(r);
    // A 401/403 on the streaming API usually means the gsToken expired mid-session.
    // Refresh once and replay; a second refusal is a real error.
    if ((response.status == 401 || response.status == 403) && refresh) {
        try {
            const std::string fresh = refresh();
            if (!fresh.empty()) {
                {
                    std::lock_guard lock(tokenMutex_);
                    token_ = fresh;
                }
                r.headers["Authorization"] = "Bearer " + fresh;
                log::info("xbox", "streaming token refreshed after HTTP " + std::to_string(response.status));
                response = http_->send(r);
            }
        } catch (const std::exception& e) {
            log::warn("xbox", std::string("token refresh failed: ") + e.what());
        }
    }
    if (response.status < 200 || response.status > 299)
        throw ServiceError(response.status, response.body, method + " " + path + " returned HTTP " + std::to_string(response.status));
    return response;
}

std::vector<Console> StreamApi::parseConsoles(const std::string& body) {
    std::vector<Console> out;
    const json j = json::parse(body);
    for (const auto& c : j.value("results", json::array())) {
        Console console;
        console.serverId = c.value("serverId", "");
        console.name = c.value("deviceName", "");
        console.powerState = c.value("powerState", "");
        console.consoleType = c.value("consoleType", "");
        console.outOfHomeWarning = c.value("outOfHomeWarning", false);
        if (!console.serverId.empty()) out.push_back(std::move(console));
    }
    return out;
}

std::vector<Console> StreamApi::consoles() {
    const HttpsResponse response = call("GET", "/v6/servers/home", "");
    try {
        return parseConsoles(response.body);
    } catch (const json::exception&) {
        throw std::runtime_error("console list is not JSON");
    }
}

std::string StreamApi::play(const std::string& serverId, const std::string& locale, bool controlOnly, StreamResolution resolution) {
    if (controlOnly) {
        // Controller-only sessions always request the 720p android profile consistently
        // across settings.osName and X-MS-Device-Info (ignoring video resolution overrides).
        StreamProfile controlProfile;
        controlProfile.tier = QualityTier::P720;
        return play(serverId, locale, controlProfile, StreamResolution::Auto);
    }
    const json body = {
        {"titleId", ""}, {"systemUpdateGroup", ""}, {"clientSessionId", ""},
        {"settings", {{"nanoVersion", "V3;WebrtcTransport.dll"}, {"enableTextToSpeech", false}, {"highContrast", 0},
                      {"locale", locale}, {"useIceConnection", false}, {"timezoneOffsetMinutes", 480},
                      {"sdkType", "web"}, {"osName", "windows"}}},
        {"serverId", serverId}, {"fallbackRegionNames", json::array()},
    };
    std::string deviceInfo = kDeviceInfo;
    if (resolution == StreamResolution::QuadHd) {
        auto device = json::parse(deviceInfo);
        const auto [width, height] = streamExtent(resolution);
        device["dev"]["displayInfo"]["dimensions"] = {{"widthInPixels", width}, {"heightInPixels", height}};
        deviceInfo = device.dump();
    }
    const json j = parse(call("POST", "/v5/sessions/home/play", body.dump(), {{"X-MS-Device-Info", deviceInfo}}), "play");
    const std::string path = j.value("sessionPath", "");
    // "v5/sessions/home/<id>"
    const auto slash = path.find_last_of('/');
    const std::string id = slash == std::string::npos ? path : path.substr(slash + 1);
    if (id.empty()) throw std::runtime_error("play returned no session");
    return id;
}

std::string StreamApi::play(const std::string& serverId, const std::string& locale, const StreamProfile& profile, StreamResolution resolution) {
    const json body = {
        {"titleId", ""}, {"systemUpdateGroup", ""}, {"clientSessionId", ""},
        {"settings", {{"nanoVersion", "V3;WebrtcTransport.dll"}, {"enableTextToSpeech", false}, {"highContrast", 0},
                      {"locale", locale}, {"useIceConnection", false}, {"timezoneOffsetMinutes", 480},
                      {"sdkType", "web"}, {"osName", osNameForTier(profile.tier)}}},
        {"serverId", serverId}, {"fallbackRegionNames", json::array()},
    };
    std::string deviceInfo = deviceInfoForTier(profile.tier);
    if (resolution == StreamResolution::QuadHd && profile.tier != QualityTier::P720) {
        auto device = json::parse(deviceInfo);
        const auto [width, height] = streamExtent(resolution);
        device["dev"]["displayInfo"]["dimensions"] = {{"widthInPixels", width}, {"heightInPixels", height}};
        deviceInfo = device.dump();
    }
    const json j = parse(call("POST", "/v5/sessions/home/play", body.dump(), {{"X-MS-Device-Info", deviceInfo}}), "play");
    const std::string path = j.value("sessionPath", "");
    // "v5/sessions/home/<id>"
    const auto slash = path.find_last_of('/');
    const std::string id = slash == std::string::npos ? path : path.substr(slash + 1);
    if (id.empty()) throw std::runtime_error("play returned no session");
    return id;
}

SessionState StreamApi::state(const std::string& sessionId) {
    const json j = parse(call("GET", "/v5/sessions/home/" + sessionId + "/state", ""), "session state");
    SessionState s;
    s.state = j.value("state", "");
    if (j.contains("errorDetails") && j["errorDetails"].is_object()) {
        const json& e = j["errorDetails"];
        s.errorCode = errorCode(e);
        s.errorMessage = text(e, "message");
    }
    return s;
}

void StreamApi::connect(const std::string& sessionId, const std::string& transferToken) {
    call("POST", "/v5/sessions/home/" + sessionId + "/connect", json{{"userToken", transferToken}}.dump());
}

// The service returns 204 or a nullable pending wrapper until the console replies.
// Keep the same bounded polling budget for both forms.
std::string StreamApi::getExchange(const std::string& path) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        const HttpsResponse response = call("GET", path, "");
        if (response.status != 204 && !response.body.empty()) {
            const json j = parse(response, path);
            if (!j.is_object()) throw std::runtime_error(path + ": invalid exchange wrapper");
            const std::string why = serviceError(j);
            if (!why.empty()) {
                log::warn("xbox", "exchange " + path.substr(path.rfind('/')) + " failed: " + why);
                throw std::runtime_error(path.substr(path.rfind('/') + 1) + ": the service reported " + why);
            }
            const auto exchange = j.find("exchangeResponse");
            if (exchange != j.end() && !exchange->is_null()) {
                if (!exchange->is_string()) throw std::runtime_error(path + ": invalid exchangeResponse type");
                const std::string value = exchange->get<std::string>();
                if (!value.empty()) return value;
            }
        }
        if (attempt + 1 < 40) std::this_thread::sleep_for(std::chrono::milliseconds(retryDelayMs_));
    }
    throw std::runtime_error(path + ": the console did not answer");
}

std::string StreamApi::exchangeSdp(const std::string& sessionId, const std::string& offerSdp) {
    const LocalIceOffer local = localIceOffer(offerSdp);
    // A failed renegotiation must not leave the previous offer's credentials usable.
    {
        std::lock_guard lock(localIceMutex_);
        localIceSession_.clear();
        localIceMids_.clear();
        localIceUfrags_.clear();
    }
    const json body = {
        {"messageType", "offer"}, {"sdp", offerSdp},
        {"configuration", {
            {"chatConfiguration", {{"bytesPerSample", 2}, {"expectedClipDurationMs", 20},
                                   {"format", {{"codec", "opus"}, {"container", "webm"}}},
                                   {"numChannels", 1}, {"sampleFrequencyHz", 24000}}},
            {"chat", {{"minVersion", 1}, {"maxVersion", 1}}},
            {"control", {{"minVersion", 1}, {"maxVersion", 3}}},
            {"input", {{"minVersion", 1}, {"maxVersion", 8}}},
            {"message", {{"minVersion", 1}, {"maxVersion", 1}}},
        }},
    };
    const std::string path = "/v5/sessions/home/" + sessionId + "/sdp";
    call("POST", path, body.dump());
    const std::string exchange = getExchange(path);
    json answer;
    try {
        answer = json::parse(exchange);
    } catch (const json::exception&) {
        throw std::runtime_error("the console's answer is not JSON");
    }
    if (!answer.is_object()) throw std::runtime_error("the console's SDP answer is not an object");
    const std::string sdp = text(answer, "sdp"), error = serviceError(answer);
    if (sdp.empty() || !error.empty()) {
        json summary = answer;
        summary.erase("sdp");
        log::warn("xbox", "invalid console SDP answer: " + summary.dump());
        const std::string why = error.empty() ? text(answer, "status") : error;
        throw std::runtime_error("the console returned no usable SDP (" + (why.empty() ? std::string("no reason given") : why) + ")");
    }
    {
        std::lock_guard lock(localIceMutex_);
        localIceSession_ = sessionId;
        localIceMids_ = local.mids;
        localIceUfrags_ = local.ufrags;
    }
    return sdp;
}

bool StreamApi::teredoIpv4(const std::string& ipv6, std::string* ipv4, int* port, std::string* serverIpv4) {
    in6_addr address{};
    if (InetPtonA(AF_INET6, ipv6.c_str(), &address) != 1) return false;
    const uint8_t* b = address.s6_addr;
    if (!(b[0] == 0x20 && b[1] == 0x01 && b[2] == 0x00 && b[3] == 0x00)) return false;
    const int p = ((b[10] << 8) | b[11]) ^ 0xFFFF;
    char text[INET_ADDRSTRLEN] = {};
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", b[12] ^ 0xFFu, b[13] ^ 0xFFu, b[14] ^ 0xFFu, b[15] ^ 0xFFu);
    if (ipv4) *ipv4 = text;
    if (port) *port = p;
    if (serverIpv4) {
        char server[INET_ADDRSTRLEN] = {};
        std::snprintf(server, sizeof(server), "%u.%u.%u.%u", b[4], b[5], b[6], b[7]);
        *serverIpv4 = server;
    }
    return true;
}

std::vector<IceCandidate> StreamApi::parseIce(const std::string& exchangeResponse, bool fullTeredo) {
    std::vector<IceCandidate> out;
    const json list = json::parse(exchangeResponse);
    if (!list.is_array()) throw std::runtime_error("the console's ICE candidates are not an array");
    int foundation = 10;
    for (const auto& c : list) {
        IceCandidate candidate;
        candidate.candidate = text(c, "candidate");
        if (candidate.candidate.empty() || candidate.candidate == "a=end-of-candidates") continue;
        candidate.sdpMid = text(c, "sdpMid");
        if (candidate.sdpMid.empty()) candidate.sdpMid = c.contains("sdpMid") && c["sdpMid"].is_number_integer() ? c["sdpMid"].dump() : "0";
        if (c.contains("sdpMLineIndex")) {
            const json& index = c["sdpMLineIndex"];
            if (index.is_string()) candidate.sdpMLineIndex = std::atoi(index.get<std::string>().c_str());
            else if (index.is_number_integer()) candidate.sdpMLineIndex = index.get<int>();
        }
        // Greenlight: a Teredo candidate also reaches the console on the IPv4 address and port it hides,
        // and on port 9002 of that address. The reference mobile client additionally tries the Teredo
        // server's IPv4 and the Xbox game port 3074 (teredoCandidates.ts); fullTeredo enables those.
        std::istringstream fields(candidate.candidate);
        std::vector<std::string> parts;
        for (std::string part; fields >> part;) parts.push_back(part);
        std::string ipv4, server4;
        int port = 0;
        if (parts.size() > 5 && parts[4].rfind("2001", 0) == 0 && teredoIpv4(parts[4], &ipv4, &port, &server4)) {
            const int candidatePort = std::atoi(parts[5].c_str());
            const auto add = [&](const std::string& ip, int p) {
                const std::string line = "a=candidate:" + std::to_string(foundation++) + " 1 UDP 1 " + ip + " " + std::to_string(p) + " typ host ";
                for (const auto& existing : out) if (existing.candidate == line) return;
                out.push_back({line, candidate.sdpMid, candidate.sdpMLineIndex});
            };
            if (fullTeredo) {
                add(ipv4, port);
                add(server4, candidatePort);
                add(ipv4, candidatePort);
                if (candidatePort != 3074) { add(server4, 3074); add(ipv4, 3074); }
            } else {
                // Historical two-candidate form, kept byte for byte for the default profile.
                out.push_back({"a=candidate:10 1 UDP 1 " + ipv4 + " 9002 typ host ", candidate.sdpMid, candidate.sdpMLineIndex});
                out.push_back({"a=candidate:11 1 UDP 1 " + ipv4 + " " + std::to_string(port) + " typ host ", candidate.sdpMid, candidate.sdpMLineIndex});
            }
        }
        out.push_back(std::move(candidate));
    }
    return out;
}

std::vector<IceCandidate> StreamApi::exchangeIce(const std::string& sessionId, const std::vector<IceCandidate>& local) {
    std::vector<std::string> mids;
    std::map<std::string, std::string> ufrags;
    {
        std::lock_guard lock(localIceMutex_);
        if (localIceSession_ != sessionId)
            throw std::runtime_error("ICE exchange has no accepted local offer for this session");
        mids = localIceMids_;
        ufrags = localIceUfrags_;
    }
    // The current xHome batch endpoint expects serialized RTCIceCandidate objects,
    // followed by the literal completion marker. A legacy singular candidate array
    // can return HTTP 202 while the subsequent ICE connection still times out.
    json candidates = json::array();
    for (const auto& c : local) {
        if (c.candidate.empty() || c.candidate == "a=end-of-candidates" || c.candidate == "end-of-candidates") continue;
        if (c.sdpMLineIndex < 0 || size_t(c.sdpMLineIndex) >= mids.size())
            throw std::runtime_error("local ICE candidate does not match its offer");
        const std::string mid = c.sdpMid.empty() ? mids[size_t(c.sdpMLineIndex)] : c.sdpMid;
        const auto fragment = ufrags.find(mid);
        if (mid != mids[size_t(c.sdpMLineIndex)] || fragment == ufrags.end())
            throw std::runtime_error("local ICE candidate has no matching offer credentials");
        std::string line = c.candidate;
        if (line.rfind("a=candidate:", 0) == 0) line.erase(0, 2);
        if (line.rfind("candidate:", 0) != 0)
            throw std::runtime_error("invalid local ICE candidate");
        const std::string extension = candidateUfrag(line);
        if (!extension.empty() && extension != fragment->second)
            throw std::runtime_error("local ICE candidate credentials do not match its offer");
        candidates.push_back(json{{"candidate", line}, {"sdpMid", mid},
            {"sdpMLineIndex", c.sdpMLineIndex}, {"usernameFragment", fragment->second}}.dump());
    }
    candidates.push_back("a=end-of-candidates");
    const std::string path = "/v5/sessions/home/" + sessionId + "/ice";
    call("POST", path, json{{"candidates", std::move(candidates)}}.dump());
    try {
        return parseIce(getExchange(path), profile_.fullTeredo);
    } catch (const json::exception&) {
        throw std::runtime_error("the console's ICE candidates are not JSON");
    }
}

int StreamApi::keepAlivePulseInSeconds(const std::string& sessionId) {
    const HttpsResponse response = call("GET", "/v5/sessions/home/" + sessionId + "/configuration", "");
    try {
        const json j = json::parse(response.body);
        const int pulse = j.value("keepAlivePulseInSeconds", 0);
        return pulse > 0 ? pulse : 0;
    } catch (const json::exception&) {
        return 0; // the pulse is advisory; a malformed configuration must not break the session
    }
}

void StreamApi::keepalive(const std::string& sessionId, const RenewToken& renew) {
    const std::string path = "/v5/sessions/home/" + sessionId + "/keepalive";
    try {
        call("POST", path, "{}");
    } catch (const ServiceError& error) {
        if (error.status != 401 || !renew) throw;
        std::string replacement;
        try { replacement = renew(); } catch (const std::exception&) {}
        std::string current;
        {
            std::lock_guard lock(tokenMutex_);
            current = token_;
        }
        if (replacement.empty() || replacement == current) throw;
        setToken(std::move(replacement));
        call("POST", path, "{}");
    }
}

void StreamApi::stop(const std::string& sessionId) {
    {
        std::lock_guard lock(localIceMutex_);
        if (localIceSession_ == sessionId) {
            localIceSession_.clear();
            localIceMids_.clear();
            localIceUfrags_.clear();
        }
    }
    call("DELETE", "/v5/sessions/home/" + sessionId, "");
}

} // namespace veyra::xbox
