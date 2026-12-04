#include "veyra/ngx/DlssgLite.h"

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
using namespace veyra::ngx;
}

int main() {
    check(kDlssgLiteNotRequested == 0 && kDlssgLiteActive == 1 && kDlssgLiteRuntimeMissing == 2 &&
              kDlssgLiteUnlockKeepsStock == 3 && kDlssgLiteRejectedUseStock == 4,
          "state numbers stay compatible with saved snapshots");

    check(admitDlssgLite(false, true, true, true) == kDlssgLiteNotRequested, "off stays off on every GPU");
    check(admitDlssgLite(true, true, false, false) == kDlssgLiteActive, "RTX 50 uses the performance runtime");
    check(admitDlssgLite(true, false, false, false) == kDlssgLiteRuntimeMissing, "missing runtime stays missing");

    check(admitDlssgLite(true, true, true, true) == kDlssgLiteActive, "RTX 40 2x may use the performance runtime");
    check(admitDlssgLite(true, false, true, true) == kDlssgLiteRuntimeMissing, "RTX 40 2x without the DLL does not pretend it is active");
    check(admitDlssgLite(true, true, true, false) == kDlssgLiteUnlockKeepsStock, "RTX 40 above 2x keeps the unlock runtime");
    check(admitDlssgLite(true, true, true, false) == kDlssgLiteUnlockKeepsStock, "RTX 30 keeps the unlock runtime");
    check(admitDlssgLite(true, false, true, false) == kDlssgLiteUnlockKeepsStock, "unlock GPUs do not report a missing performance DLL");

    check(std::string(dlssgLiteStateName(kDlssgLiteActive)) == "active", "active name");
    check(std::string(dlssgLiteStateName(kDlssgLiteRejectedUseStock)).find("standard") != std::string::npos, "rejection name");
    check(std::string(dlssgLiteStateName(99)) == "not requested", "unknown state name");

    std::printf("%s dlssg lite policy\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
