#include "veyra/engine/VideoExportJob.h"
#include "veyra/Log.h"
#include <atomic>
namespace veyra::engine {
bool exportVideo(const std::wstring&, const std::wstring&, PlayerOptions, bool, std::atomic<bool>&,
                 const std::function<void(double, const std::wstring&)>&, unsigned, const std::function<bool()>&,
                 const std::function<void(const ExportCounts&)>&, ExportResume*, const ExportSegments&, unsigned) {
    log::info("export", "video export removed from this fork");
    return false;
}
bool joinExportSegments(const ExportSegments&, const std::wstring&, bool, std::wstring& error) {
    error = L"export removed";
    return false;
}
}
