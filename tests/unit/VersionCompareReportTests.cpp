// SPDX-License-Identifier: GPL-3.0-only
// Settings -> Compare with original: CSV reading and the side-by-side numbers.
// The rules repeat tools/measurement_harness/host_compare.py (harness.py
// compare-hosts); the expected values below are what that script reports for
// the same files.
#include "veyra/diagnostics/VersionCompareReport.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}
bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

const veyra::diagnostics::version_compare::MetricRow* rowFor(
    const std::vector<veyra::diagnostics::version_compare::MetricRow>& rows, const char* key) {
    for (const auto& row : rows) {
        if (std::string(row.info.key) == key) return &row;
    }
    return nullptr;
}
}  // namespace

int main() {
    using namespace veyra::diagnostics::version_compare;

    // CSV: byte order mark, CRLF, a quoted comma and an escaped quote, a blank line.
    const auto csv = parseCsv("\xEF\xBB\xBF" "a,b,c\r\n1,\"x,y\",\"he said \"\"hi\"\"\"\r\n\r\n2,,3\n");
    check(csv.header.size() == 3 && csv.header[0] == "a", "header without the byte order mark");
    check(csv.rows.size() == 2, "blank line skipped");
    check(csv.rows[0][1] == "x,y" && csv.rows[0][2] == "he said \"hi\"", "quoted fields");
    check(csv.rows[1][1].empty() && csv.rows[1][2] == "3", "empty field kept");

    // host_compare._number
    check(number(" 4.5 ").value_or(-1) == 4.5, "trimmed number");
    check(!number("NA") && !number("n/a") && !number("NaN") && !number("") && !number("-1") && !number("abc") && !number("inf"),
          "NA, blank, negative, text and infinity are no sample");
    check(number("1e3").value_or(-1) == 1000.0, "exponent");

    // metrics.linear_distribution
    const auto d = distribution({4, 1, 3, 2});
    check(d.samples == 4 && near(d.min, 1) && near(d.max, 4) && near(d.mean, 2.5), "min, max, mean");
    check(near(d.p50, 2.5) && near(d.p95, 3.85) && near(d.p99, 3.97), "linear quantiles");
    check(distribution({}).samples == 0, "empty distribution");

    // PresentMon 2.x column names on one side, 1.x names on the other.
    CollectionFiles original{
        std::string("Application,ProcessID,PresentMode,MsBetweenPresents,MsInPresentAPI,MsUntilDisplayed,MsClickToPhotonLatency,Dropped\n"
                    "veyra_qml_ui.exe,10,Hardware: Independent Flip,5,0.4,7,30,0\n"
                    "veyra_qml_ui.exe,10,Hardware: Independent Flip,6,0.5,NA,,0\n"
                    "veyra_qml_ui.exe,10,Composed: Flip,7,0.6,9,32,1\n"),
        std::string("unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c\n"
                    "1,40,10,2500,9000,3000,8188,90,55\n2,50,12,2510,9000,3010,8188,95,56\n"),
        std::string("unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib\n1,10,veyra,,400\n2,10,veyra,80,401\n3,10,veyra,120,402\n"),
        std::string("trial,camera_fps,frames_from_marker_to_panel\n1,240,12\n2,240,\n3,0,5\n"),
    };
    CollectionFiles fork{
        std::string("application,processid,presentmode,msBetweenPresents,msInPresent,msUntilDisplayed,dropped\n"
                    "veyra_qml_ui.exe,20,Hardware: Independent Flip,4,0.3,5,0\n"
                    "veyra_qml_ui.exe,20,Hardware: Independent Flip,5,0.3,6,0\n"),
        std::string("unix_s,utilization_gpu_percent,utilization_memory_percent,clock_sm_mhz,clock_mem_mhz,memory_used_mib,memory_total_mib,power_w,temperature_c\n"
                    "1,35,9,2500,9000,2900,8188,[N/A],54\n"),
        std::string("unix_s,pid,process_name,cpu_percent_of_one_core,working_set_mib\n1,20,veyra,60,380\n2,20,veyra,70,381\n"),
        std::nullopt,
    };
    const auto left = readSide(original);
    const auto right = readSide(fork);
    check(left.presentRows == 3 && right.presentRows == 2, "PresentMon rows");
    check(left.series.at("presentmon_until_displayed_ms").size() == 2, "NA display time left out");
    check(left.series.at("presentmon_click_to_photon_ms").size() == 2, "blank click-to-photon left out");
    check(right.series.at("presentmon_present_api_ms").size() == 2, "1.x msInPresent alias");
    check(right.series.at("presentmon_click_to_photon_ms").empty(), "missing column is no sample, not zero");
    check(left.presentModes.at("Hardware: Independent Flip") == 2 && left.presentModes.at("Composed: Flip") == 1, "present modes");
    check(left.droppedPresents.value_or(-1) == 1 && right.droppedPresents.value_or(-1) == 0, "dropped presents");
    check(left.series.at("phone_camera_click_to_photon_ms").size() == 1
              && near(left.series.at("phone_camera_click_to_photon_ms")[0], 50.0),
          "phone count: 12 frames at 240 fps, zero fps and blank rows left out");
    check(right.series.at("gpu_power_w").empty(), "[N/A] power left out");
    check(right.missing.empty() && left.missing.empty(), "no file reported missing");

    const auto rows = compare(left, right);
    check(rows.size() == 13, "thirteen metrics in host_compare order");
    check(std::string(rows.front().info.key) == "presentmon_frame_time_ms" && std::string(rows.back().info.key) == "process_working_set_mib",
          "metric order");
    const auto* frame = rowFor(rows, "presentmon_frame_time_ms");
    check(frame && frame->comparable && near(frame->original.p50, 6) && near(frame->fork.p50, 4.5) && near(frame->delta.p50, -1.5),
          "frame interval delta is this build minus original");
    const auto* display = rowFor(rows, "presentmon_until_displayed_ms");
    check(display && near(display->original.mean, 8) && near(display->fork.mean, 5.5) && near(display->delta.mean, -2.5), "display time");
    check(verdict(*display, display->original.mean, display->delta.mean) == -1, "lower display time is better");
    const auto* cpu = rowFor(rows, "process_cpu_percent_of_one_core");
    check(cpu && cpu->original.samples == 2 && near(cpu->original.mean, 100) && near(cpu->fork.mean, 65), "CPU percent");
    check(verdict(*cpu, cpu->original.mean, cpu->delta.mean) == -1, "less CPU is better");
    const auto* clock = rowFor(rows, "gpu_sm_clock_mhz");
    check(clock && verdict(*clock, clock->original.mean, clock->delta.mean) == 0, "a clock has no better side");
    const auto* click = rowFor(rows, "presentmon_click_to_photon_ms");
    check(click && !click->comparable && click->original.samples == 2 && click->fork.samples == 0, "one-sided metric is not compared");
    const auto* power = rowFor(rows, "gpu_power_w");
    check(power && !power->comparable, "no power samples on one side");

    // Noise floor: 0.01 ms on a 5 ms present is not a verdict.
    MetricRow tiny{metrics()[1], distribution({5}), distribution({5.01}), true, {0.01, 0.01, 0.01, 0.01}};
    check(verdict(tiny, 5, 0.01) == 0, "change below the noise floor is neutral");
    check(verdict(tiny, 5, 0.5) == 1, "more time inside Present is worse");

    // Missing files.
    const auto empty = readSide(CollectionFiles{});
    check(empty.missing.size() == 3, "presentmon, gpu and cpu reported missing; the phone file is optional");

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("version compare: all checks passed\n");
    return 0;
}
