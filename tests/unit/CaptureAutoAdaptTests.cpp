// One-click adaptation planner (include/veyra/source/CaptureAutoAdapt.h) against synthetic format lists for
// the card classes the feature targets: MS2131-class, 5G USB, 10G USB, PCIe / 20G flagship and
// an MJPEG-only card.
#include "veyra/source/CaptureAutoAdapt.h"
#include <format>
#include <iostream>
#include <string>
#include <vector>

using namespace veyra::source;

namespace {
int failures = 0;
void check(bool ok, const std::string& name) {
    if (!ok) { ++failures; std::cerr << "FAIL " << name << '\n'; }
    else std::cout << "PASS " << name << '\n';
}
CaptureFormat F(unsigned w, unsigned h, double fps, const wchar_t* pixel, bool interlaced = false, bool supported = true) {
    static int index = 0;
    CaptureFormat f;
    f.index = index++;
    f.width = w; f.height = h; f.fps = fps; f.pixel = pixel; f.interlaced = interlaced; f.supported = supported;
    f.key = std::format(L"{}x{}@{:.3f}-{}{}", w, h, fps, pixel, interlaced ? L"i" : L"");
    return f;
}
const CaptureAdaptPlan* plan(const CaptureAdaptResult& r, const char* id) {
    for (const auto& p : r.plans) if (p.id == id) return &p;
    return nullptr;
}
bool is(const CaptureAdaptPlan* p, unsigned w, unsigned h, double fps, const wchar_t* pixel) {
    return p && p->format && p->format->width == w && p->format->height == h && std::abs(p->format->fps - fps) < 0.01 && p->format->pixel == pixel;
}
std::string describe(const CaptureAdaptResult& r) {
    std::string s;
    for (const auto& p : r.plans) {
        std::wstring px = p.format ? p.format->pixel : L"?";
        s += std::format("{}{}={}x{}@{:.2f}/{} ", p.recommended ? "*" : "", p.id, p.format ? p.format->width : 0, p.format ? p.format->height : 0,
                         p.format ? p.format->fps : 0, std::string(px.begin(), px.end()));
    }
    return s;
}
}

int main() {
    const CaptureAdaptDisplay qhd165{2560, 1440, 165, false, true};
    const CaptureAdaptDisplay uhd60hdr{3840, 2160, 60, true, true};
    const CaptureAdaptDisplay uhd60sdr{3840, 2160, 60, false, true};
    const CaptureAdaptDisplay uhd144hdr{3840, 2160, 144, true, true};
    const CaptureAdaptDisplay fhd60{1920, 1080, 60, false, true};

    // Resolution class of the monitor.
    check(captureAdaptTargetHeight({3840, 2160, 60}) == 2160, "4K monitor -> 2160 class");
    check(captureAdaptTargetHeight({3440, 1440, 144}) == 1440, "ultrawide 3440x1440 -> 1440 class");
    check(captureAdaptTargetHeight({1920, 1200, 60}) == 1080, "1920x1200 -> 1080 class");
    check(captureAdaptTargetHeight({}) == 1080, "unknown monitor -> 1080 class");

    // MS2131 class: 1080p60 uncompressed, 2K30 uncompressed, everything above as MJPEG.
    {
        std::vector<CaptureFormat> card{F(1920, 1080, 60, L"YUY2"), F(1920, 1080, 60, L"MJPEG"), F(2560, 1440, 30, L"YUY2"),
                                        F(2560, 1440, 60, L"MJPEG"), F(3840, 2160, 30, L"MJPEG"), F(1280, 720, 60, L"YUY2"),
                                        F(1920, 1080, 60, L"YUY2", true)};
        const auto r = planCaptureAdapt(card, qhd165);
        std::cout << "  ms2131/qhd: " << describe(r) << '\n';
        check(r.tier == CaptureAdaptTier::Entry1080p60, "MS2131 class recognised as 1080p60 entry card");
        check(is(plan(r, "low-latency"), 1920, 1080, 60, L"YUY2") && plan(r, "low-latency")->recommended, "MS2131 on 2K: 1080p60 YUY2 recommended");
        check(is(plan(r, "native"), 2560, 1440, 30, L"YUY2"), "MS2131 on 2K: 2K30 offered as native resolution");
        check(!plan(r, "mjpeg"), "MS2131: MJPEG 2K60 never offered while uncompressed works");
        check(!plan(r, "hdr") && !plan(r, "rgb"), "MS2131: no HDR / RGB plans");
        check(!plan(r, "low-latency")->format->interlaced, "interlaced 1080i60 never chosen");
        const auto f = planCaptureAdapt(card, fhd60);
        check(is(plan(f, "low-latency"), 1920, 1080, 60, L"YUY2") && !plan(f, "native"), "MS2131 on 1080p: 1080p60, no extra native plan");
    }
    // 5G USB (ITE / Realtek): 4K30 NV12, 2K60 NV12, 1080p120 NV12, 4K60 only as MJPEG.
    {
        std::vector<CaptureFormat> card{F(3840, 2160, 30, L"NV12"), F(3840, 2160, 30, L"YUY2"), F(2560, 1440, 60, L"NV12"),
                                        F(2560, 1440, 60, L"YUY2"), F(1920, 1080, 60, L"NV12"), F(1920, 1080, 120, L"NV12"),
                                        F(3840, 2160, 60, L"MJPEG")};
        const auto r = planCaptureAdapt(card, uhd60hdr);
        std::cout << "  5g/4k: " << describe(r) << '\n';
        check(r.tier == CaptureAdaptTier::Usb5G, "5G card recognised");
        check(is(plan(r, "low-latency"), 2560, 1440, 60, L"NV12") && plan(r, "low-latency")->recommended, "5G on 4K: 2K60 NV12 recommended (low latency)");
        check(is(plan(r, "native"), 3840, 2160, 30, L"NV12") && plan(r, "native")->latency == 1, "5G on 4K: 4K30 NV12 offered as medium-latency native");
        check(!plan(r, "mjpeg"), "5G on 4K: 4K60 MJPEG not offered");
        check(!plan(r, "hdr"), "5G: no 10-bit, no HDR plan");
        check(!plan(r, "high-refresh"), "60 Hz monitor: no high-refresh plan");
        const auto q = planCaptureAdapt(card, qhd165);
        std::cout << "  5g/qhd165: " << describe(q) << '\n';
        check(is(plan(q, "low-latency"), 2560, 1440, 60, L"NV12") && !plan(q, "native"), "5G on 2K: 2K60 NV12, no native 30 plan");
        check(is(plan(q, "supersample-4k"), 3840, 2160, 30, L"NV12"), "5G on 2K: 4K30 supersample option offered");
        check(is(plan(q, "high-refresh"), 1920, 1080, 120, L"NV12"), "5G on 165 Hz: 1080p120 high-refresh plan");
    }
    // 10G USB: 4K60 NV12, 2K60 P010 / RGB, 4K30 P010.
    {
        std::vector<CaptureFormat> card{F(3840, 2160, 60, L"NV12"), F(3840, 2160, 30, L"P010"), F(3840, 2160, 30, L"NV12"),
                                        F(2560, 1440, 60, L"P010"), F(2560, 1440, 60, L"RGB24"), F(2560, 1440, 60, L"NV12"),
                                        F(2560, 1440, 59.94, L"NV12"), F(1920, 1080, 60, L"NV12")};
        const auto r = planCaptureAdapt(card, uhd60hdr);
        std::cout << "  10g/4k-hdr: " << describe(r) << '\n';
        check(r.tier == CaptureAdaptTier::Usb10G, "10G card recognised");
        check(is(plan(r, "low-latency"), 3840, 2160, 60, L"NV12") && plan(r, "low-latency")->recommended, "10G on 4K: 4K60 NV12 recommended");
        const auto* h = plan(r, "hdr");
        check(is(h, 2560, 1440, 60, L"P010") && h->colorSpace == 1 && h->available, "10G on 4K HDR: 2K60 P010 with HDR PQ");
        check(is(plan(r, "rgb"), 2560, 1440, 60, L"RGB24") && plan(r, "rgb")->latency == 1, "10G: 2K60 RGB as SDR high spec (medium latency)");
        check(is(plan(r, "light"), 2560, 1440, 60, L"NV12"), "10G on 4K: 2K60 NV12 lighter-load plan, 60.000 preferred over 59.94");
        check(!plan(r, "native"), "10G on 4K: 4K60 exists, no 30 fps native plan");
        const auto s = planCaptureAdapt(card, uhd60sdr);
        const auto* hs = plan(s, "hdr");
        check(hs && !hs->available && hs->unavailableReason == "windows-hdr-off" && !hs->recommended, "Windows HDR off: HDR plan shown greyed with the reason");
        check(plan(s, "low-latency")->recommended, "Windows HDR off: low latency stays recommended");
        for (const auto& p : r.plans)
            if (p.id != "hdr") check(p.colorSpace == 0, "SDR plan '" + p.id + "' resets colour to automatic");
    }
    // PCIe / 20G flagship: 4K60 in NV12, P010, YUY2, RGB32, RGB24, P210, Y210, plus 4K120 / 1440p120.
    {
        std::vector<CaptureFormat> card{F(3840, 2160, 60, L"NV12"), F(3840, 2160, 60, L"P010"), F(3840, 2160, 60, L"YUY2"),
                                        F(3840, 2160, 60, L"RGB24"), F(3840, 2160, 60, L"RGB32"), F(3840, 2160, 60, L"P210"),
                                        F(3840, 2160, 60, L"Y210"), F(3840, 2160, 120, L"NV12"),
                                        F(2560, 1440, 120, L"NV12"), F(2560, 1440, 60, L"NV12"), F(2560, 1440, 60, L"P010"),
                                        F(2560, 1440, 60, L"RGB24"), F(1920, 1080, 240, L"NV12")};
        const auto r = planCaptureAdapt(card, uhd144hdr);
        std::cout << "  flagship/4k144: " << describe(r) << '\n';
        check(r.tier == CaptureAdaptTier::Flagship, "flagship card recognised");
        check(is(plan(r, "low-latency"), 3840, 2160, 60, L"NV12") && plan(r, "low-latency")->recommended, "flagship: 4K60 NV12 recommended");
        check(is(plan(r, "hdr"), 3840, 2160, 60, L"Y210") && plan(r, "hdr")->latency == 1, "flagship: 4K60 Y210 HDR (4:2:2 Y210 preferred over P210/P010)");
        check(is(plan(r, "rgb"), 3840, 2160, 60, L"RGB32"), "flagship: 4K60 RGB32 SDR high spec (RGB32 preferred over RGB24)");
        check(is(plan(r, "high-refresh"), 3840, 2160, 120, L"NV12"), "flagship on 144 Hz: 4K120 high refresh");
        check(is(plan(r, "light"), 2560, 1440, 60, L"NV12"), "flagship on 4K: 2K60 lighter-load plan");
        check(r.plans.front().id == "low-latency", "recommended plan listed first");

        // 2K monitor on flagship card: still offers 4K60 supersample, 4K60 Y210 HDR, and 4K60 RGB32!
        const CaptureAdaptDisplay qhd165hdr{2560, 1440, 165, true, true};
        const auto q = planCaptureAdapt(card, qhd165hdr);
        std::cout << "  flagship/qhd165hdr: " << describe(q) << '\n';
        check(is(plan(q, "low-latency"), 2560, 1440, 60, L"NV12") && plan(q, "low-latency")->recommended, "flagship on 2K: 2K60 low-latency recommended");
        check(is(plan(q, "supersample-4k"), 3840, 2160, 60, L"NV12"), "flagship on 2K: 4K60 supersample option offered");
        check(is(plan(q, "hdr"), 3840, 2160, 60, L"Y210"), "flagship on 2K HDR: prefers 4K60 Y210 4:2:2 over 2K60 P010");
        check(is(plan(q, "rgb"), 3840, 2160, 60, L"RGB32"), "flagship on 2K RGB: prefers 4K60 RGB32 over 2K60 RGB24");
    }
    // P210 strictly preferred over P010 when Y210 is absent.
    {
        std::vector<CaptureFormat> card{F(3840, 2160, 60, L"NV12"), F(3840, 2160, 60, L"P010"), F(3840, 2160, 60, L"P210")};
        const auto r = planCaptureAdapt(card, uhd60hdr);
        check(is(plan(r, "hdr"), 3840, 2160, 60, L"P210"), "HDR: P210 4:2:2 strictly preferred over P010 4:2:0");
    }
    // MJPEG-only card: MJPEG as the flagged last resort.
    {
        std::vector<CaptureFormat> card{F(1920, 1080, 30, L"MJPEG"), F(1920, 1080, 60, L"MJPEG"), F(640, 480, 30, L"YUY2")};
        const auto r = planCaptureAdapt(card, fhd60);
        std::cout << "  mjpeg-only: " << describe(r) << '\n';
        const auto* m = plan(r, "mjpeg");
        check(is(m, 1920, 1080, 60, L"MJPEG") && m->latency == 2 && m->recommended, "MJPEG-only card: 1080p60 MJPEG, flagged high latency");
        check(r.plans.size() == 1, "MJPEG-only card: no other plan");
    }
    // Unsupported formats and an empty list.
    {
        std::vector<CaptureFormat> card{F(3840, 2160, 60, L"NV12", false, false), F(1920, 1080, 60, L"NV12")};
        const auto r = planCaptureAdapt(card, uhd60sdr);
        check(is(plan(r, "low-latency"), 1920, 1080, 60, L"NV12"), "unsupported 4K60 skipped");
        check(planCaptureAdapt({}, uhd60sdr).plans.empty(), "no formats: no plans");
    }
    // Game type -> content rate at the capture rate.
    check(captureAdaptContentRate(CaptureAdaptGame::Stable30, 60) == 6, "stable 30 fps game at 60 Hz -> 60->30");
    check(captureAdaptContentRate(CaptureAdaptGame::Unstable30, 59.94) == 5, "unstable 30 fps game -> 60->30 compatible dedup");
    check(captureAdaptContentRate(CaptureAdaptGame::Stable60, 60) == 0, "60 fps game -> dedup off");
    check(captureAdaptContentRate(CaptureAdaptGame::Unknown, 60) == 1, "unknown game -> auto dedup");
    check(captureAdaptContentRate(CaptureAdaptGame::Stable30, 30) == 0, "30 fps capture: nothing to de-duplicate");
    check(captureAdaptContentRate(CaptureAdaptGame::Stable60, 120) == 1, "120 Hz capture: auto dedup keeps a 60 fps game whole");

    std::cout << (failures ? "FAILED " : "OK ") << failures << '\n';
    return failures ? 1 : 0;
}
