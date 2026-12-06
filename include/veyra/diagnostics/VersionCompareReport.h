// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Settings -> Compare with original: the side-by-side numbers for one original
// Veyra collection and one collection of this build.
//
// The folders have the layout tools/measurement_harness/collect-compare.ps1
// writes (presentmon.csv, gpu.csv, cpu.csv, photon-camera.csv,
// collect-manifest.json), so `harness.py compare-hosts` reads the same folders.
// The arithmetic here repeats host_compare.py: the same column aliases, the
// same "NA / negative / not a number is left out" rule, and the analyser's
// linear quantiles. Delta is this build minus the original.
//
// Header only and standard C++ only, so veyra_version_compare_tests needs no
// Qt runtime on PATH.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace veyra::diagnostics::version_compare {

struct Csv {
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
};

// RFC 4180 subset: quoted fields with "" escapes, CRLF or LF, an optional
// UTF-8 byte order mark. Blank lines are skipped, as csv.DictReader does.
inline Csv parseCsv(std::string_view text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB
        && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    Csv out;
    std::vector<std::string> record;
    std::string field;
    bool quoted = false;
    bool fieldStarted = false;
    auto endRecord = [&] {
        if (fieldStarted || !field.empty() || !record.empty()) {
            record.push_back(field);
            if (out.header.empty()) out.header = record;
            else out.rows.push_back(record);
        }
        record.clear();
        field.clear();
        fieldStarted = false;
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                field.push_back(c);
            }
            continue;
        }
        if (c == '"') {
            quoted = true;
            fieldStarted = true;
        } else if (c == ',') {
            record.push_back(field);
            field.clear();
            fieldStarted = true;
        } else if (c == '\n') {
            endRecord();
        } else if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') continue;
            endRecord();
        } else {
            field.push_back(c);
        }
    }
    endRecord();
    return out;
}

inline std::string fold(std::string_view text) {
    std::string out(text);
    for (auto& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

inline std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) text.remove_suffix(1);
    return text;
}

// host_compare._number: blank, NA, N/A, NaN, infinite, negative and text are no sample.
inline std::optional<double> number(std::string_view text) {
    const auto raw = trim(text);
    if (raw.empty()) return std::nullopt;
    const auto folded = fold(raw);
    if (folded == "na" || folded == "n/a" || folded == "nan") return std::nullopt;
    const std::string copy(raw);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0') return std::nullopt;
    if (!std::isfinite(value) || value < 0) return std::nullopt;
    return value;
}

// Index of the first header that matches one of the lower-case aliases, or -1.
inline int column(const Csv& csv, std::initializer_list<std::string_view> aliases) {
    for (const auto alias : aliases) {
        for (std::size_t i = 0; i < csv.header.size(); ++i) {
            if (fold(trim(csv.header[i])) == alias) return static_cast<int>(i);
        }
    }
    return -1;
}

inline std::string_view cell(const std::vector<std::string>& row, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= row.size()) return {};
    return row[static_cast<std::size_t>(index)];
}

inline std::vector<double> numericColumn(const Csv& csv, std::initializer_list<std::string_view> aliases) {
    std::vector<double> values;
    const int index = column(csv, aliases);
    if (index < 0) return values;
    for (const auto& row : csv.rows) {
        if (const auto value = number(cell(row, index))) values.push_back(*value);
    }
    return values;
}

inline double round6(double value) { return std::round(value * 1e6) / 1e6; }

struct Distribution {
    std::size_t samples = 0;
    double min = 0, mean = 0, p50 = 0, p95 = 0, p99 = 0, max = 0;
};

// metrics.linear_distribution: sorted data, index = fraction * (n - 1), linear
// between the two neighbours, six decimals.
inline Distribution distribution(std::vector<double> data) {
    Distribution out;
    if (data.empty()) return out;
    std::sort(data.begin(), data.end());
    const auto quantile = [&](double fraction) {
        const double index = fraction * static_cast<double>(data.size() - 1);
        const auto lower = static_cast<std::size_t>(std::floor(index));
        const auto upper = static_cast<std::size_t>(std::ceil(index));
        return data[lower] + (data[upper] - data[lower]) * (index - static_cast<double>(lower));
    };
    double sum = 0;
    for (const double value : data) sum += value;
    out.samples = data.size();
    out.min = round6(data.front());
    out.mean = round6(sum / static_cast<double>(data.size()));
    out.p50 = round6(quantile(0.50));
    out.p95 = round6(quantile(0.95));
    out.p99 = round6(quantile(0.99));
    out.max = round6(data.back());
    return out;
}

// Which way is better for the person comparing builds. Neutral rows are shown
// without a colour: a frame interval follows the source, and a clock is not a cost.
enum class Better { Lower, Higher, Neutral };

struct MetricInfo {
    const char* key;      // host-compare.json metric key
    const char* label;    // English row title on the page
    const char* unit;     // shown after the number
    const char* group;    // "latency" | "smoothness" | "cost"
    Better better;
};

// The same thirteen metrics and order as host_compare.METRIC_ORDER.
inline const std::vector<MetricInfo>& metrics() {
    static const std::vector<MetricInfo> list = {
        {"presentmon_frame_time_ms", "Frame interval (between presents)", "ms", "smoothness", Better::Neutral},
        {"presentmon_present_api_ms", "Time inside Present", "ms", "latency", Better::Lower},
        {"presentmon_until_displayed_ms", "Present to displayed (PresentMon estimate)", "ms", "latency", Better::Lower},
        {"presentmon_click_to_photon_ms", "Click to photon (PresentMon)", "ms", "latency", Better::Lower},
        {"phone_camera_click_to_photon_ms", "Click to photon (phone camera count)", "ms", "latency", Better::Lower},
        {"gpu_utilization_percent", "GPU busy (whole adapter)", "%", "cost", Better::Lower},
        {"gpu_sm_clock_mhz", "GPU core clock", "MHz", "cost", Better::Neutral},
        {"gpu_mem_clock_mhz", "GPU memory clock", "MHz", "cost", Better::Neutral},
        {"gpu_memory_used_mib", "GPU memory used (whole adapter)", "MiB", "cost", Better::Lower},
        {"gpu_power_w", "GPU power", "W", "cost", Better::Lower},
        {"gpu_temperature_c", "GPU temperature", "\xC2\xB0" "C", "cost", Better::Lower},
        {"process_cpu_percent_of_one_core", "CPU (100 = one logical core)", "%", "cost", Better::Lower},
        {"process_working_set_mib", "Process memory (working set)", "MiB", "cost", Better::Lower},
    };
    return list;
}

// One collection folder, already read. A missing file is std::nullopt.
struct CollectionFiles {
    std::optional<std::string> presentMon, gpu, cpu, phone;
};

struct Side {
    std::map<std::string, std::vector<double>> series;
    std::map<std::string, int> presentModes;
    std::optional<int> droppedPresents;
    std::size_t presentRows = 0;
    std::vector<std::string> missing;   // one line per absent source, for the page
};

inline Side readSide(const CollectionFiles& files) {
    Side side;
    for (const auto& metric : metrics()) side.series[metric.key] = {};
    if (!files.presentMon) {
        side.missing.push_back("presentmon.csv is missing.");
    } else {
        const auto csv = parseCsv(*files.presentMon);
        side.presentRows = csv.rows.size();
        if (csv.rows.empty()) side.missing.push_back("presentmon.csv has a header and no rows.");
        side.series["presentmon_frame_time_ms"] = numericColumn(csv, {"msbetweenpresents"});
        side.series["presentmon_present_api_ms"] = numericColumn(csv, {"msinpresentapi", "msinpresent"});
        side.series["presentmon_until_displayed_ms"] = numericColumn(csv, {"msuntildisplayed"});
        side.series["presentmon_click_to_photon_ms"] = numericColumn(csv, {"msclicktophotonlatency", "clicktophotonlatency"});
        const int mode = column(csv, {"presentmode"});
        const int dropped = column(csv, {"dropped"});
        if (dropped >= 0) side.droppedPresents = 0;
        for (const auto& row : csv.rows) {
            if (mode >= 0) {
                std::string name(trim(cell(row, mode)));
                if (name.empty()) name = "(blank)";
                ++side.presentModes[name];
            }
            if (dropped >= 0) {
                const auto flag = fold(trim(cell(row, dropped)));
                if (flag == "1" || flag == "true" || flag == "yes") ++*side.droppedPresents;
            }
        }
    }
    if (!files.gpu) {
        side.missing.push_back("gpu.csv is missing.");
    } else {
        const auto csv = parseCsv(*files.gpu);
        side.series["gpu_utilization_percent"] = numericColumn(csv, {"utilization_gpu_percent"});
        side.series["gpu_sm_clock_mhz"] = numericColumn(csv, {"clock_sm_mhz"});
        side.series["gpu_mem_clock_mhz"] = numericColumn(csv, {"clock_mem_mhz"});
        side.series["gpu_memory_used_mib"] = numericColumn(csv, {"memory_used_mib"});
        side.series["gpu_power_w"] = numericColumn(csv, {"power_w"});
        side.series["gpu_temperature_c"] = numericColumn(csv, {"temperature_c"});
    }
    if (!files.cpu) {
        side.missing.push_back("cpu.csv is missing.");
    } else {
        const auto csv = parseCsv(*files.cpu);
        side.series["process_cpu_percent_of_one_core"] = numericColumn(csv, {"cpu_percent_of_one_core"});
        side.series["process_working_set_mib"] = numericColumn(csv, {"working_set_mib"});
    }
    if (files.phone) {
        const auto csv = parseCsv(*files.phone);
        const int fps = column(csv, {"camera_fps"});
        const int frames = column(csv, {"frames_from_marker_to_panel"});
        auto& phone = side.series["phone_camera_click_to_photon_ms"];
        if (fps >= 0 && frames >= 0) {
            for (const auto& row : csv.rows) {
                const auto f = number(cell(row, fps));
                const auto n = number(cell(row, frames));
                if (f && n && *f > 0) phone.push_back(*n / *f * 1000.0);
            }
        }
    }
    return side;
}

struct Delta {
    double mean = 0, p50 = 0, p95 = 0, p99 = 0;
};

struct MetricRow {
    MetricInfo info;
    Distribution original, fork;
    bool comparable = false;
    Delta delta;   // fork minus original; valid only when comparable
};

inline std::vector<MetricRow> compare(const Side& original, const Side& fork) {
    std::vector<MetricRow> rows;
    for (const auto& info : metrics()) {
        MetricRow row{info, {}, {}, false, {}};
        const auto find = [&](const Side& side) {
            const auto it = side.series.find(info.key);
            return it == side.series.end() ? std::vector<double>{} : it->second;
        };
        row.original = distribution(find(original));
        row.fork = distribution(find(fork));
        row.comparable = row.original.samples > 0 && row.fork.samples > 0;
        if (row.comparable) {
            row.delta.mean = round6(row.fork.mean - row.original.mean);
            row.delta.p50 = round6(row.fork.p50 - row.original.p50);
            row.delta.p95 = round6(row.fork.p95 - row.original.p95);
            row.delta.p99 = round6(row.fork.p99 - row.original.p99);
        }
        rows.push_back(row);
    }
    return rows;
}

// -1 this build is better, +1 worse, 0 neutral or within the noise floor
// (|delta| below max(0.5 % of the original, an absolute floor per unit)).
inline int verdict(const MetricRow& row, double originalValue, double delta) {
    if (!row.comparable || row.info.better == Better::Neutral) return 0;
    const std::string_view unit = row.info.unit;
    const double noiseFloor = unit == "ms" ? 0.05 : unit == "%" ? 0.5 : unit == "MiB" ? 1.0 : unit == "W" ? 0.5 : 0.5;
    const double noise = std::max(noiseFloor, std::abs(originalValue) * 0.005);
    if (std::abs(delta) < noise) return 0;
    const bool lower = delta < 0;
    return (row.info.better == Better::Lower) == lower ? -1 : 1;
}

}  // namespace veyra::diagnostics::version_compare
