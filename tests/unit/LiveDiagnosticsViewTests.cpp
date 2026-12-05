#include "veyra/ui/LiveDiagnosticsView.h"
#include <cstdio>
#include <limits>
#include <optional>

int main() {
    using namespace veyra::ui::live_diagnostics;
    int failed = 0;
    const auto check = [&](bool ok, const char* why) {
        if (!ok) {
            std::fprintf(stderr, "FAIL %s\n", why);
            ++failed;
        }
    };

    check(sinceReset(10, 3) == 7, "subtract the panel baseline");
    check(sinceReset(4, 4) == 0, "reset lands on zero");
    check(sinceReset(2, 9) == 2, "a restarted counter below the baseline shows the new count");
    check(sinceReset(0, 0) == 0, "zero stays zero");

    CounterBaseline baseline;
    baseline.reset(100, 40);
    check(baseline.droppedSince(100) == 0 && baseline.skippedSince(40) == 0, "reset shows zero at the current counters");
    check(baseline.droppedSince(103) == 3 && baseline.skippedSince(41) == 1, "counts grow from the baseline");
    baseline.observe(0, 0);
    check(baseline.dropped == 0 && baseline.skipped == 0, "a restarted counter expires the baseline");
    check(baseline.droppedSince(7) == 7 && baseline.skippedSince(2) == 2, "the new counter is shown in full");
    baseline.reset(7, 2);
    baseline.observe(9, 2);
    check(baseline.dropped == 7 && baseline.skipped == 2 && baseline.droppedSince(9) == 2, "growth within the same era keeps the baseline");

    const auto inactive = timing(false, 4, 1.5, 2.0);
    check(!inactive.known && !inactive.p95Known && inactive.mean == 0.0, "an inactive window is unmeasured");
    const auto empty = timing(true, 0, 0.0, 0.0);
    check(!empty.known, "no samples is unmeasured, not zero milliseconds");
    const auto missing = timing(true, 3, std::optional<double>{}, 1.0);
    check(!missing.known, "a missing mean is unmeasured");
    const auto nan = timing(true, 3, std::numeric_limits<double>::quiet_NaN(), 1.0);
    check(!nan.known, "a non-finite mean is unmeasured");
    const auto negative = timing(true, 3, -1.0, 1.0);
    check(!negative.known, "a negative mean is unmeasured");
    const auto measured = timing(true, 8, 1.25, 2.5);
    check(measured.known && measured.p95Known && measured.mean == 1.25 && measured.p95 == 2.5, "measured mean and p95");
    const auto zero = timing(true, 2, 0.0, 0.0);
    check(zero.known && zero.p95Known && zero.mean == 0.0 && zero.p95 == 0.0, "a real zero stays measured");
    const auto meanOnly = timing(true, 8, 1.25, std::optional<double>{});
    check(meanOnly.known && !meanOnly.p95Known && meanOnly.mean == 1.25, "mean without p95 stays known");

    if (failed) return 1;
    std::puts("live diagnostics view: pass");
    return 0;
}
