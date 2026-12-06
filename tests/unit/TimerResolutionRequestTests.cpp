// TimerResolutionRequest: the opt-in precise timer keeps timeBeginPeriod and
// timeEndPeriod balanced. Header-only; fake begin/end calls, no winmm.
#include "veyra/base/TimerResolutionRequest.h"
#include <cstdio>

namespace {
int begins = 0, ends = 0;
unsigned lastPeriod = 0;
unsigned beginResult = 0;
unsigned fakeBegin(unsigned p) { ++begins; lastPeriod = p; return beginResult; }
unsigned fakeEnd(unsigned p) { ++ends; lastPeriod = p; return 0; }
void reset() { begins = ends = 0; lastPeriod = 0; beginResult = 0; }
}

int main() {
    using veyra::base::TimerResolutionRequest;
    int failed = 0;
    auto check = [&](bool ok, const char* label) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
        if (!ok) ++failed;
    };
    {
        reset();
        { TimerResolutionRequest r(&fakeBegin, &fakeEnd); check(!r.held(), "starts released"); }
        check(begins == 0 && ends == 0, "never enabled: no calls at all");
    }
    {
        reset();
        TimerResolutionRequest r(&fakeBegin, &fakeEnd);
        check(r.set(true) && begins == 1 && lastPeriod == 1, "enable begins a 1 ms period");
        check(r.set(true) && begins == 1, "enable twice begins once");
        check(!r.set(false) && ends == 1, "disable ends it");
        check(!r.set(false) && ends == 1, "disable twice ends once");
    }
    {
        reset();
        { TimerResolutionRequest r(&fakeBegin, &fakeEnd); r.set(true); }
        check(begins == 1 && ends == 1, "destructor releases a held request");
    }
    {
        reset();
        beginResult = 97; // TIMERR_NOCANDO
        TimerResolutionRequest r(&fakeBegin, &fakeEnd);
        check(!r.set(true) && !r.held(), "failed begin is not held");
        r.set(false);
        check(ends == 0, "failed begin is never ended");
    }
    return failed ? 1 : 0;
}
