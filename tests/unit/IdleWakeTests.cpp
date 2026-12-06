// IdleWake: the paused/still-image engine loop wakes on control calls instead
// of sleeping out its 50 ms poll. Header-only; no device or display.
#include "veyra/engine/IdleWake.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

int main() {
    using namespace std::chrono;
    using veyra::engine::IdleWake;
    int failed = 0;
    auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };
    {
        IdleWake wake;
        const auto start = steady_clock::now();
        const bool woken = wake.waitFor(milliseconds(20));
        check(!woken && steady_clock::now() - start >= milliseconds(15), "no notify: waits out the poll interval");
    }
    {
        IdleWake wake;
        wake.notify();
        const auto start = steady_clock::now();
        const bool woken = wake.waitFor(seconds(5));
        check(woken && steady_clock::now() - start < seconds(1), "notify before the wait is not lost");
        const auto again = steady_clock::now();
        check(!wake.waitFor(milliseconds(10)) && steady_clock::now() - again >= milliseconds(5), "one notify wakes one wait");
    }
    {
        IdleWake wake;
        std::atomic<bool> waiting{false};
        bool woken = false;
        steady_clock::duration took{};
        std::thread loop([&] {
            waiting = true;
            const auto start = steady_clock::now();
            woken = wake.waitFor(seconds(5));
            took = steady_clock::now() - start;
        });
        while (!waiting) std::this_thread::yield();
        std::this_thread::sleep_for(milliseconds(5));
        wake.notify();
        loop.join();
        check(woken && took < seconds(1), "notify during the wait ends it early");
    }
    {
        IdleWake wake;
        wake.notify();
        wake.notify();
        check(wake.waitFor(seconds(1)) && !wake.waitFor(milliseconds(1)), "repeated notifies coalesce");
    }
    std::printf("%d failure(s)\n", failed);
    return failed ? 1 : 0;
}
