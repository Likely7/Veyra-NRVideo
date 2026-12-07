// SPDX-License-Identifier: GPL-3.0-only
// veyra_frame_analysis_tests <empty directory>
// A synthetic performance diagnostic package with four hits of known cause and two known
// environment problems; the analyzer has to name each of them.
#include "veyra/diagnostics/FrameAnalysis.h"
#include "../../src/diagnostics/MiniJson.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace analysis = veyra::diagnostics::analysis;
namespace json = veyra::diagnostics::json;

namespace {
constexpr int64_t H0 = 1000000000000;   // host ticks (100 ns)
constexpr int64_t U0 = 1795800000000;   // started_utc_ms
constexpr int64_t Frame = 166667;       // 60 fps

std::string read(const fs::path& p) { std::ifstream in(p, std::ios::binary); std::stringstream s; s << in.rdbuf(); return s.str(); }

struct Row {
    std::string event, frameKind, stage;
    int64_t host = 0, process = 0, ready = 0, begin = 0, end = 0, arrival = 0, call = 0, pts = 0;
    uint64_t revision = 1, source = 0;
    uint32_t detail = 0, count = 1;
    double ms = 0;
    uint64_t gpuBegin = 0, gpuEnd = 0, gpuFrequency = 0;
};
std::string row(const Row& r) {
    char b[700];
    std::snprintf(b, sizeof(b), "%s,%lld,1,%llu,1,%llu,%llu,0,%lld,%u,%u,%.3f,0,%lld,%lld,%lld,%lld,0,0,1,0,0,0,0,0,0,0,0,0,0,%s,%s,%lld,0,0,0,%llu,%llu,%llu,%lld\n",
                  r.event.c_str(), (long long)r.host, (unsigned long long)r.revision, (unsigned long long)r.source, (unsigned long long)r.source,
                  (long long)r.pts, r.detail, r.count, r.ms, (long long)r.process, (long long)r.ready, (long long)r.begin, (long long)r.end,
                  r.frameKind.c_str(), r.stage.c_str(), (long long)r.arrival, (unsigned long long)r.gpuBegin, (unsigned long long)r.gpuEnd,
                  (unsigned long long)r.gpuFrequency, (long long)r.call);
    return b;
}

// A 30 fps file whose timestamps hold every 100th sample for 54.8 ms (a variable
// frame rate recording), with GPU stamps on a 1 GHz clock and GPU/host clock pairs.
void writeVfrPackage(const fs::path& dir, bool mixedPresentIntervals = false) {
    fs::create_directories(dir / "raw");
    constexpr uint64_t G0 = 5000000000000;   // GPU ticks (1 ns) at H0
    const auto gpuAt = [&](int64_t host) { return G0 + uint64_t(host - H0) * 100; };
    std::vector<Row> rows;
    int64_t pts = 0, present = 0;
    const int frames = 1200;
    for (int i = 0; i < frames; ++i) {
        if (i != 0) {
            pts += mixedPresentIntervals ? 100000 : (i % 100 == 0 ? 548000 : 333667);
            present += mixedPresentIntervals ? (i == 600 ? 350000 : (i % 5 % 2 == 0 ? 58000 : 134000)) : 0;
        }
        const int64_t t = H0 + 2000000 + (mixedPresentIntervals ? present : pts);
        const uint64_t source = uint64_t(i + 1);
        Row s; s.event = "Source"; s.stage = "File"; s.source = source; s.pts = pts + 1; s.process = t - 80000; s.host = s.process; s.ms = 0.2;
        rows.push_back(s);
        Row g; g.event = "Gpu"; g.stage = "Color"; g.source = source; g.host = t - 30000; g.ms = 2.0;
        g.gpuBegin = gpuAt(s.process + 2000); g.gpuEnd = g.gpuBegin + 2000000; g.gpuFrequency = 1000000000;
        rows.push_back(g);
        Row p; p.event = "Present"; p.frameKind = mixedPresentIntervals && i % 2 == 0 ? "generated" : "real"; p.source = source;
        p.begin = t; p.end = t + 5000; p.call = t + 2000; p.host = p.end; p.ready = t - 30000; p.process = s.process; p.ms = 0.5;
        Row blit; blit.event = "Gpu"; blit.stage = "Blit"; blit.source = source; blit.host = p.end + 1000; blit.ms = 0.2;
        blit.gpuBegin = gpuAt(p.call + 3000); blit.gpuEnd = gpuAt(p.call + 5000); blit.gpuFrequency = 1000000000;
        rows.push_back(blit);
        rows.push_back(p);
        if (i % 30 == 0) {
            Row clock; clock.event = "GpuClock"; clock.stage = "present"; clock.host = t + 100;
            clock.gpuBegin = gpuAt(clock.host); clock.gpuEnd = clock.gpuBegin; clock.gpuFrequency = 1000000000;
            rows.push_back(clock);
        }
    }
    const int64_t end = H0 + 2000000 + (mixedPresentIntervals ? present : pts) + 1000000;
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.host < b.host; });
    std::ofstream trace(dir / "raw" / "trace.csv", std::ios::binary);
    trace << "# schema=veyra-frame-trace/1\n# pid=1\n# host_ticks_per_second=10000000\n# started_host=" << H0 << "\n# ended_host=" << end
          << "\n# requested_ms=60000\n# termination=shutdown\n# recorded=" << rows.size() << "\n# dropped=0\n# capacity=200000000\n# started_utc_ms=" << U0
          << "\n# writer=veyra-diagnostic-stream/2\n# finalized=1\n"
             "event,host,session,revision,epoch,source,batch,fence,pts,detail,count,ms,decodedHost,processHost,readyHost,presentBeginHost,"
             "presentEndHost,entryDeviationMs,returnDeviationMs,queueDepth,mediaDeviationValid,providerInstance,providerCycle,preparationCycle,"
             "providerCallerRva,providerScheduleBeginHost,providerFenceSampled,providerFenceBefore,providerFenceAtDeadline,providerFenceTarget,"
             "frameKind,stage,arrivalHost,deadlineHost,sourceA,sourceAHost,gpuBegin,gpuEnd,gpuFrequency,presentCallHost\n";
    for (const auto& r : rows) trace << row(r);
    trace << "# complete=1\n";
    std::ofstream(dir / "raw" / "telemetry.csv", std::ios::binary) << "host,utc_ms,cpu_total,cpu_veyra,gpu_busy_max\n";
    std::ofstream log(dir / "raw" / "veyra-log.txt", std::ios::binary);
    // started_utc_ms U0 is 2026-11-27T17:20:00Z.
    log << "2026-11-27T17:20:01.000Z t=1 [INFO ] [qml-window] region probe=normal visible=true regionType=3 regionBoxType=3\n"
           "2026-11-27T17:20:02.000Z t=1 [INFO ] [gpu-priority] requested=5 automatic=true actual=4\n"
           "2026-11-27T17:20:03.000Z t=1 [INFO ] [gpu-priority] requested=5 automatic=true actual=5\n"
           "2026-11-27T17:20:30.000Z t=1 [INFO ] [qml-window] region probe=normal visible=true regionType=0 regionBoxType=0\n";
    std::ofstream(dir / "raw" / "snapshot.json", std::ios::binary)
        << "{\"schema\":\"veyra-diagnostic-snapshot/1\",\"system\":{\"modules\":{\"flagged\":[]},\"processes\":{\"flagged\":[]},"
           "\"power\":{\"acLine\":\"online\"}},\"veyra\":{\"version\":\"C\"},\"interface\":{}}";
    std::ofstream(dir / "raw" / "events.json", std::ios::binary) << "{\"events\":[],\"trace\":{\"startedUtcMs\":" << U0 << "}}";
}

void writePackage(const fs::path& dir, bool smoothMotion) {
    fs::create_directories(dir / "raw");
    std::vector<Row> rows;
    int64_t shift = 0;
    const int frames = 1200;
    for (int i = 0; i < frames; ++i) {
        int64_t extraGpu = 0;
        int64_t blockPrevious = 0;
        if (i == 300) { shift += 400000; extraGpu = 400000; }        // GPU stall 40 ms
        if (i == 600) { shift += 350000; blockPrevious = 350000; }   // previous Present blocked 35 ms
        if (i == 900) shift += 500000;                                 // input gap 50 ms
        if (i == 1050) {                                                // reset 80 ms
            shift += 800000;
            Row reset; reset.event = "Reset"; reset.host = H0 + int64_t(i) * Frame + shift - 300000; reset.detail = 9; reset.ms = 80;
            rows.push_back(reset);
        }
        const int64_t t = H0 + int64_t(i) * Frame + shift;
        const bool real = i % 2 == 0;
        const uint64_t source = uint64_t(i / 2 + 1);
        Row p;
        p.event = "Present"; p.frameKind = real ? "real" : "generated"; p.source = source;
        p.revision = i >= 1050 ? 2 : 1;
        p.begin = t; p.end = t + 5000; p.call = t + 2000; p.host = p.end;
        p.ready = t - 30000;
        p.process = i == 600 ? t - 350000 - 80000 : t - 80000 - extraGpu;
        if (i == 600) p.ready = t - 350000 - 30000;
        p.arrival = p.process - 10000;
        p.ms = 0.5;
        if (i == 600 && !rows.empty()) {
            // The previous Present call took 35 ms.
            for (auto it = rows.rbegin(); it != rows.rend(); ++it) if (it->event == "Present") { it->end += blockPrevious; it->host = it->end; break; }
        }
        if (real) {
            Row s; s.event = "Source"; s.frameKind = "real"; s.stage = "CaptureCard"; s.source = source;
            s.arrival = p.arrival; s.host = s.arrival + 20000; s.pts = s.arrival - H0; s.ms = 1.2;
            s.revision = p.revision;
            rows.push_back(s);
            Row g; g.event = "Gpu"; g.stage = "Fg1"; g.source = source; g.host = p.ready + 1000; g.ms = 4.0 + double(extraGpu) / 10000.0;
            g.revision = p.revision;
            rows.push_back(g);
            Row blit = g; blit.stage = "Blit"; blit.ms = 0.2;
            rows.push_back(blit);
        }
        rows.push_back(p);
    }
    Row mark; mark.event = "Mark"; mark.stage = "User"; mark.detail = 1; mark.host = H0 + 302 * Frame + 400000;
    rows.push_back(mark);
    const int64_t end = H0 + int64_t(frames) * Frame + shift;
    std::ofstream trace(dir / "raw" / "trace.csv", std::ios::binary);
    trace << "# schema=veyra-frame-trace/1\n# pid=1\n# host_ticks_per_second=10000000\n# started_host=" << H0 << "\n# ended_host=" << end
          << "\n# requested_ms=60000\n# termination=shutdown\n# recorded=" << rows.size() << "\n# dropped=0\n# capacity=200000000\n# started_utc_ms=" << U0
          << "\n# writer=veyra-diagnostic-stream/2\n# finalized=1\n"
             "event,host,session,revision,epoch,source,batch,fence,pts,detail,count,ms,decodedHost,processHost,readyHost,presentBeginHost,"
             "presentEndHost,entryDeviationMs,returnDeviationMs,queueDepth,mediaDeviationValid,providerInstance,providerCycle,preparationCycle,"
             "providerCallerRva,providerScheduleBeginHost,providerFenceSampled,providerFenceBefore,providerFenceAtDeadline,providerFenceTarget,"
             "frameKind,stage,arrivalHost,deadlineHost,sourceA,sourceAHost,gpuBegin,gpuEnd,gpuFrequency,presentCallHost\n";
    for (const auto& r : rows) trace << row(r);
    trace << "# complete=1\n";
    std::ofstream telemetry(dir / "raw" / "telemetry.csv", std::ios::binary);
    telemetry << "host,utc_ms,cpu_total,cpu_veyra,gpu_busy_max,gpu_veyra_max,gpu_others_max,gpu_top_other_util,gpu_top_other_name,ui_gap_ms\n";
    for (int s = 1; s <= 22; ++s)
        telemetry << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",30,4,90,30,60,60,Game.exe,250\n";
    std::ofstream log(dir / "raw" / "veyra-log.txt", std::ios::binary);
    for (int s = 1; s <= 20; ++s) {
        char line[400];
        std::snprintf(line, sizeof(line),
                      "2026-11-27T10:00:%02d.000Z t=1 [INFO ] [display-latency] presentToScanoutP50Ms=8.000 presentToScanoutP95Ms=9.000 "
                      "presentToScanoutMaxMs=10.000 samples=60 replacedAtLeast=0 compositionMode=2 refreshHz=60.000 vrrCapable=true vrrActive=false (legend)\n", s);
        log << line;
        std::snprintf(line, sizeof(line), "2026-11-27T10:00:%02d.100Z t=1 [INFO ] [display-stats] refreshHz=60.000 presentCalls=60 dxgiPresentCount=%d refreshes=60\n",
                      s, smoothMotion ? 120 : 60);
        log << line;
        if (s % 10 == 0) {
            std::snprintf(line, sizeof(line), "2026-11-27T10:00:%02d.200Z t=1 [INFO ] [player-timing] vramMiB=900 budgetMiB=11000 revision=1 "
                          "graphSubmitP95Ms=1.200 gpuNrP95Ms=%.3f gpuFgBatchP95Ms=3.100 presentP95Ms=0.900\n", s, 4.0 + s / 10.0);
            log << line;
        }
    }
    std::ofstream snapshot(dir / "raw" / "snapshot.json", std::ios::binary);
    snapshot << "{\"schema\":\"veyra-diagnostic-snapshot/1\",\"system\":{\"modules\":{\"flagged\":["
             << (smoothMotion ? "{\"module\":\"NvPresent64.dll\",\"product\":\"NVIDIA Smooth Motion\"}" : "")
             << "]},\"processes\":{\"flagged\":[]},\"power\":{\"acLine\":\"online\"},\"gpus\":[{\"name\":\"Test GPU\",\"driver\":\"1.2.3.4\"}],"
                "\"displays\":[],\"os\":{\"product\":\"Windows\",\"build\":\"26200.1\"},\"graphics\":{\"hagsEnabled\":true}},"
                "\"veyra\":{\"version\":\"" << (smoothMotion ? "A" : "B") << "\",\"preferences\":{\"fgQuality\":" << (smoothMotion ? 1 : 2) << "}},"
                "\"interface\":{\"variableRefresh\":false,\"fgMultiplier\":2}}";
    std::ofstream events(dir / "raw" / "events.json", std::ios::binary);
    events << "{\"events\":[{\"type\":\"setting\",\"name\":\"fgQuality\",\"previous\":1,\"value\":2,\"host\":" << (H0 + 120000000)
           << "}],\"trace\":{\"startedUtcMs\":" << U0 << "}}";
}

void writeScanoutPackage(const fs::path& dir, int seconds, const std::string& telemetryBody, const std::string& interfaceJson,
                         const std::string& logBody = "") {
    fs::create_directories(dir / "raw");
    const int frames = seconds * 60;
    std::vector<Row> rows;
    rows.reserve(size_t(frames));
    for (int i = 0; i < frames; ++i) {
        const int64_t t = H0 + int64_t(i) * Frame;
        Row p;
        p.event = "Present"; p.frameKind = (i % 2 == 0) ? "real" : "generated"; p.source = uint64_t(i / 2 + 1);
        p.revision = 1;
        p.begin = t; p.end = t + 4000; p.call = t + 2000; p.host = p.end;
        p.ready = t - 25000; p.process = t - 60000; p.arrival = t - 70000; p.ms = 0.4;
        rows.push_back(p);
    }
    const int64_t end = H0 + int64_t(frames) * Frame;
    std::ofstream trace(dir / "raw" / "trace.csv", std::ios::binary);
    trace << "# schema=veyra-frame-trace/1\n# pid=1\n# host_ticks_per_second=10000000\n# started_host=" << H0 << "\n# ended_host=" << end
          << "\n# requested_ms=" << (seconds * 1000) << "\n# termination=duration\n# recorded=" << rows.size() << "\n# dropped=0\n# capacity=200000000\n# started_utc_ms=" << U0
          << "\n# writer=veyra-diagnostic-stream/2\n# finalized=1\n"
             "event,host,session,revision,epoch,source,batch,fence,pts,detail,count,ms,decodedHost,processHost,readyHost,presentBeginHost,"
             "presentEndHost,entryDeviationMs,returnDeviationMs,queueDepth,mediaDeviationValid,providerInstance,providerCycle,preparationCycle,"
             "providerCallerRva,providerScheduleBeginHost,providerFenceSampled,providerFenceBefore,providerFenceAtDeadline,providerFenceTarget,"
             "frameKind,stage,arrivalHost,deadlineHost,sourceA,sourceAHost,gpuBegin,gpuEnd,gpuFrequency,presentCallHost\n";
    for (const auto& r : rows) trace << row(r);
    trace << "# complete=1\n";
    std::ofstream(dir / "raw" / "telemetry.csv", std::ios::binary) << telemetryBody;
    if (!logBody.empty()) std::ofstream(dir / "raw" / "veyra-log.txt", std::ios::binary) << logBody;
    std::ofstream(dir / "raw" / "snapshot.json", std::ios::binary)
        << "{\"schema\":\"veyra-diagnostic-snapshot/1\",\"system\":{\"modules\":{\"flagged\":[]},\"processes\":{\"flagged\":[]},"
           "\"power\":{\"acLine\":\"online\"},\"displays\":[{\"monitor\":\"Panel60\",\"width\":3840,\"height\":2160,\"refreshHz\":60.0,\"primary\":true}]},"
           "\"veyra\":{\"version\":\"2.2.4\"},\"interface\":" << interfaceJson << "}";
    std::ofstream(dir / "raw" / "events.json", std::ios::binary) << "{\"events\":[],\"trace\":{\"startedUtcMs\":" << U0 << "}}";
}

bool check(bool ok, const char* what) {
    std::cout << (ok ? "PASS " : "FAIL ") << what << "\n";
    return ok;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const fs::path root = fs::absolute(argv[1]);
    if (fs::exists(root / "a")) { std::cerr << "use a fresh directory\n"; return 2; }
    writePackage(root / "a", true);
    writePackage(root / "b", false);
    bool passed = true;
    std::string error;
    analysis::Options options;
    passed &= check(analysis::analyze(root / "a", root / "a", options, error) == 0, "analyze package");
    if (!error.empty()) std::cout << "  " << error << "\n";
    json::Value report;
    try { report = json::parse(read(root / "a" / "report.json")); } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; return 1; }
    const double fps = report["summary"]["averageFps"].number();
    passed &= check(fps > 55 && fps < 61, "average fps near 60");
    std::set<std::string> causes, stages;
    for (const auto& e : report["events"].array()) { causes.insert(e["cause"].string()); if (e["stage"].isString()) stages.insert(e["stage"].string()); }
    for (const char* cause : {"gpu", "present", "input", "reset"})
        passed &= check(causes.count(cause) == 1, (std::string("hitch attributed: ") + cause).c_str());
    passed &= check(stages.count("Fg1") == 1, "GPU hitch names stage Fg1");
    std::set<std::string> ids;
    for (const auto& f : report["findings"].array()) ids.insert(f["id"].string());
    passed &= check(ids.count("R1") == 1, "R1 Smooth Motion");
    passed &= check(ids.count("R10") == 1, "R10 other process on the GPU");
    passed &= check(ids.count("R3") == 0, "R3 not raised at 8 ms scanout");
    passed &= check(report["marks"].array().size() == 1 && report["marks"].array()[0]["cause"].string() == "gpu", "mark tied to the GPU hitch");
    passed &= check(report["settingsChanges"].array().size() == 1, "settings change listed");
    passed &= check(report["display"]["dxgiPresentsPerSecond"]["p50"].number() == 120, "display stats from the log");
    const std::string frames = read(root / "a" / "frames.csv");
    const auto lines = size_t(std::count(frames.begin(), frames.end(), '\n'));
    passed &= check(lines == 1201, "frames.csv has every present");
    passed &= check(read(root / "a" / "report.html").find("window.R={") != std::string::npos, "report.html embeds the report");
    passed &= check(read(root / "a" / "SUMMARY.md").find("Smooth Motion") != std::string::npos, "SUMMARY.md names the finding");
    // Log-only analysis (versions without the recorder).
    fs::create_directories(root / "log");
    passed &= check(analysis::analyze(root / "a" / "raw" / "veyra-log.txt", root / "log", options, error) == 0, "log-only analysis");
    try {
        const auto logOnly = json::parse(read(root / "log" / "report.json"));
        bool g3 = false;
        for (const auto& f : logOnly["findings"].array()) g3 |= f["id"].string() == "G3";
        const auto& nr = logOnly["output"]["playerTimingP95Ms"]["gpuNrP95Ms"];
        passed &= check(logOnly["summary"]["logOnly"].boolean() && g3 && nr["n"].number() == 2 && nr["max"].number() > 5.9,
                        "log-only report: G3 and per-stage P95 from player-timing");
    } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    // A recording with no playback names that instead of reporting zeros.
    {
        const fs::path empty = root / "empty";
        fs::create_directories(empty / "raw");
        std::ofstream(empty / "raw" / "trace.csv", std::ios::binary)
            << "# schema=veyra-frame-trace/1\n# pid=1\n# host_ticks_per_second=10000000\n# started_host=" << H0 << "\n# ended_host=" << (H0 + 300000000)
            << "\n# requested_ms=30000\n# termination=duration\n# recorded=0\n# dropped=0\n# capacity=200000000\n# started_utc_ms=" << U0
            << "\n# writer=veyra-diagnostic-stream/2\n# finalized=1\nevent,host,session,revision,epoch,source,batch,pts,detail,count,ms\n# complete=1\n";
        passed &= check(analysis::analyze(empty, empty, options, error) == 0, "empty recording analysed");
        const auto report = json::parse(read(empty / "report.json"));
        passed &= check(report["summary"]["noFrames"].boolean() && !report["findings"].array().empty() &&
                        report["findings"].array()[0]["id"].string() == "G4", "empty recording: G4 first");
    }
    // Comparison.
    passed &= check(analysis::analyze(root / "b", root / "b", options, error) == 0, "analyze second package");
    passed &= check(analysis::compare(root / "a", root / "b", root / "cmp", options, error) == 0, "compare");
    try {
        const auto cmp = json::parse(read(root / "cmp" / "compare.json"));
        bool version = false, pref = false;
        for (const auto& d : cmp["environmentDifferences"].array()) version |= d["name"].string() == "veyraVersion";
        for (const auto& d : cmp["preferenceDifferences"].array()) pref |= d["name"].string() == "fgQuality";
        passed &= check(version && pref && !cmp["metrics"].array().empty(), "compare lists version and setting differences");
    } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    // Variable frame rate file + GPU clock pairs (2026-11-30).
    writeVfrPackage(root / "vfr");
    passed &= check(analysis::analyze(root / "vfr", root / "vfr", options, error) == 0, "analyze VFR package");
    try {
        const auto report = json::parse(read(root / "vfr" / "report.json"));
        std::set<std::string> ids;
        for (const auto& f : report["findings"].array()) ids.insert(f["id"].string());
        passed &= check(ids.count("R19") == 1, "R19 file timestamps explain the long intervals");
        passed &= check(ids.count("R5") == 0, "R5 not raised for content gaps");
        passed &= check(report["hitchCauseShare"]["source"].number() > 0.9, "hitches attributed to the source timestamps");
        const auto& tl = report["gpuTimeline"];
        passed &= check(tl["calibrated"].boolean(), "GPU clock pairs read");
        const double flip = tl["presentToFlippableMs"]["real"]["p50"].number(-1);
        passed &= check(flip > 0.45 && flip < 0.55, "present call to blit end 0.5 ms");
        const double first = tl["processToFirstGpuMs"]["p50"].number(-1);
        passed &= check(first > 0.15 && first < 0.25, "process to first GPU work 0.2 ms");
        passed &= check(tl["chainIdleMs"]["n"].number() > 1000, "chain idle gaps measured");
        const auto& region = report["log"]["videoWindowRegionSeconds"];
        passed &= check(region["complex"].number() > 25 && region["none"].number() > 5, "video window region seconds from the log");
        passed &= check(report["log"]["gpuPriorityChanges"].number() == 1, "GPU priority change counted");
        passed &= check(read(root / "vfr" / "SUMMARY.md").find("Present call to displayable") != std::string::npos, "SUMMARY.md lists the flip time");
    } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    writeVfrPackage(root / "mixed-cadence", true);
    passed &= check(analysis::analyze(root / "mixed-cadence", root / "mixed-cadence", options, error) == 0, "analyze mixed output cadence");
    try {
        const auto summary = json::parse(read(root / "mixed-cadence" / "report.json"))["summary"];
        passed &= check(summary["expectedFps"].number() > 110 && summary["expectedFps"].number() < 116,
                        "normal short and long gaps both contribute to the cadence estimate");
        passed &= check(summary["hitches"].number() == 1, "only the injected stall is counted as a hitch");
    } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }

    // True scanout drop & 1% low detection tests (2026-12-04).
    const std::string scanoutHeader =
        "host,utc_ms,cpu_total,cpu_veyra,gpu_busy_max,gpu_veyra_max,gpu_others_max,submit_fps,low1_fps,display_refresh_hz,"
        "scanout_fps,scanout_low1_fps,scanout_drops,scanout_repeats,scanout_supported,scanout_composed,display_lock_active,"
        "scanout_displayed,scanout_multi_repeats\n";
    // (a) Healthy 60 Hz stream (drops=0, low1=59.9) -> verdict="pass", G0 allowed.
    {
        std::ostringstream tel;
        tel << scanoutHeader;
        for (int s = 1; s <= 20; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50,45,2,60.00,59.95,60.000,"
                << "60.00,59.90,0,0,1,0,1," << (s * 60) << ",0\n";
        }
        writeScanoutPackage(root / "scanout-healthy", 20, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":false,\"fgBackendName\":\"vfg\",\"fgEnabled\":true,\"fgMultiplier\":2}");
        passed &= check(analysis::analyze(root / "scanout-healthy", root / "scanout-healthy", options, error) == 0,
                        "analyze healthy 60 Hz scanout package");
        try {
            const auto rep = json::parse(read(root / "scanout-healthy" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            std::set<std::string> ids;
            for (const auto& f : rep["findings"].array()) ids.insert(f["id"].string());
            passed &= check(sc["hasData"].boolean() && sc["supported"].boolean() && sc["source"].string() == "telemetry" &&
                            sc["verdict"].string() == "pass" && sc["dropsSteady"].number() == 0 &&
                            sc["low1FpsP50"].number() > 59.5 && sc["displayLockActive"].boolean() &&
                            rep["summary"]["scanoutVerdict"].string() == "pass",
                            "healthy 60 Hz scanout reports pass with 0 drops and 59.9 1% low");
            passed &= check(ids.count("R21") == 0 && ids.count("R22") == 0 && ids.count("G0") == 1,
                            "healthy 60 Hz scanout allows G0 and suppresses R21/R22");
            // SUMMARY.md and report.html's dashboard script are both English.
            passed &= check(read(root / "scanout-healthy" / "SUMMARY.md").find("True scanout") != std::string::npos &&
                            read(root / "scanout-healthy" / "report.html").find("True scanout frame rate") != std::string::npos,
                            "SUMMARY.md and report.html render true scanout sections");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    // (b) 60 Hz scanout drop oscillation (dropsSteady > 0, low1=30.0) -> verdict="fail", R21 & R22, blocks G0.
    {
        std::ostringstream tel;
        tel << scanoutHeader;
        for (int s = 1; s <= 20; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50,45,2,60.00,59.95,60.000,"
                << "57.00,30.00," << (s * 2) << "," << (s * 2) << ",1,0,0," << (s * 57) << ",0\n";
        }
        writeScanoutPackage(root / "scanout-osc", 20, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":false,\"fgBackendName\":\"vfg\",\"fgEnabled\":true,\"fgMultiplier\":2}");
        passed &= check(analysis::analyze(root / "scanout-osc", root / "scanout-osc", options, error) == 0,
                        "analyze 60 Hz scanout drop oscillation package");
        try {
            const auto rep = json::parse(read(root / "scanout-osc" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            std::set<std::string> ids;
            std::string r21Sev, r22Sev;
            for (const auto& f : rep["findings"].array()) {
                ids.insert(f["id"].string());
                if (f["id"].string() == "R21") r21Sev = f["severity"].string();
                if (f["id"].string() == "R22") r22Sev = f["severity"].string();
            }
            passed &= check(sc["supported"].boolean() && sc["verdict"].string() == "fail" &&
                            sc["dropsSteady"].number() > 0 && sc["low1FpsP50"].number() > 29.5 && sc["low1FpsP50"].number() < 30.5 &&
                            rep["summary"]["scanoutVerdict"].string() == "fail",
                            "60 Hz scanout drop oscillation yields fail verdict and 30 fps 1% low");
            passed &= check(ids.count("R21") == 1 && r21Sev == "high" && ids.count("R22") == 1 && r22Sev == "high" && ids.count("G0") == 0,
                            "60 Hz scanout oscillation triggers high R21 & R22 and blocks G0");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
        // Compare healthy vs oscillating verifies scanoutFps / scanoutLow1Fps / scanoutDrops.
        passed &= check(analysis::compare(root / "scanout-healthy", root / "scanout-osc", root / "scanout-cmp", options, error) == 0,
                        "compare healthy vs oscillating scanout packages");
        try {
            const auto cmp = json::parse(read(root / "scanout-cmp" / "compare.json"));
            std::set<std::string> metricNames;
            for (const auto& m : cmp["metrics"].array()) metricNames.insert(m["name"].string());
            passed &= check(metricNames.count("scanoutFps") == 1 && metricNames.count("scanoutLow1Fps") == 1 &&
                            metricNames.count("scanoutDrops") == 1,
                            "compare emits scanoutFps, scanoutLow1Fps, and scanoutDrops metrics");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    // (c) Cumulative counter swapchain reset mid-recording (0 -> 2 -> 0 -> 3) -> exact positive delta sum (5).
    {
        std::ostringstream tel;
        tel << scanoutHeader;
        const int dropSeq[10] = {0, 2, 0, 3, 3, 3, 3, 3, 3, 3};
        for (int s = 1; s <= 10; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50,45,2,60.00,59.90,60.000,"
                << "59.50,58.00," << dropSeq[s - 1] << "," << dropSeq[s - 1] << ",1,0,1," << (s * 60) << ",0\n";
        }
        writeScanoutPackage(root / "scanout-reset", 10, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":false,\"fgBackendName\":\"vfg\",\"fgEnabled\":true,\"fgMultiplier\":2}");
        passed &= check(analysis::analyze(root / "scanout-reset", root / "scanout-reset", options, error) == 0,
                        "analyze scanout counter reset package");
        try {
            const auto rep = json::parse(read(root / "scanout-reset" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            passed &= check(sc["dropsTotal"].number() == 5 && sc["dropsSteady"].number() == 5 &&
                            sc["repeatsTotal"].number() == 5 && sc["repeatsSteady"].number() == 5,
                            "swapchain reset 0->2->0->3 sums exact positive deltas (5)");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    // (d) Unsupported tearing & XeSS sessions -> verdict="unsupported" with exact unsupportedReason.
    {
        std::ostringstream tel;
        tel << scanoutHeader;
        for (int s = 1; s <= 10; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50,45,2,60.00,59.90,60.000,"
                << ",,0,0,0,0,0,0,0\n";
        }
        writeScanoutPackage(root / "scanout-tearing", 10, tel.str(),
                            "{\"displaySync\":0,\"variableRefresh\":false,\"fgBackendName\":\"vfg\",\"fgEnabled\":true,\"fgMultiplier\":2}");
        passed &= check(analysis::analyze(root / "scanout-tearing", root / "scanout-tearing", options, error) == 0,
                        "analyze tearing unsupported scanout package");
        try {
            const auto rep = json::parse(read(root / "scanout-tearing" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            passed &= check(sc["hasData"].boolean() && !sc["supported"].boolean() &&
                            sc["verdict"].string() == "unsupported" && sc["unsupportedReason"].string() == "tearing",
                            "tearing session reports unsupported with unsupportedReason=tearing");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }

        writeScanoutPackage(root / "scanout-xess", 10, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":false,\"fgBackendName\":\"xess\",\"fgEnabled\":true,\"presentationOwned\":true}");
        passed &= check(analysis::analyze(root / "scanout-xess", root / "scanout-xess", options, error) == 0,
                        "analyze XeSS unsupported scanout package");
        try {
            const auto rep = json::parse(read(root / "scanout-xess" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            passed &= check(sc["hasData"].boolean() && !sc["supported"].boolean() &&
                            sc["verdict"].string() == "unsupported" && sc["unsupportedReason"].string() == "xess",
                            "XeSS session reports unsupported with unsupportedReason=xess");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    // (e) Log fallback ([display-latency] + [display-lock]) when telemetry lacks scanout columns.
    {
        std::ostringstream tel, log;
        tel << "host,utc_ms,cpu_total,cpu_veyra,gpu_busy_max\n";
        for (int s = 1; s <= 10; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50\n";
            char line[360];
            std::snprintf(line, sizeof(line),
                          "2026-11-27T17:20:%02d.000Z t=1 [INFO ] [display-latency] presentToScanoutP50Ms=8.000 presentToScanoutP95Ms=9.000 "
                          "presentToScanoutMaxMs=10.000 samples=60 replacedAtLeast=0 compositionMode=2 refreshHz=60.000 vrrCapable=false vrrActive=false "
                          "displayedFps=59.95 scanoutDrops=0 scanoutRepeats=0 (legend)\n", s);
            log << line;
            std::snprintf(line, sizeof(line),
                          "2026-11-27T17:20:%02d.100Z t=1 [INFO ] [display-lock] revision=1 refreshHz=60.000 latchMs=2.000 virtual=false nearInt=true "
                          "anchored=true allowanceMs=0.50 frames=%d meanAdvanceMs=12.00 held=1 repeat=0 behind=0 tooLate=0 dropped=%d missed=%d\n",
                          s, s * 60, s >= 5 ? 2 : 0, s >= 7 ? 1 : 0);
            log << line;
        }
        writeScanoutPackage(root / "scanout-logfallback", 10, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":false,\"fgBackendName\":\"vfg\",\"fgEnabled\":true}", log.str());
        passed &= check(analysis::analyze(root / "scanout-logfallback", root / "scanout-logfallback", options, error) == 0,
                        "analyze display-latency fallback scanout package");
        try {
            const auto rep = json::parse(read(root / "scanout-logfallback" / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            passed &= check(sc["supported"].boolean() && sc["source"].string() == "display-latency" &&
                            sc["verdict"].string() == "pass" && sc["displayLockActive"].boolean() &&
                            sc["displayLockDropped"].number() == 2 && sc["displayLockMissed"].number() == 1,
                            "display-latency & display-lock log fallback populates scanout and lock counters");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    // VRR slot counts are unavailable in new exports. Older exports could contain
    // false drop counts based on fixed-refresh counters.
    for (const bool legacy : {false, true}) {
        std::ostringstream tel;
        tel << scanoutHeader.substr(0, scanoutHeader.size() - 1) << ",display_vrr\n";
        for (int s = 1; s <= 20; ++s) {
            tel << (H0 + int64_t(s) * 10000000) << "," << (U0 + s * 1000) << ",20,3,50,45,2,60.00,59.95,144.000,";
            tel << "60.00,,"; // Observed IDs establish a rate, not a physical refresh-slot ledger.
            if (legacy) tel << (s * 23) << "," << (s * 18);
            else tel << ",";
            tel << ",1,0,0," << (s * 60) << "," << (legacy ? "0" : "") << ",4\n";
        }
        const auto folder = root / (legacy ? "scanout-vrr-legacy" : "scanout-vrr");
        writeScanoutPackage(folder, 20, tel.str(),
                            "{\"displaySync\":2,\"variableRefresh\":true,\"fgBackendName\":\"vfg\",\"fgEnabled\":true,\"fgMultiplier\":2}");
        const bool analyzed = analysis::analyze(folder, folder, options, error) == 0;
        passed &= check(analyzed, "analyze VRR scanout package");
        if (!analyzed) continue;
        try {
            const auto rep = json::parse(read(folder / "report.json"));
            const auto& sc = rep["display"]["scanout"];
            const auto& summary = rep["summary"];
            std::set<std::string> ids;
            for (const auto& f : rep["findings"].array()) ids.insert(f["id"].string());
            passed &= check(sc["supported"].boolean() && sc["fpsMean"].number() == 60 &&
                            sc["dropsSteady"].isNull() && sc["repeatsSteady"].isNull() &&
                            summary["scanoutDrops"].isNull() && summary["scanoutVerdict"].string() == "inconclusive" &&
                            ids.count("R21") == 0 && ids.count("G0") == 0,
                            "VRR displays measured FPS and leaves refresh-slot counts inconclusive");
        } catch (const std::exception& ex) { std::cout << ex.what() << "\n"; passed = false; }
    }
    return passed ? 0 : 1;
}
