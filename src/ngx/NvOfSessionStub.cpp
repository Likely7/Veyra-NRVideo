// Stand-in for NvOfSession when the NVIDIA Optical Flow SDK is not
// present (its D3D12 header is only distributed behind an NVIDIA developer
// login). The shared EnhanceGraph still links; NVOF reports itself unavailable
// at run time and the AMD FidelityFX / DIS flow paths are unaffected.
#include "veyra/ngx/NvOfSession.h"

#include "veyra/Log.h"

namespace veyra::ngx {

NvOfSession::~NvOfSession() { shutdown(); }

bool NvOfSession::initialize(ID3D12Device*, ID3D12Resource*, ID3D12Resource*,
                             ID3D12Resource*, ID3D12Resource*, const Desc&,
                             Status& status)
{
    log::error("nvof-session", "NVIDIA Optical Flow SDK not compiled into this build");
    status = Status::LoadLibraryFailure;
    return false;
}

bool NvOfSession::execute(uint64_t, Status& status, bool)
{
    status = Status::DeviceFailure;
    return false;
}

bool NvOfSession::unregisterAll(Status& status)
{
    status = Status::Ok;
    return true;
}

void NvOfSession::shutdown() { initialized_ = false; }

} // namespace veyra::ngx
