// SPDX-License-Identifier: GPL-3.0-only
// Offline tests for the Xbox streaming core: the input/report formats, the session API and the sign-in
// chain against scripted service replies, and the WebRTC session against a second local libdatachannel
// peer that plays the console (real ICE, DTLS, SCTP and RTP on loopback). None of this proves that
// Microsoft's services or a real console accept the client; it proves the client does what the reference
// client does and survives the replies it can get.
#include <windows.h>

#include <rtc/rtc.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <algorithm>
#include <deque>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <thread>

#include "veyra/xbox/Account.h"
#include "veyra/xbox/ControlRequest.h"
#include "veyra/xbox/ErrorDiagnostics.h"
#include "veyra/xbox/Protocol.h"
#include "veyra/xbox/StreamApi.h"
#include "veyra/xbox/StreamProfile.h"
#include "veyra/xbox/WebRtcSession.h"
#include "veyra/xbox/DisconnectPolicy.h"
#include "veyra/xbox/VideoDecodeRecovery.h"

using namespace veyra::xbox;
using json = nlohmann::json;

namespace {

int g_checks = 0, g_failures = 0;
void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) { ++g_failures; std::printf("FAIL %s\n", what); }
    else if (GetEnvironmentVariableA("VEYRA_TEST_VERBOSE", nullptr, 0) > 0) std::printf("ok   %s\n", what);
    std::fflush(stdout);
}

// ---------------------------------------------------------------- scripted HTTPS

struct FakeTransport final : HttpsTransport {
    struct Reply { std::string host, path; int status; std::string body; };
    std::deque<Reply> script;
    std::vector<HttpsRequest> seen;
    std::mutex mutex;
    std::function<void()> beforeReply;
    HttpsResponse send(const HttpsRequest& r) override {
        std::lock_guard lock(mutex);
        seen.push_back(r);
        if (script.empty()) return {599, "no scripted reply for " + r.host + r.path};
        Reply reply = script.front();
        if (reply.host != r.host || reply.path != r.path) return {598, "unexpected request " + r.method + " " + r.host + r.path + " (wanted " + reply.host + reply.path + ")"};
        script.pop_front();
        if (beforeReply) beforeReply();
        return {reply.status, reply.body};
    }
    void add(std::string host, std::string path, int status, std::string body) { script.push_back({std::move(host), std::move(path), status, std::move(body)}); }
};

// ---------------------------------------------------------------- protocol

void protocolTests() {
    const auto mouse = mouseReport(9, 20., {-17, 65, 120, -240, 5, true});
    check(mouse.size() == 33 && mouse[0] == ReportMouse && mouse[14] == 1 &&
          detail::get32(mouse.data() + 15) == uint32_t(-17) && detail::get32(mouse.data() + 19) == 65 &&
          detail::get32(mouse.data() + 23) == 120 && detail::get32(mouse.data() + 27) == uint32_t(-240) &&
          mouse[31] == 5 && mouse[32] == 0, "native mouse report preserves signed motion, wheel, buttons and relative flag");
    const auto keyboard = keyboardReport(10, 20., {'W', true});
    check(keyboard.size() == 18 && keyboard[0] == ReportKeyboard && keyboard[14] == 1 &&
          keyboard[15] == 2 && keyboard[16] == 1 && keyboard[17] == 'W', "native keyboard report marks a VKey press");
    const auto meta = clientMetadataReport(0, 12.5, 1);
    check(meta.size() == 15 && meta[0] == 8 && meta[1] == 0 && meta[14] == 1, "client metadata report: type 8, 15 bytes, touch points last");
    double t = 0;
    std::memcpy(&t, meta.data() + 6, 8);
    check(t == 12.5, "report timestamp is a little-endian double at offset 6");

    GamepadFrame pad;
    pad.index = 0;
    pad.buttons = BtnA | BtnMenu | BtnNexus;
    pad.leftX = 1000; pad.leftY = -2; pad.rightX = -32767; pad.rightY = 32767;
    pad.leftTrigger = 65535; pad.rightTrigger = 257;
    const auto r = gamepadReport(7, 0, {pad});
    check(r.size() == 14 + 1 + 23, "gamepad report: 14 header + count + 23 per pad");
    check(r[0] == 2 && r[2] == 7 && r[14] == 1 && r[15] == 0, "type 2, sequence, one pad, index 0");
    check(r[16] == uint8_t((BtnA | BtnMenu | BtnNexus) & 0xFF) && r[17] == 0, "button mask little-endian");
    check(r[18] == 0xE8 && r[19] == 0x03 && r[20] == 0xFE && r[21] == 0xFF, "left stick X/Y as signed little-endian");
    check(r[26] == 0xFF && r[27] == 0xFF && r[28] == 0x01 && r[29] == 0x01, "triggers 0..65535");
    const uint32_t phys = PhysA | PhysMenu | PhysNexus | PhysLeftTrigger | PhysRightTrigger |
                          PhysLeftThumbX | PhysLeftThumbY | PhysRightThumbX | PhysRightThumbY;
    check(r[30] == uint8_t(phys & 0xffu) && r[31] == uint8_t((phys >> 8) & 0xffu) && r[32] == uint8_t((phys >> 16) & 0xffu) && r[33] == uint8_t((phys >> 24) & 0xffu),
          "physicality: little-endian bits for every button, trigger and stick in use");
    check(r[34] == 0 && r[35] == 0 && r[36] == 0 && r[37] == 0, "virtual physicality 0");
    check(gamepadPhysicality(GamepadFrame{}) == 0, "an idle pad reports no physicality");
    check(clientMetadataReport(0, 0)[14] == 0, "client metadata defaults to no touch points");

    veyra::remoteplay::ControllerState s;
    s.inputActive = true;
    s.buttons = veyra::remoteplay::ControllerState::Cross | veyra::remoteplay::ControllerState::Options |
                veyra::remoteplay::ControllerState::Share | veyra::remoteplay::ControllerState::PS | veyra::remoteplay::ControllerState::Down;
    s.leftY = 32767; s.rightY = -32768; s.leftX = -32768; s.l2 = 255; s.r2 = 1;
    const GamepadFrame f = gamepadFromController(s);
    check(f.buttons == (BtnA | BtnMenu | BtnView | BtnNexus | BtnDown), "SDL buttons map positionally; Guide is Nexus");
    check(f.leftY == -32767 && f.rightY == 32767 && f.leftX == -32767, "sticks: Y flipped to up-positive, clamped to +-32767");
    check(f.leftTrigger == 65535 && f.rightTrigger == 257, "triggers scaled from 0..255");
    s.inputActive = false;
    check(gamepadFromController(s) == GamepadFrame{}, "an inactive pad sends a neutral frame");

    const uint8_t vib[] = {128, 0, 0, 0, 80, 20, 0, 5, 0x10, 0x00, 0x05, 0x00, 1};
    const auto v = parseVibration(vib, sizeof(vib));
    check(v && v->leftMotor == 80 && v->rightMotor == 20 && v->rightTrigger == 5 && v->durationMs == 16 && v->delayMs == 5 && v->repeat == 1, "vibration report");
    check(!parseVibration(vib, 5), "a short vibration report is ignored");
    const uint8_t meta2[] = {16, 0, 0x38, 0x04, 0, 0, 0x80, 0x07, 0, 0};
    uint32_t w = 0, h = 0;
    check(parseServerMetadata(meta2, sizeof(meta2), &w, &h) && w == 1920 && h == 1080, "server metadata: height then width");
}

// ---------------------------------------------------------------- session API

void apiTests() {
    std::string ip;
    int port = 0;
    check(StreamApi::teredoIpv4("2001:0:4136:e378:8000:63bf:3fff:fdd2", &ip, &port) && ip == "192.0.2.45" && port == 40000, "Teredo address decodes to the RFC 4380 example");
    check(!StreamApi::teredoIpv4("2001:db8::1", &ip, &port), "a non-Teredo 2001: address is not decoded");

    const auto consoles = StreamApi::parseConsoles(R"({"totalItems":2,"results":[{"deviceName":"客厅 Series X","serverId":"F4001234ABCD5678","powerState":"ConnectedStandby","consoleType":"XboxSeriesX","playPath":"x","outOfHomeWarning":false},{"deviceName":"broken"}],"continuationToken":null})");
    check(consoles.size() == 1 && consoles[0].serverId == "F4001234ABCD5678" && consoles[0].name == "客厅 Series X" && consoles[0].powerState == "ConnectedStandby", "console list (entries without a server id are skipped)");

    const auto ice = StreamApi::parseIce(R"([{"candidate":"a=candidate:1 1 UDP 100 2001:0:4136:e378:8000:63bf:3fff:fdd2 9002 typ host","sdpMid":"0","sdpMLineIndex":"0"},{"candidate":"a=candidate:2 1 UDP 90 192.168.1.30 9002 typ host","sdpMid":"0","sdpMLineIndex":0},{"candidate":"a=end-of-candidates"}])");
    check(ice.size() == 4, "a Teredo candidate adds two IPv4 candidates; end-of-candidates is dropped");
    check(ice[0].candidate.find("192.0.2.45 9002") != std::string::npos && ice[1].candidate.find("192.0.2.45 40000") != std::string::npos, "the IPv4 candidates use port 9002 and the Teredo port");

    auto http = std::make_shared<FakeTransport>();
    const std::string host = "uks.core.gssv-play-prodxhome.xboxlive.com";
    StreamApi api(http, host, "GS");
    api.setRetryDelayMs(1);
    http->add(host, "/v6/servers/home", 200, R"({"results":[{"deviceName":"X","serverId":"F1","powerState":"On"}]})");
    check(api.consoles().size() == 1, "consoles() reads the list");
    check(http->seen.back().headers["Authorization"] == "Bearer GS", "the streaming token is the bearer");
    http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/ABC-123","state":"Provisioning"})");
    check(api.play("F1") == "ABC-123", "play returns the session id from sessionPath");
    {
        const json body = json::parse(http->seen.back().body);
        check(body["serverId"] == "F1" && body["settings"]["nanoVersion"] == "V3;WebrtcTransport.dll" && !http->seen.back().headers["X-MS-Device-Info"].empty(),
              "play sends the server id, nano V3 and the device info header");
    }
    check(json::parse(http->seen.back().headers["X-MS-Device-Info"])["dev"]["os"]["name"] == "Windows 11",
          "full Xbox streaming keeps the existing device profile");
    http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/CONTROLLER"})");
    check(api.play("F1", "en-US", true) == "CONTROLLER" &&
          json::parse(http->seen.back().body)["settings"]["osName"] == "android" &&
          http->seen.back().headers["X-MS-Device-Info"] == deviceInfoForTier(QualityTier::P720) &&
          json::parse(http->seen.back().headers["X-MS-Device-Info"])["dev"]["os"]["name"] == "android" &&
          json::parse(http->seen.back().headers["X-MS-Device-Info"])["dev"]["displayInfo"]["dimensions"] ==
              json{{"widthInPixels", 1280}, {"heightInPixels", 720}},
          "controller-only Xbox sends consistent osName=android with P720 X-MS-Device-Info");
    const auto controllerProfile = http->seen.back().headers.at("X-MS-Device-Info");
    for (const auto resolution : {StreamResolution::FullHd, StreamResolution::QuadHd}) {
        http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/EXPLICIT"})");
        check(api.play("F1", "en-US", false, resolution) == "EXPLICIT", "play accepts an explicit stream resolution");
        const auto [width, height] = streamExtent(resolution);
        const auto device = json::parse(http->seen.back().headers.at("X-MS-Device-Info"));
        check(device["dev"]["displayInfo"]["dimensions"] == json{{"widthInPixels", width}, {"heightInPixels", height}},
              "full Xbox stream advertises the requested display dimensions");
    }
    http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/CONTROLLER"})");
    check(api.play("F1", "en-US", true, StreamResolution::QuadHd) == "CONTROLLER" &&
          json::parse(http->seen.back().body)["settings"]["osName"] == "android" &&
          http->seen.back().headers.at("X-MS-Device-Info") == controllerProfile,
          "controller-only Xbox keeps its consistent android/P720 profile when a video resolution is supplied");
    // The HQ tier must reach both the play settings and the device-info header, consistently.
    http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/HQ-1","state":"Provisioning"})");
    StreamProfile hq;
    hq.tier = QualityTier::P1080Hq;
    check(api.play("F1", "zh-CN", hq) == "HQ-1", "play accepts the HQ profile");
    {
        const json body = json::parse(http->seen.back().body);
        const json info = json::parse(http->seen.back().headers["X-MS-Device-Info"]);
        check(body["settings"]["osName"] == "tizen" && info["dev"]["os"]["name"] == "tizen" &&
              info["dev"]["displayInfo"]["dimensions"]["widthInPixels"] == 1920,
              "the HQ tier is consistent across settings.osName and the device-info header");
    }
    http->add(host, "/v5/sessions/home/play", 200, R"({"sessionPath":"v5/sessions/home/HQ-1440","state":"Provisioning"})");
    check(api.play("F1", "zh-CN", hq, StreamResolution::QuadHd) == "HQ-1440", "play accepts HQ profile with 1440p");
    {
        const json info = json::parse(http->seen.back().headers["X-MS-Device-Info"]);
        check(info["dev"]["os"]["name"] == "tizen" &&
              info["dev"]["displayInfo"]["dimensions"] == json{{"widthInPixels", 2560}, {"heightInPixels", 1440}},
              "HQ profile preserves tizen identity while advertising requested 1440p display dimensions");
    }
    http->add(host, "/v5/sessions/home/ABC-123/state", 200, R"({"state":"Failed","errorDetails":{"code":"WNSError","message":"WaitingForServerToRegister"}})");
    const auto st = api.state("ABC-123");
    check(st.state == "Failed" && st.errorCode == "WNSError" && st.errorMessage == "WaitingForServerToRegister", "state with error details");
    http->add(host, "/v5/sessions/home/ABC-123/sdp", 202, "");
    http->add(host, "/v5/sessions/home/ABC-123/sdp", 204, "");
    http->add(host, "/v5/sessions/home/ABC-123/sdp", 204, "");
    http->add(host, "/v5/sessions/home/ABC-123/sdp", 200, json{{"exchangeResponse", json{{"sdp", "v=0\r\n"}, {"sdpType", "answer"}, {"status", "success"}}.dump()}}.dump());
    check(api.exchangeSdp("ABC-123", "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=mid:0\r\na=ice-ufrag:API1\r\n") == "v=0\r\n", "SDP exchange waits through 204 replies for the answer");
    {
        const json body = json::parse(http->seen[http->seen.size() - 4].body);
        check(body["messageType"] == "offer" && body["configuration"]["input"]["maxVersion"] == 8, "the offer carries the channel versions");
    }
    http->add(host, "/v5/sessions/home/ABC-123/ice", 200, "");
    http->add(host, "/v5/sessions/home/ABC-123/ice", 200, json{{"exchangeResponse", R"([{"candidate":"a=candidate:2 1 UDP 90 192.168.1.30 9002 typ host","sdpMid":"0","sdpMLineIndex":0}])"}}.dump());
    check(api.exchangeIce("ABC-123", {{"candidate:1 1 udp 2122260223 192.168.1.10 50000 typ host", "0", 0}}).size() == 1, "ICE exchange returns the console's candidates");
    http->add(host, "/v5/sessions/home/ABC-123/connect", 401, R"({"code":"Unauthorized"})");
    bool threw = false;
    try { api.connect("ABC-123", "LPT"); } catch (const ServiceError& e) { threw = e.status == 401; }
    check(threw, "a refused connect is a ServiceError with the status");

    const std::string keepalive = "/v5/sessions/home/ABC-123/keepalive";
    int renewals = 0;
    http->add(host, keepalive, 401, "{}");
    http->add(host, keepalive, 200, "{}");
    api.keepalive("ABC-123", [&] { ++renewals; return std::string("RENEWED"); });
    check(renewals == 1 && http->seen.back().headers.at("Authorization") == "Bearer RENEWED",
          "an expired keepalive lease is renewed and retried once");
    http->add(host, keepalive, 401, "{}");
    http->add(host, keepalive, 401, "{}");
    threw = false;
    try { api.keepalive("ABC-123", [&] { ++renewals; return std::string("REJECTED"); }); }
    catch (const ServiceError& e) { threw = e.status == 401; }
    check(threw && renewals == 2 && http->script.empty(), "a second 401 is reported without another renewal");
    http->add(host, keepalive, 401, "original service error");
    threw = false;
    try { api.keepalive("ABC-123", []() -> std::string { throw NetworkError("simulated renewal timeout"); }); }
    catch (const ServiceError& e) { threw = e.status == 401 && e.body == "original service error"; }
    check(threw, "a renewal timeout retains the original keepalive failure");
    http->add(host, keepalive, 404, "{}");
    threw = false;
    try { api.keepalive("ABC-123", [&] { ++renewals; return std::string("UNUSED"); }); }
    catch (const ServiceError& e) { threw = e.status == 404; }
    check(threw && renewals == 2, "an ended session is not renewed");
    api.setToken("PROACTIVE");
    http->add(host, keepalive, 200, "{}");
    api.keepalive("ABC-123");
    check(http->seen.back().headers.at("Authorization") == "Bearer PROACTIVE", "an early renewal is used on the next keepalive");

    // The xHome wrapper is nullable even on success (Greenlight's SDPResponse).
    // A pending wrapper is different from a console error; neither may be turned
    // into a json type exception or mistaken for a completed negotiation.
    const std::string answer = json{{"sdp", "v=0\r\n"}, {"sdpType", "answer"}, {"status", "success"}}.dump();
    const auto sdpReply = [&](const std::vector<std::pair<int, json>>& replies, std::string* error = nullptr) {
        auto transport = std::make_shared<FakeTransport>();
        StreamApi session(transport, host, "GS");
        session.setRetryDelayMs(0);
        const std::string path = "/v5/sessions/home/test/sdp";
        transport->add(host, path, 202, "");
        for (const auto& [status, body] : replies) transport->add(host, path, status, body.dump());
        try { return session.exchangeSdp("test", "v=0 offer"); }
        catch (const std::exception& e) { if (error) *error = e.what(); return std::string(); }
    };
    check(sdpReply({{200, {{"exchangeResponse", answer}, {"errorDetails", {{"code", nullptr}, {"message", nullptr}}}}}}) == "v=0\r\n",
          "a successful SDP with null error fields is accepted (field log 11 regression)");
    check(sdpReply({{200, {{"exchangeResponse", answer}, {"errorDetails", nullptr}}}}) == "v=0\r\n",
          "a successful SDP with null errorDetails is accepted");
    check(sdpReply({{200, {{"exchangeResponse", answer}, {"errorDetails", {{"code", 0}, {"message", nullptr}}}}}}) == "v=0\r\n",
          "a zero numeric error code does not reject a successful answer");
    check(sdpReply({{200, {{"exchangeResponse", nullptr}, {"errorDetails", {{"code", nullptr}, {"message", nullptr}}}}},
                    {202, {{"exchangeResponse", ""}, {"errorDetails", nullptr}}},
                    {200, {{"exchangeResponse", answer}, {"errorDetails", nullptr}}}}) == "v=0\r\n",
          "pending 200/202 wrappers are polled until the SDP is ready");
    std::string error;
    check(sdpReply({{200, {{"exchangeResponse", answer}, {"errorDetails", {{"code", 17}, {"message", nullptr}}}}}}, &error).empty() &&
              error.find("17") != std::string::npos,
          "a nonzero numeric service error is not silently accepted even with SDP present");
    error.clear();
    check(sdpReply({{200, {{"exchangeResponse", nullptr}, {"errorDetails", {{"code", "OfferRejected"}, {"message", "unsupported codec"}}}}}}, &error).empty() &&
              error.find("OfferRejected") != std::string::npos && error.find("unsupported codec") != std::string::npos,
          "a real console refusal preserves its code and message");
    error.clear();
    std::vector<std::pair<int, json>> pending(40, {200, {{"exchangeResponse", nullptr}, {"errorDetails", nullptr}}});
    check(sdpReply(pending, &error).empty() && error.find("did not answer") != std::string::npos && error.find("refused") == std::string::npos,
          "an unfinished exchange times out within the bounded polling budget without claiming refusal");
    try {
        const auto nullableIce = StreamApi::parseIce(R"([{"candidate":null,"sdpMid":null,"sdpMLineIndex":null},{"candidate":"a=candidate:1 1 UDP 90 192.168.1.30 9002 typ host","sdpMid":null,"sdpMLineIndex":null}])");
        check(nullableIce.size() == 1 && nullableIce[0].sdpMid == "0" && nullableIce[0].sdpMLineIndex == 0,
              "null ICE metadata and end markers do not abort the connection after SDP succeeds");
    } catch (const std::exception&) { check(false, "null ICE metadata and end markers do not abort the connection after SDP succeeds"); }
}

// ---------------------------------------------------------------- quality / ICE profile

void profileTests() {
    check(std::string(osNameForTier(QualityTier::P720)) == "android" &&
          std::string(osNameForTier(QualityTier::P1080)) == "windows" &&
          std::string(osNameForTier(QualityTier::P1080Hq)) == "tizen",
          "the quality tiers map to the reference clients' osName values");
    int w = 0, h = 0;
    viewportForTier(QualityTier::P720, &w, &h);
    check(w == 1280 && h == 720, "the 720p tier reports a 1280x720 viewport");
    viewportForTier(QualityTier::P1080Hq, &w, &h);
    check(w == 1920 && h == 1080, "HQ keeps the 1080p viewport; the bitrate comes from the identity");

    // The device info must match the reference browser client identity: the service
    // picks its encoder policy from it, so any drift changes the delivered stream.
    const std::string reference = R"({"appInfo":{"env":{"clientAppId":"www.xbox.com","clientAppType":"browser","clientAppVersion":"26.1.97","clientSdkVersion":"10.3.7","httpEnvironment":"prod","sdkInstallId":""}},"dev":{"hw":{"make":"Microsoft","model":"unknown","sdktype":"web"},"os":{"name":"windows","ver":"22631.2715","platform":"desktop"},"displayInfo":{"dimensions":{"widthInPixels":1920,"heightInPixels":1080},"pixelDensity":{"dpiX":1,"dpiY":1}},"browser":{"browserName":"chrome","browserVersion":"130.0"}}})";
    check(deviceInfoForTier(QualityTier::P1080) == reference, "the default tier's device info matches the reference browser client");
    const json hq = json::parse(deviceInfoForTier(QualityTier::P1080Hq));
    check(hq["dev"]["os"]["name"] == "tizen" && hq["appInfo"]["env"]["clientAppId"] == "www.xbox.com" &&
          hq["dev"]["browser"]["browserName"] == "chrome",
          "the HQ tier keeps the browser identity and switches os.name to tizen");

    std::string host; uint16_t port = 0; bool turn = true;
    check(parseIceServerUrl("stun:stun.l.google.com:19302", &host, &port, &turn) && host == "stun.l.google.com" && port == 19302 && !turn,
          "a STUN URL parses with its port");
    check(parseIceServerUrl("turn:relay.example.com", &host, &port, &turn) && host == "relay.example.com" && port == 3478 && turn,
          "a TURN URL without a port defaults to 3478");
    check(parseIceServerUrl("stun:[2001:db8::1]:3478", &host, &port, &turn) && host == "2001:db8::1" && port == 3478,
          "bracketed IPv6 literals parse");
    check(!parseIceServerUrl("turns:secure.example.com:5349", &host, &port, &turn) &&
          !parseIceServerUrl("stun:", &host, &port, &turn) &&
          !parseIceServerUrl("stun:host:0", &host, &port, &turn) &&
          !parseIceServerUrl("stun:host:99999", &host, &port, &turn) &&
          !parseIceServerUrl("http:host:80", &host, &port, &turn),
          "unknown schemes, empty hosts and invalid ports are rejected");
    check(defaultStunServers().size() == 7, "the reference STUN list has seven entries");

    // Full Teredo expansion: client4/server4 x decoded/candidate/3074 ports, deduplicated.
    const auto full = StreamApi::parseIce(R"([{"candidate":"a=candidate:1 1 UDP 100 2001:0:4136:e378:8000:63bf:3fff:fdd2 9002 typ host","sdpMid":"0","sdpMLineIndex":"0"},{"candidate":"a=end-of-candidates"}])", true);
    check(full.size() == 6, "full expansion adds five IPv4 candidates and keeps the Teredo one");
    std::string server4, client4;
    int teredoPort = 0;
    check(StreamApi::teredoIpv4("2001:0:4136:e378:8000:63bf:3fff:fdd2", &client4, &teredoPort, &server4) && server4 == "65.54.227.120",
          "the Teredo server IPv4 is bytes 4..7, unobfuscated");
    bool hasClientPort = false, hasServerCandidate = false, hasClientCandidate = false, hasServer3074 = false, hasClient3074 = false;
    for (const auto& c : full) {
        hasClientPort |= c.candidate.find("192.0.2.45 40000") != std::string::npos;
        hasServerCandidate |= c.candidate.find("65.54.227.120 9002") != std::string::npos;
        hasClientCandidate |= c.candidate.find("192.0.2.45 9002") != std::string::npos;
        hasServer3074 |= c.candidate.find("65.54.227.120 3074") != std::string::npos;
        hasClient3074 |= c.candidate.find("192.0.2.45 3074") != std::string::npos;
    }
    check(hasClientPort && hasServerCandidate && hasClientCandidate && hasServer3074 && hasClient3074,
          "the five combinations cover client/server addresses and the decoded/candidate/3074 ports");
    const auto dedup = StreamApi::parseIce(R"([{"candidate":"a=candidate:1 1 UDP 100 2001:0:4136:e378:8000:63bf:3fff:fdd2 3074 typ host","sdpMid":"0","sdpMLineIndex":"0"}])", true);
    check(dedup.size() == 4, "a candidate already on port 3074 does not duplicate the 3074 pairs");

    // Control-only request builder (used by XboxModel::controlRequest): must inherit
    // STUN/Teredo/TURN network resilience, P720 tier, and configured transportEngine (default V1).
    {
        const auto v2 = makeControlConnectDesc(
            nullptr, "F4001234", "LivingRoom",
            {2, "turn:relay.example.com:3478", "alice", "secret"});
        check(v2.controlOnly && v2.gamepad && v2.serverId == "F4001234" && v2.consoleName == "LivingRoom" &&
              v2.transportEngine == 2 && v2.profile.tier == QualityTier::P720 &&
              v2.profile.useStun && v2.profile.fullTeredo &&
              v2.profile.iceServers.size() == 1 &&
              v2.profile.iceServers[0].url == "turn:relay.example.com:3478" &&
              v2.profile.iceServers[0].username == "alice" &&
              v2.profile.iceServers[0].credential == "secret",
              "controlRequest builder populates P720, STUN, fullTeredo, custom TURN, and V2 transportEngine");

        const auto v1 = makeControlConnectDesc(nullptr, "F1", {}, {1, {}, {}, {}});
        check(v1.controlOnly && v1.transportEngine == 1 && v1.profile.tier == QualityTier::P720 &&
              v1.profile.useStun && v1.profile.fullTeredo && v1.profile.iceServers.empty(),
              "controlRequest builder honors explicit V1 transportEngine and omits empty TURN");

        const auto fallback = makeControlConnectDesc(nullptr, "F2", {}, {0, {}, {}, {}});
        check(fallback.transportEngine == 1, "controlRequest builder defaults unknown transportEngine to V1");
    }

    // Actionable user-facing diagnostics for common provisioning & ICE/WebRTC failures.
    {
        const std::wstring reg = describeSessionFailure("WNSError", "WaitingForServerToRegister");
        check(reg.find(L"远程功能") != std::wstring::npos && reg.find(L"睡眠") != std::wstring::npos,
              "WaitingForServerToRegister guidance names remote features and sleep mode");
        const std::wstring inUse = describeSessionFailure("InUse", "Console is InUse");
        check(inUse.find(L"远程游玩") != std::wstring::npos && inUse.find(L"占用") != std::wstring::npos,
              "InUse guidance tells the user to close other active Xbox Remote Play sessions");
        const std::wstring iceV1 = describeIceOrConnectionFailure("timed out connecting to the console", 1);
        check(iceV1.find(L"TUN") != std::wstring::npos && iceV1.find(L"V2") != std::wstring::npos,
              "V1 ICE timeout guidance mentions TUN/proxy and switching to V2");
        const std::wstring iceV2 = describeIceOrConnectionFailure("timed out", 2);
        check(iceV2.find(L"TUN") != std::wstring::npos,
              "V2 ICE timeout guidance mentions proxy / Clash TUN");
        check(!describeServiceBodyFailure(R"({"error":"WaitingForServerToRegister"})").empty() &&
              !describeServiceBodyFailure(R"({"code":"InUse"})").empty() &&
              describeServiceBodyFailure(R"({"code":"Other"})").empty(),
              "service body diagnostics match WaitingForServerToRegister and InUse without masking unrelated errors");
    }
}

void iceEnvelopeTests() {
    const std::string host = "test.example";
    auto http = std::make_shared<FakeTransport>();
    StreamApi api(http, host, "TEST");
    api.setRetryDelayMs(0);
    const auto offer = [&](const std::string& session, const std::string& sdp) {
        const std::string path = "/v5/sessions/home/" + session + "/sdp";
        http->add(host, path, 202, "");
        http->add(host, path, 200, json{{"exchangeResponse", json{{"sdp", "v=0 answer"}}.dump()}}.dump());
        (void)api.exchangeSdp(session, sdp);
    };
    const auto exchange = [&](const std::string& session, const std::vector<IceCandidate>& local) {
        const std::string path = "/v5/sessions/home/" + session + "/ice";
        http->add(host, path, 202, "");
        http->add(host, path, 200, json{{"exchangeResponse", R"([{"candidate":"candidate:9 1 udp 1 192.0.2.20 9002 typ host","sdpMid":"0","sdpMLineIndex":0},{"candidate":"a=end-of-candidates"}])"}}.dump());
        const auto remote = api.exchangeIce(session, local);
        check(remote.size() == 1 && remote[0].candidate.find("192.0.2.20 9002") != std::string::npos,
              "new local ICE envelope preserves legacy-compatible remote parsing and drops completion marker");
        return json::parse(http->seen[http->seen.size() - 2].body);
    };
    const std::string initial = "v=0\r\na=ice-ufrag:GLOB\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=mid:0\r\nm=video 9 UDP/TLS/RTP/SAVPF 102\r\na=mid:1\r\na=ice-ufrag:VID1\r\nm=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\na=mid:2\r\n";
    offer("one", initial);
    const std::string first = "candidate:1 1 udp 1 192.0.2.1 50000 typ host";
    const std::string video = "candidate:2 1 udp 1 192.0.2.2 50001 typ host ufrag VID1";
    const auto batch = exchange("one", {{"a=" + first, "0", 0}, {video, "1", 1}, {"candidate:3 1 udp 1 192.0.2.3 50002 typ host", "", 2}, {"a=end-of-candidates", "0", 0}});
    check(batch.is_object() && batch.size() == 1 && batch.contains("candidates") && batch["candidates"].is_array() && batch["candidates"].size() == 4,
          "ICE wire request uses only plural candidates with one string per real candidate and one completion marker");
    check(batch["candidates"][0].is_string() && batch["candidates"][1].is_string() && batch["candidates"][3] == "a=end-of-candidates",
          "ICE batch contains JSON strings followed by the literal end-of-candidates string");
    const auto a = json::parse(batch["candidates"][0].get<std::string>());
    const auto b = json::parse(batch["candidates"][1].get<std::string>());
    const auto c = json::parse(batch["candidates"][2].get<std::string>());
    check(a.size() == 4 && a["candidate"] == first && a["sdpMid"] == "0" && a["sdpMLineIndex"].is_number_integer() && a["sdpMLineIndex"] == 0 && a["usernameFragment"] == "GLOB",
          "serialized candidate strips only leading a= and carries matching fresh offer ufrag with integer index");
    check(b["candidate"] == video && b["usernameFragment"] == "VID1" && c["sdpMid"] == "2" && c["usernameFragment"] == "GLOB",
          "media-level ICE ufrag overrides session fallback while missing candidate mid resolves from its m-line index");
    const auto rejectsWithoutHttp = [&](const std::string& session, const std::vector<IceCandidate>& candidates, const char* description) {
        const size_t before = http->seen.size();
        bool rejected = false;
        try { (void)api.exchangeIce(session, candidates); } catch (const std::runtime_error&) { rejected = true; }
        check(rejected && http->seen.size() == before, description);
    };
    rejectsWithoutHttp("other", {{first, "0", 0}}, "ICE credentials cannot leak across streaming sessions");
    rejectsWithoutHttp("one", {{first, "1", 0}}, "mismatched candidate mid/index is rejected before a network request");
    rejectsWithoutHttp("one", {{"candidate:1 1 udp 1 192.0.2.1 50000 typ host ufrag OLD1", "0", 0}}, "stale candidate ufrag extension is rejected before a network request");
    offer("one", "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=mid:0\r\na=ice-ufrag:NEW1\r\n");
    const auto refreshed = exchange("one", {{first, "0", 0}});
    check(json::parse(refreshed["candidates"][0].get<std::string>())["usernameFragment"] == "NEW1",
          "renegotiation replaces the old offer's ufrag rather than reusing stale credentials");
    http->add(host, "/v5/sessions/home/one/sdp", 500, "{}");
    bool sdpFailed = false;
    try { (void)api.exchangeSdp("one", initial); } catch (const ServiceError&) { sdpFailed = true; }
    check(sdpFailed, "failed SDP renegotiation is reported");
    rejectsWithoutHttp("one", {{first, "0", 0}}, "failed renegotiation invalidates the previous local ICE credentials");
    offer("empty", "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=mid:0\r\n");
    rejectsWithoutHttp("empty", {{first, "0", 0}}, "missing offer ufrag cannot silently produce an unauthenticated ICE batch");
    offer("one", initial);
    http->add(host, "/v5/sessions/home/one", 202, "");
    api.stop("one");
    rejectsWithoutHttp("one", {{first, "0", 0}}, "stopping a session clears its cached local ICE credentials");
}

// ---------------------------------------------------------------- token refresh / pulse

void resilienceTests() {
    auto http = std::make_shared<FakeTransport>();
    const std::string host = "uks.core.gssv-play-prodxhome.xboxlive.com";
    StreamApi api(http, host, "OLD");
    api.setRetryDelayMs(1);
    int refreshes = 0;
    api.setTokenRefresh([&] { ++refreshes; return std::string("NEW"); });
    http->add(host, "/v5/sessions/home/S1/keepalive", 401, R"({"code":"Unauthorized"})");
    http->add(host, "/v5/sessions/home/S1/keepalive", 200, "{}");
    api.keepalive("S1");
    check(refreshes == 1 && http->seen.size() == 2 && http->seen.back().headers["Authorization"] == "Bearer NEW",
          "a 401 refreshes the token once and replays the request");
    http->add(host, "/v5/sessions/home/S1/keepalive", 401, "{}");
    http->add(host, "/v5/sessions/home/S1/keepalive", 401, "{}");
    bool threw = false;
    try { api.keepalive("S1"); } catch (const ServiceError& e) { threw = e.status == 401; }
    check(threw && refreshes == 2, "a second refusal is a real error; the refresh is not looped");

    auto plain = std::make_shared<FakeTransport>();
    StreamApi noRefresh(plain, host, "GS");
    noRefresh.setRetryDelayMs(1);
    plain->add(host, "/v5/sessions/home/S1/keepalive", 403, "{}");
    threw = false;
    try { noRefresh.keepalive("S1"); } catch (const ServiceError& e) { threw = e.status == 403; }
    check(threw && plain->seen.size() == 1, "without a refresh callback a 403 is not retried");

    http->add(host, "/v5/sessions/home/S1/configuration", 200, R"({"keepAlivePulseInSeconds":120})");
    check(api.keepAlivePulseInSeconds("S1") == 120, "the configuration pulse is read");
    http->add(host, "/v5/sessions/home/S1/configuration", 200, R"({"serverDetails":{}})");
    check(api.keepAlivePulseInSeconds("S1") == 0, "a missing pulse falls back to the caller's default");
    http->add(host, "/v5/sessions/home/S1/configuration", 200, "not json");
    check(api.keepAlivePulseInSeconds("S1") == 0, "a malformed configuration does not break the session");
}

// ---------------------------------------------------------------- sign-in

void accountTests() {
    const auto dir = std::filesystem::temp_directory_path() / ("veyra-xbox-test-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(dir);
    const auto file = dir / "account.bin";
    int64_t now = 1'800'000'000;

    auto http = std::make_shared<FakeTransport>();
    {
        Account account(http, file);
        account.setClock([&] { return now; });
        check(!account.signedIn(), "no saved sign-in at first");
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/devicecode", 200,
                  R"({"user_code":"ABCD-EFGH","device_code":"DEV","verification_uri":"https://www.microsoft.com/link","expires_in":900,"interval":5,"message":"..."})");
        const DeviceCode code = account.beginSignIn();
        check(code.userCode == "ABCD-EFGH" && code.verificationUri == "https://www.microsoft.com/link" && code.intervalSeconds == 5, "device code");
        check(http->seen.back().body.find("client_id=1f907974-e22b-4810-a9de-d9647380c97e") != std::string::npos &&
              http->seen.back().body.find("scope=xboxlive.signin%20openid%20profile%20offline_access") != std::string::npos, "device code uses the xbox.com client id and scope");
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/token", 400, R"({"error":"authorization_pending"})");
        check(account.pollSignIn(code) == SignInPoll::Pending, "pending while the user has not signed in");
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/token", 400, R"({"error":"slow_down"})");
        check(account.pollSignIn(code) == SignInPoll::SlowDown, "slow_down is reported");
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/token", 200, R"({"access_token":"AT1","refresh_token":"RT1","expires_in":3600})");
        check(account.pollSignIn(code) == SignInPoll::Done && account.signedIn(), "signed in");
        check(std::filesystem::exists(file), "the sign-in is saved");
        std::ifstream in(file, std::ios::binary);
        const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        check(raw.find("RT1") == std::string::npos, "the saved file does not contain the refresh token in clear");
    }
    {
        Account account(http, file);
        account.setClock([&] { return now; });
        check(account.signedIn(), "the sign-in survives a restart");
        http->add("user.auth.xboxlive.com", "/user/authenticate", 200, R"({"Token":"UT","NotAfter":"2032-01-01T00:00:00.0000000Z","DisplayClaims":{"xui":[{"uhs":"123"}]}})");
        http->add("xsts.auth.xboxlive.com", "/xsts/authorize", 200, R"({"Token":"GSSV","NotAfter":"2027-01-01T00:00:00Z","DisplayClaims":{"xui":[{"uhs":"123"}]}})");
        http->add("xhome.gssv-play-prod.xboxlive.com", "/v2/login/user", 200,
                  R"({"offeringSettings":{"regions":[{"name":"WestEurope","baseUri":"https://weu.core.gssv-play-prodxhome.xboxlive.com","isDefault":false},{"name":"EastAsia","baseUri":"https://eas.core.gssv-play-prodxhome.xboxlive.com/","isDefault":true}]},"market":"CN","gsToken":"GS","tokenType":"bearer","durationInSeconds":14400})");
        const StreamingAccess access = account.streamingAccess();
        check(access.host == "eas.core.gssv-play-prodxhome.xboxlive.com" && access.gsToken == "GS" && access.regionName == "EastAsia", "the default region and the streaming token");
        const json userAuth = json::parse(http->seen[http->seen.size() - 3].body);
        check(userAuth["Properties"]["RpsTicket"] == "d=AT1" && userAuth["RelyingParty"] == "http://auth.xboxlive.com", "user authentication uses the access token as an RPS ticket");
        const json xsts = json::parse(http->seen[http->seen.size() - 2].body);
        check(xsts["RelyingParty"] == "http://gssv.xboxlive.com/" && xsts["Properties"]["UserTokens"][0] == "UT", "XSTS for the gssv relying party");
        check(http->seen.back().headers["x-gssv-client"] == "XboxComBrowser" && json::parse(http->seen.back().body)["offeringId"] == "xhome", "streaming sign-in for the xhome offering");
        const size_t before = http->seen.size();
        account.streamingAccess();
        check(http->seen.size() == before, "a valid streaming token is reused");

        auto renewal = std::make_shared<FakeTransport>();
        renewal->add("xsts.auth.xboxlive.com", "/xsts/authorize", 503, "{}");
        std::promise<void> requestEntered, releaseRequest;
        auto requestPending = requestEntered.get_future();
        auto release = releaseRequest.get_future();
        renewal->beforeReply = [&] { requestEntered.set_value(); release.wait(); };
        auto failedRenewal = std::async(std::launch::async, [&] {
            try { account.tryRenewStreamingAccess("GS", *renewal); }
            catch (const ServiceError& e) { return e.status == 503; }
            return false;
        });
        const bool pending = requestPending.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
        FakeTransport competing;
        auto status = std::async(std::launch::async, [&] {
            if (!account.signedIn()) return false;
            try { return !account.tryRenewStreamingAccess("GS", competing) && competing.seen.empty(); }
            catch (const std::exception&) { return false; }
        });
        const bool statusReady = status.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
        releaseRequest.set_value();
        check(pending && statusReady && status.get(), "UI status stays responsive and a concurrent renewal skips a busy account without sending HTTP");
        check(failedRenewal.get() && account.signedIn() && account.streamingAccess().gsToken == "GS",
              "an unavailable renewal endpoint preserves the valid lease and sign-in");
        renewal->beforeReply = {};
        renewal->add("xsts.auth.xboxlive.com", "/xsts/authorize", 200, R"({"Token":"GSSV2"})");
        renewal->add("xhome.gssv-play-prod.xboxlive.com", "/v2/login/user", 200,
                     R"({"offeringSettings":{"regions":[{"name":"EastAsia","baseUri":"https://eas.core.gssv-play-prodxhome.xboxlive.com/","isDefault":true}]},"gsToken":"GS2","durationInSeconds":14400})");
        const auto access2 = account.tryRenewStreamingAccess("GS", *renewal);
        check(access2 && access2->gsToken == "GS2" && access2->expiresAt == now + 14400 && account.streamingAccess().gsToken == "GS2",
              "forced renewal uses the session transport and publishes the replacement lease");
        const auto reused = account.tryRenewStreamingAccess("GS", *renewal);
        check(reused && reused->gsToken == "GS2" && renewal->seen.size() == 3,
              "a caller holding a stale lease reuses the already renewed one");

        http->add("login.live.com", "/oauth20_token.srf", 200, R"({"access_token":"LPT","refresh_token":"RT-X"})");
        check(account.transferToken() == "LPT", "console transfer token");
        check(http->seen.back().body.find("PURPOSE_XBOX_CLOUD_CONSOLE_TRANSFER_TOKEN") != std::string::npos && http->seen.back().body.find("refresh_token=RT1") != std::string::npos,
              "the transfer token comes from the refresh token");

        // An hour later the access token has expired: it is refreshed and the rotated refresh token kept.
        now += 3700;
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/token", 200, R"({"access_token":"AT2","refresh_token":"RT2","expires_in":3600})");
        http->add("login.live.com", "/oauth20_token.srf", 200, R"({"access_token":"LPT2"})");
        check(account.transferToken() == "LPT2" && http->seen.back().body.find("refresh_token=RT2") != std::string::npos, "an expired access token is refreshed and the new refresh token used");
    }
    {
        Account account(http, file);
        account.setClock([&] { return now + 7200; });
        http->add("login.microsoftonline.com", "/consumers/oauth2/v2.0/token", 400, R"({"error":"invalid_grant"})");
        bool expired = false;
        try { account.transferToken(); } catch (const ServiceError& e) { expired = e.status == 400; }
        check(expired && !account.signedIn() && !std::filesystem::exists(file), "a refused refresh signs out and deletes the saved sign-in");
    }
    check(describeXboxError(R"({"Identity":"0","XErr":2148916233,"Message":""})").find(L"Xbox 档案") != std::wstring::npos, "XErr: no Xbox profile");
    check(describeXboxError("not json").empty(), "an unknown error has no sentence");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

// ---------------------------------------------------------------- WebRTC loopback

// A second libdatachannel peer playing the console: answers the offer, sends H.264 and Opus, speaks the
// message-channel handshake and records what the client sends.
class FakeConsole final : public Signaling {
public:
    FakeConsole() {
        rtc::Configuration config;
        config.disableAutoNegotiation = true;
        config.bindAddress = "127.0.0.1";   // loopback only: VPN/TUN adapters must not take the test's packets
        pc = std::make_shared<rtc::PeerConnection>(config);
        pc->onGatheringStateChange([this](rtc::PeerConnection::GatheringState) { cv.notify_all(); });
        pc->onTrack([this](std::shared_ptr<rtc::Track> track) {
            auto desc = track->description();
            if (desc.type() == "video") {
                desc.addSSRC(4242, "video");
                track->setDescription(desc);
                auto config = std::make_shared<rtc::RtpPacketizationConfig>(4242, "video", 102, rtc::H264RtpPacketizer::ClockRate);
                track->setMediaHandler(std::make_shared<rtc::H264RtpPacketizer>(rtc::NalUnit::Separator::LongStartSequence, config, 1200));
                video = track;
                videoConfig = config;
            } else if (desc.type() == "audio") {
                desc.addSSRC(4343, "audio");
                track->setDescription(desc);
                auto config = std::make_shared<rtc::RtpPacketizationConfig>(4343, "audio", 111, 48000);
                track->setMediaHandler(std::make_shared<rtc::OpusRtpPacketizer>(config));
                audio = track;
                audioConfig = config;
            }
        });
        pc->onDataChannel([this](std::shared_ptr<rtc::DataChannel> dc) {
            std::lock_guard lock(mutex);
            channels.push_back(dc);   // libdatachannel drops the callbacks of a channel nobody holds
            labels.push_back(dc->label() + "/" + dc->protocol());
            if (dc->label() == "message") {
                message = dc;
                dc->onMessage([this](rtc::message_variant data) {
                    std::string text;
                    if (auto* b = std::get_if<rtc::binary>(&data)) text.assign(reinterpret_cast<const char*>(b->data()), b->size());
                    else text = std::get<std::string>(data);
                    const json j = json::parse(text);
                    std::lock_guard l(mutex);
                    messages.push_back(j);
                    if (j.value("type", "") == "ReceiverCancel") cancelledTouchId = j.value("id", "");
                    if (j.value("type", "") == "Handshake") {
                        const std::string ack = json{{"type", "HandshakeAck"}, {"id", j.value("id", "")}, {"cv", ""}}.dump();
                        message->send(ack);
                    }
                    cv.notify_all();
                });
            } else if (dc->label() == "control") {
                dc->onMessage([this](rtc::message_variant data) {
                    std::string text;
                    if (auto* b = std::get_if<rtc::binary>(&data)) text.assign(reinterpret_cast<const char*>(b->data()), b->size());
                    else text = std::get<std::string>(data);
                    std::lock_guard l(mutex);
                    control.push_back(json::parse(text));
                    controlTimes.push_back(std::chrono::steady_clock::now());
                    cv.notify_all();
                });
            } else if (dc->label() == "input") {
                input = dc;
                dc->onMessage([this](rtc::message_variant data) {
                    if (auto* b = std::get_if<rtc::binary>(&data)) {
                        std::lock_guard l(mutex);
                        reports.emplace_back(reinterpret_cast<const uint8_t*>(b->data()), reinterpret_cast<const uint8_t*>(b->data()) + b->size());
                        cv.notify_all();
                    }
                });
            }
        });
    }
    ~FakeConsole() override { if (pc) pc->close(); }

    std::string exchangeSdp(const std::string& offer) override {
        offerSdp = offer;
        pc->setRemoteDescription(rtc::Description(offer, rtc::Description::Type::Offer));
        pc->setLocalDescription(rtc::Description::Type::Answer);
        std::unique_lock lock(mutex);
        cv.wait_for(lock, std::chrono::seconds(5), [&] { return pc->gatheringState() == rtc::PeerConnection::GatheringState::Complete; });
        std::string sdp = std::string(*pc->localDescription());
        // Answer without candidates: they go through the ICE exchange, as with the service.
        std::string out, line;
        std::istringstream in(sdp);
        while (std::getline(in, line)) {
            if (line.rfind("a=candidate", 0) == 0 || line.rfind("a=end-of-candidates", 0) == 0) continue;
            out += line + "\n";
        }
        return out;
    }

    std::vector<IceCandidate> exchangeIce(const std::vector<IceCandidate>& local) override {
        for (const auto& c : local) pc->addRemoteCandidate(rtc::Candidate(c.candidate, c.sdpMid));
        std::vector<IceCandidate> out;
        for (const auto& c : pc->localDescription()->candidates()) out.push_back({"a=" + std::string(c.candidate()), "0", 0});
        return out;
    }

    template <typename F> bool waitFor(F f, int ms = 5000) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::milliseconds(ms), f);
    }

    std::shared_ptr<rtc::PeerConnection> pc;
    std::shared_ptr<rtc::Track> video, audio;
    std::shared_ptr<rtc::RtpPacketizationConfig> videoConfig, audioConfig;
    std::shared_ptr<rtc::DataChannel> message, input;
    std::vector<std::shared_ptr<rtc::DataChannel>> channels;
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::string> labels;
    std::vector<json> messages, control;
    std::vector<std::chrono::steady_clock::time_point> controlTimes;
    std::vector<std::vector<uint8_t>> reports;
    std::string offerSdp;
    std::string cancelledTouchId;
};

std::vector<uint8_t> nal(uint8_t header, size_t size, uint8_t seed) {
    std::vector<uint8_t> out = {0, 0, 0, 1, header};
    for (size_t i = 0; i < size; ++i) out.push_back(uint8_t((i * 31 + seed) | 1));   // never a start-code pattern
    return out;
}

void videoRtpWindowTests() {
    VideoRtpReceiveWindow window;
    window.observe(42, 65534);
    const auto gap = window.observe(42, 0);
    check(gap.received == 2 && gap.pendingMissing == 1 && gap.expiredMissing == 0,
          "video RTP treats a skipped packet across 16-bit wrap as pending");
    const auto recovered = window.observe(42, 65535);
    check(recovered.pendingMissing == 0 && recovered.recoveredReorder == 1 && recovered.expiredMissing == 0,
          "a late packet can fill the wrapped sequence gap");
    check(window.observe(42, 65535).duplicate == 1, "a repeated sequence does not create another recovery");
    const auto aged = window.observe(42, 72);
    check(aged.expiredMissing == 8 && aged.pendingMissing == 63,
          "a jump past the observation window confirms only the aged-out holes");
    const auto late = window.observe(42, 2);
    check(late.outsideWindow == 1 && late.expiredMissing == 8 && late.recoveredReorder == 1,
          "an arrival older than the tracked window does not rewrite the loss history");
    check(window.observe(42, 4000).sequenceResets == 0, "one distant sequence does not create a discontinuity");
    const auto restart = window.observe(42, 4001);
    check(restart.sequenceResets == 1 && restart.pendingMissing == 0 && restart.expiredMissing == 8,
          "two consecutive packets confirm a sequence restart without counting unknown loss");
    check(window.observe(43, 500).sequenceResets == 1, "one other SSRC does not replace the current video sequence");
    check(window.observe(43, 501).sequenceResets == 2, "a new consecutive SSRC closes the old sequence epoch");
}

void videoNackAcceptedTests() {
    const auto answer = [](const std::string& payloads, const std::string& attributes) {
        return "v=0\r\n"
               "o=- 0 0 IN IP4 127.0.0.1\r\n"
               "s=-\r\n"
               "t=0 0\r\n"
               "m=video 9 UDP/TLS/RTP/SAVPF " + payloads + "\r\n"
               "a=mid:1\r\n" + attributes;
    };
    const auto withNack = answer("102", "a=rtpmap:102 H264/90000\r\na=rtcp-fb:102 nack\r\n");
    check(WebRtcSession::videoNackAccepted(withNack, "1"), "generic NACK is accepted for one H.264 payload");
    check(!WebRtcSession::videoNackAccepted(answer("102 104", "a=rtpmap:102 H264/90000\r\n"
                                                             "a=rtcp-fb:102 nack\r\n"
                                                             "a=rtpmap:104 H264/90000\r\n"), "1"),
          "generic NACK is required for every H.264 payload");
    check(!WebRtcSession::videoNackAccepted(answer("102", "a=rtpmap:102 H264/90000\r\na=rtcp-fb:102 nack pli\r\n"), "1"),
          "NACK PLI alone does not accept generic NACK");
    check(!WebRtcSession::videoNackAccepted(answer("96", "a=rtpmap:96 VP8/90000\r\na=rtcp-fb:96 nack\r\n"), "1"),
          "generic NACK requires an H.264 payload");
    check(!WebRtcSession::videoNackAccepted(withNack, "2"), "generic NACK on a different mid is ignored");
}

void webrtcTests() {
    FakeConsole console;
    WebRtcSession session;
    session.setBindAddress("127.0.0.1");
    std::mutex m;
    std::vector<std::vector<uint8_t>> units;
    std::vector<std::vector<uint8_t>> opus;
    std::optional<Vibration> vibration;
    std::string endedReason;
    uint32_t serverW = 0, serverH = 0;
    WebRtcCallbacks callbacks;
    callbacks.video = [&](std::vector<uint8_t>&& unit, uint32_t, int64_t arrival) { std::lock_guard l(m); if (arrival > 0) units.push_back(std::move(unit)); };
    callbacks.audio = [&](const uint8_t* d, size_t n, uint32_t) { std::lock_guard l(m); opus.emplace_back(d, d + n); };
    callbacks.vibration = [&](const Vibration& v) { std::lock_guard l(m); vibration = v; };
    callbacks.serverVideoSize = [&](uint32_t w, uint32_t h) { std::lock_guard l(m); serverW = w; serverH = h; };
    callbacks.ended = [&](const std::string& reason) { std::lock_guard l(m); endedReason=reason; };
    session.setCallbacks(callbacks);

    std::string error;
    // The synthetic NALs below exercise depacketization without valid H.264 slice headers.
    const StreamProfile profile{.lossRecovery = LossRecovery::Legacy};
    const bool started = session.start(console, &error, std::chrono::seconds(15), profile);
    check(started, ("the Legacy client connects to a local peer playing the console: " + error).c_str());
    if (!started) return;
    check(!session.stats().repairActive, "Legacy keeps the repair receiver inactive");
    check(!console.offerSdp.empty() && console.offerSdp.find(" RTX/") == std::string::npos &&
          console.offerSdp.find("apt=") == std::string::npos, "Legacy offer carries no RTX");
    check(console.offerSdp.find("profile-level-id=4d001f") != std::string::npos && console.offerSdp.find("profile-level-id=42e01f") != std::string::npos,
          "the offer lists H.264 Main and Constrained Baseline");
    check(console.offerSdp.find("a=candidate") == std::string::npos, "the offer carries no candidates (they go through the ICE exchange)");
    check(session.waitReady(std::chrono::seconds(5)), "the message-channel handshake completes");
    check(console.waitFor([&] { return console.labels.size() == 4; }), "four data channels arrive");
    {
        std::lock_guard l(console.mutex);
        std::vector<std::string> sorted = console.labels;
        std::sort(sorted.begin(), sorted.end());
        check(sorted == std::vector<std::string>{"chat/chatV1", "control/controlV1", "input/1.0", "message/messageV1"}, "channel labels and protocols as the reference client");
    }
    check(console.waitFor([&] { return console.control.size() >= 2; }), "initial control messages arrive");
    {
        std::lock_guard l(console.mutex);
        check(console.control.size() >= 2 &&
              console.control[0].value("message", "") == "authorizationRequest" &&
              console.control[1].value("message", "") == "gamepadChanged" &&
              console.control[1].value("gamepadIndex", -1) == 0 &&
              console.control[1].value("wasAdded", true) == false,
              "control: authorization, then gamepadChanged(0, false) without 0 ms add burst");
    }
    // Verify gamepadChanged(0, true) is delayed (~500 ms), not sent in a 0 ms burst.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    {
        std::lock_guard l(console.mutex);
        const bool earlyAdd = std::any_of(console.control.begin(), console.control.end(), [](const json& c) {
            return c.value("message", "") == "gamepadChanged" && c.value("wasAdded", false);
        });
        check(!earlyAdd, "gamepadChanged(0, true) is not sent during the initial 150 ms window");
    }
    check(console.waitFor([&] {
        return std::any_of(console.control.begin(), console.control.end(), [](const json& c) {
            return c.value("message", "") == "gamepadChanged" && c.value("wasAdded", false);
        });
    }, 2000), "delayed gamepadChanged(0, true) arrives after 500 ms");
    {
        std::lock_guard l(console.mutex);
        size_t addIdx = console.control.size();
        for (size_t i = 0; i < console.control.size(); ++i) {
            if (console.control[i].value("message", "") == "gamepadChanged" && console.control[i].value("wasAdded", false)) {
                addIdx = i;
                break;
            }
        }
        const auto gapMs = addIdx < console.controlTimes.size() && console.controlTimes.size() > 1
            ? std::chrono::duration_cast<std::chrono::milliseconds>(console.controlTimes[addIdx] - console.controlTimes[1]).count()
            : -1;
        check(gapMs >= 400, "gamepadChanged(0, true) follows gamepadChanged(0, false) by ~500 ms");
    }
    check(console.waitFor([&] { return !console.reports.empty(); }), "the input channel receives the client metadata report");
    {
        std::lock_guard l(console.mutex);
        check(!console.reports.empty() && console.reports[0].size() == 15 && console.reports[0][0] == 8 && console.reports[0][14] == 0,
              "first input report advertises no touch points");
    }
    check(console.waitFor([&] {
        for (const auto& packet : console.messages)
            if (packet.value("target", "") == "/streaming/characteristics/dimensionschanged") return true;
        return false;
    }), "the client sends its configuration messages");
    console.message->send(json{{"type", "TransactionStart"}, {"target", "/streaming/touchcontrols/showlayoutv2"},
                               {"id", "touch-layout"}, {"content", "{}"}}.dump());
    check(console.waitFor([&] { return console.cancelledTouchId == "touch-layout"; }),
          "a console touch layout is declined on the message channel");

    GamepadFrame pad;
    pad.buttons = BtnA;
    pad.leftX = 1234;
    session.sendGamepad(pad);
    check(console.waitFor([&] { return console.reports.size() >= 2; }), "a gamepad report arrives");
    {
        std::lock_guard l(console.mutex);
        const auto r = console.reports.empty() ? std::vector<uint8_t>{} : console.reports.back();
        const auto expected = gamepadReport(1, 0, {pad});
        check(r.size() == expected.size() && std::equal(r.begin() + 14, r.end(), expected.begin() + 14) && r[0] == 2, "gamepad report bytes as built");
    }
    session.sendKeyboard({'W', true});
    session.sendMouse({-22, 5, 0, 120, 1, true});
    session.sendKeyboard({'W', false});
    check(console.waitFor([&] { return console.reports.size() >= 5; }), "native keyboard and mouse reports reach the peer");
    {
        std::lock_guard lock(console.mutex);
        if (console.reports.size() >= 5) {
            const auto& down = console.reports[2];
            const auto& mouse = console.reports[3];
            const auto& up = console.reports[4];
            check(down.size() == 18 && down[0] == ReportKeyboard && down[16] == 1 &&
                  mouse.size() == 33 && mouse[0] == ReportMouse && detail::get32(mouse.data() + 15) == uint32_t(-22) &&
                  up.size() == 18 && up[0] == ReportKeyboard && up[16] == 0,
                  "native key edge order and relative motion on WebRTC");
        }
    }

    // Console -> client: a vibration report and the server's video size on the input channel.
    const uint8_t vib[] = {128, 0, 0, 0, 60, 40, 0, 0, 100, 0, 0, 0, 0};
    console.input->send(reinterpret_cast<const std::byte*>(vib), sizeof(vib));
    const uint8_t size[] = {16, 0, 0x38, 0x04, 0, 0, 0x80, 0x07, 0, 0};
    console.input->send(reinterpret_cast<const std::byte*>(size), sizeof(size));

    // Media: wait until the console's tracks are open, then send an IDR access unit larger than one
    // packet (fragmented) and a P frame, and two Opus packets.
    check(console.waitFor([&] { return console.video && console.video->isOpen() && console.audio && console.audio->isOpen(); }), "the console's media tracks open");
    std::vector<std::vector<uint8_t>> sent;
    std::vector<uint8_t> idr;
    for (const auto& part : {nal(0x67, 12, 1), nal(0x68, 4, 2), nal(0x65, 5000, 3)}) idr.insert(idr.end(), part.begin(), part.end());
    const auto p1 = nal(0x41, 800, 4);
    sent.push_back(idr);
    sent.push_back(p1);
    uint32_t ts = 0;
    for (const auto& unit : sent) {
        console.videoConfig->timestamp = ts;
        console.video->sendFrame(reinterpret_cast<const std::byte*>(unit.data()), unit.size(), rtc::FrameInfo(ts));
        ts += 1500;
    }
    // A third frame: the depacketizer emits a frame once the next timestamp starts.
    const auto p2 = nal(0x41, 100, 5);
    console.video->sendFrame(reinterpret_cast<const std::byte*>(p2.data()), p2.size(), rtc::FrameInfo(ts));
    const std::vector<uint8_t> opus1 = {0xFC, 1, 2, 3}, opus2 = {0xFC, 4, 5, 6, 7};
    console.audio->sendFrame(reinterpret_cast<const std::byte*>(opus1.data()), opus1.size(), rtc::FrameInfo(uint32_t(0)));
    console.audio->sendFrame(reinterpret_cast<const std::byte*>(opus2.data()), opus2.size(), rtc::FrameInfo(uint32_t(960)));

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        {
            std::lock_guard l(m);
            if (units.size() >= 2 && opus.size() >= 2 && vibration && serverW) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    {
        std::lock_guard l(m);
        check(units.size() >= 2, "access units arrive");
        check(units.size() >= 2 && units[0] == sent[0], "the fragmented IDR access unit (SPS, PPS, IDR) arrives byte for byte, Annex-B");
        check(units.size() >= 2 && units[1] == sent[1], "the P frame arrives byte for byte");
        check(opus.size() >= 2 && opus[0] == opus1 && opus[1] == opus2, "Opus packets arrive unchanged");
        check(vibration && vibration->leftMotor == 60 && vibration->rightMotor == 40 && vibration->durationMs == 100, "vibration reaches the callback");
        check(serverW == 1920 && serverH == 1080, "server video size reaches the callback");
    }
    session.requestKeyframe();
    check(console.waitFor([&] { for (const auto& c : console.control) if (c.value("message", "") == "videoKeyframeRequested") return true; return false; }), "a keyframe request goes out on the control channel");
    const auto stats = session.stats();
    if (!(stats.videoUnits >= 2 && stats.audioPackets >= 2 && stats.handshakeDone && stats.videoBytes > 5000))
        std::printf("stats: units=%llu audio=%llu handshake=%d bytes=%llu\n", (unsigned long long)stats.videoUnits, (unsigned long long)stats.audioPackets, int(stats.handshakeDone), (unsigned long long)stats.bytesReceived);
    check(stats.videoUnits >= 2 && stats.audioPackets >= 2 && stats.handshakeDone && stats.videoBytes > 5000, "statistics");
    check(stats.videoRtp.received > stats.videoUnits && stats.videoRtp.pendingMissing == 0,
          "native RTP counts fragments separately from depacketized pictures");
    const auto rtpReady = [&](uint64_t packets) {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (std::chrono::steady_clock::now() < limit) {
            if (session.stats().videoRtp.received >= packets) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    const auto sendVideo = [&] {
        ts += 1500;
        console.video->sendFrame(reinterpret_cast<const std::byte*>(p2.data()), p2.size(), rtc::FrameInfo(ts));
    };
    const uint16_t missingSequence = console.videoConfig->sequenceNumber++;
    sendVideo();
    check(rtpReady(stats.videoRtp.received + 1) && session.stats().videoRtp.pendingMissing == 1,
          "one intentionally delayed local video RTP packet appears as a pending gap");
    const uint16_t nextSequence = console.videoConfig->sequenceNumber;
    console.videoConfig->sequenceNumber = missingSequence;
    sendVideo();
    console.videoConfig->sequenceNumber = nextSequence;
    check(rtpReady(stats.videoRtp.received + 2) && session.stats().videoRtp.recoveredReorder == 1 &&
          session.stats().videoRtp.pendingMissing == 0,
          "the late SRTP packet reaches native receive diagnostics and recovers the gap");
    ++console.videoConfig->sequenceNumber;
    for (int count = 0; count < 64; ++count) sendVideo();
    check(rtpReady(stats.videoRtp.received + 66) && session.stats().videoRtp.expiredMissing == 1 &&
          session.stats().videoRtp.pendingMissing == 0,
          "one omitted loopback packet ages into the expired sequence counter");
    // Malformed fields used to throw through the asynchronous callback.
    console.message->send(std::string("{\"type\":null}"));
    console.message->send(std::string("{\"type\":\"Message\",\"target\":null}"));
    session.videoPresented(0xFABCDE12,1000000,1100000,1200000,1300000);
    check(console.waitFor([&]{for(const auto& report:console.reports)if(report.size()==43&&report[0]==ReportMetadata)return true;return false;}),"rendered video feedback is sent even without a gamepad change");
    {
        std::lock_guard lock(console.mutex);
        bool valid=false;
        for(const auto& report:console.reports)if(report.size()==43&&report[0]==ReportMetadata)
            valid=report[14]==1&&detail::get32(report.data()+15)==0xFABCDE12;
        check(valid,"feedback preserves the original RTP key and count");
    }
    const auto encoded=videoFeedbackReport(7,1234,{0xFABCDE12,101,102,103,104});
    check(encoded.size()==43&&detail::get32(encoded.data()+2)==7&&detail::get32(encoded.data()+19)==101&&
          detail::get32(encoded.data()+23)==102&&detail::get32(encoded.data()+27)==103&&
          detail::get32(encoded.data()+31)==104&&detail::get32(encoded.data()+35)==1234&&
          detail::get32(encoded.data()+39)==1234,"frame feedback matches Greenlight's seven-field wire format");
    const auto arrival=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()/100;
    session.videoPresented(42,arrival,arrival,arrival,arrival);
    check(console.waitFor([&]{
        for(const auto& report:console.reports)
            if(report.size()==43&&report[0]==ReportMetadata&&detail::get32(report.data()+15)==42) {
                const auto t=detail::get32(report.data()+19);
                return t==detail::get32(report.data()+23)&&t==detail::get32(report.data()+27)&&t==detail::get32(report.data()+31);
            }
        return false;
    }),"discarded keepalive frame reports arrival for all four timestamps");
    // Exercise real transport shutdown while the caller sends input/keyframe
    console.message->send(json{{"type","TransactionStart"},{"target","/streaming/sessionLifetimeManagement/serverInitiatedDisconnect"},{"id","shutdown-test"},{"content",json{{"reason","KickForServerShutdown"}}.dump()}}.dump());
    for(unsigned i=0;i<100;++i){ {std::lock_guard l(m);if(!endedReason.empty())break;} std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    {std::lock_guard l(m);check(endedReason=="KickForServerShutdown","specific server shutdown reason survives the real message channel");}

    // Exercise real transport shutdown while the caller sends input/keyframe
    // requests. This covers both the isOpen/send race and local close racing
    // callbacks; exceptions escaping any thread terminate this test process.
    std::atomic<bool> stopped=false;
    std::thread sender([&]{while(!stopped){session.sendGamepad(pad);session.requestKeyframe();std::this_thread::sleep_for(std::chrono::milliseconds(1));}});
    console.pc->close();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    session.close();stopped=true;sender.join();
    session.sendGamepad(pad);session.requestKeyframe();session.close();
    check(!session.ready(), "remote/local close with active sends is contained and clears readiness");
}

void videoPreferenceTests(unsigned width, unsigned height, bool explicitRequest) {
    FakeConsole console;
    WebRtcSession session;
    session.setBindAddress("127.0.0.1");
    if (height != 1080 || explicitRequest) session.preferVideoSize(width, height, explicitRequest);
    std::string error;
    const bool connected = session.start(console, &error, std::chrono::seconds(15)) &&
                           session.waitReady(std::chrono::seconds(5));
    check(connected, ("video preference connects to local peer: " + error).c_str());
    if (!connected) return;
    const auto* dimensionsTarget = "/streaming/characteristics/dimensionschanged";
    const size_t controlCount = explicitRequest ? 4 : 2;
    const auto isDimensions = [dimensionsTarget](const json& packet) {
        return packet.value("target", "") == dimensionsTarget;
    };
    check(console.waitFor([&] {
        return console.control.size() >= controlCount &&
               std::any_of(console.messages.begin(), console.messages.end(), isDimensions);
    }), "local console receives the expected setup messages");
    {
        std::lock_guard lock(console.mutex);
        const auto dimensions = std::find_if(console.messages.begin(), console.messages.end(), isDimensions);
        check(dimensions != console.messages.end() &&
              json::parse(dimensions->at("content").get<std::string>()) ==
                json{{"horizontal", width}, {"vertical", height}, {"preferredWidth", width}, {"preferredHeight", height},
                     {"safeAreaLeft", 0}, {"safeAreaTop", 0}, {"safeAreaRight", width}, {"safeAreaBottom", height},
                     {"supportsCustomResolution", true}},
              "console receives matching display, preference and safe-area dimensions");
        size_t immediateControlCount = 0;
        for (const auto& c : console.control) {
            if (c.value("message", "") == "gamepadChanged" && c.value("wasAdded", false)) continue;
            ++immediateControlCount;
        }
        check(immediateControlCount == controlCount, "only explicit preferences add control messages");
        if (explicitRequest) {
            const json extent = {{"width", width}, {"height", height}};
            check(console.control.size() >= 4 &&
                  console.control[2] == json{{"message", "VideoPreference"}, {"type", "VideoPreference"},
                      {"resolution", extent}, {"dimensions", extent}, {"maxFPS", 60}} &&
                  console.control[3] == json{{"message", "userRequestedResolutionUpdate"},
                      {"resolutionAlias", std::to_string(height)}},
                  "both explicit resolution messages match the requested stream profile");
        }
    }
    session.close();
}

void gamepadResyncTests() {
    FakeConsole console;
    WebRtcSession session;
    session.setBindAddress("127.0.0.1");
    std::string error;
    const bool connected = session.start(console, &error, std::chrono::seconds(15)) &&
                           session.waitReady(std::chrono::seconds(5));
    check(connected, ("gamepad resync connects to local peer: " + error).c_str());
    if (!connected) return;

    const auto countPad = [&](bool added) {
        size_t n = 0;
        for (const auto& c : console.control) {
            if (c.value("message", "") == "gamepadChanged" && c.value("gamepadIndex", -1) == 0 &&
                c.value("wasAdded", !added) == added) ++n;
        }
        return n;
    };

    // Wait for initial handshake delayed add to complete.
    check(console.waitFor([&] { return countPad(false) == 1 && countPad(true) == 1; }, 2000),
          "initial handshake completes 1 remove + 1 delayed add");

    // First resync: immediately emits remove(0), delays add(0).
    check(session.resyncGamepad(), "resyncGamepad succeeds while session is ready");
    check(console.waitFor([&] { return countPad(false) == 2; }, 1000),
          "first resync immediately sends gamepadChanged(0, false)");
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    {
        std::lock_guard lock(console.mutex);
        check(countPad(true) == 1, "first resync does not emit gamepadChanged(0, true) early");
    }

    // Second resync while first is pending: emits another remove(0) and resets the 500 ms timer.
    const auto secondResyncAt = std::chrono::steady_clock::now();
    check(session.resyncGamepad(), "repeated resyncGamepad succeeds and resets pending timer");
    check(console.waitFor([&] { return countPad(false) == 3; }, 1000),
          "repeated resync immediately sends another gamepadChanged(0, false)");
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    {
        std::lock_guard lock(console.mutex);
        check(countPad(true) == 1, "repeated resync cancels the first 500 ms deadline");
    }
    check(console.waitFor([&] { return countPad(true) == 2; }, 2000),
          "resync eventually sends exactly one gamepadChanged(0, true) after the reset delay");
    {
        std::lock_guard lock(console.mutex);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            console.controlTimes.back() - secondResyncAt).count();
        check(elapsedMs >= 400 && countPad(true) == 2,
              "final gamepadChanged(0, true) fires ~500 ms after the last resyncGamepad call");
    }

    session.close();
    check(!session.resyncGamepad(), "resyncGamepad returns false after session close");
}

void controlVideoFeedbackTests() {
    FakeConsole console;
    std::atomic<unsigned> payloadCallbacks{0};
    WebRtcSession session;
    session.setBindAddress("127.0.0.1");
    session.preferVideoSize(1280, 720);
    WebRtcCallbacks callbacks;
    callbacks.video = [&](std::vector<uint8_t>&&, uint32_t, int64_t) { ++payloadCallbacks; };
    callbacks.videoKeepalive = [&](uint32_t rtp, int64_t arrival) {
        session.videoPresented(rtp, arrival, arrival, arrival, arrival);
    };
    session.setCallbacks(std::move(callbacks));
    const StreamProfile profile{.lossRecovery = LossRecovery::Repair};
    std::string error;
    const bool connected = session.start(console, &error, std::chrono::seconds(15), profile) &&
                           session.waitReady(std::chrono::seconds(5));
    check(connected, ("controller-only media feedback connects with Repair selected: " + error).c_str());
    if (!connected) return;
    check(!session.stats().repairActive, "controller-only session uses the stock receiver");
    check(!console.offerSdp.empty() && console.offerSdp.find(" RTX/") == std::string::npos &&
          console.offerSdp.find("apt=") == std::string::npos, "controller-only offer carries no RTX");
    const bool videoReady = console.waitFor([&] { return console.video && console.video->isOpen(); });
    check(videoReady, "controller-only session keeps a video track");
    if (!videoReady) return;

    uint32_t timestamp = 1500;
    for (const auto& unit : {nal(0x65, 5000, 9), nal(0x41, 800, 10), nal(0x41, 100, 11)}) {
        console.videoConfig->timestamp = timestamp;
        console.video->sendFrame(reinterpret_cast<const std::byte*>(unit.data()), unit.size(), rtc::FrameInfo(timestamp));
        timestamp += 1500;
    }
    check(console.waitFor([&] {
        bool first = false, second = false;
        for (const auto& report : console.reports) {
            if (report.size() != 43 || report[0] != ReportMetadata || report[14] != 1) continue;
            const auto time = detail::get32(report.data() + 19);
            if (time != detail::get32(report.data() + 23) || time != detail::get32(report.data() + 27) ||
                time != detail::get32(report.data() + 31)) continue;
            const auto rtp = detail::get32(report.data() + 15);
            first |= rtp == 1500;
            second |= rtp == 3000;
        }
        return first && second;
    }), "fragmented and single-packet keepalive frames acknowledge original RTP timestamps");
    const auto counters = session.stats();
    check(counters.videoRtp.received > counters.videoUnits && counters.videoUnits >= 2 && counters.videoBytes >= 5810,
          "controller-only tracks maintain both RTP and depacketized frame and byte counts");
    session.close();
    check(payloadCallbacks.load() == 0, "controller-only timing bypasses the video payload callback");
}

std::vector<uint8_t> repairIdrAccessUnit() {
    // The same sps(), pps(false) and slice(0) NALs as in rx/ReceiverTests.cpp.
    return {0, 0, 0, 1, 0x67, 0x42, 0xc0, 0x1e, 0xda, 0x11, 0x44,
            0, 0, 0, 1, 0x68, 0xce, 0x3c, 0x80,
            0, 0, 0, 1, 0x65, 0x88, 0x84, 0x00, 0x00, 0x03, 0x01, 0x56, 0xaa};
}

void repairVideoDeliveryTests() {
    FakeConsole console;
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> pictures;
    WebRtcSession session;
    session.setBindAddress("127.0.0.1");
    WebRtcCallbacks callbacks;
    callbacks.video = [&](std::vector<uint8_t>&& unit, uint32_t timestamp, int64_t) {
        std::lock_guard lock(console.mutex);
        pictures.emplace_back(timestamp, std::move(unit));
        console.cv.notify_all();
    };
    session.setCallbacks(std::move(callbacks));

    std::string error;
    const bool connected = session.start(console, &error, std::chrono::seconds(15), StreamProfile{});
    check(connected, ("default Repair session connects for video delivery: " + error).c_str());
    if (!connected) return;
    check(console.offerSdp.find(" RTX/90000") != std::string::npos && console.offerSdp.find("apt=102") != std::string::npos,
          "the repair offer carries RTX for the H.264 payloads");
    const bool videoReady = console.waitFor([&] { return console.video && console.video->isOpen(); });
    check(videoReady, "the Repair session's video track opens");
    if (!videoReady) return;

    const auto idr = repairIdrAccessUnit();
    const uint32_t timestamp = 1500;
    console.videoConfig->timestamp = timestamp;
    console.video->sendFrame(reinterpret_cast<const std::byte*>(idr.data()), idr.size(), rtc::FrameInfo(timestamp));

    console.waitFor([&] { return !pictures.empty(); });
    check(session.stats().repairActive, "the repair receiver is active during video delivery");
    session.close();
    check(session.stats().repairBudgetMs == 100, "Repair reports a 100 ms budget after close");
    check(pictures.size() == 1 && pictures.front().first == timestamp,
          "Repair delivers one picture with the sent RTP timestamp");
    check(pictures.size() == 1 && pictures.front().second == idr,
          "Repair delivers the SPS, PPS and IDR slice in order, byte for byte in Annex-B");
}

} // namespace

int main(int argc, char** argv) {
    {
        VideoDecodeRecovery recovery;
        check(recovery.failed(true)==VideoDecodeRecoveryAction::ResetHistory,
              "one decode error resets references without replacing hardware");
        recovery.picture();
        check(recovery.failed(true)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(true)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(true)==VideoDecodeRecoveryAction::ReopenHardware,
              "three consecutive hard errors permit one hardware reopen");
        recovery.picture();
        check(recovery.failed(true)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(true)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(true)==VideoDecodeRecoveryAction::UseSoftware,
              "a recovered picture does not refill the hardware reopen budget");
        check(recovery.failed(false)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(false)==VideoDecodeRecoveryAction::ResetHistory&&
              recovery.failed(false)==VideoDecodeRecoveryAction::Stop,
              "persistent failure after software fallback ends explicitly");
        const auto start = std::chrono::steady_clock::time_point{};
        check(!recovery.keyframeWaitExpired(start) && !recovery.keyframeWaitExpired(start + std::chrono::milliseconds(7999)) &&
              recovery.keyframeWaitExpired(start + std::chrono::seconds(8)),
              "a continuous run of unusable input gets one bounded recovery interval");
        recovery.picture();
        check(!recovery.keyframeWaitExpired(start + std::chrono::seconds(9)) &&
              recovery.keyframeWaitExpired(start + std::chrono::seconds(17)),
              "a valid picture starts a fresh wait interval without refilling the hardware retry budget");
        struct Unit { unsigned id; bool inputLoss=false; };
        std::deque<Unit> queue;
        for(unsigned i=0;i<8;++i)queue.push_back({i});
        check(trimVideoInputs(queue,8)==1&&queue.size()==7&&queue.front().id==1&&queue.front().inputLoss,
              "dropped compressed AU marks the first survivor for reference reset");
        queue.push_back({8});
        check(trimVideoInputs(queue,8)==1&&queue.front().id==2&&queue.front().inputLoss,
              "repeated queue overflow propagates the lost-chain boundary");
        queue.pop_front();
        check(trimVideoInputs(queue,8)==0&&!queue.front().inputLoss,
              "continuous queued units do not invent extra resets");
    }
    check(reconnectableDisconnect("KickForServerShutdown"), "server service restart is recoverable");
    check(reconnectableDisconnect("connection lost"), "transport loss is recoverable");
    check(!reconnectableDisconnect("KickForStreamingClientDisconnect") && !reconnectableDisconnect("unknown server disconnect"), "unknown kicks and takeover are not retried");
    ReconnectBudget budget;
    check(budget.take() && budget.take() && budget.take() && !budget.take(), "retry budget stops at three");
    budget.decoded(1);budget.decoded(10000001);budget.disconnected();budget.decoded(400000000);
    check(!budget.take(), "a brief return or a gap cannot refill retries");
    for(int64_t t=400000000;t<=710000000;t+=5000000)budget.decoded(t);
    check(budget.take() && budget.attempts()==1, "30 seconds of continuous decoded progress refills retries");
    // --live-device-code: asks Microsoft for a sign-in code with the client id the product uses (no account
    // is involved, nothing is signed in). Confirms the first step of the real service still answers.
    if (argc > 1 && std::string(argv[1]) == "--live-device-code") {
        const auto dir = std::filesystem::temp_directory_path() / "veyra-xbox-live-check";
        Account account(makeWinHttpTransport(), dir / "unused.bin");
        try {
            const DeviceCode code = account.beginSignIn();
            std::printf("device code issued: user code %zu characters, verification %s, expires in %d s, interval %d s\n",
                        code.userCode.size(), code.verificationUri.c_str(), code.expiresInSeconds, code.intervalSeconds);
            return code.userCode.empty() ? 1 : 0;
        } catch (const ServiceError& e) {
            std::printf("service error %d: %s\n", e.status, e.body.substr(0, 300).c_str());
        } catch (const std::exception& e) {
            std::printf("error: %s\n", e.what());
        }
        return 1;
    }
    protocolTests();
    apiTests();
    iceEnvelopeTests();
    profileTests();
    resilienceTests();
    accountTests();
    videoRtpWindowTests();
    videoNackAcceptedTests();
    webrtcTests();
    gamepadResyncTests();
    videoPreferenceTests(1920, 1080, false); // Auto
    videoPreferenceTests(1920, 1080, true);
    videoPreferenceTests(2560, 1440, true);
    videoPreferenceTests(1280, 720, false);  // Controller-only
    controlVideoFeedbackTests();
    repairVideoDeliveryTests();
    std::printf("xbox tests: %d checks, %d failures\n", g_checks, g_failures);
    rtc::Cleanup();
    return g_failures == 0 ? 0 : 1;
}
