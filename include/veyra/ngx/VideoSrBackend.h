#pragma once
#include <d3d12.h>
#include <nvsdk_ngx.h>
#include "veyra/ngx/NgxCoreHost.h"
namespace veyra::ngx {
// Independent adapter to the RTX Video SR NGX D3D12 ABI (v1.6.0.0 & v1.8.3.0).
// Uses the existing NGX core session; supports RGBA8, BGRA8, and 10-bit RGB10A2
// (on v1.8.3.0) across Standard (1..4), Denoise (8..11), Deblur (12..15),
// HighBitrate (16..19), and Streaming (20..23) quality levels.
class VideoSrBackend {
public:
    ~VideoSrBackend(){release();}
    bool create(NgxCoreHost&,ID3D12GraphicsCommandList*,unsigned width=0,unsigned height=0,unsigned outWidth=0,unsigned outHeight=0);
    // inputWidth/inputHeight: top-left input region to read; zero reads the whole input.
    // modelStrength: [0..1], default 1.0f (read by nvngx_vsr 1.8.3.0 via VSR.ModelStrength).
    bool evaluate(ID3D12GraphicsCommandList*,ID3D12Resource*,ID3D12Resource*,unsigned,unsigned inputWidth=0,unsigned inputHeight=0,float modelStrength=1.0f);
    bool release();
    const void* identity() const { return handle_; }
    bool duplicateCreation() const { return duplicateCreation_; }
private:
    NgxCoreHost* core_=nullptr;
    NVSDK_NGX_Parameter* params_=nullptr;
    NVSDK_NGX_Handle* handle_=nullptr;
    bool duplicateCreation_=false;
};
}
