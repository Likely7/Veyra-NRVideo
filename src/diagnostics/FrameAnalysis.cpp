// SPDX-License-Identifier: GPL-3.0-only
// Performance diagnostic analysis. Extends the method of tools/frame_analyzer (the private
// trace analyzer contributed by the Magpie author): one host clock for every
// event, steady-state statistics, and anomalies explained by the stage that
// took the extra time. Rules R1–R17 encode past field cases (docs/PERF_DIAGNOSTICS.md).
#include "veyra/diagnostics/FrameAnalysis.h"
#include "FrameAnalysisInternal.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace veyra::diagnostics::analysis {
using namespace detail;
using json::Array;
using json::Object;
using json::Value;
namespace fs = std::filesystem;

namespace detail {
std::string readText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}
bool writeText(const fs::path& path, const std::string& text) {
    auto temporary = path;
    temporary += L".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out || !(out << text) || !out.flush()) return false;
    }
    std::error_code ec;
    fs::rename(temporary, path, ec);
    if (ec) { fs::remove(temporary, ec); return false; }
    return true;
}
}

namespace {
// ---------------------------------------------------------------- helpers
template <class T> T num(std::string_view s, T fallback = T{}) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    T v{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() ? v : fallback;
}
void split(std::string_view line, char separator, std::vector<std::string_view>& out) {
    out.clear();
    size_t start = 0;
    for (;;) {
        const auto at = line.find(separator, start);
        if (at == std::string_view::npos) { out.push_back(line.substr(start)); return; }
        out.push_back(line.substr(start, at - start));
        start = at + 1;
    }
}
double round3(double v) { return std::isfinite(v) ? std::round(v * 1000.0) / 1000.0 : 0; }
double round1(double v) { return std::isfinite(v) ? std::round(v * 10.0) / 10.0 : 0; }

struct Dist {
    size_t n = 0;
    double mean = 0, sd = 0, min = 0, p50 = 0, p90 = 0, p95 = 0, p99 = 0, p999 = 0, max = 0;
};
double quantileSorted(const std::vector<double>& v, double q) {
    if (v.empty()) return 0;
    const double pos = q * double(v.size() - 1);
    const size_t lo = size_t(std::floor(pos)), hi = std::min(v.size() - 1, lo + 1);
    return v[lo] + (v[hi] - v[lo]) * (pos - double(lo));
}
Dist distOf(std::vector<double> v) {
    Dist d;
    v.erase(std::remove_if(v.begin(), v.end(), [](double x) { return !std::isfinite(x); }), v.end());
    d.n = v.size();
    if (v.empty()) return d;
    std::sort(v.begin(), v.end());
    d.min = v.front(); d.max = v.back();
    d.mean = std::accumulate(v.begin(), v.end(), 0.0) / double(v.size());
    double sq = 0;
    for (double x : v) sq += (x - d.mean) * (x - d.mean);
    d.sd = v.size() > 1 ? std::sqrt(sq / double(v.size() - 1)) : 0;
    d.p50 = quantileSorted(v, 0.5); d.p90 = quantileSorted(v, 0.9); d.p95 = quantileSorted(v, 0.95);
    d.p99 = quantileSorted(v, 0.99); d.p999 = quantileSorted(v, 0.999);
    return d;
}
Value distJson(const Dist& d) {
    Object o;
    o["n"] = d.n;
    if (d.n) {
        o["mean"] = round3(d.mean); o["sd"] = round3(d.sd); o["min"] = round3(d.min); o["p50"] = round3(d.p50);
        o["p90"] = round3(d.p90); o["p95"] = round3(d.p95); o["p99"] = round3(d.p99); o["p999"] = round3(d.p999); o["max"] = round3(d.max);
    }
    return o;
}
double median(std::vector<double> v) { return distOf(std::move(v)).p50; }

// ---------------------------------------------------------------- trace
enum class K : uint8_t { Submitted, Ready, Present, Gpu, Reset, Cancelled, FrameReady, Discarded, XessSleep, XessBind, XessPresent,
                         ProviderOutput, ProviderDeadline, Source, SourceSkipped, Cpu, GpuUnavailable, Mark, GpuClock, Other };
K kindOf(std::string_view name) {
    static const std::pair<std::string_view, K> table[] = {
        {"Submitted", K::Submitted}, {"Ready", K::Ready}, {"Present", K::Present}, {"Gpu", K::Gpu}, {"Reset", K::Reset},
        {"Cancelled", K::Cancelled}, {"FrameReady", K::FrameReady}, {"Discarded", K::Discarded}, {"XessSleep", K::XessSleep},
        {"XessBind", K::XessBind}, {"XessPresent", K::XessPresent}, {"ProviderOutput", K::ProviderOutput},
        {"ProviderDeadline", K::ProviderDeadline}, {"Source", K::Source}, {"SourceSkipped", K::SourceSkipped}, {"Cpu", K::Cpu},
        {"GpuUnavailable", K::GpuUnavailable}, {"Mark", K::Mark}, {"GpuClock", K::GpuClock}};
    for (const auto& [n, k] : table) if (n == name) return k;
    return K::Other;
}

struct Ev {
    K kind = K::Other;
    uint8_t frameKind = 0;       // 1 real, 2 generated
    uint16_t stage = 0;
    uint32_t detail = 0, count = 0, queueDepth = 0;
    int64_t host = 0, pts = 0;
    uint64_t session = 0, revision = 0, epoch = 0, source = 0, batch = 0, sourceA = 0;
    double ms = 0;
    int64_t decodedHost = 0, processHost = 0, readyHost = 0, presentBeginHost = 0, presentEndHost = 0;
    int64_t arrivalHost = 0, deadlineHost = 0, sourceAHost = 0, presentCallHost = 0;
    uint64_t gpuBegin = 0, gpuEnd = 0, gpuFrequency = 0;   // Gpu stage stamps, GpuClock pairs
};

struct Trace {
    std::map<std::string, std::string> meta;
    std::vector<Ev> events;
    std::vector<std::string> stages{""};
    bool complete = false, finalized = false, partial = false;
    uint64_t malformed = 0;
    int64_t started = 0, ended = 0, startedUtcMs = 0;
    uint64_t declaredRecorded = 0, dropped = 0;
    std::string termination, file;
};

bool readTrace(const fs::path& path, Trace& trace, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { error = "cannot open " + path.string(); return false; }
    trace.file = path.filename().string();
    trace.partial = path.extension() == ".partial";
    enum Col { cEvent, cHost, cSession, cRevision, cEpoch, cSource, cBatch, cPts, cDetail, cCount, cMs, cDecoded, cProcess, cReady,
               cBegin, cEnd, cQueue, cFrameKind, cStage, cArrival, cDeadline, cSourceA, cSourceAHost, cCall, cGpuBegin, cGpuEnd, cGpuFrequency,
               cColumns };
    static const char* names[] = {"event", "host", "session", "revision", "epoch", "source", "batch", "pts", "detail", "count", "ms",
                                  "decodedHost", "processHost", "readyHost", "presentBeginHost", "presentEndHost", "queueDepth",
                                  "frameKind", "stage", "arrivalHost", "deadlineHost", "sourceA", "sourceAHost", "presentCallHost",
                                  "gpuBegin", "gpuEnd", "gpuFrequency"};
    std::array<int, cColumns> col;
    col.fill(-1);
    size_t columnCount = 0;
    bool header = false;
    std::unordered_map<std::string, uint16_t> stageIndex{{"", 0}};
    std::vector<std::string_view> cells;
    std::string carry;
    std::vector<char> buffer(8 << 20);
    const auto line = [&](std::string_view text) {
        if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
        if (text.empty()) return;
        if (text.front() == '#') {
            if (text == "# complete=1") { trace.complete = true; return; }
            const auto eq = text.find('=');
            if (eq != std::string_view::npos && text.size() > 2) {
                std::string key(text.substr(2, eq - 2));
                std::string value(text.substr(eq + 1));
                while (!value.empty() && value.back() == ' ') value.pop_back();
                trace.meta[key] = value;
            }
            return;
        }
        if (!header) {
            split(text, ',', cells);
            columnCount = cells.size();
            for (size_t i = 0; i < cells.size(); ++i)
                for (int c = 0; c < cColumns; ++c) if (cells[i] == names[c]) col[size_t(c)] = int(i);
            header = true;
            return;
        }
        split(text, ',', cells);
        if (cells.size() != columnCount || col[cEvent] < 0 || col[cHost] < 0) { ++trace.malformed; return; }
        const auto get = [&](int c) -> std::string_view { return col[size_t(c)] >= 0 ? cells[size_t(col[size_t(c)])] : std::string_view(); };
        Ev e;
        e.kind = kindOf(get(cEvent));
        e.host = num<int64_t>(get(cHost));
        if (e.host <= 0) { ++trace.malformed; return; }
        e.session = num<uint64_t>(get(cSession)); e.revision = num<uint64_t>(get(cRevision)); e.epoch = num<uint64_t>(get(cEpoch));
        e.source = num<uint64_t>(get(cSource)); e.batch = num<uint64_t>(get(cBatch)); e.pts = num<int64_t>(get(cPts));
        e.detail = num<uint32_t>(get(cDetail)); e.count = num<uint32_t>(get(cCount)); e.ms = num<double>(get(cMs));
        e.decodedHost = num<int64_t>(get(cDecoded)); e.processHost = num<int64_t>(get(cProcess)); e.readyHost = num<int64_t>(get(cReady));
        e.presentBeginHost = num<int64_t>(get(cBegin)); e.presentEndHost = num<int64_t>(get(cEnd)); e.queueDepth = num<uint32_t>(get(cQueue));
        const auto fk = get(cFrameKind);
        e.frameKind = fk == "real" ? 1 : fk == "generated" ? 2 : 0;
        const std::string stage(get(cStage));
        auto [it, inserted] = stageIndex.try_emplace(stage, uint16_t(trace.stages.size()));
        if (inserted) trace.stages.push_back(stage);
        e.stage = it->second;
        e.arrivalHost = num<int64_t>(get(cArrival)); e.deadlineHost = num<int64_t>(get(cDeadline));
        e.sourceA = num<uint64_t>(get(cSourceA)); e.sourceAHost = num<int64_t>(get(cSourceAHost)); e.presentCallHost = num<int64_t>(get(cCall));
        e.gpuBegin = num<uint64_t>(get(cGpuBegin)); e.gpuEnd = num<uint64_t>(get(cGpuEnd)); e.gpuFrequency = num<uint64_t>(get(cGpuFrequency));
        trace.events.push_back(e);
    };
    while (in) {
        in.read(buffer.data(), std::streamsize(buffer.size()));
        const size_t got = size_t(in.gcount());
        if (!got) break;
        std::string_view chunk(buffer.data(), got);
        size_t start = 0;
        for (;;) {
            const auto nl = chunk.find('\n', start);
            if (nl == std::string_view::npos) { carry.append(chunk.substr(start)); break; }
            if (!carry.empty()) { carry.append(chunk.substr(start, nl - start)); line(carry); carry.clear(); }
            else line(chunk.substr(start, nl - start));
            start = nl + 1;
        }
    }
    // A torn last line (the process died while writing) is ignored by the count check.
    if (!carry.empty()) { std::vector<std::string_view> probe; split(carry, ',', probe); if (probe.size() == columnCount) line(carry); else ++trace.malformed; }
    if (!header) { error = "no column header in " + path.string(); return false; }
    const auto metaNum = [&](const char* key) { const auto it = trace.meta.find(key); return it == trace.meta.end() ? int64_t(0) : num<int64_t>(it->second); };
    trace.started = metaNum("started_host");
    trace.ended = metaNum("ended_host");
    trace.startedUtcMs = metaNum("started_utc_ms");
    trace.declaredRecorded = uint64_t(metaNum("recorded"));
    trace.dropped = uint64_t(metaNum("dropped"));
    trace.finalized = trace.meta["finalized"] == "1" || (trace.complete && trace.meta.find("finalized") == trace.meta.end());
    trace.termination = trace.meta["termination"];
    if (trace.meta["schema"] != "veyra-frame-trace/1") { error = "unsupported trace schema '" + trace.meta["schema"] + "'"; return false; }
    std::stable_sort(trace.events.begin(), trace.events.end(), [](const Ev& a, const Ev& b) { return a.host < b.host; });
    return true;
}

// ---------------------------------------------------------------- telemetry
struct Telemetry {
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
    std::unordered_map<std::string, size_t> index;
    double get(size_t row, std::string_view name, double fallback = NAN) const {
        const auto it = index.find(std::string(name));
        if (it == index.end() || row >= rows.size() || it->second >= rows[row].size()) return fallback;
        const auto& text = rows[row][it->second];
        if (text.empty()) return fallback;
        if (text.size() > 2 && text[0] == '0' && text[1] == 'x') return double(std::strtoull(text.c_str() + 2, nullptr, 16));
        return num<double>(text, fallback);
    }
    std::string text(size_t row, std::string_view name) const {
        const auto it = index.find(std::string(name));
        if (it == index.end() || row >= rows.size() || it->second >= rows[row].size()) return {};
        return rows[row][it->second];
    }
};
Telemetry readTelemetry(const fs::path& path) {
    Telemetry t;
    std::ifstream in(path, std::ios::binary);
    std::string text;
    std::vector<std::string_view> cells;
    while (std::getline(in, text)) {
        if (!text.empty() && text.back() == '\r') text.pop_back();
        if (text.empty()) continue;
        split(text, ',', cells);
        if (t.columns.empty()) {
            for (auto c : cells) { t.index[std::string(c)] = t.columns.size(); t.columns.emplace_back(c); }
            continue;
        }
        if (cells.size() != t.columns.size()) continue;
        std::vector<std::string> row;
        row.reserve(cells.size());
        for (auto c : cells) row.emplace_back(c);
        t.rows.push_back(std::move(row));
    }
    return t;
}

// ---------------------------------------------------------------- log
struct LogLine {
    double t = NAN;            // ms on the trace timeline (NaN when it cannot be placed)
    int64_t utcMs = 0;
    char level = 'I';
    std::string tag, text;
    std::map<std::string, std::string> kv;
    double d(const char* key, double fallback = NAN) const {
        const auto it = kv.find(key);
        return it == kv.end() ? fallback : num<double>(it->second, fallback);
    }
    std::string s(const char* key) const { const auto it = kv.find(key); return it == kv.end() ? std::string() : it->second; }
};
int64_t parseIsoUtcMs(std::string_view s) {
    // 2026-11-27T09:03:16.914Z
    if (s.size() < 23 || s[4] != '-' || s[10] != 'T') return 0;
    std::tm tm{};
    tm.tm_year = num<int>(s.substr(0, 4)) - 1900; tm.tm_mon = num<int>(s.substr(5, 2)) - 1; tm.tm_mday = num<int>(s.substr(8, 2));
    tm.tm_hour = num<int>(s.substr(11, 2)); tm.tm_min = num<int>(s.substr(14, 2)); tm.tm_sec = num<int>(s.substr(17, 2));
    const int ms = num<int>(s.substr(20, 3));
    const auto seconds = _mkgmtime(&tm);
    return seconds < 0 ? 0 : int64_t(seconds) * 1000 + ms;
}
std::vector<LogLine> readLog(const fs::path& path, int64_t startedUtcMs) {
    std::vector<LogLine> out;
    std::ifstream in(path, std::ios::binary);
    std::string text;
    while (std::getline(in, text)) {
        if (!text.empty() && text.back() == '\r') text.pop_back();
        // 2026-11-27T09:03:16.914Z t=32468 [INFO ] [tag] key=value …
        const auto tagOpen = text.find("] [");
        if (text.size() < 30 || tagOpen == std::string::npos) continue;
        const auto tagClose = text.find(']', tagOpen + 3);
        if (tagClose == std::string::npos) continue;
        LogLine l;
        l.utcMs = parseIsoUtcMs(text);
        if (startedUtcMs && l.utcMs) l.t = double(l.utcMs - startedUtcMs);
        const auto levelAt = text.find(" [");
        if (levelAt != std::string::npos && levelAt + 2 < text.size()) l.level = text[levelAt + 2];
        l.tag = text.substr(tagOpen + 3, tagClose - tagOpen - 3);
        l.text = text.substr(std::min(text.size(), tagClose + 2));
        // key=value tokens up to the first parenthesised legend.
        std::string_view body(l.text);
        const auto legend = body.find(" (");
        if (legend != std::string_view::npos) body = body.substr(0, legend);
        size_t start = 0;
        while (start < body.size()) {
            const auto space = body.find(' ', start);
            const auto token = body.substr(start, space == std::string_view::npos ? std::string_view::npos : space - start);
            const auto eq = token.find('=');
            if (eq != std::string_view::npos && eq > 0) l.kv[std::string(token.substr(0, eq))] = std::string(token.substr(eq + 1));
            if (space == std::string_view::npos) break;
            start = space + 1;
        }
        out.push_back(std::move(l));
    }
    return out;
}

// ---------------------------------------------------------------- analysis state
struct Inputs {
    fs::path folder, traceFile, telemetryFile, eventsFile, snapshotFile, logFile, logHeadFile;
    bool logOnly = false;
};

Inputs locate(const fs::path& input) {
    Inputs in;
    std::error_code ec;
    if (fs::is_directory(input, ec)) {
        in.folder = input;
        const fs::path raw = fs::exists(input / "raw") ? input / "raw" : input;
        for (const char* name : {"trace.csv", "trace.csv.partial"}) if (fs::exists(raw / name)) { in.traceFile = raw / name; break; }
        if (fs::exists(raw / "telemetry.csv")) in.telemetryFile = raw / "telemetry.csv";
        if (fs::exists(raw / "events.json")) in.eventsFile = raw / "events.json";
        if (fs::exists(raw / "snapshot.json")) in.snapshotFile = raw / "snapshot.json";
        if (fs::exists(raw / "veyra-log.txt")) in.logFile = raw / "veyra-log.txt";
        if (fs::exists(raw / "veyra-log-head.txt")) in.logHeadFile = raw / "veyra-log-head.txt";
    } else {
        in.folder = input.parent_path();
        const auto ext = input.extension().string();
        if (ext == ".csv" || ext == ".partial") in.traceFile = input;
        else { in.logFile = input; in.logOnly = true; }
    }
    if (in.traceFile.empty() && !in.logFile.empty()) in.logOnly = true;
    return in;
}

const char* resetReasonName(uint32_t reason) {
    static const char* names[] = {"None", "Open", "Seek", "SceneCut", "FrameDrop", "Resize", "SourceSwitch", "PauseResume", "DeviceLost",
                                  "Settings", "PtsDiscontinuity", "CadenceBreak"};
    return reason < std::size(names) ? names[reason] : "Other";
}

struct Finding {
    std::string id, severity, title, advice, evidence, developer;
    double score = 0;
    Object params;
};

struct Context {
    Options options;
    Inputs in;
    Trace trace;
    Telemetry telemetry;
    std::vector<LogLine> log, logHead;
    Value snapshot, events;
    double durationMs = 0;
    // derived
    double targetMs = 0, sourceIntervalMs = 0;
    std::vector<FrameRow> frames;
    std::vector<double> resetTimes, markTimes, hitchOnsets;
    std::vector<int> markNumbers;
    Object report;
    std::vector<Finding> findings;
    std::vector<Object> eventsOut;
};

double ms(const Context& c, int64_t host) { return host > 0 ? double(host - c.trace.started) / 10000.0 : NAN; }

// ---------------------------------------------------------------- frames & hitches
struct HitchEvent {
    double start = 0, end = 0, worst = 0, excess = 0;
    int count = 0;
    std::array<double, CauseCount> causeMs{};
    std::map<std::string, double> stageMs;
    uint64_t revision = 0;
    std::vector<int> marks;
    std::vector<std::string> tags;
};

void buildFrames(Context& c) {
    std::vector<const Ev*> presents;
    for (const auto& e : c.trace.events) if (e.kind == K::Present) presents.push_back(&e);
    const auto keyOf = [](const Ev* e) { return e->presentCallHost > 0 ? e->presentCallHost : e->presentEndHost > 0 ? e->presentEndHost : e->host; };
    std::stable_sort(presents.begin(), presents.end(), [&](const Ev* a, const Ev* b) { return keyOf(a) < keyOf(b); });
    // Session starts and resets bound the steady state.
    std::map<uint64_t, double> sessionStart;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Reset) c.resetTimes.push_back(ms(c, e.host));
        if (e.kind == K::Mark) { c.markTimes.push_back(ms(c, e.host)); c.markNumbers.push_back(int(e.detail)); }
    }
    const double warmup = c.options.warmupSeconds * 1000.0;
    const Ev* previous = nullptr;
    for (const Ev* e : presents) {
        FrameRow f;
        f.t = ms(c, keyOf(e));
        f.kind = e->frameKind;
        f.session = e->session; f.revision = e->revision; f.source = e->source; f.subframe = e->detail;
        if (e->presentBeginHost > 0 && e->presentEndHost >= e->presentBeginHost) f.callMs = double(e->presentEndHost - e->presentBeginHost) / 10000.0;
        if (e->arrivalHost > 0 && e->processHost >= e->arrivalHost) f.waitInMs = double(e->processHost - e->arrivalHost) / 10000.0;
        if (e->processHost > 0 && e->readyHost >= e->processHost) f.gpuMs = double(e->readyHost - e->processHost) / 10000.0;
        if (e->readyHost > 0 && e->presentBeginHost >= e->readyHost) f.pacingMs = double(e->presentBeginHost - e->readyHost) / 10000.0;
        if (e->deadlineHost > 0 && e->presentBeginHost > 0) f.lateMs = double(e->presentBeginHost - e->deadlineHost) / 10000.0;
        if (e->arrivalHost > 0 && keyOf(e) > e->arrivalHost) f.latencyMs = double(keyOf(e) - e->arrivalHost) / 10000.0;
        if (!sessionStart.count(e->session)) sessionStart[e->session] = f.t;
        if (previous && previous->session == e->session) f.dt = f.t - c.frames.back().t;
        f.steady = f.t - sessionStart[e->session] >= warmup;
        for (double r : c.resetTimes) if (f.t >= r && f.t - r < warmup) { f.steady = false; break; }
        c.frames.push_back(f);
        previous = e;
    }
}

// Estimate observed cadence over complete groups of frames. With mixed real
// and generated intervals the median of individual gaps can pick only the
// shorter interval and turn regular alternating gaps into hundreds of hitches.
double typicalCadence(const std::vector<double>& intervals) {
    constexpr size_t blockSize = 12;
    if (intervals.size() < 5 * blockSize) return median(intervals);
    std::vector<double> blocks;
    blocks.reserve(intervals.size() / blockSize);
    for (size_t begin = 0; begin + blockSize <= intervals.size(); begin += blockSize) {
        blocks.push_back(std::accumulate(intervals.begin() + begin, intervals.begin() + begin + blockSize, 0.0) / blockSize);
    }
    return median(std::move(blocks));
}

struct CadenceReference {
    double interval = 0;
    double hitchLimit = 0;
};

// Estimate each settings revision independently unless the caller supplied a target.
std::map<uint64_t, CadenceReference> expectedIntervals(Context& c) {
    std::map<uint64_t, std::vector<double>> byRevision;
    std::set<uint64_t> withGeneratedFrames;
    std::vector<double> all;
    for (const auto& f : c.frames) if (f.dt > 0 && f.steady) {
        byRevision[f.revision].push_back(f.dt);
        all.push_back(f.dt);
        if (f.kind == 2) withGeneratedFrames.insert(f.revision);
    }
    std::map<uint64_t, CadenceReference> out;
    const double global = c.options.targetFps > 0 ? 1000.0 / c.options.targetFps : typicalCadence(all);
    c.targetMs = global;
    for (auto& [revision, values] : byRevision) {
        const bool sampled = c.options.targetFps <= 0 && values.size() >= 60;
        const double interval = sampled ? typicalCadence(values) : global;
        double limit = std::max(1.5 * interval, interval + 4.0);
        // Mixed output can regularly land near the threshold. Allow one ms
        // around its usual long gap without treating dropped frames as normal.
        if (sampled && withGeneratedFrames.count(revision))
            limit = std::max(limit, std::min(distOf(std::move(values)).p90, 1.5 * interval) + 1.0);
        out[revision] = {interval, limit};
    }
    return out;
}

double windowMax(const std::vector<std::pair<double, double>>& series, double from, double to) {
    double best = 0;
    auto it = std::lower_bound(series.begin(), series.end(), std::make_pair(from, -1e300));
    for (; it != series.end() && it->first <= to; ++it) best = std::max(best, it->second);
    return best;
}

void attribute(Context& c, std::vector<HitchEvent>& out) {
    const auto expected = expectedIntervals(c);
    // Baselines over steady frames.
    std::vector<double> calls, waits, gpus, pacings;
    for (const auto& f : c.frames) {
        if (!f.steady) continue;
        if (f.callMs >= 0) calls.push_back(f.callMs);
        if (f.waitInMs >= 0) waits.push_back(f.waitInMs);
        if (f.gpuMs >= 0) gpus.push_back(f.gpuMs);
        if (f.pacingMs >= 0) pacings.push_back(f.pacingMs);
    }
    const double callBase = median(calls), waitBase = median(waits), gpuBase = median(gpus), pacingBase = median(pacings);
    // Source arrival gaps and discards on the timeline.
    std::vector<std::pair<double, double>> arrivalExcess, discards;
    std::vector<double> arrivals;
    std::vector<double> sourceIntervals;
    int64_t lastArrival = 0;
    uint64_t lastSession = 0;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Source) {
            const int64_t a = e.arrivalHost > 0 ? e.arrivalHost : e.decodedHost > 0 ? e.decodedHost : e.host;
            if (lastArrival && e.session == lastSession && a > lastArrival) sourceIntervals.push_back(double(a - lastArrival) / 10000.0);
            lastArrival = a; lastSession = e.session;
            arrivals.push_back(ms(c, a));
        }
        if (e.kind == K::Discarded) discards.emplace_back(ms(c, e.host), 1.0);
        // Submitted.detail = frame-generation candidates skipped before evaluation
        // (budget rejection or a reduced multiplier): those generated frames never exist.
        if (e.kind == K::Submitted && e.detail > 0) discards.emplace_back(ms(c, e.host), 2.0);
    }
    c.sourceIntervalMs = median(sourceIntervals);
    // A file plays on its media time: a sample whose timestamp steps by ≥ 1.5× the
    // median (variable frame rate recordings) makes long present intervals by itself.
    std::set<std::pair<uint64_t, uint64_t>> longSourceSteps;   // (session, source id after the step)
    {
        std::map<uint64_t, std::vector<std::pair<uint64_t, int64_t>>> bySession;   // source id → pts
        for (const auto& e : c.trace.events)
            if (e.kind == K::Source && e.pts > 0 && c.trace.stages[e.stage] == "File") bySession[e.session].emplace_back(e.source, e.pts);
        for (auto& [session, list] : bySession) {
            std::sort(list.begin(), list.end());
            const auto consecutive = [&](size_t i) { return list[i].first == list[i - 1].first + 1 && list[i].second > list[i - 1].second; };
            std::vector<double> steps;
            for (size_t i = 1; i < list.size(); ++i) if (consecutive(i)) steps.push_back(double(list[i].second - list[i - 1].second));
            const double typical = median(steps);
            if (steps.size() < 30 || !(typical > 0)) continue;
            for (size_t i = 1; i < list.size(); ++i)
                if (consecutive(i) && double(list[i].second - list[i - 1].second) >= 1.5 * typical) longSourceSteps.insert({session, list[i].first});
        }
    }
    for (size_t i = 1; i < arrivals.size(); ++i)
        arrivalExcess.emplace_back(arrivals[i], std::max(0.0, arrivals[i] - arrivals[i - 1] - c.sourceIntervalMs));
    std::sort(arrivalExcess.begin(), arrivalExcess.end());
    // Per-stage GPU baselines for the stage named in a GPU hitch.
    std::map<uint16_t, std::vector<double>> gpuStage;
    std::vector<const Ev*> gpuEvents, cpuEvents;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Gpu) { gpuStage[e.stage].push_back(e.ms); gpuEvents.push_back(&e); }
        if (e.kind == K::Cpu) cpuEvents.push_back(&e);
    }
    std::map<uint16_t, double> gpuStageBase;
    for (auto& [stage, values] : gpuStage) gpuStageBase[stage] = median(values);
    // Waits are not CPU work: the scheduler's idle wait (controlAndSchedule),
    // GPU readiness (ReadyWait) and pacing (DeadlineWait, DisplayCapacityWait).
    static const std::set<std::string> waitStages = {"controlAndSchedule", "ReadyWait", "DeadlineWait", "DisplayCapacityWait"};
    cpuEvents.erase(std::remove_if(cpuEvents.begin(), cpuEvents.end(), [&](const Ev* e) { return waitStages.count(c.trace.stages[e->stage]) > 0; }),
                    cpuEvents.end());
    std::map<uint16_t, std::vector<double>> cpuStage;
    for (const Ev* e : cpuEvents) cpuStage[e->stage].push_back(e->ms);
    std::map<uint16_t, double> cpuStageBase;
    for (auto& [stage, values] : cpuStage) cpuStageBase[stage] = median(values);

    const auto stageExcessNear = [&](const std::vector<const Ev*>& list, const std::map<uint16_t, double>& base, double from, double to) {
        std::pair<std::string, double> best{"", 0};
        const int64_t a = c.trace.started + int64_t(from * 10000.0), b = c.trace.started + int64_t(to * 10000.0);
        auto it = std::lower_bound(list.begin(), list.end(), a, [](const Ev* e, int64_t h) { return e->host < h; });
        for (; it != list.end() && (*it)->host <= b; ++it) {
            const double excess = (*it)->ms - base.at((*it)->stage);
            if (excess > best.second) best = {c.trace.stages[(*it)->stage], excess};
        }
        return best;
    };

    HitchEvent current;
    bool open = false;
    const auto close = [&] {
        if (open) out.push_back(current);
        open = false;
        current = HitchEvent{};
    };
    for (size_t i = 1; i < c.frames.size(); ++i) {
        auto& f = c.frames[i];
        if (f.dt <= 0) continue;
        const auto it = expected.find(f.revision);
        const double target = it != expected.end() ? it->second.interval : c.targetMs;
        f.target = target;
        if (!(target > 0)) continue;
        const double limit = it != expected.end() ? it->second.hitchLimit : std::max(1.5 * target, target + 4.0);
        if (f.dt <= limit) continue;
        f.hitch = true;
        const double excess = f.dt - target;
        const auto& p = c.frames[i - 1];
        // Candidate explanations, in ms of extra time.
        std::array<double, CauseCount> share{};
        for (double r : c.resetTimes) if (r > p.t - 300 && r <= f.t + 1) share[CauseReset] = excess;
        if (std::any_of(discards.begin(), discards.end(), [&](const auto& d) { return d.second == 1.0 && d.first > p.t && d.first < f.t; }))
            share[CauseDiscard] = std::max(share[CauseDiscard], std::min(excess, target));
        // A pair skipped before evaluation explains the gap by itself.
        const bool skipped = std::any_of(discards.begin(), discards.end(), [&](const auto& d) {
            return d.second == 2.0 && d.first > p.t - 2 * target - 40 && d.first <= f.t; });
        share[CauseInput] = std::min(excess, windowMax(arrivalExcess, f.t - 2 * target - 20, f.t));
        if (f.waitInMs >= 0) share[CauseEngine] = std::max(0.0, f.waitInMs - waitBase);
        if (f.gpuMs >= 0) share[CauseGpu] = std::max(0.0, f.gpuMs - gpuBase);
        if (f.callMs >= 0) share[CausePresent] = std::max(0.0, f.callMs - callBase);
        if (p.callMs >= 0) share[CausePresent] = std::max(share[CausePresent], p.callMs - callBase);
        if (f.pacingMs >= 0) share[CausePacing] = std::max(0.0, f.pacingMs - pacingBase);
        int cause = CauseUnknown;
        double best = 0.3 * excess;
        // Reset and discard explain the gap by themselves; the timed stages
        // compete by how much of the extra time they account for.
        if (share[CauseReset] > 0) cause = CauseReset;
        else if (longSourceSteps.count({f.session, f.source})) { cause = CauseSource; share[CauseSource] = excess; }
        else if (skipped) cause = CauseDiscard;
        else {
            for (int k : {CauseInput, CauseEngine, CauseGpu, CausePresent, CausePacing})
                if (share[size_t(k)] > best) { best = share[size_t(k)]; cause = k; }
            if (cause == CauseUnknown && share[CauseDiscard] > 0) cause = CauseDiscard;
        }
        f.cause = int16_t(cause);
        if (cause == CauseGpu) f.stage = stageExcessNear(gpuEvents, gpuStageBase, f.t - f.gpuMs - 5, f.t + 50).first;
        if (cause == CauseEngine) f.stage = stageExcessNear(cpuEvents, cpuStageBase, f.t - f.waitInMs - target - 5, f.t).first;
        if (open && (f.t - current.end > 1000 || f.t - current.start > 2000)) close();
        // Onsets: the first hitch after a quiet second; the period test uses these.
        // Gaps that are in the file's own timestamps are content, not a beat.
        if ((!open || f.t - current.end > 1000) && cause != CauseSource) c.hitchOnsets.push_back(f.t);
        if (!open) { open = true; current.start = p.t; current.revision = f.revision; }
        current.end = f.t;
        current.worst = std::max(current.worst, f.dt);
        current.excess += excess;
        ++current.count;
        current.causeMs[size_t(cause)] += excess;
        if (!f.stage.empty()) current.stageMs[f.stage] += excess;
        f.event = int(out.size());
    }
    close();
}

// ---------------------------------------------------------------- metrics
Value outputMetrics(Context& c, Object& summary) {
    Object o;
    std::vector<double> steady, all;
    size_t real = 0, generated = 0;
    for (const auto& f : c.frames) {
        if (f.dt > 0) { all.push_back(f.dt); if (f.steady) steady.push_back(f.dt); }
        if (f.kind == 1) ++real; else if (f.kind == 2) ++generated;
    }
    const Dist d = distOf(steady);
    o["intervalMs"] = distJson(d);
    o["intervalMsAll"] = distJson(distOf(all));
    o["presents"] = c.frames.size();
    o["realPresents"] = real;
    o["generatedPresents"] = generated;
    double span = c.frames.size() > 1 ? c.frames.back().t - c.frames.front().t : 0;
    const double fps = d.n && d.mean > 0 ? 1000.0 / d.mean : 0;
    o["averageFps"] = round3(fps);
    // Both readings of "1% low": the P99 interval (what Veyra's interface and
    // RTSS show) and the average of the slowest 1% of frames.
    std::vector<double> sorted = steady;
    std::sort(sorted.begin(), sorted.end(), std::greater<double>());
    const auto slowAvg = [&](double share) {
        const size_t n = std::max<size_t>(1, size_t(std::ceil(double(sorted.size()) * share)));
        if (sorted.empty()) return 0.0;
        double sum = 0;
        for (size_t i = 0; i < std::min(n, sorted.size()); ++i) sum += sorted[i];
        return 1000.0 / (sum / double(std::min(n, sorted.size())));
    };
    o["low1FpsP99"] = round3(d.p99 > 0 ? 1000.0 / d.p99 : 0);
    o["low1FpsSlowestAverage"] = round3(slowAvg(0.01));
    o["low01FpsP999"] = round3(d.p999 > 0 ? 1000.0 / d.p999 : 0);
    o["low01FpsSlowestAverage"] = round3(slowAvg(0.001));
    o["expectedIntervalMs"] = round3(c.targetMs);
    o["expectedFps"] = round3(c.targetMs > 0 ? 1000.0 / c.targetMs : 0);
    // Hitches by how far they overran the expected interval.
    size_t h15 = 0, h2 = 0, h3 = 0, h50 = 0, h100 = 0, hitches = 0;
    const auto targetOf = [&](const FrameRow& f) { return f.target > 0 ? f.target : c.targetMs; };
    for (const auto& f : c.frames) {
        const double target = targetOf(f);
        if (f.dt <= 0 || target <= 0) continue;
        if (f.hitch) ++hitches;
        if (f.dt > 1.5 * target) ++h15;
        if (f.dt > 2 * target) ++h2;
        if (f.dt > 3 * target) ++h3;
        if (f.dt > 50) ++h50;
        if (f.dt > 100) ++h100;
    }
    Object h;
    h["total"] = hitches; h["over1_5x"] = h15; h["over2x"] = h2; h["over3x"] = h3; h["over50ms"] = h50; h["over100ms"] = h100;
    h["perMinute"] = round3(span > 0 ? double(hitches) / (span / 60000.0) : 0);
    o["hitches"] = h;
    // Pacing regularity: share of intervals more than 25% away from expected.
    size_t irregular = 0;
    for (const auto& f : c.frames) {
        const double target = targetOf(f);
        if (f.steady && f.dt > 0 && target > 0 && std::abs(f.dt - target) > 0.25 * target) ++irregular;
    }
    o["irregularShare"] = round3(steady.empty() ? 0 : double(irregular) / double(steady.size()));
    o["spanSeconds"] = round3(span / 1000.0);
    summary["averageFps"] = o["averageFps"];
    summary["low1FpsP99"] = o["low1FpsP99"];
    summary["low1FpsSlowestAverage"] = o["low1FpsSlowestAverage"];
    summary["expectedFps"] = o["expectedFps"];
    summary["hitches"] = hitches;
    summary["hitchesPerMinute"] = h["perMinute"];
    summary["worstIntervalMs"] = round3(distOf(all).max);
    return o;
}

// Settings change mid-recording (another multiplier, another tier): each
// revision gets its own rate, 1% low and hitch count.
Value revisionMetrics(Context& c) {
    std::map<uint64_t, std::vector<const FrameRow*>> byRevision;
    for (const auto& f : c.frames) byRevision[f.revision].push_back(&f);
    Array out;
    for (const auto& [revision, frames] : byRevision) {
        std::vector<double> steady;
        size_t real = 0, generated = 0, hitches = 0;
        double target = 0;
        for (const auto* f : frames) {
            if (f->steady && f->dt > 0) steady.push_back(f->dt);
            if (f->kind == 1) ++real; else if (f->kind == 2) ++generated;
            if (f->hitch) ++hitches;
            if (f->target > 0) target = f->target;
        }
        if (frames.size() < 2) continue;
        const Dist d = distOf(steady);
        std::vector<double> sorted = steady;
        std::sort(sorted.begin(), sorted.end(), std::greater<double>());
        const size_t n = std::min(sorted.size(), std::max<size_t>(1, sorted.size() / 100));
        const double slow = n ? std::accumulate(sorted.begin(), sorted.begin() + long(n), 0.0) / double(n) : 0;
        Object o;
        o["revision"] = revision;
        o["fromMs"] = round3(frames.front()->t);
        o["toMs"] = round3(frames.back()->t);
        o["presents"] = frames.size();
        o["averageFps"] = round3(d.mean > 0 ? 1000.0 / d.mean : 0);
        o["low1FpsP99"] = round3(d.p99 > 0 ? 1000.0 / d.p99 : 0);
        o["low1FpsSlowestAverage"] = round3(slow > 0 ? 1000.0 / slow : 0);
        o["expectedFps"] = round3(target > 0 ? 1000.0 / target : 0);
        o["observedMultiplier"] = round3(real ? double(real + generated) / double(real) : 0);
        o["hitches"] = hitches;
        out.push_back(Value(std::move(o)));
    }
    return out;
}

Value latencyMetrics(Context& c) {
    Object o;
    std::vector<double> latency, late, calls, waits, gpus, pacing;
    size_t lateCount = 0, withDeadline = 0;
    for (const auto& f : c.frames) {
        if (!f.steady) continue;
        if (f.kind == 1 && f.latencyMs >= 0) latency.push_back(f.latencyMs);
        if (std::isfinite(f.lateMs)) { ++withDeadline; late.push_back(f.lateMs); if (f.lateMs > 0.5) ++lateCount; }
        if (f.callMs >= 0) calls.push_back(f.callMs);
        if (f.waitInMs >= 0) waits.push_back(f.waitInMs);
        if (f.gpuMs >= 0) gpus.push_back(f.gpuMs);
        if (f.pacingMs >= 0) pacing.push_back(f.pacingMs);
    }
    o["arrivalToPresentMs"] = distJson(distOf(latency));
    o["presentCallMs"] = distJson(distOf(calls));
    o["arrivalToProcessMs"] = distJson(distOf(waits));
    o["processToReadyMs"] = distJson(distOf(gpus));
    o["readyToPresentMs"] = distJson(distOf(pacing));
    o["lateVsDeadlineMs"] = distJson(distOf(late));
    o["lateShare"] = round3(withDeadline ? double(lateCount) / double(withDeadline) : 0);
    return o;
}

Value sourceMetrics(Context& c, Object& summary) {
    Object o;
    std::map<std::string, size_t> skipped;
    std::vector<double> decode;
    std::string kindName;
    std::vector<const Ev*> sources;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Source) { sources.push_back(&e); decode.push_back(e.ms); kindName = c.trace.stages[e.stage]; }
        if (e.kind == K::SourceSkipped) ++skipped[c.trace.stages[e.stage]];
    }
    o["kind"] = kindName;
    o["accepted"] = sources.size();
    Object skip;
    for (const auto& [reason, n] : skipped) skip[reason] = n;
    o["skipped"] = skip;
    o["decodeMs"] = distJson(distOf(decode));
    // Arrival cadence (capture callback times; decode times for files).
    std::vector<double> intervals;
    std::vector<std::pair<double, double>> drift;   // (t, arrival - pts) in ms
    int64_t lastArrival = 0;
    uint64_t lastSession = 0;
    for (const Ev* e : sources) {
        const int64_t a = e->arrivalHost > 0 ? e->arrivalHost : e->host;
        if (lastArrival && e->session == lastSession && a > lastArrival) intervals.push_back(double(a - lastArrival) / 10000.0);
        lastArrival = a; lastSession = e->session;
        if (e->arrivalHost > 0 && e->pts > 0) drift.emplace_back(ms(c, a), double(a - e->pts) / 10000.0);
    }
    const Dist d = distOf(intervals);
    o["arrivalIntervalMs"] = distJson(d);
    o["arrivalFps"] = round3(d.p50 > 0 ? 1000.0 / d.p50 : 0);
    // Clock drift (capture only): change of (arrival − pts) between the first
    // and the last tenth of the recording, from medians so single late
    // callbacks do not count. Only when the device timestamps advance like the
    // arrivals (no seek, reset or format change in between).
    if (kindName == "CaptureCard" && drift.size() > 600) {
        size_t consistent = 0;
        for (size_t i = 1; i < drift.size(); ++i) {
            const double dArrival = drift[i].first - drift[i - 1].first;
            const double dPts = dArrival - (drift[i].second - drift[i - 1].second);
            if (dArrival > 0 && std::abs(dPts - dArrival) < 0.5 * dArrival) ++consistent;
        }
        const size_t tenth = drift.size() / 10;
        std::vector<double> head, tail;
        for (size_t i = 0; i < tenth; ++i) head.push_back(drift[i].second);
        for (size_t i = drift.size() - tenth; i < drift.size(); ++i) tail.push_back(drift[i].second);
        const double span = drift[drift.size() - tenth / 2].first - drift[tenth / 2].first;
        if (double(consistent) > 0.98 * double(drift.size() - 1) && span > 60000)
            o["clockDriftPpm"] = round1((median(tail) - median(head)) / span * 1e6);
    }
    summary["sourceKind"] = kindName;
    summary["sourceFps"] = o["arrivalFps"];
    return o;
}

Value stageMetrics(Context& c) {
    Object o, gpu, cpu;
    std::map<uint16_t, std::vector<double>> g, k;
    size_t unavailable = 0;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Gpu) g[e.stage].push_back(e.ms);
        if (e.kind == K::Cpu) k[e.stage].push_back(e.ms);
        if (e.kind == K::GpuUnavailable) ++unavailable;
    }
    for (auto& [stage, values] : g) gpu[c.trace.stages[stage].empty() ? "?" : c.trace.stages[stage]] = distJson(distOf(values));
    for (auto& [stage, values] : k) cpu[c.trace.stages[stage].empty() ? "?" : c.trace.stages[stage]] = distJson(distOf(values));
    o["gpuMs"] = gpu;
    o["cpuMs"] = cpu;
    o["gpuUnavailable"] = unavailable;
    return o;
}

Value fgMetrics(Context& c) {
    Object o;
    std::map<std::string, size_t> discarded;
    size_t discardedGenerated = 0, evaluated = 0, skippedBeforeEval = 0, cancelled = 0;
    for (const auto& e : c.trace.events) {
        if (e.kind == K::Discarded) { ++discarded[c.trace.stages[e.stage]]; if (e.frameKind == 2) ++discardedGenerated; }
        if (e.kind == K::Submitted) { evaluated += e.count; skippedBeforeEval += e.detail; }
        if (e.kind == K::Cancelled) ++cancelled;
    }
    Object d;
    for (const auto& [reason, n] : discarded) d[reason.empty() ? "?" : reason] = n;
    o["discarded"] = d;
    o["discardedGenerated"] = discardedGenerated;
    o["evaluatedPairs"] = evaluated;
    o["skippedBeforeEvaluation"] = skippedBeforeEval;
    o["cancelledBatches"] = cancelled;
    const double generated = c.report["output"]["generatedPresents"].number();
    o["discardedGeneratedShare"] = round3(generated + double(discardedGenerated) > 0 ? double(discardedGenerated) / (generated + double(discardedGenerated)) : 0);
    o["skippedShare"] = round3(evaluated + skippedBeforeEval > 0 ? double(skippedBeforeEval) / double(evaluated + skippedBeforeEval) : 0);
    const double real = c.report["output"]["realPresents"].number();
    o["observedMultiplier"] = round3(real > 0 ? (real + generated) / real : 0);
    return o;
}

struct ScanoutCounterAcc {
    bool hasPrev = false;
    uint64_t prev = 0;
    int64_t total = 0;
    int64_t steady = 0;
    int64_t observe(double raw, bool supportedRow, bool steadyRow) {
        if (!std::isfinite(raw) || raw < 0.0) return 0;
        const uint64_t cur = uint64_t(std::llround(raw));
        if (!hasPrev) {
            hasPrev = true;
            prev = cur;
            return 0;
        }
        if (!supportedRow) {
            if (cur < prev) prev = cur;
            return 0;
        }
        const uint64_t step = cur >= prev ? (cur - prev) : cur;
        prev = cur;
        total += int64_t(step);
        if (steadyRow) steady += int64_t(step);
        return int64_t(step);
    }
};

bool telemetryRowScanoutSupported(const Telemetry& t, size_t r) {
    if (t.index.count("scanout_supported") > 0) {
        const double v = t.get(r, "scanout_supported");
        return std::isfinite(v) && v >= 0.5;
    }
    const double sfps = t.get(r, "scanout_fps");
    const double slow1 = t.get(r, "scanout_low1_fps");
    return (std::isfinite(sfps) && sfps > 0.0) || (std::isfinite(slow1) && slow1 > 0.0);
}

double telemetrySlotCounter(const Telemetry& t, size_t row, const char* name) {
    // Older diagnostic packages could report fixed-slot counts during active VRR.
    return t.get(row, "display_vrr") == 4.0 ? NAN : t.get(row, name);
}

double scanoutLow1Threshold(double refreshHz, double expectedFps, double fpsMean) {
    if (refreshHz >= 55.0 && refreshHz <= 65.0 && expectedFps >= 54.0) return 55.0;
    if (refreshHz >= 110.0 && refreshHz <= 130.0 && expectedFps >= 105.0) return 110.0;
    if (fpsMean > 10.0) return fpsMean * 0.85;
    return 0.0;
}

double expectedScanoutOutputFps(const Context& c, double fpsMean) {
    if (c.options.targetFps > 0.0) return c.options.targetFps;
    if (const auto* out = c.report.find("output")) {
        if (const double exp = (*out)["expectedFps"].number(0.0); exp > 0.0) return exp;
        if (const double avg = (*out)["averageFps"].number(0.0); avg > 0.0) return avg;
    }
    if (!c.telemetry.rows.empty()) {
        std::vector<double> sub;
        for (size_t r = 0; r < c.telemetry.rows.size(); ++r) {
            const double v = c.telemetry.get(r, "submit_fps");
            if (std::isfinite(v) && v > 0.0) sub.push_back(v);
        }
        if (!sub.empty()) return median(std::move(sub));
    }
    return fpsMean > 0.0 ? fpsMean : 0.0;
}

// Per-second series: output fps, worst interval, hitches, the interface-style
// 1% low (P99 of the last 10 s), the slowest-1% average over the same window
// and the telemetry sample of that second.
Value perSecond(Context& c, Object& summary) {
    Array series;
    if (c.frames.empty() && c.telemetry.rows.empty()) return series;
    const double end = std::max(c.durationMs, c.frames.empty() ? 0.0 : c.frames.back().t);
    // Whole seconds only: a trailing partial second would read as a drop.
    const size_t seconds = std::max<size_t>(1, size_t(std::floor(end / 1000.0)));
    std::vector<std::vector<double>> intervals(seconds);
    std::vector<int> hitches(seconds), real(seconds), gen(seconds);
    for (const auto& f : c.frames) {
        if (f.t < 0) continue;
        const size_t s = size_t(f.t / 1000.0);
        if (s >= seconds) continue;
        if (f.dt > 0) intervals[s].push_back(f.dt);
        if (f.hitch) ++hitches[s];
        if (f.kind == 1) ++real[s]; else if (f.kind == 2) ++gen[s];
    }
    std::map<size_t, size_t> telemetryRow;
    std::map<size_t, int64_t> scanoutDropsDeltaBySec, scanoutRepeatsDeltaBySec;
    const bool hasScanoutDrops = c.telemetry.index.count("scanout_drops") > 0;
    const bool hasScanoutRepeats = c.telemetry.index.count("scanout_repeats") > 0;
    ScanoutCounterAcc perSecDrops, perSecRepeats;
    for (size_t r = 0; r < c.telemetry.rows.size(); ++r) {
        const bool rowSup = telemetryRowScanoutSupported(c.telemetry, r);
        const double drops = hasScanoutDrops ? telemetrySlotCounter(c.telemetry, r, "scanout_drops") : NAN;
        const double repeats = hasScanoutRepeats ? telemetrySlotCounter(c.telemetry, r, "scanout_repeats") : NAN;
        const int64_t dDrops = perSecDrops.observe(drops, rowSup, true);
        const int64_t dReps = perSecRepeats.observe(repeats, rowSup, true);
        const double host = c.telemetry.get(r, "host");
        if (!std::isfinite(host)) continue;
        const double t = (host - double(c.trace.started)) / 10000.0;
        if (t >= 0) {
            const size_t sec = size_t(t / 1000.0);
            telemetryRow[sec] = r;
            if (rowSup && drops >= 0.0) scanoutDropsDeltaBySec[sec] += dDrops;
            if (rowSup && repeats >= 0.0) scanoutRepeatsDeltaBySec[sec] += dReps;
        }
    }
    std::vector<double> lowP99, lowAvg;
    for (size_t s = 0; s < seconds; ++s) {
        Object o;
        o["s"] = s;
        o["presents"] = intervals[s].size();
        o["real"] = real[s]; o["generated"] = gen[s];
        o["hitches"] = hitches[s];
        o["maxIntervalMs"] = round3(intervals[s].empty() ? 0 : *std::max_element(intervals[s].begin(), intervals[s].end()));
        std::vector<double> window;
        for (size_t w = s >= 9 ? s - 9 : 0; w <= s; ++w) window.insert(window.end(), intervals[w].begin(), intervals[w].end());
        if (window.size() >= 30) {
            const Dist d = distOf(window);
            std::sort(window.begin(), window.end(), std::greater<double>());
            const size_t n = std::max<size_t>(1, window.size() / 100);
            const double avg = std::accumulate(window.begin(), window.begin() + long(n), 0.0) / double(n);
            o["low1P99Fps"] = round1(1000.0 / d.p99);
            o["low1AvgFps"] = round1(1000.0 / avg);
            if (s >= 10) { lowP99.push_back(1000.0 / d.p99); lowAvg.push_back(1000.0 / avg); }
        }
        if (const auto it = telemetryRow.find(s); it != telemetryRow.end()) {
            const size_t r = it->second;
            for (const char* column : {"cpu_total", "cpu_veyra", "gpu_busy_max", "gpu_veyra_max", "gpu_others_max", "gpu_top_other_util",
                                       "nv_clock_mhz", "nv_power_w", "nv_temp_c", "nv_throttle", "gpu_veyra_dedicated_mib", "ui_gap_ms",
                                       "submit_fps", "low1_fps", "capture_fps"}) {
                const double v = c.telemetry.get(r, column);
                if (std::isfinite(v)) o[column] = round1(v);
            }
            if (telemetryRowScanoutSupported(c.telemetry, r)) {
                if (const double v = c.telemetry.get(r, "scanout_fps"); std::isfinite(v) && v > 0.0) o["scanout_fps"] = round1(v);
                if (const double v = c.telemetry.get(r, "scanout_low1_fps"); std::isfinite(v) && v > 0.0) o["scanout_low1_fps"] = round1(v);
            }
            if (scanoutDropsDeltaBySec.contains(s)) o["scanout_drops_delta"] = scanoutDropsDeltaBySec.at(s);
            if (scanoutRepeatsDeltaBySec.contains(s)) o["scanout_repeats_delta"] = scanoutRepeatsDeltaBySec.at(s);
            const std::string name = c.telemetry.text(r, "gpu_top_other_name");
            if (!name.empty()) o["gpu_top_other_name"] = name;
        }
        series.push_back(Value(std::move(o)));
    }
    // R17 evidence: how much the interface-style 1% low swings compared with
    // the slowest-1% average over the same windows.
    if (lowP99.size() >= 5) {
        const auto range = [](const std::vector<double>& v) {
            const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
            return *hi > 0 ? (*hi - *lo) / *hi : 0.0;
        };
        summary["low1P99Swing"] = round3(range(lowP99));
        summary["low1AvgSwing"] = round3(range(lowAvg));
    }
    return series;
}

Value telemetryMetrics(Context& c) {
    Object o;
    const auto& t = c.telemetry;
    if (t.rows.empty()) return o;
    o["rows"] = t.rows.size();
    for (const char* column : {"cpu_total", "cpu_veyra", "gpu_busy_max", "gpu_veyra_max", "gpu_others_max", "nv_util", "nv_clock_mhz",
                               "nv_mem_clock_mhz", "nv_temp_c", "nv_power_w", "nv_power_limit_w", "gpu_veyra_dedicated_mib",
                               "gpu_adapter_dedicated_mib", "nv_mem_used_mib", "ui_gap_ms", "submit_fps", "low1_fps", "capture_fps",
                               "scanout_fps", "scanout_low1_fps", "veyra_private_mib"}) {
        const bool positiveOnly = std::strcmp(column, "scanout_fps") == 0 || std::strcmp(column, "scanout_low1_fps") == 0;
        std::vector<double> v;
        for (size_t r = 0; r < t.rows.size(); ++r) {
            if (positiveOnly && !telemetryRowScanoutSupported(t, r)) continue;
            const double x = t.get(r, column);
            if (std::isfinite(x) && (!positiveOnly || x > 0.0)) v.push_back(x);
        }
        if (!v.empty()) o[column] = distJson(distOf(v));
    }
    // The other processes that used the GPU most.
    std::map<std::string, std::pair<int, double>> others;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const auto name = t.text(r, "gpu_top_other_name");
        const double util = t.get(r, "gpu_top_other_util", 0);
        if (name.empty() || util < 5) continue;
        auto& entry = others[name];
        ++entry.first;
        entry.second = std::max(entry.second, util);
    }
    Array top;
    std::vector<std::pair<std::string, std::pair<int, double>>> list(others.begin(), others.end());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second.first > b.second.first; });
    for (size_t i = 0; i < std::min<size_t>(5, list.size()); ++i)
        top.push_back(Object{{{"process", list[i].first}, {"seconds", list[i].second.first}, {"peakPercent", round1(list[i].second.second)}}});
    o["topOtherGpuProcesses"] = top;
    // NVIDIA clock-event reasons seen (bit -> seconds).
    std::map<int, int> reasons;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const double v = t.get(r, "nv_throttle");
        if (!std::isfinite(v)) continue;
        const auto bits = uint64_t(v);
        for (int b = 0; b < 12; ++b) if (bits & (1ull << b)) ++reasons[b];
    }
    static const char* reasonNames[] = {"GpuIdle", "ApplicationsClocksSetting", "SwPowerCap", "HwSlowdown", "SyncBoost", "SwThermalSlowdown",
                                        "HwThermalSlowdown", "HwPowerBrakeSlowdown", "DisplayClockSetting", "undocumented-bit9",
                                        "undocumented-bit10", "undocumented-bit11"};
    Object r;
    for (const auto& [bit, seconds] : reasons) r[reasonNames[bit]] = seconds;
    o["nvidiaClockReasonsSeconds"] = r;
    return o;
}

// Display side from the per-second telemetry & log lines (DXGI frame statistics; no admin).
Value displayMetrics(Context& c, Object& summary) {
    Object o;
    std::vector<double> scanP50, scanP95, refresh, presentCalls, dxgiPresents, refreshes, replaced;
    std::map<int, int> composition;
    int vrrActive = 0, vrrLines = 0;
    bool hasLogScanout = false;
    for (const auto& l : c.log) {
        if (l.tag == "display-latency") {
            const double p50 = l.d("presentToScanoutP50Ms"), p95 = l.d("presentToScanoutP95Ms"), samples = l.d("samples", 0);
            if (samples > 0) { scanP50.push_back(p50); scanP95.push_back(p95); }
            const double replacements = l.d("replacedAtLeast");
            if (l.s("vrrActive") != "true" && replacements >= 0.0) replaced.push_back(replacements);
            ++composition[int(l.d("compositionMode", -1))];
            const double hz = l.d("refreshHz");
            if (std::isfinite(hz) && hz > 0.0) refresh.push_back(hz);
            ++vrrLines;
            if (l.s("vrrActive") == "true") ++vrrActive;
            if (l.kv.count("displayedFps") || l.kv.count("scanoutDrops") || l.kv.count("scanoutRepeats"))
                hasLogScanout = true;
        } else if (l.tag == "display-stats") {
            presentCalls.push_back(l.d("presentCalls", 0));
            dxgiPresents.push_back(l.d("dxgiPresentCount", 0));
            refreshes.push_back(l.d("refreshes", 0));
        }
    }
    o["presentToScanoutP50Ms"] = distJson(distOf(scanP50));
    o["presentToScanoutP95Ms"] = distJson(distOf(scanP95));
    const double logRefreshHz = median(refresh);
    o["refreshHz"] = round3(logRefreshHz);
    Object comp;
    for (const auto& [mode, n] : composition) {
        static const char* names[] = {"composed", "overlay", "none", "failure"};
        comp[mode >= 0 && mode <= 3 ? names[mode] : "unknown"] = n;
    }
    o["compositionModeSeconds"] = comp;
    o["vrrActiveSeconds"] = vrrActive;
    o["vrrSampledSeconds"] = vrrLines;
    o["presentCallsPerSecond"] = distJson(distOf(presentCalls));
    o["dxgiPresentsPerSecond"] = distJson(distOf(dxgiPresents));
    o["refreshesPerSecond"] = distJson(distOf(refreshes));
    double replacedTotal = std::accumulate(replaced.begin(), replaced.end(), 0.0);
    o["replacedAtLeast"] = replaced.empty() ? Value{} : Value(replacedTotal);

    // True DXGI scanout monitoring: telemetry.csv first, [display-latency] fallback.
    const double warmupMs = c.options.warmupSeconds * 1000.0;
    const double sessionStartMs = (!c.frames.empty() && c.frames.front().t > 500.0) ? c.frames.front().t : 0.0;
    const auto isSteadyMs = [&](double tMs) {
        if (!std::isfinite(tMs) || tMs - sessionStartMs < warmupMs) return false;
        for (double rt : c.resetTimes) if (tMs >= rt && tMs - rt < warmupMs) return false;
        return true;
    };

    const auto& t = c.telemetry;
    const bool hasTelScanoutCols = !t.rows.empty() &&
        (t.index.count("scanout_supported") > 0 || t.index.count("scanout_fps") > 0 ||
         t.index.count("scanout_low1_fps") > 0 || t.index.count("scanout_drops") > 0 ||
         t.index.count("scanout_repeats") > 0 || t.index.count("scanout_displayed") > 0 ||
         t.index.count("scanout_multi_repeats") > 0);

    std::string source = "none";
    int totalSeconds = 0, supportedSeconds = 0, steadySeconds = 0;
    int composedSeconds = 0, displayLockActiveSeconds = 0;
    int slotCounterSeconds = 0, steadySlotCounterSeconds = 0;
    std::vector<double> fpsSteady, fpsAll, low1Steady, low1All, telRefresh;
    int64_t displayedTotal = 0, displayedSteady = 0;
    int64_t dropsTotal = 0, dropsSteady = 0;
    int64_t repeatsTotal = 0, repeatsSteady = 0;
    int64_t multiRepeatsTotal = 0, multiRepeatsSteady = 0;

    for (size_t r = 0; r < t.rows.size(); ++r) {
        const double hz = t.get(r, "display_refresh_hz");
        if (std::isfinite(hz) && hz > 0.0) telRefresh.push_back(hz);
    }

    if (hasTelScanoutCols) {
        source = "telemetry";
        totalSeconds = int(t.rows.size());
        const bool hasComposedCol = t.index.count("scanout_composed") > 0;
        const bool hasCompModeCol = t.index.count("composition_mode") > 0;
        const bool hasLockCol = t.index.count("display_lock_active") > 0;
        const bool hasDisplayedCol = t.index.count("scanout_displayed") > 0;
        const bool hasDropsCol = t.index.count("scanout_drops") > 0;
        const bool hasRepeatsCol = t.index.count("scanout_repeats") > 0;
        const bool hasMultiCol = t.index.count("scanout_multi_repeats") > 0;
        const double firstUtcMs = t.get(0, "utc_ms");
        ScanoutCounterAcc accDisplayed, accDrops, accRepeats, accMulti;
        for (size_t r = 0; r < t.rows.size(); ++r) {
            double tMs = NAN;
            const double host = t.get(r, "host");
            if (c.trace.started > 0 && std::isfinite(host) && host > 0.0) {
                tMs = (host - double(c.trace.started)) / 10000.0;
            } else {
                const double utc = t.get(r, "utc_ms");
                if (std::isfinite(firstUtcMs) && std::isfinite(utc)) tMs = (utc - firstUtcMs) + 1000.0;
                else tMs = double(r + 1) * 1000.0;
            }
            const bool rowSupported = telemetryRowScanoutSupported(t, r);
            const bool steadyRow = isSteadyMs(tMs);
            if (rowSupported) {
                ++supportedSeconds;
                if (steadyRow) ++steadySeconds;
                if (const double sfps = t.get(r, "scanout_fps"); std::isfinite(sfps) && sfps > 0.0) {
                    fpsAll.push_back(sfps);
                    if (steadyRow) fpsSteady.push_back(sfps);
                }
                if (const double slow1 = t.get(r, "scanout_low1_fps"); std::isfinite(slow1) && slow1 > 0.0) {
                    low1All.push_back(slow1);
                    if (steadyRow) low1Steady.push_back(slow1);
                }
            }
            if (hasDisplayedCol) accDisplayed.observe(t.get(r, "scanout_displayed"), rowSupported, steadyRow);
            const double drops = hasDropsCol ? telemetrySlotCounter(t, r, "scanout_drops") : NAN;
            const double repeats = hasRepeatsCol ? telemetrySlotCounter(t, r, "scanout_repeats") : NAN;
            if (rowSupported && drops >= 0.0 && repeats >= 0.0) {
                ++slotCounterSeconds;
                if (steadyRow) ++steadySlotCounterSeconds;
            }
            accDrops.observe(drops, rowSupported, steadyRow);
            accRepeats.observe(repeats, rowSupported, steadyRow);
            if (hasMultiCol) accMulti.observe(telemetrySlotCounter(t, r, "scanout_multi_repeats"), rowSupported, steadyRow);
            bool rowComposed = false;
            if (hasComposedCol) {
                const double cv = t.get(r, "scanout_composed");
                rowComposed = std::isfinite(cv) && cv >= 0.5;
            } else if (hasCompModeCol) {
                const double cm = t.get(r, "composition_mode");
                rowComposed = std::isfinite(cm) && int(std::llround(cm)) == 0;
            }
            if (rowComposed) ++composedSeconds;
            if (hasLockCol) {
                const double lv = t.get(r, "display_lock_active");
                if (std::isfinite(lv) && lv >= 0.5) ++displayLockActiveSeconds;
            }
        }
        displayedTotal = accDisplayed.total;
        displayedSteady = accDisplayed.steady;
        dropsTotal = accDrops.total;
        dropsSteady = accDrops.steady;
        repeatsTotal = accRepeats.total;
        repeatsSteady = accRepeats.steady;
        multiRepeatsTotal = accMulti.total;
        multiRepeatsSteady = accMulti.steady;
    } else if (hasLogScanout) {
        source = "display-latency";
        for (const auto& l : c.log) {
            if (l.tag != "display-latency") continue;
            if (!l.kv.count("displayedFps") && !l.kv.count("scanoutDrops") && !l.kv.count("scanoutRepeats")) continue;
            ++totalSeconds;
            const double dfps = l.d("displayedFps");
            const bool fixedSlotCounts = l.s("vrrActive") != "true";
            const double ldrops = fixedSlotCounts ? l.d("scanoutDrops") : NAN;
            const double lreps = fixedSlotCounts ? l.d("scanoutRepeats") : NAN;
            const bool rowSupported = (std::isfinite(dfps) && dfps > 0.0) || (std::isfinite(ldrops) && ldrops > 0.0);
            const bool steadyRow = !std::isfinite(l.t) || isSteadyMs(l.t);
            if (rowSupported) {
                ++supportedSeconds;
                if (steadyRow) ++steadySeconds;
                if (std::isfinite(dfps) && dfps > 0.0) {
                    fpsAll.push_back(dfps);
                    if (steadyRow) fpsSteady.push_back(dfps);
                }
                if (ldrops >= 0.0 && lreps >= 0.0) {
                    ++slotCounterSeconds;
                    if (steadyRow) ++steadySlotCounterSeconds;
                }
                const int64_t dStep = std::isfinite(ldrops) && ldrops > 0.0 ? int64_t(std::llround(ldrops)) : 0;
                const int64_t rStep = std::isfinite(lreps) && lreps > 0.0 ? int64_t(std::llround(lreps)) : 0;
                dropsTotal += dStep;
                repeatsTotal += rStep;
                if (steadyRow) {
                    dropsSteady += dStep;
                    repeatsSteady += rStep;
                }
            }
            if (int(l.d("compositionMode", -1)) == 0) ++composedSeconds;
        }
    }

    // Parse [display-lock] log lines (cumulative per session) for dropped/missed counts
    // and fallback displayLockActiveSeconds when telemetry lacks display_lock_active.
    int64_t displayLockDropped = 0, displayLockMissed = 0;
    int displayLockLogSeconds = 0;
    {
        bool dlHasPrev = false;
        uint64_t dlPrevDropped = 0, dlPrevMissed = 0;
        for (const auto& l : c.log) {
            if (l.tag != "display-lock") continue;
            ++displayLockLogSeconds;
            const double dFrames = l.d("frames", 0.0);
            const double dDrop = l.d("dropped", 0.0);
            const double dMiss = l.d("missed", 0.0);
            const uint64_t curDrop = (std::isfinite(dDrop) && dDrop >= 0.0) ? uint64_t(std::llround(dDrop)) : 0u;
            const uint64_t curMiss = (std::isfinite(dMiss) && dMiss >= 0.0) ? uint64_t(std::llround(dMiss)) : 0u;
            if (!dlHasPrev) {
                dlHasPrev = true;
                if (dFrames <= 300.0) {
                    displayLockDropped += int64_t(curDrop);
                    displayLockMissed += int64_t(curMiss);
                }
                dlPrevDropped = curDrop;
                dlPrevMissed = curMiss;
            } else {
                displayLockDropped += int64_t(curDrop >= dlPrevDropped ? (curDrop - dlPrevDropped) : curDrop);
                displayLockMissed += int64_t(curMiss >= dlPrevMissed ? (curMiss - dlPrevMissed) : curMiss);
                dlPrevDropped = curDrop;
                dlPrevMissed = curMiss;
            }
        }
    }
    if (t.index.count("display_lock_active") == 0 && displayLockLogSeconds > 0)
        displayLockActiveSeconds = displayLockLogSeconds;

    // Best refreshHz: telemetry -> [display-latency] log -> snapshot primary display.
    double scanoutRefreshHz = !telRefresh.empty() ? median(telRefresh) : logRefreshHz;
    if (!(scanoutRefreshHz > 0.0)) {
        for (const auto& d : c.snapshot["system"]["displays"].array()) {
            const double hz = d["refreshHz"].number(0.0);
            if (hz > 0.0 && (d["primary"].boolean(false) || !(scanoutRefreshHz > 0.0))) {
                scanoutRefreshHz = hz;
                if (d["primary"].boolean(false)) break;
            }
        }
    }
    if (!(logRefreshHz > 0.0) && scanoutRefreshHz > 0.0) o["refreshHz"] = round3(scanoutRefreshHz);

    const Dist fpsDist = distOf(!fpsSteady.empty() ? fpsSteady : fpsAll);
    const Dist low1Dist = distOf(!low1Steady.empty() ? low1Steady : low1All);
    const double fpsMean = fpsDist.n ? round3(fpsDist.mean) : -1.0;
    const double low1FpsP50 = low1Dist.n ? round3(low1Dist.p50) : -1.0;
    const double low1FpsMin = low1Dist.n ? round3(low1Dist.min) : -1.0;

    const bool hasData = !t.rows.empty() || !c.snapshot.isNull() || source != "none";
    const bool supported = supportedSeconds > 0;
    std::string unsupportedReason;
    if (!supported) {
        const auto& iface = c.snapshot["interface"];
        const std::string fgBackend = iface["fgBackendName"].string();
        const bool fgOn = iface["fgEnabled"].boolean(false) || iface["fgActive"].boolean(false) ||
                          (!iface["fgEnabled"].isBool() && iface["fgMultiplier"].number(0.0) > 1.0);
        bool xessTrace = false;
        for (const auto& e : c.trace.events)
            if (e.kind == K::XessPresent || e.kind == K::XessSleep || e.kind == K::XessBind) { xessTrace = true; break; }
        const bool isXess = xessTrace || iface["presentationOwned"].boolean(false) ||
                            (_stricmp(fgBackend.c_str(), "xess") == 0 && (fgOn || !iface["fgEnabled"].isBool()));
        const Value& ds = iface["displaySync"];
        const bool isTearing = (ds.isNumber() && int(std::llround(ds.number(-1.0))) == 0) ||
                               (ds.isString() && _stricmp(ds.string().c_str(), "tearing") == 0) ||
                               iface["allowTearing"].boolean(false);
        if (isXess) unsupportedReason = "xess";
        else if (isTearing) unsupportedReason = "tearing";
        else unsupportedReason = "no-data";
    }

    const double dropsPerMinute = steadySlotCounterSeconds > 0
        ? round3(double(dropsSteady) / (double(steadySlotCounterSeconds) / 60.0)) : 0.0;
    const int compDenom = supportedSeconds > 0 ? supportedSeconds : totalSeconds;
    const bool composed = composedSeconds > 0 && compDenom > 0 && composedSeconds * 2 >= compDenom;
    const bool displayLockActive = displayLockActiveSeconds > 0;
    const bool lowRefreshTarget = scanoutRefreshHz >= 50.0 && scanoutRefreshHz <= 130.0;

    const double expectedFps = expectedScanoutOutputFps(c, fpsMean);
    const double low1Threshold = scanoutLow1Threshold(scanoutRefreshHz, expectedFps, fpsMean);
    const bool fullRefreshOutput = (scanoutRefreshHz > 0.0 && expectedFps >= scanoutRefreshHz * 0.85);

    std::string verdict;
    if (!supported || supportedSeconds == 0) {
        verdict = "unsupported";
    } else if (dropsSteady >= 5 || dropsPerMinute >= 6.0 || (fullRefreshOutput && multiRepeatsSteady >= 3) ||
               (low1FpsP50 > 0.0 && low1Threshold > 0.0 && low1FpsP50 < low1Threshold * 0.90)) {
        verdict = "fail";
    } else if (dropsSteady > 0 || (fullRefreshOutput && multiRepeatsSteady > 0) ||
               (low1FpsP50 > 0.0 && low1Threshold > 0.0 && low1FpsP50 < low1Threshold)) {
        verdict = "warn";
    } else if (slotCounterSeconds < supportedSeconds) {
        verdict = "inconclusive";
    } else {
        verdict = "pass";
    }

    Object sc;
    sc["hasData"] = hasData;
    sc["supported"] = supported;
    sc["unsupportedReason"] = unsupportedReason;
    sc["source"] = source;
    sc["supportedSeconds"] = supportedSeconds;
    sc["totalSeconds"] = totalSeconds;
    sc["steadySeconds"] = steadySeconds;
    sc["refreshHz"] = round3(scanoutRefreshHz);
    sc["fps"] = distJson(fpsDist);
    sc["low1Fps"] = distJson(low1Dist);
    sc["fpsMean"] = fpsMean;
    sc["low1FpsP50"] = low1FpsP50;
    sc["low1FpsMin"] = low1FpsMin;
    sc["displayedTotal"] = displayedTotal;
    sc["displayedSteady"] = displayedSteady;
    sc["slotCounterSeconds"] = slotCounterSeconds;
    sc["dropsTotal"] = slotCounterSeconds ? Value(dropsTotal) : Value{};
    sc["dropsSteady"] = steadySlotCounterSeconds ? Value(dropsSteady) : Value{};
    sc["dropsPerMinute"] = steadySlotCounterSeconds ? Value(dropsPerMinute) : Value{};
    sc["repeatsTotal"] = slotCounterSeconds ? Value(repeatsTotal) : Value{};
    sc["repeatsSteady"] = steadySlotCounterSeconds ? Value(repeatsSteady) : Value{};
    sc["multiRepeatsTotal"] = slotCounterSeconds ? Value(multiRepeatsTotal) : Value{};
    sc["multiRepeatsSteady"] = steadySlotCounterSeconds ? Value(multiRepeatsSteady) : Value{};
    sc["composedSeconds"] = composedSeconds;
    sc["composed"] = composed;
    sc["displayLockActiveSeconds"] = displayLockActiveSeconds;
    sc["displayLockActive"] = displayLockActive;
    sc["displayLockDropped"] = displayLockDropped;
    sc["displayLockMissed"] = displayLockMissed;
    sc["lowRefreshTarget"] = lowRefreshTarget;
    sc["verdict"] = verdict;
    o["scanout"] = sc;

    summary["scanoutSupported"] = supported;
    summary["scanoutFps"] = fpsMean;
    summary["scanoutLow1Fps"] = low1FpsP50;
    summary["scanoutDrops"] = sc["dropsSteady"];
    summary["scanoutDropsTotal"] = sc["dropsTotal"];
    summary["scanoutRepeats"] = sc["repeatsSteady"];
    summary["scanoutMultiRepeats"] = sc["multiRepeatsSteady"];
    summary["scanoutVerdict"] = verdict;

    return o;
}

// ---------------------------------------------------------------- GPU timeline
// GpuClock events pair a queue timestamp with the trace clock once a second
// (ID3D12CommandQueue::GetClockCalibration). With them a GPU stamp can be placed
// on the host timeline: the end of the present blit (when a frame can flip), and
// the first GPU work of a source frame. Chain gaps need no calibration.
Value gpuTimelineMetrics(Context& c) {
    Object o;
    std::map<uint64_t, std::vector<std::pair<uint64_t, int64_t>>> pairs;   // frequency → (gpu ticks, host)
    size_t pairCount = 0;
    for (const auto& e : c.trace.events)
        if (e.kind == K::GpuClock && e.gpuFrequency && e.gpuBegin && e.host > 0) { pairs[e.gpuFrequency].emplace_back(e.gpuBegin, e.host); ++pairCount; }
    for (auto& [frequency, list] : pairs) std::sort(list.begin(), list.end());
    // Host time (100 ns) of a GPU stamp from the nearest pair of the same clock.
    const auto toHost = [&](uint64_t ticks, uint64_t frequency) -> int64_t {
        const auto it = pairs.find(frequency);
        if (!ticks || it == pairs.end() || it->second.empty()) return 0;
        const auto& list = it->second;
        auto j = std::lower_bound(list.begin(), list.end(), std::make_pair(ticks, std::numeric_limits<int64_t>::min()));
        if (j == list.end()) --j;
        else if (j != list.begin() && ticks - std::prev(j)->first < j->first - ticks) --j;
        const int64_t delta = int64_t(ticks) - int64_t(j->first);
        return j->second + int64_t(double(delta) * 1e7 / double(frequency));
    };
    o["clockPairs"] = pairCount;
    const double warmup = c.options.warmupSeconds * 1000.0;
    struct Chain { uint64_t begin = UINT64_MAX, end = 0, frequency = 0; };
    using Key = std::tuple<uint64_t, uint64_t, uint64_t, uint64_t>;   // session, revision, epoch, source
    std::map<Key, Chain> chains;
    std::map<Key, std::vector<std::tuple<uint64_t, uint64_t, uint64_t>>> blits;  // begin, end, frequency per source frame
    std::map<Key, std::vector<const Ev*>> presents;
    std::map<Key, int64_t> process;
    for (const auto& e : c.trace.events) {
        const Key key{e.session, e.revision, e.epoch, e.source};
        if (e.kind == K::Gpu && e.gpuFrequency && e.gpuBegin && e.gpuEnd >= e.gpuBegin) {
            if (c.trace.stages[e.stage] == "Blit") { blits[key].emplace_back(e.gpuBegin, e.gpuEnd, e.gpuFrequency); continue; }
            auto& ch = chains[key];
            if (ch.frequency && ch.frequency != e.gpuFrequency) continue;
            ch.frequency = e.gpuFrequency; ch.begin = std::min(ch.begin, e.gpuBegin); ch.end = std::max(ch.end, e.gpuEnd);
        } else if (e.kind == K::Present) presents[key].push_back(&e);
        else if (e.kind == K::Source && e.processHost > 0) process[key] = e.processHost;
    }
    // Idle time of the processing engine between consecutive source frames' work.
    std::vector<Chain> ordered;
    for (const auto& [key, ch] : chains) if (ch.end > ch.begin) ordered.push_back(ch);
    std::sort(ordered.begin(), ordered.end(), [](const Chain& a, const Chain& b) { return a.begin < b.begin; });
    std::vector<double> idle;
    double idleTotal = 0, spanTotal = 0;
    for (size_t i = 1; i < ordered.size(); ++i) {
        const auto& a = ordered[i - 1];
        const auto& b = ordered[i];
        if (a.frequency != b.frequency) continue;
        const double gap = (double(int64_t(b.begin) - int64_t(a.end))) * 1000.0 / double(b.frequency);
        const double span = (double(int64_t(b.begin) - int64_t(a.begin))) * 1000.0 / double(b.frequency);
        if (!(span > 0) || span > 1000) continue;   // a pause or reset between them
        idle.push_back(std::max(0.0, gap));
        idleTotal += std::max(0.0, gap); spanTotal += span;
    }
    o["chainIdleMs"] = distJson(distOf(idle));
    o["chainIdleShare"] = spanTotal > 0 ? round3(idleTotal / spanTotal) : 0.0;
    if (pairs.empty()) { o["calibrated"] = false; return o; }
    o["calibrated"] = true;
    // Engine took the source frame → its first GPU work began.
    std::vector<double> toFirst;
    for (const auto& [key, ch] : chains) {
        const auto it = process.find(key);
        if (it == process.end() || ch.end <= ch.begin) continue;
        if (ms(c, it->second) < warmup) continue;
        const int64_t begin = toHost(ch.begin, ch.frequency);
        if (begin > 0) toFirst.push_back(double(begin - it->second) / 10000.0);
    }
    o["processToFirstGpuMs"] = distJson(distOf(toFirst));
    // Present call → the frame's present blit finished on the GPU (it can flip).
    std::vector<double> real, generated;
    for (auto& [key, list] : presents) {
        auto bl = blits.find(key);
        if (bl == blits.end() || bl->second.size() != list.size()) continue;
        auto& gpu = bl->second;
        std::sort(gpu.begin(), gpu.end());
        std::sort(list.begin(), list.end(), [](const Ev* a, const Ev* b) { return a->presentBeginHost < b->presentBeginHost; });
        for (size_t i = 0; i < list.size(); ++i) {
            const Ev* p = list[i];
            const int64_t call = p->presentCallHost > 0 ? p->presentCallHost : p->presentBeginHost;
            if (call <= 0 || ms(c, call) < warmup) continue;
            const int64_t end = toHost(std::get<1>(gpu[i]), std::get<2>(gpu[i]));
            if (end <= 0) continue;
            (p->frameKind == 2 ? generated : real).push_back(double(end - call) / 10000.0);
        }
    }
    Object flippable;
    flippable["real"] = distJson(distOf(real));
    flippable["generated"] = distJson(distOf(generated));
    o["presentToFlippableMs"] = flippable;
    return o;
}

Value logMetrics(Context& c) {
    Object o;
    std::map<std::string, int> tags;
    int errors = 0, warnings = 0;
    Array firstErrors;
    std::vector<double> stalls, vram, budget, fgBatch, gpuReady;
    std::map<std::string, int> gpuStalls;
    double admitted = 0, rejected = 0;
    double fgCandidates = 0, fgValid = 0, fgInvalid = 0;
    int captureLost = 0, captureReconnect = 0;
    std::vector<double> driverAge;
    int64_t dlFrames = 0, dlHeld = 0, dlRepeat = 0, dlDropped = 0, dlMissed = 0;
    int dlAnchoredSeconds = 0;
    {
        bool dlHasPrev = false;
        uint64_t prevFrames = 0, prevHeld = 0, prevRepeat = 0, prevDrop = 0, prevMiss = 0;
        const auto stepAcc = [](double raw, bool first, bool includeFirst, uint64_t& prev, int64_t& total) {
            const uint64_t cur = (std::isfinite(raw) && raw >= 0.0) ? uint64_t(std::llround(raw)) : 0u;
            if (first) {
                if (includeFirst) total += int64_t(cur);
                prev = cur;
            } else {
                total += int64_t(cur >= prev ? (cur - prev) : cur);
                prev = cur;
            }
        };
        for (const auto& l : c.log) {
            if (l.tag != "display-lock") continue;
            const std::string anc = l.s("anchored");
            if (anc == "true" || anc == "1") ++dlAnchoredSeconds;
            const double fr = l.d("frames", 0.0);
            const bool first = !dlHasPrev;
            const bool includeFirst = first && fr <= 300.0;
            dlHasPrev = true;
            stepAcc(fr, first, includeFirst, prevFrames, dlFrames);
            stepAcc(l.d("held", 0.0), first, includeFirst, prevHeld, dlHeld);
            stepAcc(l.d("repeat", 0.0), first, includeFirst, prevRepeat, dlRepeat);
            stepAcc(l.d("dropped", 0.0), first, includeFirst, prevDrop, dlDropped);
            stepAcc(l.d("missed", 0.0), first, includeFirst, prevMiss, dlMissed);
        }
    }
    // Video window region over time (GetWindowRgn: 0 none, 2 rectangle, 3 holes cut by
    // covers): any region keeps a fullscreen picture out of independent flip.
    std::vector<std::pair<double, int>> regions;
    Array priority;
    int priorityChanges = 0, guardEngaged = 0, lastActual = -1;
    for (const auto& l : c.log) {
        if (l.tag == "qml-window" && l.kv.count("probe") && l.kv.count("regionType") && std::isfinite(l.t))
            regions.emplace_back(l.t, int(l.d("regionType", -1)));
        if (l.tag == "gpu-priority" && l.kv.count("actual")) {
            const int actual = int(l.d("actual", -1));
            if (actual != lastActual) {
                if (lastActual >= 0) ++priorityChanges;
                if (priority.size() < 16)
                    priority.push_back(Object{{{"t", std::isfinite(l.t) ? round1(l.t / 1000.0) : -1.0}, {"requested", l.d("requested", -1)}, {"actual", actual}}});
                lastActual = actual;
            }
        }
        if (l.text.find("overload guard engaged") != std::string::npos) ++guardEngaged;
    }
    {
        Object seconds;
        double none = 0, simple = 0, complex = 0;
        std::sort(regions.begin(), regions.end());
        for (size_t i = 0; i < regions.size(); ++i) {
            const double from = std::max(0.0, regions[i].first), to = i + 1 < regions.size() ? regions[i + 1].first : c.durationMs;
            if (!(to > from)) continue;
            const double s = (std::min(to, c.durationMs) - from) / 1000.0;
            if (s <= 0) continue;
            (regions[i].second == 3 ? complex : regions[i].second == 2 ? simple : none) += s;
        }
        seconds["none"] = round1(none); seconds["simple"] = round1(simple); seconds["complex"] = round1(complex);
        o["videoWindowRegionSeconds"] = seconds;
        o["gpuPriorityTimeline"] = priority;
        o["gpuPriorityChanges"] = priorityChanges;
        o["overloadGuardEngaged"] = guardEngaged;
    }
    for (const auto& l : c.log) {
        ++tags[l.tag];
        if (l.level == 'E') { ++errors; if (firstErrors.size() < 12) firstErrors.push_back("[" + l.tag + "] " + l.text.substr(0, 240)); }
        if (l.level == 'W') ++warnings;
        if (l.tag == "engine-stall") stalls.push_back(l.d("totalMs", 0));
        if (l.tag == "gpu-stage-stall") ++gpuStalls[l.s("stage")];
        if (l.tag == "player-timing") {
            if (const double v = l.d("vramMiB"); std::isfinite(v)) vram.push_back(v);
            if (const double v = l.d("budgetMiB"); std::isfinite(v)) budget.push_back(v);
            if (const double v = l.d("gpuFgBatchP95Ms"); std::isfinite(v) && v > 0) fgBatch.push_back(v);
            if (const double v = l.d("gpuReadyP95Ms"); std::isfinite(v) && v > 0) gpuReady.push_back(v);
        }
        if (l.tag == "live-fg-admission") { admitted = std::max(admitted, l.d("admittedPairs", 0)); rejected = std::max(rejected, l.d("rejectedPairs", 0)); }
        if (l.tag == "fg-validity") { fgCandidates += l.d("candidate", 0); fgValid += l.d("valid", 0); fgInvalid += l.d("invalid", 0); }
        if (l.text.find("EC_DEVICE_LOST") != std::string::npos) ++captureLost;
        if (l.tag.rfind("capture", 0) == 0 && l.text.find("reconnect") != std::string::npos) ++captureReconnect;
        if (l.tag == "capture-driver-age") { const double v = l.d("ageMs", l.d("driverAgeMs")); if (std::isfinite(v)) driverAge.push_back(v); }
    }
    o["lines"] = c.log.size();
    o["errors"] = errors;
    o["warnings"] = warnings;
    o["firstErrors"] = firstErrors;
    o["engineStalls"] = distJson(distOf(stalls));
    Object gs;
    for (const auto& [stage, n] : gpuStalls) gs[stage.empty() ? "?" : stage] = n;
    o["gpuStageStalls"] = gs;
    o["vramMiB"] = distJson(distOf(vram));
    o["vramBudgetMiB"] = distJson(distOf(budget));
    o["gpuFgBatchP95Ms"] = distJson(distOf(fgBatch));
    o["gpuReadyP95Ms"] = distJson(distOf(gpuReady));
    o["fgAdmittedPairs"] = admitted;
    o["fgRejectedPairs"] = rejected;
    o["fgValidityCandidates"] = fgCandidates;
    o["fgValidityValid"] = fgValid;
    o["fgValidityInvalid"] = fgInvalid;
    o["captureDeviceLost"] = captureLost;
    o["captureReconnects"] = captureReconnect;
    o["captureDriverAgeMs"] = distJson(distOf(driverAge));
    o["displayLockFrames"] = dlFrames;
    o["displayLockHeld"] = dlHeld;
    o["displayLockRepeat"] = dlRepeat;
    o["displayLockDropped"] = dlDropped;
    o["displayLockMissed"] = dlMissed;
    o["displayLockAnchoredSeconds"] = dlAnchoredSeconds;
    Object top;
    std::vector<std::pair<std::string, int>> list(tags.begin(), tags.end());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    for (size_t i = 0; i < std::min<size_t>(25, list.size()); ++i) top[list[i].first] = list[i].second;
    o["tagCounts"] = top;
    return o;
}

// ---------------------------------------------------------------- rules
bool moduleLoaded(const Context& c, std::string_view name) {
    for (const auto& m : c.snapshot["system"]["modules"]["flagged"].array())
        if (_stricmp(m["module"].string().c_str(), std::string(name).c_str()) == 0) return true;
    return false;
}
std::vector<std::string> flaggedProcesses(const Context& c, std::initializer_list<std::string_view> products) {
    std::vector<std::string> out;
    for (const auto& p : c.snapshot["system"]["processes"]["flagged"].array())
        for (auto product : products) if (p["product"].string().find(product) != std::string::npos) out.push_back(p["process"].string());
    return out;
}
std::string fmt(double v, int digits = 1) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.*f", digits, v);
    return b;
}
void add(Context& c, Finding f) { c.findings.push_back(std::move(f)); }

double causeShare(const std::vector<HitchEvent>& events, int cause) {
    double total = 0, part = 0;
    for (const auto& e : events) for (int k = 0; k < CauseCount; ++k) { total += e.causeMs[size_t(k)]; if (k == cause) part += e.causeMs[size_t(k)]; }
    return total > 0 ? part / total : 0;
}

void rules(Context& c, const std::vector<HitchEvent>& events) {
    const Value report = Value(c.report);
    const auto& out = report["output"];
    const auto& tel = report["telemetry"];
    const auto& disp = report["display"];
    const auto& lg = report["log"];
    const auto& src = report["source"];
    const auto& fg = report["frameGeneration"];
    const double fps = out["averageFps"].number();
    const double hitchesPerMin = out["hitches"]["perMinute"].number();
    const double presentShare = causeShare(events, CausePresent);
    const double gpuShare = causeShare(events, CauseGpu);
    const double inputShare = causeShare(events, CauseInput);
    const double engineShare = causeShare(events, CauseEngine);

    // R1 Smooth Motion (11-18): the driver doubles presents of this process.
    if (moduleLoaded(c, "NvPresent64.dll")) {
        const double calls = disp["presentCallsPerSecond"]["p50"].number(), dxgi = disp["dxgiPresentsPerSecond"]["p50"].number();
        Finding f{"R1", "high", "NVIDIA Smooth Motion is acting on Veyra", "In NVIDIA App → Graphics → Program Settings, turn Smooth Motion off for Veyra (veyra_qml_ui.exe).",
                  "The driver frame-generation module NvPresent64.dll is loaded into the Veyra process" + (calls > 0 ? "; Present calls per second " + fmt(calls, 0) + ", DXGI count " + fmt(dxgi, 0) : std::string()),
                  "Driver frame generation doubles presents; VFG High then looks like ~30 fps (field 2026-11-18).", 100};
        add(c, f);
    }
    // R2 RTSS / GamePP injection (11-21).
    for (const auto& [module, product] : {std::pair{"RTSSHooks64.dll", "RivaTuner (RTSS)"}, std::pair{"GPP64.dll", "GamePP"},
                                          std::pair{"GameTracker64.dll", "GamePP"}}) {
        if (!moduleLoaded(c, module)) continue;
        const bool hurts = presentShare > 0.3 && hitchesPerMin > 1;
        Finding f{"R2", hurts ? "high" : "medium", std::string(product) + " injected into Veyra",
                  "Close it, or add veyra_qml_ui.exe to its exclusion list.",
                  std::string(module) + " is loaded" + (hurts ? "; during hitches " + fmt(presentShare * 100, 0) + "% of the extra time was spent in the present call" : std::string()),
                  "Overlay hooks run inside Present; the 2026-11-21 case stalled Present ~60 s.", hurts ? 90.0 : 40.0};
        f.params["product"] = product;
        add(c, std::move(f));
        break;
    }
    // R3 Driver forced V-Sync off: immediate flips while unobstructed (11-21).
    const double scanP50 = disp["presentToScanoutP50Ms"]["p50"].number(-1);
    if (scanP50 >= 0 && scanP50 < 1.0 && disp["presentToScanoutP50Ms"]["n"].number() >= 10 && disp["vrrActiveSeconds"].number() == 0)
        add(c, Finding{"R3", "medium", "The driver may be forcing V-Sync off (tearing)", "NVIDIA Control Panel → Manage 3D settings → Program Settings: set Vertical sync for veyra_qml_ui.exe to Use the 3D application setting.",
                       "Median time from present to scanout " + fmt(scanP50, 2) + " ms (on a fixed refresh rate this should be close to one refresh)", "Present-to-scanout P50 < 1 ms at fixed refresh = immediate flips.", 45});
    // R4 Display VRR follows Veyra although Veyra's own VRR is off (11-06/11-20).
    const double vrrSeconds = disp["vrrActiveSeconds"].number(), vrrSampled = disp["vrrSampledSeconds"].number();
    const bool veyraVrr = c.snapshot["interface"]["variableRefresh"].boolean(false);
    if (vrrSampled >= 10 && vrrSeconds / vrrSampled > 0.5 && !veyraVrr)
        add(c, Finding{"R4", hitchesPerMin > 2 ? "medium" : "info", "The display's variable refresh is following Veyra",
                       "If the picture flickers or looks like jelly: in the NVIDIA Control Panel set Monitor Technology for Veyra to Fixed refresh, or turn on variable refresh in Veyra so presentation matches the display.",
                       "Variable refresh active for " + fmt(vrrSeconds, 0) + "/" + fmt(vrrSampled, 0) + " s", "Driver VRR follows uneven presents; flicker/overdrive cases 11-06, 11-20.", 35});
    // R5 Periodic hitches (beat between output rate and refresh, 11-01).
    if (c.hitchOnsets.size() >= 4) {
        std::vector<double> gaps;
        for (size_t i = 1; i < c.hitchOnsets.size(); ++i) gaps.push_back(c.hitchOnsets[i] - c.hitchOnsets[i - 1]);
        const Dist g = distOf(gaps);
        // A beat shows up as pacing/present/unexplained hitches; periodic
        // frame-generation probing or rebuilds are reported by their own rules.
        const double displaySide = causeShare(events, CausePacing) + causeShare(events, CausePresent) + causeShare(events, CauseUnknown);
        if (g.mean > 1500 && g.sd / g.mean < 0.25 && displaySide > 0.5) {
            const double refresh = disp["refreshHz"].number();
            Finding f{"R5", "medium", "Hitches repeat on a fixed period (about every " + fmt(g.p50 / 1000.0, 1) + " s)",
                           "Usually a beat between the output frame rate and a refresh rate that is not a whole multiple: make the output rate equal to the refresh rate or a whole fraction of it, or turn on variable refresh.",
                           fmt(double(c.hitchOnsets.size()), 0) + " hitches, median gap " + fmt(g.p50 / 1000.0, 2) + " s (spread " + fmt(g.sd / g.mean * 100, 0) + "%)" +
                               (refresh > 0 ? "; refresh " + fmt(refresh, 2) + " Hz, output " + fmt(fps, 2) + " fps" : std::string()),
                           "Beat period ≈ 1/|f_out − f_refresh/k| (16.5 s case 2026-11-01).", 60};
            f.params["periodSeconds"] = round1(g.p50 / 1000.0);
            add(c, std::move(f));
        }
    }
    // R19 The file's own timestamps make the long intervals (variable frame rate, 11-30).
    const double sourceTimingShare = causeShare(events, CauseSource);
    if (sourceTimingShare > 0.3)
        add(c, Finding{"R19", "info", "The long gaps come from the source timestamps (variable frame rate)",
                       "These gaps are in the source (frames were dropped while recording or transcoding). The player follows the source timestamps. Use a constant-frame-rate source to judge smoothness.",
                       "Of the extra hitch time, " + fmt(sourceTimingShare * 100, 0) + "% falls on source timestamp jumps",
                       "File PTS step >= 1.5x the median at the long present interval (gta-native-2997, 2026-11-30).", 25});
    // R6 Capture arrival jitter (11-20 ITE 5G card).
    const bool capture = src["kind"].string() == "CaptureCard";
    const double sd = src["arrivalIntervalMs"]["sd"].number(), p99 = src["arrivalIntervalMs"]["p99"].number(), med = src["arrivalIntervalMs"]["p50"].number();
    if (capture && med > 0 && sd > 1.0 && p99 > 1.3 * med)
        add(c, Finding{"R6", inputShare > 0.3 ? "high" : "medium", "The capture card delivers frames unevenly", "Try another USB port (a motherboard USB 3 port), another cable, and turn off USB selective suspend. Compare with another capture card.",
                       "Median arrival interval " + fmt(med, 2) + " ms, standard deviation " + fmt(sd, 2) + " ms, P99 " + fmt(p99, 2) + " ms", "Arrival SD > 1 ms (ITE 048d:900c case 2026-11-20).", 55});
    // R7 Capture clock drift (#268).
    const double drift = src["clockDriftPpm"].number(0);
    if (capture && std::abs(drift) > 300)
        add(c, Finding{"R7", "medium", "The capture card's clock drifts against the system clock", "If the frame rate halves after hours, unplug and replug the capture card; you can also report it to the card's maker.",
                       "Device timestamps drift from the system clock by about " + fmt(drift, 0) + " ppm", "Device PTS drift; halved fps after hours (#268).", 30});
    // R8 Dedup judging unstable: duplicates skipped only part of the time.
    const double accepted = src["accepted"].number(), dedup = src["skipped"]["ContentDedup"].number(0), half = src["skipped"]["CaptureHalfRate"].number(0);
    if (accepted + dedup > 300 && dedup > 0) {
        const double share = dedup / (accepted + dedup);
        if (share > 0.05 && share < 0.42)
            add(c, Finding{"R8", "medium", "Deduplication decisions are unstable", "For 30 fps games use “60→30” instead, or switch the capture format to NV12/P010 and try automatic deduplication again.",
                           "Dedup dropped " + fmt(share * 100, 0) + "% of input frames (about 50% is expected for steady 30 fps content)", "RGB24/T911 4K60 false-new cases (11-18, 11-02).", 35});
    }
    (void)half;
    // R9 Frame generation over budget.
    const double discardShare = fg["discardedGeneratedShare"].number();
    const double skippedShare = fg["skippedShare"].number();
    const double rejected = lg["fgRejectedPairs"].number(), admitted = lg["fgAdmittedPairs"].number();
    const double fgP95 = lg["gpuFgBatchP95Ms"]["p50"].number();
    const double interval = c.sourceIntervalMs;
    const bool overBudget = discardShare > 0.05 || skippedShare > 0.05 || (admitted + rejected > 100 && rejected / (admitted + rejected) > 0.05) ||
                            (interval > 0 && fgP95 > 0.9 * interval);
    if (overBudget)
        add(c, Finding{"R9", "high", "Frame generation exceeds the GPU budget", "Lower the frame-generation quality (VFG High to Medium) or the multiplier, drop one NR layer, or set internal processing to 1080p or Auto.",
                       "Generated frames discarded " + fmt(discardShare * 100, 1) + "%, frame generation skipped before evaluation " + fmt(skippedShare * 100, 1) + "%" + (admitted + rejected > 0 ? ", frame-generation pairs rejected " + fmt(rejected, 0) + "/" + fmt(admitted + rejected, 0) : std::string()) +
                           (fgP95 > 0 ? ", frame-generation GPU P95 " + fmt(fgP95, 2) + " ms (source interval " + fmt(interval, 2) + " ms)" : std::string()),
                       "Generated frames discarded/rejected or FG P95 near the source interval.", 85});
    if (overBudget && c.hitchOnsets.size() >= 4) {
        std::vector<double> gaps;
        for (size_t i = 1; i < c.hitchOnsets.size(); ++i) gaps.push_back(c.hitchOnsets[i] - c.hitchOnsets[i - 1]);
        const Dist g = distOf(gaps);
        if (g.mean > 1000 && g.sd / g.mean < 0.3 && !c.findings.empty() && c.findings.back().id == "R9")
            c.findings.back().evidence += "; hitches about every " + fmt(g.p50 / 1000.0, 1) + " s in a burst (periodic retry after frame generation was rejected)";
    }
    else if (gpuShare > 0.5 && hitchesPerMin > 1)
        add(c, Finding{"R18", "medium", "Most stutters happen in GPU processing", "Lower the enhancement quality or the resolution. In the report, see which GPU stage takes the longest.",
                       "Of the extra hitch time, " + fmt(gpuShare * 100, 0) + "% in the GPU processing stage", "GPU-bound hitches.", 50});
    // R10 GPU shared with another process.
    const double othersMax = tel["gpu_others_max"]["p90"].number(0);
    if (othersMax > 30) {
        std::string who;
        for (const auto& p : tel["topOtherGpuProcesses"].array()) { if (!who.empty()) who += ", "; who += p["process"].string(); if (who.size() > 60) break; }
        add(c, Finding{"R10", othersMax > 50 ? "high" : "medium", "Another program is using the GPU heavily", "Quit or pause those programs (games, recorders, wallpapers) and try again. If a game is running on the same PC, cap its frame rate.",
                       "Other processes' GPU use, P90 " + fmt(othersMax, 0) + "%" + (who.empty() ? std::string() : ", mostly " + who), "Other processes on the GPU engines (PDH GPU Engine).", 70});
    }
    // R11 GPU clocks held down (power, thermal) or running on battery / power saving.
    const auto& reasons = tel["nvidiaClockReasonsSeconds"];
    const double thermal = reasons["SwThermalSlowdown"].number(0) + reasons["HwThermalSlowdown"].number(0);
    const double power = reasons["SwPowerCap"].number(0) + reasons["HwPowerBrakeSlowdown"].number(0) + reasons["HwSlowdown"].number(0);
    const double rows = tel["rows"].number(0);
    const auto& pw = c.snapshot["system"]["power"];
    const bool battery = pw["acLine"].string() == "battery";
    const bool saver = pw["batterySaver"].boolean(false) || pw["powerMode"].string() == "best-power-efficiency";
    if (battery || saver || (rows > 0 && (thermal / rows > 0.1 || power / rows > 0.3)))
        add(c, Finding{"R11", battery || thermal / std::max(1.0, rows) > 0.1 ? "high" : "medium", "The GPU clock is limited (power, power limit, or temperature)",
                       "Plug in the laptop, set the Windows power mode to “Best performance” and check the cooling.",
                       std::string(battery ? "On battery; " : "") + (saver ? "Power saver is on; " : "") +
                           (rows > 0 ? "Power limit for " + fmt(power, 0) + " s, thermal limit for " + fmt(thermal, 0) + " s (of " + fmt(rows, 0) + " s)" : std::string()),
                       "NVML clock event reasons / power status.", 55});
    // R12 CPU short or engine thread delayed.
    const double cpuP90 = tel["cpu_total"]["p90"].number(0);
    const double stalls = lg["engineStalls"]["n"].number(0);
    if (cpuP90 > 90 || (engineShare > 0.4 && hitchesPerMin > 1) || stalls >= 5)
        add(c, Finding{"R12", cpuP90 > 90 ? "high" : "medium", "CPU is short or the engine thread is held up", "Close background programs that use the CPU. A game on the same PC can use the whole CPU.",
                       "System CPU use, P90 " + fmt(cpuP90, 0) + "%, engine hitch records " + fmt(stalls, 0) + " times. Of the extra hitch time, " + fmt(engineShare * 100, 0) + "% was spent queued in the engine",
                       "CPU saturation / engine-stall lines.", 50});
    // R13 Frequent settings changes caused rebuild stalls.
    const double resets = double(c.resetTimes.size());
    const double minutes = std::max(1.0, out["spanSeconds"].number() / 60.0);
    if (resets >= 3 && resets / minutes >= 1.0)
        add(c, Finding{"R13", "info", "Settings were changed or the playback position jumped several times during the recording. Each change rebuilds the pipeline.", "These pauses are normal rebuilds. Judge smoothness over a stretch where the settings stay put.",
                       "Rebuilds " + fmt(resets, 0) + " times (per minute " + fmt(resets / minutes, 1) + " times)", "Reset events on the trace.", 20});
    // R14 Window composed by the system.
    const double composed = disp["compositionModeSeconds"]["composed"].number(0);
    const double compositionTotal = composed + disp["compositionModeSeconds"]["overlay"].number(0) + disp["compositionModeSeconds"]["none"].number(0);
    if (compositionTotal >= 10 && composed / compositionTotal > 0.8)
        add(c, Finding{"R14", "info", "The picture is composed by the system (windowed)", "Fullscreen playback can cut about a frame of display latency and keeps the compositor from dropping generated frames.",
                       "Time spent with composition mode \"composed\": " + fmt(composed / compositionTotal * 100, 0) + "%", "DXGI composition mode composed.", 15});
    // R20 Something stays over the picture: covers keep holes cut in the video window.
    const auto& region = lg["videoWindowRegionSeconds"];
    const double complexRegion = region["complex"].number(0);
    const double regionTotal = complexRegion + region["simple"].number(0) + region["none"].number(0);
    if (regionTotal >= 10 && complexRegion / regionTotal > 0.5)
        add(c, Finding{"R20", "info", "Interface elements stay on top of the picture, so the picture goes through the system compositor", "Close menus, tips, or panels that cover the picture. In fullscreen, let the control bar hide itself.",
                       "Time the picture window was cut out by the interface: " + fmt(complexRegion / regionTotal * 100, 0) + "%",
                       "Video window regionType=3 (COMPLEXREGION): covers cut holes, no independent flip.", 15});
    // R15 First run / shader rebuild (from the log head).
    double longest = 0;
    for (const auto& l : c.logHead) for (const char* key : {"createMs", "deviceCreateMs", "pipelineMs", "compileMs"}) longest = std::max(longest, l.d(key, 0));
    if (longest > 5000)
        add(c, Finding{"R15", "info", "Compiling took a long time at start-up or on first use of an effect", "Shaders are recompiled on first run or after a driver update; let it finish once. If it is slow every time, check the driver's shader cache setting.",
                       "Longest single create/compile " + fmt(longest / 1000.0, 1) + " s", "Long device/pipeline creation in the log head.", 15});
    // R16 VRAM pressure.
    const double vram = lg["vramMiB"]["max"].number(0), budget = lg["vramBudgetMiB"]["p50"].number(0);
    if (budget > 0 && vram > 0.9 * budget)
        add(c, Finding{"R16", "medium", "Video memory is tight", "Lower the processing resolution or the frame-generation quality, and close games or other programs that use video memory.",
                       "Veyra video memory peaked at " + fmt(vram, 0) + " MiB, budget " + fmt(budget, 0) + " MiB", "VRAM over 90% of the budget.", 45});
    // R17 The interface's 1% low steps while the frame time distribution is stable.
    const double swingP99 = report["summary"]["low1P99Swing"].number(0), swingAvg = report["summary"]["low1AvgSwing"].number(0);
    if (swingP99 > 0.2 && swingAvg < swingP99 * 0.5)
        add(c, Finding{"R17", "info", "The \"1% low\" reading jumps in steps, while the frame-time spread itself is stable", "The on-screen 1% low is the 99th percentile of frame intervals over the last 10 seconds. When the count of long intervals crosses that cutoff, the reading steps. That is not a new stutter.",
                       "P99 over the 10-second window varies by " + fmt(swingP99 * 100, 0) + "%, while the average of the slowest 1% varies by only " + fmt(swingAvg * 100, 0) + "%", "Step artefact of the P99 readout (2026-11-26).", 10});
    // R21 / R22 True DXGI scanout drop & 1% low detection (2026-12-04).
    const auto& scanout = disp["scanout"];
    const bool scanoutSupported = scanout["supported"].boolean(false);
    const std::string scanoutVerdict = scanout["verdict"].string();
    if (scanoutSupported && !report["summary"]["noFrames"].boolean(false)) {
        const int64_t scDrops = int64_t(std::llround(scanout["dropsSteady"].number(0)));
        const double scDropsPerMin = scanout["dropsPerMinute"].number(0);
        const int64_t scRepeats = int64_t(std::llround(scanout["repeatsSteady"].number(0)));
        const int64_t scMultiRepeats = int64_t(std::llround(scanout["multiRepeatsSteady"].number(0)));
        const bool scComposed = scanout["composed"].boolean(false);
        const bool scLockActive = scanout["displayLockActive"].boolean(false);
        const double scRefreshHz = scanout["refreshHz"].number(0);
        const double scFpsMean = scanout["fpsMean"].number(-1);
        const double scLow1P50 = scanout["low1FpsP50"].number(-1);
        const double scLow1Min = scanout["low1FpsMin"].number(-1);
        const double scExpectedFps = expectedScanoutOutputFps(c, scFpsMean);
        const double scLow1Threshold = scanoutLow1Threshold(scRefreshHz, scExpectedFps, scFpsMean);
        const bool scFullRefresh = (scRefreshHz > 0.0 && scExpectedFps >= scRefreshHz * 0.85);

        if (scDrops > 0) {
            const bool severeDrops = (scDrops >= 5) || (scDropsPerMin >= 6.0) || (scFullRefresh && scMultiRepeats >= 3);
            std::string advice = scComposed
                ? "The window is going through the system compositor, which tends to bump and drop frames on the display. Switch to fullscreen and leave display sync on Auto so Veyra can use independent flip."
                : (scanout["lowRefreshTarget"].boolean(false) && !scLockActive)
                    ? "On a fixed low refresh rate, leave display sync on Auto (turn off allow-tearing) so DisplayLock lines up with the refresh, or check how much GPU time is left."
                    : "Check GPU load and background programs using the GPU. Lower the frame-generation quality or the processing resolution. Fullscreen reduces compositor drops.";
            std::string ev = "Steady-state true scanout drops " + fmt(double(scDrops), 0) + " frames (" + fmt(scDropsPerMin, 1) + "/min), repeats " +
                             fmt(double(scRepeats), 0) + " times";
            if (scMultiRepeats > 0) ev += "(of which repeats across 3 or more refreshes " + fmt(double(scMultiRepeats), 0) + " times)";
            if (scRefreshHz > 0.0) ev += "; display " + fmt(scRefreshHz, 2) + " Hz";
            if (scComposed) ev += ", window system composition";
            if (scLockActive) ev += ", DisplayLock is on";
            Finding f{"R21", severeDrops ? "high" : "medium",
                      severeDrops ? "The display is dropping a noticeable number of frames" : "The display is dropping frames",
                      std::move(advice), std::move(ev),
                      "DXGI ScanoutMonitor proven drops (dP > availableRefreshes) in steady state.",
                      severeDrops ? 88.0 : 66.0};
            f.params["drops"] = scDrops;
            f.params["dropsPerMinute"] = round3(scDropsPerMin);
            f.params["repeats"] = scRepeats;
            f.params["multiRepeats"] = scMultiRepeats;
            f.params["composed"] = scComposed;
            f.params["displayLockActive"] = scLockActive;
            f.params["refreshHz"] = round3(scRefreshHz);
            add(c, std::move(f));
        }

        if (scLow1P50 > 0.0 && scLow1Threshold > 0.0 && scLow1P50 < scLow1Threshold) {
            const bool severeLow1 = scLow1P50 < scLow1Threshold * 0.90;
            const double submitLow1 = out["low1FpsP99"].number(0);
            std::string advice = (submitLow1 >= scLow1Threshold)
                ? "The presented frame rate looks fine, but the true scanout 1% low is much lower. That is common with a fixed refresh rate (repeat one frame, then skip one) or with windowed composition. Switch to fullscreen and leave sync on Auto so DisplayLock can run, or turn on variable refresh."
                : "True scanout 1% low is under the target. Check the scanout drops above, the GPU budget, and input jitter.";
            std::string ev = "True scanout 1% low, median " + fmt(scLow1P50, 1) + " fps (lowest " + fmt(scLow1Min, 1) +
                             " fps, threshold " + fmt(scLow1Threshold, 1) + " fps). True scanout average " + fmt(scFpsMean, 1) + " fps";
            if (submitLow1 > 0.0) ev += ", submitted 1% low (P99) " + fmt(submitLow1, 1) + " fps";
            if (scRefreshHz > 0.0) ev += "; display " + fmt(scRefreshHz, 2) + " Hz";
            Finding f{"R22", severeLow1 ? "high" : "medium",
                      "True scanout 1% low is under the threshold (" + fmt(scLow1P50, 1) + " fps)",
                      std::move(advice), std::move(ev),
                      "True DXGI scanout 1% low below threshold (not submission 1% low).",
                      severeLow1 ? 84.0 : 64.0};
            f.params["scanoutLow1Fps"] = round3(scLow1P50);
            f.params["scanoutLow1Min"] = round3(scLow1Min);
            f.params["scanoutFps"] = round3(scFpsMean);
            f.params["submitLow1Fps"] = round3(submitLow1);
            f.params["refreshHz"] = round3(scRefreshHz);
            f.params["threshold"] = round3(scLow1Threshold);
            add(c, std::move(f));
        }
    }
    if (report["summary"]["noFrames"].boolean(false))
        add(c, Finding{"G4", "info", "Nothing was playing during the recording", "Start diagnostics while a video or capture is playing; this time only system load and the log were recorded.",
                       "Nothing was presented during this recording", "No Present events in the trace.", 95});
    if (report["summary"]["logOnly"].boolean(false))
        add(c, Finding{"G3", "info", "Only a log, no per-frame data", "This build has no frame recorder. The conclusion uses one-second stats only. Hitch causes need the newer performance diagnostics.",
                       "Log " + fmt(c.durationMs / 1000.0, 0) + " s, present stats " + fmt(out["presentCallsPerSecond"]["n"].number(), 0) + " s", "Log-only analysis.", 2});
    // General: dropped trace events, incomplete recording.
    if (c.trace.dropped > 0 || c.trace.partial)
        add(c, Finding{"G1", "info", "Recording incomplete", "The data can still be analyzed. If this keeps happening, record a shorter diagnostic.",
                       c.trace.partial ? "The recording did not finish (the program quit or crashed)" : "Lost " + fmt(double(c.trace.dropped), 0) + " events", "Trace incomplete.", 5});
    // General: output below the expected rate.
    const double expectedFps = out["expectedFps"].number();
    const double low = out["low1FpsSlowestAverage"].number();
    const bool scanoutBlocked =
        scanoutVerdict == "fail" || scanoutVerdict == "warn" || scanoutVerdict == "inconclusive";
    if (c.findings.empty() && !scanoutBlocked && fps > 0 && hitchesPerMin < 1 && low > 0.85 * fps) {
        std::string g0Ev = "Average " + fmt(fps, 1) + " fps, slowest 1% average " + fmt(low, 1) + " fps, hitches per minute " + fmt(hitchesPerMin, 1) + " times";
        if (scanoutSupported && scanout["fpsMean"].number(-1) > 0) {
            g0Ev += "; true scanout " + fmt(scanout["fpsMean"].number(), 1) + " fps";
            if (scanout["low1FpsP50"].number(-1) > 0)
                g0Ev += " (1% low " + fmt(scanout["low1FpsP50"].number(), 1) + " fps, 0 drops)";
        }
        add(c, Finding{"G0", "pass", "Smooth overall", "No obvious problem in this recording.", std::move(g0Ev), "", 1});
    } else if (c.findings.empty() && hitchesPerMin >= 1) {
        // Name the stage when no rule matched.
        int bestCause = CauseUnknown;
        double best = 0;
        for (int k = 0; k < CauseCount; ++k) { const double s = causeShare(events, k); if (s > best) { best = s; bestCause = k; } }
        Finding f{"G2", "medium", std::string("Hitches were mostly in: ") + causeZh(bestCause), "Send this diagnostic package to the developer.",
                  "Hitches per minute " + fmt(hitchesPerMin, 1) + " times, " + fmt(best * 100, 0) + "% of the extra time was in this stage", "No rule matched.", 30};
        f.params["cause"] = causeId(bestCause);
        add(c, std::move(f));
    }
    (void)expectedFps;
    std::stable_sort(c.findings.begin(), c.findings.end(), [](const Finding& a, const Finding& b) { return a.score > b.score; });
}

Value eventsJson(Context& c, const std::vector<HitchEvent>& events) {
    std::vector<size_t> order(events.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return events[a].excess > events[b].excess; });
    Array out;
    for (size_t rank = 0; rank < std::min<size_t>(60, order.size()); ++rank) {
        const auto& e = events[order[rank]];
        int cause = CauseUnknown;
        double best = 0;
        for (int k = 0; k < CauseCount; ++k) if (e.causeMs[size_t(k)] > best) { best = e.causeMs[size_t(k)]; cause = k; }
        Object o;
        o["index"] = order[rank];
        o["startMs"] = round3(e.start);
        o["endMs"] = round3(e.end);
        o["hitches"] = e.count;
        o["worstIntervalMs"] = round3(e.worst);
        o["extraMs"] = round3(e.excess);
        o["cause"] = causeId(cause);
        o["causeText"] = causeZh(cause);
        o["revision"] = e.revision;
        std::string stage;
        double stageBest = 0;
        for (const auto& [name, value] : e.stageMs) if (value > stageBest) { stageBest = value; stage = name; }
        if (!stage.empty()) o["stage"] = stage;
        Object shares;
        for (int k = 0; k < CauseCount; ++k) if (e.causeMs[size_t(k)] > 0) shares[causeId(k)] = round3(e.causeMs[size_t(k)]);
        o["extraMsByCause"] = shares;
        Array marks;
        for (size_t m = 0; m < c.markTimes.size(); ++m) if (c.markTimes[m] >= e.start - 3000 && c.markTimes[m] <= e.end + 5000) marks.push_back(c.markNumbers[m]);
        if (!marks.empty()) o["marks"] = marks;
        out.push_back(Value(std::move(o)));
    }
    return out;
}

Value marksJson(Context& c) {
    Array out;
    for (size_t m = 0; m < c.markTimes.size(); ++m) {
        const double t = c.markTimes[m];
        double worst = 0;
        int hitches = 0;
        std::array<double, CauseCount> causes{};
        for (const auto& f : c.frames) {
            if (f.t < t - 5000 || f.t > t + 1000) continue;
            worst = std::max(worst, f.dt);
            if (f.hitch) { ++hitches; if (f.cause >= 0) causes[size_t(f.cause)] += f.dt; }
        }
        int cause = -1;
        double best = 0;
        for (int k = 0; k < CauseCount; ++k) if (causes[size_t(k)] > best) { best = causes[size_t(k)]; cause = k; }
        Object o{{{"number", c.markNumbers[m]}, {"tMs", round3(t)}, {"worstIntervalMs5s", round3(worst)}, {"hitches5s", hitches}}};
        if (cause >= 0) { o["cause"] = causeId(cause); o["causeText"] = causeZh(cause); }
        out.push_back(Value(std::move(o)));
    }
    return out;
}

Value settingsChanges(const Context& c) {
    Array out;
    for (const auto& e : c.events["events"].array()) {
        if (e["type"].string() != "setting" || e["volatile"].boolean(false)) continue;
        Object o;
        o["name"] = e["name"];
        o["previous"] = e["previous"];
        o["value"] = e["value"];
        o["tMs"] = round3((e["host"].number() - double(c.trace.started)) / 10000.0);
        out.push_back(Value(std::move(o)));
    }
    return out;
}

Value environment(const Context& c) {
    Object o;
    const auto& s = c.snapshot["system"];
    const auto& v = c.snapshot["veyra"];
    o["veyraVersion"] = v["version"];
    o["os"] = s["os"]["product"].string() + " " + s["os"]["displayVersion"].string() + " (" + s["os"]["build"].string() + ")";
    o["cpu"] = s["cpu"]["name"];
    Array gpus;
    for (const auto& g : s["gpus"].array())
        if (!g["software"].boolean()) gpus.push_back(g["name"].string() + " · " + (g["nvidiaDriver"].isString() ? g["nvidiaDriver"].string() : g["driver"].string()));
    o["gpus"] = gpus;
    Array displays;
    for (const auto& d : s["displays"].array())
        displays.push_back(d["monitor"].string() + " " + fmt(d["width"].number(), 0) + "×" + fmt(d["height"].number(), 0) + " @" + fmt(d["refreshHz"].number(), 2) +
                           "Hz " + d["output"].string() + (d["hdrEnabled"].boolean() ? " HDR" : "") + (d["primary"].boolean() ? " (main)" : ""));
    o["displays"] = displays;
    o["hags"] = s["graphics"]["hagsEnabled"];
    o["gameMode"] = s["graphics"]["gameModeEnabled"];
    o["directxUserGlobalSettings"] = s["graphics"]["directxUserGlobalSettings"];
    o["powerScheme"] = s["power"]["scheme"];
    o["powerMode"] = s["power"]["powerMode"];
    o["acLine"] = s["power"]["acLine"];
    Array modules, processes;
    for (const auto& m : s["modules"]["flagged"].array()) modules.push_back(m["module"].string() + " (" + m["product"].string() + ")");
    for (const auto& p : s["processes"]["flagged"].array()) processes.push_back(p["process"].string() + " (" + p["product"].string() + ")");
    o["injectedModules"] = modules;
    o["overlayProcesses"] = processes;
    o["otherVeyraInstances"] = s["processes"]["otherVeyraInstances"];
    o["telemetrySources"] = c.events["trace"]["telemetrySources"];
    return o;
}

std::string headline(const Object& summary) {
    const Value s = Value(summary);
    if (s["noFrames"].boolean(false)) return "Nothing was presented during the recording (nothing was playing)";
    if (s["logOnly"].boolean(false))
        return "Log only: average presents per second " + fmt(s["averageFps"].number(), 1) + ", lowest second " + fmt(s["minSecondFps"].number(), 0) + " (no per-frame data)";
    std::string text = "Average " + fmt(s["averageFps"].number(), 1) + " fps · slowest 1% average " + fmt(s["low1FpsSlowestAverage"].number(), 1) +
                       " · 1% low(P99) " + fmt(s["low1FpsP99"].number(), 1) + " · hitches " + fmt(s["hitches"].number(), 0) + " times";
    if (s["scanoutSupported"].boolean(false) && s["scanoutFps"].number(-1) > 0) {
        text += " · true scanout " + fmt(s["scanoutFps"].number(), 1) + " fps";
        if (s["scanoutLow1Fps"].number(-1) > 0) text += " (1% low " + fmt(s["scanoutLow1Fps"].number(), 1) + ")";
        text += " · scanout drops " + fmt(s["scanoutDrops"].number(0), 0);
    }
    return text;
}

void analyzeLogOnly(Context& c, Object& summary) {
    // Versions without the recorder: the periodic log statistics only. The
    // player-timing lines carry each stage's P95 (decode, graph submit, GPU
    // ready, NR, FG batch, present …), which is what a version comparison of
    // processing cost needs.
    std::vector<double> calls;
    std::map<std::string, std::vector<double>> timing;
    double first = NAN, last = NAN;
    for (const auto& l : c.log) {
        if (std::isfinite(l.t)) {
            first = std::isfinite(first) ? std::min(first, l.t) : l.t;
            last = std::isfinite(last) ? std::max(last, l.t) : l.t;
        }
        if (l.tag == "display-stats") calls.push_back(l.d("presentCalls", 0));
        if (l.tag == "player-timing")
            for (const auto& [key, value] : l.kv)
                if (key.size() > 5 && key.ends_with("P95Ms")) {
                    const double v = num<double>(value, NAN);
                    if (std::isfinite(v) && v > 0) timing[key].push_back(v);
                }
    }
    const Dist d = distOf(calls);
    summary["averageFps"] = round3(d.mean);
    summary["minSecondFps"] = round3(d.min);
    summary["logOnly"] = true;
    if (std::isfinite(first) && last > first) c.durationMs = last - first;
    Object out;
    out["presentCallsPerSecond"] = distJson(d);
    Object stages;
    for (const auto& [key, values] : timing) stages[key] = distJson(distOf(values));
    out["playerTimingP95Ms"] = stages;
    c.report["output"] = out;
}
} // namespace

int analyze(const fs::path& input, const fs::path& outDir, const Options& options, std::string& error) {
    Context c;
    c.options = options;
    c.in = locate(input);
    std::error_code ec;
    fs::create_directories(outDir, ec);
    if (!c.in.traceFile.empty() && !readTrace(c.in.traceFile, c.trace, error)) return 2;
    try {
        if (!c.in.snapshotFile.empty()) c.snapshot = json::parse(readText(c.in.snapshotFile));
        if (!c.in.eventsFile.empty()) c.events = json::parse(readText(c.in.eventsFile));
    } catch (const std::exception& ex) {
        error = std::string("snapshot/events: ") + ex.what();
        return 3;
    }
    if (!c.in.telemetryFile.empty()) c.telemetry = readTelemetry(c.in.telemetryFile);
    // Without the trace header, place log lines from the events file or the first line.
    int64_t utc = c.trace.startedUtcMs ? c.trace.startedUtcMs : int64_t(c.events["trace"]["startedUtcMs"].number(0));
    if (!c.in.logFile.empty()) {
        c.log = readLog(c.in.logFile, utc);
        if (!utc && !c.log.empty()) {
            utc = c.log.front().utcMs;
            for (auto& l : c.log) l.t = l.utcMs ? double(l.utcMs - utc) : NAN;
        }
    }
    if (!c.in.logHeadFile.empty()) c.logHead = readLog(c.in.logHeadFile, utc);
    if (!c.trace.started && !c.trace.events.empty()) c.trace.started = c.trace.events.front().host;
    c.durationMs = c.trace.ended > c.trace.started ? double(c.trace.ended - c.trace.started) / 10000.0
                 : c.trace.events.empty() ? 0 : ms(c, c.trace.events.back().host);

    Object summary;
    c.report["schema"] = "veyra-diagnostic-report/1";
    c.report["analyzer"] = "veyra_frame_analyzer (C++)";
    {
        Object trace;
        trace["file"] = c.trace.file;
        trace["events"] = c.trace.events.size();
        trace["declaredRecorded"] = c.trace.declaredRecorded;
        trace["dropped"] = c.trace.dropped;
        trace["malformedRows"] = c.trace.malformed;
        trace["complete"] = c.trace.complete;
        trace["finalized"] = c.trace.finalized;
        trace["partial"] = c.trace.partial;
        trace["termination"] = c.trace.termination;
        trace["durationSeconds"] = round3(c.durationMs / 1000.0);
        trace["writer"] = c.trace.meta["writer"];
        c.report["trace"] = trace;
    }
    std::vector<HitchEvent> events;
    if (c.in.logOnly) {
        analyzeLogOnly(c, summary);
    } else {
        buildFrames(c);
        attribute(c, events);
        c.report["output"] = outputMetrics(c, summary);
        if (c.frames.empty()) summary["noFrames"] = true;
        c.report["byRevision"] = revisionMetrics(c);
        c.report["latency"] = latencyMetrics(c);
        c.report["source"] = sourceMetrics(c, summary);
        c.report["stages"] = stageMetrics(c);
        c.report["gpuTimeline"] = gpuTimelineMetrics(c);
        c.report["frameGeneration"] = fgMetrics(c);
    }
    c.report["display"] = displayMetrics(c, summary);
    c.report["telemetry"] = telemetryMetrics(c);
    c.report["log"] = logMetrics(c);
    c.report["perSecond"] = perSecond(c, summary);
    c.report["summary"] = summary;   // R17 reads the swing values
    {
        Array resets;
        for (const auto& e : c.trace.events)
            if (e.kind == K::Reset)
                resets.push_back(Object{{{"tMs", round3(ms(c, e.host))}, {"reason", resetReasonName(e.detail)}, {"outcome", e.count}, {"totalMs", round3(e.ms)}}});
        c.report["resets"] = resets;
    }
    c.report["marks"] = marksJson(c);
    c.report["settingsChanges"] = settingsChanges(c);
    c.report["environment"] = environment(c);
    rules(c, events);
    Array findings;
    for (const auto& f : c.findings)
        findings.push_back(Object{{{"id", f.id}, {"severity", f.severity}, {"title", f.title}, {"advice", f.advice}, {"evidence", f.evidence},
                                   {"developer", f.developer}, {"score", f.score}, {"params", f.params}}});
    c.report["findings"] = findings;
    c.report["events"] = eventsJson(c, events);
    // Stage attribution totals over all hitches.
    {
        Object shares;
        for (int k = 0; k < CauseCount; ++k) { const double s = causeShare(events, k); if (s > 0) shares[causeId(k)] = round3(s); }
        c.report["hitchCauseShare"] = shares;
    }
    summary["headline"] = headline(summary);
    if (!c.findings.empty()) summary["topFinding"] = c.findings.front().title;
    summary["durationSeconds"] = round3(c.durationMs / 1000.0);
    summary["marks"] = c.markTimes.size();
    c.report["summary"] = summary;

    Analysis a;
    a.report = Value(std::move(c.report));
    a.frames = std::move(c.frames);
    // Map frame -> report.events entry (events are re-ordered by severity).
    std::map<int, int> rankOf;
    const auto& list = a.report["events"].array();
    for (size_t r = 0; r < list.size(); ++r) rankOf[int(list[r]["index"].number())] = int(r);
    for (auto& f : a.frames) if (f.event >= 0) { const auto it = rankOf.find(f.event); f.event = it == rankOf.end() ? -1 : it->second; }
    if (!writeText(outDir / "report.json", json::dump(a.report))) { error = "cannot write report.json"; return 4; }
    writeFramesCsv(a, outDir / "frames.csv");
    writeSummary(a, outDir / "SUMMARY.md");
    writeHtml(a, outDir / "report.html");
    return 0;
}

// ---------------------------------------------------------------- compare
namespace {
Value loadReport(const fs::path& folder, Value& snapshot) {
    Value report = json::parse(readText(folder / "report.json"));
    const fs::path snap = fs::exists(folder / "raw" / "snapshot.json") ? folder / "raw" / "snapshot.json" : folder / "snapshot.json";
    if (fs::exists(snap)) snapshot = json::parse(readText(snap));
    return report;
}
void diffObjects(const Value& a, const Value& b, const std::string& prefix, Array& out, size_t limit = 400) {
    std::set<std::string> keys;
    for (const auto& [k, v] : a.object().items) keys.insert(k);
    for (const auto& [k, v] : b.object().items) keys.insert(k);
    for (const auto& k : keys) {
        if (out.size() >= limit) return;
        const Value& x = a[k];
        const Value& y = b[k];
        if (x.isObject() || y.isObject()) { diffObjects(x, y, prefix + k + ".", out, limit); continue; }
        if (json::dump(x, -1) == json::dump(y, -1)) continue;
        out.push_back(Object{{{"name", prefix + k}, {"a", x}, {"b", y}}});
    }
}
}

int compare(const fs::path& a, const fs::path& b, const fs::path& outDir, const Options& options, std::string& error) {
    for (const auto& folder : {a, b}) {
        if (fs::exists(folder / "report.json")) continue;
        std::string why;
        if (analyze(folder, folder, options, why) != 0) { error = "analyse " + folder.string() + ": " + why; return 2; }
    }
    Value snapA, snapB, ra, rb;
    try {
        ra = loadReport(a, snapA);
        rb = loadReport(b, snapB);
    } catch (const std::exception& ex) { error = ex.what(); return 3; }
    Object out;
    out["schema"] = "veyra-diagnostic-compare/1";
    out["a"] = Object{{{"folder", a.filename().string()}, {"version", snapA["veyra"]["version"]}, {"summary", ra["summary"]}}};
    out["b"] = Object{{{"folder", b.filename().string()}, {"version", snapB["veyra"]["version"]}, {"summary", rb["summary"]}}};
    Array metrics;
    const auto metric = [&](const char* name, const char* label, const Value& x, const Value& y, bool higherIsBetter) {
        if (!x.isNumber() && !y.isNumber()) return;
        const double va = x.number(NAN), vb = y.number(NAN);
        Object m{{{"name", name}, {"label", label}, {"a", x}, {"b", y}, {"higherIsBetter", higherIsBetter}}};
        if (std::isfinite(va) && std::isfinite(vb)) {
            m["delta"] = round3(vb - va);
            m["deltaPercent"] = round1(va != 0 ? (vb - va) / std::abs(va) * 100.0 : 0);
            const bool better = higherIsBetter ? vb > va : vb < va;
            m["verdict"] = std::abs(vb - va) <= 0.03 * std::max(std::abs(va), 1e-9) ? "same" : better ? "b-better" : "b-worse";
        }
        metrics.push_back(Value(std::move(m)));
    };
    metric("averageFps", "Average frame rate", ra["summary"]["averageFps"], rb["summary"]["averageFps"], true);
    metric("low1FpsSlowestAverage", "Slowest 1% average", ra["summary"]["low1FpsSlowestAverage"], rb["summary"]["low1FpsSlowestAverage"], true);
    metric("low1FpsP99", "1% low (P99)", ra["summary"]["low1FpsP99"], rb["summary"]["low1FpsP99"], true);
    const auto optPos = [](const Value& v) { return v.isNumber() && v.number(-1) > 0 ? v : Value(); };
    metric("scanoutFps", "True display rate", optPos(ra["summary"]["scanoutFps"]), optPos(rb["summary"]["scanoutFps"]), true);
    metric("scanoutLow1Fps", "True scanout 1% low", optPos(ra["summary"]["scanoutLow1Fps"]), optPos(rb["summary"]["scanoutLow1Fps"]), true);
    if (ra["summary"]["scanoutSupported"].boolean(false) || rb["summary"]["scanoutSupported"].boolean(false)) {
        metric("scanoutDrops", "Scanout drops (steady)",
               ra["summary"]["scanoutSupported"].boolean(false) ? ra["summary"]["scanoutDrops"] : Value(),
               rb["summary"]["scanoutSupported"].boolean(false) ? rb["summary"]["scanoutDrops"] : Value(),
               false);
    }
    metric("hitchesPerMinute", "Hitches/min", ra["summary"]["hitchesPerMinute"], rb["summary"]["hitchesPerMinute"], false);
    metric("worstIntervalMs", "Longest frame interval ms", ra["summary"]["worstIntervalMs"], rb["summary"]["worstIntervalMs"], false);
    metric("intervalP99", "Frame interval P99 ms", ra["output"]["intervalMs"]["p99"], rb["output"]["intervalMs"]["p99"], false);
    metric("irregularShare", "Uneven pacing share", ra["output"]["irregularShare"], rb["output"]["irregularShare"], false);
    metric("latencyP50", "Arrival to present P50 ms", ra["latency"]["arrivalToPresentMs"]["p50"], rb["latency"]["arrivalToPresentMs"]["p50"], false);
    metric("latencyP95", "Arrival to present P95 ms", ra["latency"]["arrivalToPresentMs"]["p95"], rb["latency"]["arrivalToPresentMs"]["p95"], false);
    metric("discardedGeneratedShare", "Generated frames discarded", ra["frameGeneration"]["discardedGeneratedShare"], rb["frameGeneration"]["discardedGeneratedShare"], false);
    metric("scanoutP50", "Present to scanout P50 ms", ra["display"]["presentToScanoutP50Ms"]["p50"], rb["display"]["presentToScanoutP50Ms"]["p50"], false);
    metric("cpuTotalMean", "System CPU average %", ra["telemetry"]["cpu_total"]["mean"], rb["telemetry"]["cpu_total"]["mean"], false);
    metric("gpuVeyraMean", "Veyra GPU use average %", ra["telemetry"]["gpu_veyra_max"]["mean"], rb["telemetry"]["gpu_veyra_max"]["mean"], false);
    // Stage P95s present on either side.
    for (const char* group : {"gpuMs", "cpuMs"}) {
        std::set<std::string> stages;
        for (const auto& [k, v] : ra["stages"][group].object().items) stages.insert(k);
        for (const auto& [k, v] : rb["stages"][group].object().items) stages.insert(k);
        for (const auto& stage : stages) {
            const std::string name = std::string(group) + "." + stage + ".p95";
            metric(name.c_str(), name.c_str(), ra["stages"][group][stage]["p95"], rb["stages"][group][stage]["p95"], false);
        }
    }
    out["metrics"] = metrics;
    Array settings, prefs, env;
    diffObjects(snapA["interface"], snapB["interface"], "", settings);
    diffObjects(snapA["veyra"]["preferences"], snapB["veyra"]["preferences"], "", prefs);
    diffObjects(ra["environment"], rb["environment"], "", env);
    out["interfaceDifferences"] = settings;
    out["preferenceDifferences"] = prefs;
    out["environmentDifferences"] = env;
    Array fa, fb;
    for (const auto& f : ra["findings"].array()) fa.push_back(f["id"].string() + " " + f["title"].string());
    for (const auto& f : rb["findings"].array()) fb.push_back(f["id"].string() + " " + f["title"].string());
    out["findingsA"] = fa;
    out["findingsB"] = fb;
    fs::create_directories(outDir);
    if (!writeText(outDir / "compare.json", json::dump(Value(out)))) { error = "cannot write compare.json"; return 4; }
    writeCompare(Value(out), outDir);
    return 0;
}

}
