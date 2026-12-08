#include "veyra/pipeline/ColorMetadata.h"
#include "veyra/RuntimePaths.h"
#include "veyra/pipeline/DolbyVisionP5.h"
#include "veyra/pipeline/HdrToneMap.h"
// EnhanceGraph implementation - the real GPU chain migrated from
// tools/player_probe main.cpp (R3.2). Ordering constraints preserved from the
// injected-layer era evidence: committed resources and NGX/NVOF objects are
// created BEFORE descriptor views; FG warm-up evaluate precedes views; static
// views are created last. Per-frame execution uses the shared command slot
// ring (NR evaluates on a fresh list - snippet constraint).
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/diagnostics/DiagnosticTrace.h"
#include "veyra/diagnostics/FrameTrace.h"
#include "veyra/pipeline/Lanczos2Reduce.h"
#include "veyra/engine/ProtectionCodec.h"
#include "BorderGuard.h"
#include "FgAntiFlicker.h"
#include "HudProtect.h"
#include "veyra/pipeline/Rdna3NrBackend.h"
#include "veyra/pipeline/AmdNrProvider.h"
#include "veyra/pipeline/VfgBackend.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/ColorLut.h"
#include "veyra/engine/EffectChain.h"
#include "veyra/diagnostics/CpuStallTrace.h"

#include <algorithm>
#include <filesystem>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <thread>

#include "veyra/Log.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "veyra/Result.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/ngx/DlssFgBackend.h"
#include "veyra/ngx/AnrProvider.h"
#include "veyra/ngx/FgCompatibilitySession.h"
#include "veyra/ngx/AdaMfgUnlock.h"
#include "veyra/ngx/AmpereMfgUnlock.h"
#include "veyra/ngx/NvapiArchSpoof.h"
#include "veyra/gfx/FsrSrBackend.h"
#include "veyra/gfx/XessSrBackend.h"
#include "veyra/gfx/Fsr4SrBackend.h"
#include "veyra/gfx/AmfVideoSrBackend.h"
#include "NisScaler.h"
#include "veyra/gfx/FsrFgPresenter.h"
#include "veyra/gfx/AmfFrcBackend.h"
#include "veyra/gfx/RifeDmlBackend.h"
#include "veyra/pipeline/VfgAmdDmlBackend.h"
#include "veyra/ngx/DlssNrParameters.h"
#include "veyra/ngx/DlssNrRuntimeAdapter.h"
#include "veyra/ngx/DlssSrBackend.h"
#include "veyra/ngx/VideoSrBackend.h"
#include "veyra/pipeline/VfxSrBackend.h"
#include "veyra/ngx/TrueHdrBackend.h"
#include "veyra/ngx/NgxCoreHost.h"
#include "veyra/ngx/DlssgLite.h"
#include "veyra/ngx/NgxCoreCache.h"
#include "veyra/ngx/NgxParameters.h"
#include "veyra/ngx/NvOfSession.h"
#include "veyra/guidance/AmdOpticalFlow.h"
#include "veyra/pipeline/AmdFlowPyramid.h"
#include "veyra/guidance/GpuDisOpticalFlow.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixdesc.h>
#include <libavutil/hwcontext_d3d12va.h>
#include <libswscale/swscale.h>
}

namespace veyra::pipeline {
using diagnostics::GpuStage;
static_assert(diagnostics::kTimedNrLayers==engine::kMaxNrInstances&&diagnostics::kTimedColorNodes==engine::kMaxColorInstances&&
              diagnostics::kTimedAaNodes==engine::kMaxAntiAliasInstances&&diagnostics::kTimedBeautyNodes==engine::kMaxBeautyInstances,
              "every NR layer / Color / anti-aliasing / beauty instance needs its own node timing slot");

namespace {

constexpr int64_t usPerSecond = 1000000;
float uintBits(uint32_t v) { return std::bit_cast<float>(v); }
// RTX Video SR passes. The final pass (SR input -> SR output) takes the second
// quality under double SR; the first pass (source -> first result) exists only
// there. Each pass runs its own family's runtime: NGX for the standard family,
// Video Effects VideoSuperRes for high bitrate and streaming.
// Under double SR (2026-11-08) each pass picks its own backend, so DLSS SR or FSR
// may sit beside an RTX Video SR pass.
std::wstring resolveVsr183Directory(const std::wstring& runtimeAbsPath) {
    static const bool legacyVfx = GetEnvironmentVariableW(L"VEYRA_TEST_VFX_SR_LEGACY", nullptr, 0) > 0;
    if (legacyVfx || runtimeAbsPath.empty()) return {};
    const auto dir = VfgBackend::runtimeDirectory(runtimeAbsPath);
    if (dir.empty()) return {};
    std::error_code ec;
    const auto dll = std::filesystem::path(dir) / L"nvngx_vsr.dll";
    if (!std::filesystem::is_regular_file(dll, ec)) return {};
    return std::filesystem::absolute(dir, ec).lexically_normal().wstring();
}
uint32_t finalVideoSrQuality(const EnhanceGraphDesc& d){return d.finalSrQuality();}
bool ngxVideoSrPass(const EnhanceGraphDesc& d, bool vsr183Native = false){
    const auto isNgx = [vsr183Native](uint32_t q) {
        return engine::ngxVideoSr(q) || (vsr183Native && (engine::vfxVideoSr(q) || engine::deblurVideoSr(q)));
    };
    return isNgx(finalVideoSrQuality(d)) || (d.dualSr && isNgx(d.videoSrQuality));
}
// The Video Effects families only enlarge: a first double SR result at the
// source size (source already at the base target) is the source itself.
bool vfxFirstSrPass(const EnhanceGraphDesc& d, bool vsr183Native = false){
    return !vsr183Native && d.dualSr && engine::vfxVideoSr(d.videoSrQuality) && d.firstSrEnlarges();
}
unsigned vfxVideoSrPasses(const EnhanceGraphDesc& d, bool vsr183Native = false){
    if (vsr183Native) return 0u;
    return unsigned(engine::vfxVideoSr(finalVideoSrQuality(d))) + unsigned(vfxFirstSrPass(d, false));
}
bool temporalSrQuality(uint32_t quality){return engine::temporalVideoSr(quality);}
bool temporalSrPass(const EnhanceGraphDesc& d){
    return temporalSrQuality(finalVideoSrQuality(d))||(d.dualSr&&temporalSrQuality(d.videoSrQuality));
}
// Double SR with at least one DLSS SR / FSR pass. Two RTX Video SR passes keep
// their original path (runVideoSr) command for command.
bool mixedDualSr(const EnhanceGraphDesc& d){
    return d.dualSr&&(!engine::rtxVideoSr(d.videoSrQuality)||!engine::rtxVideoSr(d.dualSrQuality));
}
const char* srRuntimeName(uint32_t quality){
    switch(quality){
    case 0:return "dlss";
    case engine::kVideoSrFsr:return "fsr";
    case engine::kVideoSrXess:return "xess";
    case engine::kVideoSrFsr4:return "fsr4";
    case engine::kVideoSrNis:return "nis";
    case engine::kVideoSrAmf10:return "amf-video-sr-1.0";
    case engine::kVideoSrAmf11:return "amf-video-sr-1.1";
    default:return engine::deblurVideoSr(quality)?"ngx-deblur":engine::vfxVideoSr(quality)?"video-effects":"ngx";
    }
}

// N1 packed capture ingress helpers. Codes match pipeline::packedInputCode:
// 1 BGR24, 2 RGB555, 3 RGB565, 4 UYVY, 5 YVYU, 6 v210, 7 RGBXLE10, 8 Y210.
unsigned packedIngressRowBytes(uint32_t code,unsigned width){
    if(code==6)return ((width+5)/6)*16;
    if(code==7||code==8)return width*4;
    return code==1?width*3:width*2;
}
unsigned packedIngressTexels(uint32_t code,unsigned width){
    return (packedIngressRowBytes(code,width)+3)/4;
}
AVPixelFormat packedIngressFormat(uint32_t code){
    switch(code){
    case 1:return AV_PIX_FMT_BGR24;
    case 2:return AV_PIX_FMT_RGB555LE;
    case 3:return AV_PIX_FMT_RGB565LE;
    case 4:return AV_PIX_FMT_UYVY422;
    case 5:return AV_PIX_FMT_YVYU422;
    case 6:case 7:return AV_PIX_FMT_BGRA; // raw storage carrier, explicitly unpacked
    case 8:return AV_PIX_FMT_Y210LE;
    default:break;
    }
    return AV_PIX_FMT_NONE;
}
// Coarse luma sample for scene analysis; mirrors the CPU luma weights.
uint8_t packedIngressLuma(const uint8_t* data,ptrdiff_t linesize,uint32_t code,unsigned x,unsigned y){
    const auto* p=data+ptrdiff_t(y)*linesize;
    switch(code){
    case 1:{const auto* q=p+x*3;return uint8_t((54*unsigned(q[2])+183*unsigned(q[1])+19*unsigned(q[0])+128)>>8);}
    case 2:{const unsigned w=unsigned(p[x*2])|(unsigned(p[x*2+1])<<8);
        const unsigned r=(w>>10)&31,g=(w>>5)&31,b=w&31;return uint8_t((54*(r<<3|r>>2)+183*(g<<3|g>>2)+19*(b<<3|b>>2)+128)>>8);}
    case 3:{const unsigned w=unsigned(p[x*2])|(unsigned(p[x*2+1])<<8);
        const unsigned r=(w>>11)&31,g=(w>>5)&63,b=w&31;return uint8_t((54*(r<<3|r>>2)+183*(g<<2|g>>4)+19*(b<<3|b>>2)+128)>>8);}
    case 4:return p[x*2+1]; // UYVY: Y0 follows U
    case 5:return p[x*2];   // YVYU: Y0 leads
    case 6:{const auto* q=p+(x/6)*16;uint32_t words[4];std::memcpy(words,q,16);
        constexpr unsigned word[]={0,1,1,2,3,3},shift[]={10,0,20,10,0,20};return uint8_t(((words[word[x%6]]>>shift[x%6])&1023)>>2);}
    case 8:return p[x*4+1]; // high byte of the luma word
    case 7:{uint32_t word;std::memcpy(&word,p+x*4,4);const auto r=(word>>22)&1023,g=(word>>12)&1023,b=(word>>2)&1023;return uint8_t(std::min(255u,(54*r+183*g+19*b+512)>>10));}
    default:break;
    }
    return 0;
}

} // namespace

EnhanceGraph::EnhanceGraph(gfx::D3D12DeviceContext& context, gfx::CommandSlotRing& ring,
                           ngx::NgxCoreCache* coreCache)
    : context_(context)
    , ring_(&ring)
    , coreCache_(coreCache)
{
}

EnhanceGraph::~EnhanceGraph()
{
    shutdown();
}

bool EnhanceGraph::useRenderRing(gfx::CommandSlotRing& ring)
{
    if(!initialized_||realFrameIndex_||ring_->queue()!=ring.queue()||ring_->slotCount()!=ring.slotCount())
        return false;
    ring_=&ring;
    return true;
}

bool EnhanceGraph::warmCapture()
{
    if(!initialized_||realFrameIndex_||ring_->fence()==context_.fence())return false;
    if(!srEnabled_&&!nrEnabled_&&!desc_.enableFg&&!desc_.convertVideoHdr()&&!dlaaRequested())return true;
    const D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1};
    ComPtr<ID3D12DescriptorHeap> heap;
    const auto hr=context_.device()->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap));
    if(FAILED(hr)){
        log::error("capture-startup",std::format("warmup descriptor heap hr=0x{:X}",unsigned(hr)));
        return false;
    }
    struct WarmupScope {
        ID3D12DescriptorHeap*& target;
        ~WarmupScope(){target=nullptr;}
    } scope{captureWarmupHeap_};
    captureWarmupHeap_=heap.Get();
    FrameOutputs scratch;
    const auto initialEpoch=epoch_;
    const bool evaluated=process(nullptr,0,true,scratch);
    if(!ring_->waitIdle()||!evaluated)return false;
    // The synthetic input activates lazy SDK work. Reset every temporal stage
    // again on the real input, and start its timeline from the first frame.
    realFrameIndex_=0;epoch_=initialEpoch;prevValid_=false;prevPtsMs_=0;
    uploadFences_[0]=uploadFences_[1]=0;
    lastSourceColor_={};metrics_={};
    return true;
}

void EnhanceGraph::shutdownCapturePreview(gfx::CommandSlotRing& retirementRing)
{
    // The renderer has stopped submitting this graph and drained its
    // presentation ring. shutdown fences the same producer queue before
    // releasing the resources.
    ring_=&retirementRing;
    shutdown();
}

// ---------------------------------------------------------------------------
// initialize: exact ordering of the proven probe sequence.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Colour grade (plan v4): the tables are baked on the CPU, uploaded into small
// FP32 textures and read by the ingest shaders. Nothing here allocates, copies
// or dispatches when desc.color.enabled is false, so the "off" path costs zero.
// ---------------------------------------------------------------------------
namespace {
// Settings carry the LUT name as UTF-16; log it as UTF-8 (never narrow
// character by character, and never build a range from two temporaries).
std::string utf8Of(const std::wstring& text){
    if(text.empty())return {};
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    if(size<=0)return "<invalid>";
    std::string out(std::size_t(size),'\0');
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),size,nullptr,nullptr);
    return out;
}
ComPtr<ID3D12Resource> makeColorTable(ID3D12Device* device,uint32_t width){
    return makeTexture(device,width,1,DXGI_FORMAT_R32G32B32A32_FLOAT,false);
}
ComPtr<ID3D12Resource> makeColorLut3D(ID3D12Device* device,uint32_t size){
    D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC td{};
    td.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    td.Width=size;td.Height=size;td.DepthOrArraySize=UINT16(size);td.MipLevels=1;
    td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;
    ComPtr<ID3D12Resource> r;
    if(FAILED(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&td,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&r))))return {};
    return r;
}
}
bool EnhanceGraph::createColorResources(){
    if(colorCurveTex_&&colorHueTex_&&colorLumTex_&&colorLutTex_)return true;
    colorCurveTex_=makeColorTable(context_.device(),ColorGradeTables::kCurveEntries);
    colorHueTex_=makeColorTable(context_.device(),ColorGradeTables::kHueEntries);
    colorLumTex_=makeColorTable(context_.device(),ColorGradeTables::kLumEntries);
    // 1x1x1 placeholder keeps the descriptor valid while no LUT is loaded;
    // lutStrength stays 0 in that case, so it is never sampled.
    colorLutTex_=makeColorLut3D(context_.device(),1);
    colorLutSize_=0;
    if(!colorCurveTex_||!colorHueTex_||!colorLumTex_||!colorLutTex_){
        veyra::log::error("color-grade",std::format("colour resources unavailable tables={} lut={}",colorCurveTex_?1:0,colorLutTex_?1:0));
        return false;
    }
    colorTableUploads_.resize(ring_->slotCount());
    constexpr UINT widths[]={ColorGradeTables::kCurveEntries,ColorGradeTables::kHueEntries,ColorGradeTables::kLumEntries};
    for(auto& slot:colorTableUploads_)for(unsigned t=0;t<3;++t){
        slot[t]=makeUploadBuffer(context_.device(),uint64_t(widths[t])*16);
        if(!slot[t])return false;
    }
    return true;
}
// Product default: dither exactly one LSB of whatever the graph is writing while
// the colour grade is active, and nothing at all when it is not - every ungraded
// output path therefore stays byte-identical to the pre-colour build.
float EnhanceGraph::outputDitherStep() const{
    if(desc_.outputDitherStep>=0.0f)return desc_.outputDitherStep;
    // A master switch that is on but neutral renders exactly like no grading at
    // all (contract), so it must not add noise either - only a real grade does.
    bool graded=colorActive_&&!colorTables_.identity;
    if(!graded&&additionalColorActiveCount_){
        for(const auto& instance:additionalColorInstances_)if(instance&&!instance->identity()){graded=true;break;}
    }
    if(!graded)for(const auto& instance:nodeColorInstances_)if(instance&&!instance->identity()){graded=true;break;}
    if(!graded)return 0.0f;
    if(hdr10Output())return 1.0f/1023.0f;
    if(desc_.hdrOutput)return 0.0f;   // FP16 target: nothing to quantise
    return 1.0f/255.0f;
}
void EnhanceGraph::refreshColorTables(){
    auto effective=desc_.color;
    if(!colorLutSize_&&effective.hasLut()){
        effective.lutName={};effective.lutStrength=100;effective.lutInputSpace=engine::ColorSettings::kLutInputCineon;
    }
    colorTables_=ColorGradeTables::bake(effective);
    // Preserve the original fused-ingress table lookup, including its FP16
    // rounding. The exact exposure shortcut belongs to independent instances;
    // enabling it here changes existing single-grade output/intermediate bits.
    colorDirty_=true;
}
bool EnhanceGraph::uploadColorTables(ID3D12GraphicsCommandList* list,uint32_t slot){
    if(!colorDirty_)return true;
    if(slot>=colorTableUploads_.size())return false;
    auto& uploads=colorTableUploads_[slot];
    constexpr UINT widths[]={ColorGradeTables::kCurveEntries,ColorGradeTables::kHueEntries,ColorGradeTables::kLumEntries};
    const float* data[]={colorTables_.curve.data(),colorTables_.hue.data(),colorTables_.lum.data()};
    for(unsigned t=0;t<3;++t){
        void* mapped=nullptr;const HRESULT hr=uploads[t]->Map(0,nullptr,&mapped);
        if(FAILED(hr)){veyra::log::error("color-grade",std::format("table map slot={} table={} hr=0x{:08X}",slot,t,unsigned(hr)));return false;}
        std::memcpy(mapped,data[t],size_t(widths[t])*16);uploads[t]->Unmap(0,nullptr);
    }
    auto copyTable=[&](ID3D12Resource* dst,ID3D12Resource* src,UINT width){
        tracker_.transition(list,dst,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION d{},s{};
        d.pResource=dst;d.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;d.SubresourceIndex=0;
        s.pResource=src;s.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        s.PlacedFootprint.Footprint={DXGI_FORMAT_R32G32B32A32_FLOAT,width,1,1,width*16};
        list->CopyTextureRegion(&d,0,0,0,&s,nullptr);
        tracker_.transition(list,dst,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    };
    copyTable(colorCurveTex_.Get(),uploads[0].Get(),ColorGradeTables::kCurveEntries);
    copyTable(colorHueTex_.Get(),uploads[1].Get(),ColorGradeTables::kHueEntries);
    copyTable(colorLumTex_.Get(),uploads[2].Get(),ColorGradeTables::kLumEntries);
    if(colorLutPending_&&!colorLutUpload_.empty()){
        const unsigned size=colorLutPending_;
        // D3D12 requires the copy source row pitch to be 256-byte aligned. A
        // tight size*16 pitch is invalid for every LUT size that is not a
        // multiple of 16 (2, 3, ... 17, 33, ... - most creative LUTs included),
        // and an invalid footprint lets the driver read/write past the staging
        // buffer. Measured symptom: a 2-cube upload crashed the next D3D12 call
        // with a fail-fast in the host process. Pad rows instead.
        constexpr unsigned kRowPitchAlignment=256;
        const unsigned rowPitch=(size*16u+kRowPitchAlignment-1)/kRowPitchAlignment*kRowPitchAlignment;
        const uint64_t bytes=uint64_t(rowPitch)*size*size;
        auto& staging=colorLutStaging_[colorLutStagingSlot_];
        colorLutStagingSlot_=(colorLutStagingSlot_+1)%colorLutStaging_.size();
        staging=makeUploadBuffer(context_.device(),bytes);
        void* mapped=nullptr;
        if(staging&&SUCCEEDED(staging->Map(0,nullptr,&mapped))&&mapped){
            for(unsigned z=0;z<size;++z)for(unsigned y=0;y<size;++y){
                auto* dst=reinterpret_cast<float*>(static_cast<uint8_t*>(mapped)+std::size_t(z)*rowPitch*size+std::size_t(y)*rowPitch);
                for(unsigned x=0;x<size;++x){
                    const std::size_t i=(std::size_t(z)*size+y)*size+x;
                    dst[x*4+0]=colorLutUpload_[i*3+0];
                    dst[x*4+1]=colorLutUpload_[i*3+1];
                    dst[x*4+2]=colorLutUpload_[i*3+2];
                    dst[x*4+3]=1.0f;
                }
            }
            staging->Unmap(0,nullptr);
            tracker_.transition(list,colorLutTex_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION d{},s{};
            d.pResource=colorLutTex_.Get();d.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;d.SubresourceIndex=0;
            s.pResource=staging.Get();s.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            s.PlacedFootprint.Footprint={DXGI_FORMAT_R32G32B32A32_FLOAT,size,size,size,rowPitch};
            list->CopyTextureRegion(&d,0,0,0,&s,nullptr);
            tracker_.transition(list,colorLutTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }else{
            veyra::log::error("color-grade","LUT upload unavailable; refusing to sample uninitialized texture");
            return false;
        }
        colorLutUpload_.clear();
        colorLutPending_=0;
    }
    colorDirty_=false;
    return true;
}
bool EnhanceGraph::setColorLut(const float* rgb,unsigned size,unsigned instance){
    if(instance<nodeColorInstances_.size()&&nodeColorInstances_[instance]){
        auto& grade=*nodeColorInstances_[instance];
        if(!grade.setLut(context_.device(),rgb,size))return false;
        grade.stageLut(stager_);
        return true;
    }
    if(instance){
        if(instance>desc_.additionalColorCount||instance>=engine::kMaxColorInstances||!additionalColorInstances_[instance-1])return false;
        auto& grade=*additionalColorInstances_[instance-1];
        if(!grade.setLut(context_.device(),rgb,size))return false;
        grade.stageLut(stager_); // caller drained, same contract as ingress LUT
        return true;
    }
    if(!colorActive_||!rgb||size<2||size>64)return false;
    for(size_t i=0;i<size_t(size)*size*size*3;++i)if(!std::isfinite(rgb[i]))return false;
    if(!createColorResources())return false;
    auto texture=makeColorLut3D(context_.device(),size);
    if(!texture)return false;
    colorLutTex_=std::move(texture);
    colorLutSize_=size;
    colorLutUpload_.assign(rgb,rgb+std::size_t(size)*size*size*3);
    colorLutPending_=size;
    refreshColorTables();
    // Callers must have drained the queue: the descriptor is re-staged in place.
    D3D12_SHADER_RESOURCE_VIEW_DESC lutSrv{};
    lutSrv.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
    lutSrv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;
    lutSrv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    lutSrv.Texture3D.MipLevels=1;
    for(auto* pass:{&yuvPass_,&rgbPass_})if(pass->heap)stager_.stageSrv(colorLutTex_.Get(),&lutSrv,pass->heap.Get(),11);
    return true;
}

bool EnhanceGraph::createAdditionalColorResources(){
    additionalColorActiveCount_=0;
    for(unsigned i=0;i<desc_.additionalColorCount;++i){
        const auto& settings=desc_.additionalColors[i];
        if(!settings.enabled||desc_.nodeColor(i+1))continue;
        auto& instance=additionalColorInstances_[i];
        instance=std::make_unique<ColorGradeInstance>();
        if(!instance->initialize(context_.device(),ring_->slotCount()))return false;
        instance->refresh(settings);
        if(settings.hasLut()){
            // Ingress has already tone-mapped HDR -> SDR here. Validate against
            // the texture being graded, not the source's original transfer.
            // SDR -> RTX Video HDR also grades SDR before that later conversion.
            const bool mismatch=desc_.hdrWorking()?settings.lutInputSpace==engine::ColorSettings::kLutInputSrgb:settings.lutInputSpace==engine::ColorSettings::kLutInputPq;
            engine::ColorLutData lut;
            const engine::ColorLutStore store(runtime::userDataDirectory());
            if(mismatch||!store.resolve(settings.lutNameString(),lut)||!lut.valid()||!instance->setLut(context_.device(),lut.rgb.data(),unsigned(lut.size))){
                colorLutNotice_+=std::format(L" 调色实例 {} LUT 未加载：{}；其他调色继续。",i+2,mismatch?L"输入空间不匹配":L"资源不可用");
                veyra::log::warn("color-grade",std::format("instance={} lut rejected mismatch={} name={}",i+1,mismatch,utf8Of(settings.lutNameString())));
            }else{
                veyra::log::info("color-grade",std::format("instance={} independent LUT size={} name={}",i+1,lut.size,utf8Of(settings.lutNameString())));
            }
        }
        ++additionalColorActiveCount_;
    }
    if(additionalColorActiveCount_){
        for(auto& texture:colorScratch_){texture=makeTexture(context_.device(),srcW_,srcH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);if(!texture)return false;}
        if(!colorActive_){
            preGradeRgba_=makeTexture(context_.device(),srcW_,srcH_,DXGI_FORMAT_R32G32B32A32_FLOAT,true);
            if(!preGradeRgba_)return false;
        }
    }
    return true;
}

bool EnhanceGraph::createNodeColorResources(){
    using PassSlot=EnhanceGraphDesc::PassSlot;
    tailColorActiveCount_=preNrColorActiveCount_=preSrColorActiveCount_=interNrColorActiveCount_=sourcePostColorActiveCount_=0;
    preSrColorOutput_=preNrColorOutput_=sourcePostOutput_=nullptr;
    interNrColorOutputs_={};
    sourcePostPasses_.clear();preSrPasses_.clear();preNrPasses_.clear();tailPasses_.clear();
    for(auto& passes:interNrPasses_)passes.clear();
    using engine::EffectType;
    const auto appendPass=[&](SlotPass pass,PassSlot where,uint32_t target) {
        const auto parameter=pass.parameter;
        if(pass.type==EffectType::Color){
            const auto& settings=parameter?desc_.additionalColors[parameter-1]:desc_.color;
            auto& instance=nodeColorInstances_[parameter];
            instance=std::make_unique<ColorGradeInstance>();
            if(!instance->initialize(context_.device(),ring_->slotCount()))return false;
            instance->refresh(settings);
            if(settings.hasLut()){
                const bool mismatch=desc_.hdrWorking()?settings.lutInputSpace==engine::ColorSettings::kLutInputSrgb:settings.lutInputSpace==engine::ColorSettings::kLutInputPq;
                engine::ColorLutData lut;
                const engine::ColorLutStore store(runtime::userDataDirectory());
                if(mismatch||!store.resolve(settings.lutNameString(),lut)||!lut.valid()||!instance->setLut(context_.device(),lut.rgb.data(),unsigned(lut.size))){
                    colorLutNotice_+=std::format(L" 调色实例 {} LUT 未加载：{}；其他调色继续。",parameter+1,mismatch?L"输入空间不匹配":L"资源不可用");
                    veyra::log::warn("color-grade",std::format("node instance={} lut rejected mismatch={} name={}",parameter,mismatch,utf8Of(settings.lutNameString())));
                }
            }
            nodeColorOutputs_[parameter]=makeTexture(context_.device(),pass.width,pass.height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
            if(!nodeColorOutputs_[parameter])return false;
            pass.output=nodeColorOutputs_[parameter].Get();
            if(where==PassSlot::PreNr)++preNrColorActiveCount_;
            else if(where==PassSlot::PreSr)++preSrColorActiveCount_;
            else if(where==PassSlot::InterNr)++interNrColorActiveCount_;
            else if(where==PassSlot::SourcePost)++sourcePostColorActiveCount_;
            else ++tailColorActiveCount_;
        }else if(pass.type==EffectType::AntiAliasing&&parameter<antiAliasPasses_.size()){
            if(!createAntiAlias(parameter,pass.width,pass.height))return false;
            pass.output=antiAliasOutputs_[parameter].Get();
        }else if(pass.type==EffectType::Beauty&&parameter<beautyPasses_.size()){
            if(!createBeauty(parameter,pass.width,pass.height))return false;
            pass.output=beautyOutputs_[parameter].Get();
        }else if(pass.type==EffectType::VideoDenoise){
            if(!createVideoDenoise(pass.width,pass.height))return false;
            pass.output=videoDenoiseOutput_.Get();
        }else{
            veyra::log::error("graph",std::format("no executor for same-size {} step={}",engine::effectTypeName(pass.type),pass.step));
            return false;
        }
        if(where==PassSlot::SourcePost)sourcePostPasses_.push_back(pass);
        else if(where==PassSlot::PreNr)preNrPasses_.push_back(pass);
        else if(where==PassSlot::PreSr)preSrPasses_.push_back(pass);
        else if(where==PassSlot::InterNr&&target<interNrPasses_.size())interNrPasses_[target].push_back(pass);
        else tailPasses_.push_back(pass);
        return true;
    };
    if(desc_.fixedExecutionPlan){
        const auto& plan=*desc_.fixedExecutionPlan;
        for(uint32_t i=0;i<plan.stepCount;++i){
            uint32_t target=engine::kMaxNrInstances;
            const auto where=desc_.slotOfStep(i,&target);
            // Ingress uses the fused grade of the input converter.
            if(where==PassSlot::None||where==PassSlot::Ingress)continue;
            const auto& step=plan.steps[i];
            const auto extent=desc_.previewDisplayReduced&&where==PassSlot::SourcePost?Extent{srcW_,srcH_}:step.output;
            if(!appendPass({i,step.type,step.parameterIndex,nullptr,extent.width,extent.height,step.resourceIndex},
                           where,target))return false;
        }
    }else{
        // Padded still-image tiles have their own extent and use the source-size
        // list order without a compiled whole-image plan.
        const auto appendAtSource=[&](EffectType type,uint32_t parameter,PassSlot where) {
            return appendPass({engine::kMaxChainNodes,type,parameter,nullptr,srcW_,srcH_,parameter},where,engine::kMaxNrInstances);
        };
        if(desc_.videoDenoiseEnabled){
            if(!appendAtSource(EffectType::VideoDenoise,0,PassSlot::SourcePost))return false;
            if(desc_.color.enabled&&!appendAtSource(EffectType::Color,0,PassSlot::SourcePost))return false;
            for(uint32_t i=0;i<desc_.additionalColorCount;++i)
                if(desc_.additionalColors[i].enabled&&!appendAtSource(EffectType::Color,i+1,PassSlot::SourcePost))return false;
        }
        for(uint32_t i=0;i<desc_.antiAlias.size();++i)
            if(desc_.antiAlias[i].enabled&&!appendAtSource(EffectType::AntiAliasing,i,
                desc_.enableNr?PassSlot::Tail:PassSlot::SourcePost))return false;
    }
    if(!sourcePostPasses_.empty())sourcePostOutput_=sourcePostPasses_.back().output;
    if(!preNrPasses_.empty())preNrColorOutput_=preNrPasses_.back().output;
    if(!preSrPasses_.empty())preSrColorOutput_=preSrPasses_.back().output;
    for(size_t target=0;target<interNrPasses_.size();++target)
        if(!interNrPasses_[target].empty())interNrColorOutputs_[target]=interNrPasses_[target].back().output;
    return true;
}

bool EnhanceGraph::createVideoDenoise(uint32_t width,uint32_t height){
    auto* device=context_.device();
    videoDenoiseOutput_=makeTexture(device,width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    std::vector<uint8_t> shader;
    const bool ready=videoDenoiseOutput_&&videoDenoisePass_.loadShader("VideoDenoise.dxil",shader)&&
        videoDenoisePass_.create(device,shader,2,1,1);
    if(ready)veyra::log::info("video-denoise",std::format("bilateral mean {}x{} hdr={}",width,height,desc_.hdrWorking()));
    else veyra::log::error("video-denoise",std::format("could not create GPU pass {}x{}",width,height));
    return ready;
}

bool EnhanceGraph::createAntiAlias(uint32_t parameter,uint32_t width,uint32_t height){
    if(desc_.antiAlias[parameter].usesDlaa()){
        // DLAA: the output and constant zero motion / depth at this size; the DLSS
        // feature is created with the NGX features (initNgxFeatures).
        auto& d=dlaa_[parameter];d={};d.width=width;d.height=height;
        antiAliasOutputs_[parameter]=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        // DLSS is temporal and NVIDIA RTX only: a still image or another adapter
        // passes the picture through, and the status says why.
        const wchar_t* why=desc_.stillImage?L"图片不支持 DLAA":!context_.adapter().isNvidia?L"需要 NVIDIA RTX 显卡":
            (desc_.noFeatures||desc_.noNgx)?L"增强功能已关闭":nullptr;
        if(why){d.copy=true;antiAliasNotice_+=std::format(L"抗锯齿实例 {} DLAA 未运行（{}），画面原样通过。",parameter+1,why);}
        bool created=antiAliasOutputs_[parameter]!=nullptr;
        if(created&&!d.copy){
            d.zeroMotion=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16_FLOAT,false);
            d.depth=makeTexture(context_.device(),width,height,DXGI_FORMAT_R32_FLOAT,false);
            // NR reuse may replace nrFlow_ with motion spanning two source frames.
            // DLAA always consumes motion from this frame to its immediate predecessor.
            const bool sharedMotion=(width==nvofW_&&height==nvofH_)||
                (hasBaseFlow_&&width==workW_&&height==workH_);
            if(!sharedMotion)d.adaptedMotion=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16_FLOAT,true);
            created=d.zeroMotion&&d.depth&&(sharedMotion||d.adaptedMotion)&&
                (!desc_.hdrWorking()||createSignedHdrRestore(d.hdr,width,height));
        }
        veyra::log::info("anti-alias",std::format("instance={} DLAA extent={}x{} hdr={} mode={}{}",parameter,width,height,desc_.hdrWorking(),
            d.copy?"copy":"dlss",created?"":" (texture creation failed)"));
        return created;
    }
    auto& pass=antiAliasPasses_[parameter];
    pass=std::make_unique<AntiAliasPass>();
    antiAliasOutputs_[parameter]=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    const bool created=antiAliasOutputs_[parameter]&&pass->initialize(context_.device(),desc_.antiAlias[parameter],width,height);
    if(created)veyra::log::info("anti-alias",std::format("instance={} {} extent={}x{} hdr={}",parameter,pass->describe(),width,height,desc_.hdrWorking()));
    else veyra::log::error("anti-alias",std::format("instance={} {} extent={}x{}: creation failed",parameter,pass->describe(),width,height));
    return created;
}

bool EnhanceGraph::dlaaRequested() const {
    return std::any_of(dlaa_.begin(),dlaa_.end(),[](const DlaaInstance& d){return d.width&&!d.copy;});
}
bool EnhanceGraph::sourcePostAfterFlow() const {
    return std::any_of(sourcePostPasses_.begin(),sourcePostPasses_.end(),[this](const SlotPass& p){
        return p.type==engine::EffectType::AntiAliasing&&dlaa_[p.parameter].width&&!dlaa_[p.parameter].copy;});
}
uint64_t EnhanceGraph::dlaaEvaluateCount() const {
    uint64_t n=0;for(const auto& d:dlaa_)n+=d.evaluations;return n;
}
uint64_t EnhanceGraph::dlaaMotionEvaluateCount() const {
    uint64_t n=0;
    for(const auto& d:dlaa_)n+=d.evaluations-std::min(d.evaluations,d.motionless);
    return n;
}
bool EnhanceGraph::createSignedHdrRestore(SignedHdrRestore& restore,uint32_t width,uint32_t height){
    std::vector<uint8_t> shader;
    restore.raw=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    return restore.raw&&restore.pass.loadShader("DlaaHdrRestore.dxil",shader)&&
        restore.pass.create(context_.device(),shader,3,2,1);
}
void EnhanceGraph::bindSignedHdrRestore(SignedHdrRestore& restore,ID3D12Resource* input,ID3D12Resource* output){
    if(!restore.raw)return;
    stager_.stageSrv(input,nullptr,restore.pass.heap.Get(),0);
    stager_.stageSrv(restore.raw.Get(),nullptr,restore.pass.heap.Get(),1);
    makeUav(context_.device(),output,DXGI_FORMAT_R16G16B16A16_FLOAT,cpuHandleOf(restore.pass,2));
}
void EnhanceGraph::finishTemporalOutput(ID3D12GraphicsCommandList* list,SignedHdrRestore& restore,ID3D12Resource* output){
    if(restore.raw){
        tracker_.uavBarrier(list,restore.raw.Get());
        tracker_.transition(list,restore.raw.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float constants[8]{};
        restore.pass.bind(list,constants,gpuHandleOf(restore.pass,0).ptr,gpuHandleOf(restore.pass,2).ptr);
        const auto extent=output->GetDesc();
        list->Dispatch((UINT(extent.Width)+15)/16,(extent.Height+15)/16,1);
    }
    tracker_.uavBarrier(list,output);
    tracker_.transition(list,output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}
// One DLAA instance: DLSS at the instance's size, or a copy where it cannot run.
// Motion is this frame's flow field of the same size (the optical flow itself, or
// its adaptation to the work / NR size); without one the frame is evaluated with
// zero motion and a reset, so no earlier frame is blended in at a wrong place.
bool EnhanceGraph::dispatchDlaa(ID3D12GraphicsCommandList* list,const SlotPass& pass,bool reset){
    auto& d=dlaa_[pass.parameter];
    if(!d.input||!pass.output)return false;
    if(d.copy||!d.backend||!d.backend->created()){
        tracker_.transition(list,d.input,D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker_.transition(list,pass.output,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(pass.output,d.input);
        tracker_.transition(list,d.input,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,pass.output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        return true;
    }
    ID3D12Resource* motion=nullptr;const char* field="none";
    if(frameFlowValid_){
        if(flowTex_&&d.width==nvofW_&&d.height==nvofH_){motion=flowTex_.Get();field="optical flow";}
        else if(hasBaseFlow_&&d.width==workW_&&d.height==workH_){motion=baseFlow_.Get();field="work-size flow";}
        else if(d.adaptedMotion){motion=d.adaptedMotion.Get();field="DLAA-size flow";}
    }
    const bool motionValid=motion!=nullptr;
    if(!motionValid){motion=d.zeroMotion.Get();++d.motionless;}
    if(!d.motionLogged&&frameFlowValid_){
        d.motionLogged=true;
        veyra::log::info("anti-alias",std::format("instance={} DLAA motion={} extent={}x{} flow={}x{}",pass.parameter,field,d.width,d.height,nvofW_,nvofH_));
    }
    tracker_.transition(list,d.input,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker_.transition(list,motion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker_.transition(list,d.depth.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    auto* target=d.hdr.raw?d.hdr.raw.Get():pass.output;
    tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ngx::DlssSrBackend::EvalDesc ed{};
    ed.color=d.input;ed.output=target;ed.depth=d.depth.Get();ed.motionVectors=motion;
    ed.reset=reset||!motionValid;
    Status st=Status::Ok;
    if(!d.backend->evaluate(list,ngxParams_,ed,st)){
        failedBackend_=engine::FailedBackend::Dlaa;
        veyra::log::error("anti-alias",std::format("instance={} DLAA evaluate failed",pass.parameter));
        return false;
    }
    ++d.evaluations;
    finishTemporalOutput(list,d.hdr,pass.output);
    return true;
}

bool EnhanceGraph::createBeauty(uint32_t parameter,uint32_t width,uint32_t height){
    auto& pass=beautyPasses_[parameter];
    pass=std::make_unique<BeautyPass>();
    beautyOutputs_[parameter]=makeTexture(context_.device(),width,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    const bool created=beautyOutputs_[parameter]&&pass->initialize(context_.device(),desc_.beauty[parameter],width,height,srcW_,srcH_);
    if(created){
        beautyNodesActive_=true;
        veyra::log::info("beauty",std::format("instance={} {} extent={}x{} hdr={}",parameter,pass->describe(),width,height,desc_.hdrWorking()));
    }else veyra::log::error("beauty",std::format("instance={} extent={}x{}: creation failed",parameter,width,height));
    return created;
}


namespace {
// Pose proxies for the swap gate from one slot's mesh outlines (the same
// definition enroll.py uses with detector landmarks): yaw from the eye-line
// midpoint against the contour box, pitch from the lips against the eye line,
// both normalized by the contour size. (0, 0) without a usable mesh.
std::pair<float, float> swapPoseFromShapes(const std::vector<std::array<float, 2>>& shapes, size_t slot) {
    constexpr uint32_t kEntries = 128, kContourMin = 2, kContourMax = 3, kLips = 44, kLipsCount = 20,
                       kLeftEye = 64, kRightEye = 80, kEyeCount = 16;
    if (shapes.size() < (slot + 1) * kEntries) return {};
    const auto* s = &shapes[slot * kEntries];
    if (s[0][0] < 0.5f) return {};
    const float minX = s[kContourMin][0], minY = s[kContourMin][1], maxX = s[kContourMax][0], maxY = s[kContourMax][1];
    const float width = maxX - minX, height = maxY - minY;
    if (!(width > 1e-4f && height > 1e-4f)) return {};
    const auto centre = [&](uint32_t base, uint32_t count) {
        float x = 0, y = 0;
        for (uint32_t i = 0; i < count; ++i) { x += s[base + i][0]; y += s[base + i][1]; }
        return std::pair{x / float(count), y / float(count)};
    };
    const auto left = centre(kLeftEye, kEyeCount), right = centre(kRightEye, kEyeCount), lips = centre(kLips, kLipsCount);
    const float eyeX = (left.first + right.first) * 0.5f, eyeY = (left.second + right.second) * 0.5f;
    return {(eyeX - (minX + maxX) * 0.5f) / width, (lips.second - eyeY) / height};
}

float swapHalfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1fu;
    const uint32_t frac = h & 0x3ffu;
    uint32_t bits = sign;
    if (exp == 0) {
        if (frac == 0) return std::bit_cast<float>(bits);
        float value = float(frac) / 1024.0f * 6.103515625e-5f;   // 2^-24 subnormal step
        return sign ? -value : value;
    }
    if (exp == 31) {
        bits |= 0x7f800000u | (frac << 13);
        return std::bit_cast<float>(bits);
    }
    bits |= (exp + 112u) << 23 | (frac << 13);
    return std::bit_cast<float>(bits);
}

uint32_t swapAlignUp(uint32_t value, uint32_t alignment) { return (value + alignment - 1) / alignment * alignment; }
} // namespace

bool EnhanceGraph::ensureSwapPack()
{
    if (!swapAnyActive()) return false;
    const std::string name = desc_.beautyDetection.swapPackName();
    if (name.empty()) {
        if (swapPackLoaded_ != "__none__") {
            log::warn("beauty-swap", "a beauty node enables the face swap but no pack is selected (BeautyDetection.swapPack)");
            swapPackLoaded_ = "__none__";
        }
        return false;
    }
    if (swapPackLoaded_ == name) return swapArray_ != nullptr;
    swapPackLoaded_ = name;
    const auto directory = runtime::userDataDirectory() / "face-swap" / std::filesystem::path(name);
    beauty::FaceSwapPack pack;
    std::string error;
    if (!beauty::loadFaceSwapPack(directory, pack, error)) {
        log::error("beauty-swap", "pack '" + name + "' failed to load: " + error);
        if (beautyNotice_.empty()) beautyNotice_ = L"定点换脸：资源包加载失败，换脸未启用";
        return false;
    }
    const bool identityMode = pack.hasEmbeddings() && swapScorer_.ensure();
    if (pack.hasEmbeddings() && !identityMode) {
        log::warn("beauty-swap", "identity scoring unavailable (" + swapScorer_.error() + "); the swap falls back to the largest face");
    }
    // GAN swapper (optional): any entry with the conditioning the located
    // model needs (source embedding for inswapper, FFHQ source frame for
    // UniFace) can drive it; without the model the warp swap stays active.
    if (!swapperTried_) {
        swapperTried_ = true;
        const bool anySource = std::any_of(pack.entries.begin(), pack.entries.end(), [](const beauty::FaceSwapEntry& e) { return e.hasSourceEmbedding || e.hasSourceFfhq; });
        if (anySource && swapper_.ensure(context_.device())) {
            auto* device = context_.device();
            const uint32_t ganCrop = swapper_.cropSize();
            D3D12_RESOURCE_DESC gd{};
            gd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            gd.Width = gd.Height = ganCrop; gd.DepthOrArraySize = 1; gd.MipLevels = 1;
            gd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; gd.SampleDesc.Count = 1;
            gd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            D3D12_HEAP_PROPERTIES defaultHeap{};
            defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
            bool ok = SUCCEEDED(device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &gd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&swapGanTex_)));
            if (ok) {
                D3D12_HEAP_PROPERTIES uploadHeap{};
                uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
                D3D12_RESOURCE_DESC bd{};
                bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                bd.Width = UINT64(ganCrop * 4) * ganCrop; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
                bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                for (auto& up : swapGanUploads_)
                    ok = ok && SUCCEEDED(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&up)));
            }
            if (!ok) {
                log::warn("beauty-swap", "GAN swap texture allocation failed; using the warp swap");
                swapGanTex_.Reset();
                for (auto& up : swapGanUploads_) up.Reset();
                swapper_.shutdown();
            }
        } else if (anySource) {
            log::warn("beauty-swap", "GAN swap unavailable (" + swapper_.error() + "); using the warp swap");
        }
    }
    auto* device = context_.device();
    // Full mip chain: the warp minifies the crop on distant faces and LOD-0
    // sampling aliases badly there (jagged edges).
    uint32_t mipCount = 1;
    for (uint32_t s = pack.size; s > 1; s >>= 1) ++mipCount;
    swapMipCount_ = mipCount;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = td.Height = pack.size;
    td.DepthOrArraySize = UINT(pack.entries.size());
    td.MipLevels = UINT16(mipCount);
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    ComPtr<ID3D12Resource> array;
    D3D12_HEAP_PROPERTIES defaultHeap{};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&array)))) {
        log::error("beauty-swap", "pack texture allocation failed");
        return false;
    }
    const auto mipPitch = [](uint32_t mipW) { return swapAlignUp(mipW * 4, 256); };
    uint64_t uploadBytes = 0;
    for (uint32_t mip = 0, mw = pack.size; mip < mipCount; ++mip, mw = std::max(1u, mw >> 1))
        uploadBytes += uint64_t(mipPitch(mw)) * mw;
    uploadBytes *= pack.entries.size();
    D3D12_HEAP_PROPERTIES uploadHeap{};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = uploadBytes;
    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload;
    if (FAILED(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload)))) {
        log::error("beauty-swap", "pack upload buffer allocation failed");
        return false;
    }
    void* mapped = nullptr;
    D3D12_RANGE all{0, SIZE_T(bd.Width)};
    if (FAILED(upload->Map(0, &all, &mapped)) || !mapped) {
        log::error("beauty-swap", "pack upload buffer map failed");
        return false;
    }
    auto* dst = static_cast<uint8_t*>(mapped);
    for (size_t e = 0; e < pack.entries.size(); ++e) {
        std::vector<uint8_t> cur = pack.entries[e].sourceRgba;
        uint32_t cw = pack.size, ch = pack.size;
        uint8_t* at = dst + e * size_t(uploadBytes / pack.entries.size());
        for (uint32_t mip = 0; mip < mipCount; ++mip) {
            const uint32_t pitch = mipPitch(cw);
            for (uint32_t y = 0; y < ch; ++y)
                std::memcpy(at + y * pitch, cur.data() + y * size_t(cw) * 4, size_t(cw) * 4);
            at += size_t(pitch) * ch;
            if (mip + 1 >= mipCount) break;
            std::vector<uint8_t> next(size_t(cw / 2 ? cw / 2 : 1) * (ch / 2 ? ch / 2 : 1) * 4, 0);
            const uint32_t nw = std::max(1u, cw / 2), nh = std::max(1u, ch / 2);
            for (uint32_t y = 0; y < nh; ++y) {
                for (uint32_t x = 0; x < nw; ++x) {
                    uint32_t sum[4] = {};
                    for (uint32_t dy = 0; dy < 2; ++dy)
                        for (uint32_t dx = 0; dx < 2; ++dx) {
                            const uint32_t sx = std::min(2 * x + dx, cw - 1), sy = std::min(2 * y + dy, ch - 1);
                            const uint8_t* px = cur.data() + (size_t(sy) * cw + sx) * 4;
                            for (int c = 0; c < 4; ++c) sum[c] += px[c];
                        }
                    uint8_t* outPx = next.data() + (size_t(y) * nw + x) * 4;
                    for (int c = 0; c < 4; ++c) outPx[c] = uint8_t((sum[c] + 2) / 4);
                }
            }
            cur = std::move(next);
            cw = nw; ch = nh;
        }
    }
    D3D12_RANGE none{0, 0};
    upload->Unmap(0, &none);
    swapPack_ = std::move(pack);
    swapArray_ = array;
    swapUpload_ = upload;
    // Delaunay buffers (all entries concatenated; bases recorded per entry).
    swapTrisBuf_.Reset();
    swapPtsBuf_.Reset();
    swapEntryBases_.clear();
    {
        std::vector<std::array<float, 2>> points;
        std::vector<std::array<uint32_t, 4>> tris;
        for (const auto& entry : swapPack_.entries) {
            const uint32_t pointBase = uint32_t(points.size());
            const uint32_t triBase = uint32_t(tris.size());
            points.insert(points.end(), entry.points.begin(), entry.points.end());
            for (const auto& tri : entry.triangles) tris.push_back({tri[0], tri[1], tri[2], 0});
            swapEntryBases_.push_back({pointBase, triBase, uint32_t(entry.triangles.size())});
        }
        const auto makeStructured = [&](const void* data, size_t bytes, uint32_t stride, ComPtr<ID3D12Resource>& out) {
            if (!bytes) return true;
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC bd{};
            bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width = bytes;
            bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
            bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&out)))) return false;
            void* mapped = nullptr;
            D3D12_RANGE all{0, SIZE_T(bytes)};
            if (FAILED(out->Map(0, &all, &mapped)) || !mapped) { out.Reset(); return false; }
            std::memcpy(mapped, data, bytes);
            D3D12_RANGE none{0, 0};
            out->Unmap(0, &none);
            (void)stride;
            return true;
        };
        const bool buffersOk = makeStructured(points.data(), points.size() * sizeof(points[0]), 8, swapPtsBuf_) &&
                               makeStructured(tris.data(), tris.size() * sizeof(tris[0]), 16, swapTrisBuf_);
        if (!buffersOk) {
            log::warn("beauty-swap", "triangle buffer allocation failed; falling back to the affine warp");
            swapTrisBuf_.Reset();
            swapPtsBuf_.Reset();
            swapEntryBases_.clear();
        }
    }
    swapNeedsUpload_ = true;
    swapGate_.reset();
    swapIdentityCache_.clear();
    swapLiveMeanCache_.clear();swapLiveStatsCache_.clear();
    swapLockedSlot_ = -1; swapLockedId_ = 0; swapLockedEntry_ = -1; swapLockedFade_ = 0; swapLockedIdentity_ = -1;
    swapLastEvalPtsMs_ = -1e9;
    const char* identityModeName = identityMode ? "arcface" : "largest-face fallback";
    log::info("beauty-swap", "pack '" + name + "' ready: " + std::to_string(swapPack_.entries.size()) + " poses, " +
                              std::to_string(swapPack_.size) + "x" + std::to_string(swapPack_.size) +
                              ", identity=" + identityModeName);
    return true;
}

void EnhanceGraph::updateSwapGate(ID3D12GraphicsCommandList* list, ID3D12Resource* source, uint32_t srcW, uint32_t srcH, double ptsMs, int frameSlot)
{
    if (!swapArray_ || !faceTracker_ || !source) return;
    const auto* settings = swapSettings();
    if (!settings) { swapLockedSlot_ = -1; return; }
    if (swapNeedsUpload_) {
        tracker_.transition(list, swapArray_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
        uint64_t offset = 0;
        const uint32_t mipCount = std::max(1u, swapMipCount_);
        for (uint32_t e = 0; e < swapPack_.entries.size(); ++e) {
            for (uint32_t mip = 0, mw = swapPack_.size; mip < mipCount; ++mip, mw = std::max(1u, mw >> 1)) {
                const uint32_t pitch = swapAlignUp(mw * 4, 256);
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = swapArray_.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = e * mipCount + mip;
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = swapUpload_.Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint.Offset = offset;
                src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, mw, mw, 1, pitch};
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
                offset += uint64_t(pitch) * mw;
            }
        }
        tracker_.transition(list, swapArray_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        swapNeedsUpload_ = false;
        log::info("beauty-swap", "pack texture uploaded");
    }
    const bool evalDue = ptsMs - swapLastEvalPtsMs_ >= 500.0;
    std::vector<beauty::FaceSwapTrack> tracks;
    if (evalDue) {
        swapLastEvalPtsMs_ = ptsMs;
        // Score the identity ROIs queued at the previous evaluation (copied at
        // least 500 ms of media time ago; a stale score only delays a lock).
        for (auto& roi : swapRois_) {
            if (!roi.pending || !roi.readback) continue;
            roi.pending = false;
            void* mapped = nullptr;
            D3D12_RANGE range{0, SIZE_T(roi.rowPitch) * roi.height};
            if (FAILED(roi.readback->Map(0, &range, &mapped)) || !mapped) continue;
            const auto* base = static_cast<const uint8_t*>(mapped);
            const auto sample = [&](float x, float y, float rgb[3]) {
                const float fx = std::clamp(x, 0.0f, float(roi.width - 1)), fy = std::clamp(y, 0.0f, float(roi.height - 1));
                const int x0 = int(fx), y0 = int(fy);
                const int x1 = std::min(x0 + 1, int(roi.width - 1)), y1 = std::min(y0 + 1, int(roi.height - 1));
                const float tx = fx - float(x0), ty = fy - float(y0);
                const auto px = [&](int xx, int yy, int channel) {
                    const uint8_t* at = base + yy * roi.rowPitch + xx * roi.bytesPerPixel + channel * (roi.bytesPerPixel / 4);
                    if (roi.bytesPerPixel == 16) {
                        float v;
                        std::memcpy(&v, at, 4);
                        return v;
                    }
                    uint16_t hv;
                    std::memcpy(&hv, at, 2);
                    return swapHalfToFloat(hv);
                };
                for (int c = 0; c < 3; ++c) {
                    const float top = px(x0, y0, c) * (1 - tx) + px(x1, y0, c) * tx;
                    const float bottom = px(x0, y1, c) * (1 - tx) + px(x1, y1, c) * tx;
                    rgb[c] = top * (1 - ty) + bottom * ty;
                }
            };
            const float white = roi.hdr ? 80.0f / 203.0f : 1.0f;
            std::array<uint8_t, 112 * 112 * 3> rgb{};
            double liveSum[3] = {};
            double liveSrgbSum[3] = {}, liveSrgbSq[3] = {};
            uint32_t liveCount = 0;
            for (uint32_t vy = 0; vy < 112; ++vy) {
                for (uint32_t vx = 0; vx < 112; ++vx) {
                    const float px = roi.invM[0] * (float(vx) + 0.5f) + roi.invM[1] * (float(vy) + 0.5f) + roi.invM[4];
                    const float py = roi.invM[2] * (float(vx) + 0.5f) + roi.invM[3] * (float(vy) + 0.5f) + roi.invM[5];
                    float lin[3];
                    sample(px - float(roi.left), py - float(roi.top), lin);
                    {
                        const float ex = (float(vx) + 0.5f - 56.0f) / (0.36f * 112.0f);
                        const float ey = (float(vy) + 0.5f - 56.0f) / (0.38f * 112.0f);
                        if (ex * ex + ey * ey <= 1.0f) {
                            for (int c = 0; c < 3; ++c) liveSum[c] += double(lin[c] * white);
                            ++liveCount;
                        }
                    }
                    for (int c = 0; c < 3; ++c) {
                        const float disp = std::clamp(lin[c] * white, 0.0f, 1.0f);
                        const float srgb = disp <= 0.0031308f ? disp * 12.92f : 1.055f * std::pow(disp, 1.0f / 2.4f) - 0.055f;
                        rgb[(vy * 112 + vx) * 3 + c] = uint8_t(std::lround(std::clamp(srgb, 0.0f, 1.0f) * 255.0f));
                        const float ex = (float(vx) + 0.5f - 56.0f) / (0.36f * 112.0f);
                        const float ey = (float(vy) + 0.5f - 56.0f) / (0.38f * 112.0f);
                        if (ex * ex + ey * ey <= 1.0f) {
                            liveSrgbSum[c] += double(srgb);
                            liveSrgbSq[c] += double(srgb) * double(srgb);
                        }
                    }
                }
            }
            D3D12_RANGE none{0, 0};
            roi.readback->Unmap(0, &none);
            if (liveCount > 0) {
                swapLiveMeanCache_[roi.trackId] = {float(liveSum[0] / liveCount), float(liveSum[1] / liveCount), float(liveSum[2] / liveCount)};
                SwapLiveStats stats;
                for (int c = 0; c < 3; ++c) {
                    const double mean = liveSrgbSum[c] / liveCount;
                    const double var = std::max(0.0, liveSrgbSq[c] / liveCount - mean * mean);
                    stats.mean[size_t(c)] = float(mean);
                    stats.stddev[size_t(c)] = float(std::sqrt(var));
                }
                swapLiveStatsCache_[roi.trackId] = stats;
            }
            std::array<float, 512> embedding{};
            if (swapScorer_.embed(rgb.data(), embedding)) {
                float best = -1.0f;
                for (const auto& entry : swapPack_.entries)
                    if (entry.hasEmbedding) best = std::max(best, beauty::faceSwapCosine(embedding, entry.embedding));
                if (best >= 0.0f) {
                    swapIdentityCache_[roi.trackId] = best;
                    log::info("beauty-swap", "identity scored: track=" + std::to_string(roi.trackId) +
                        " cosine=" + std::to_string(best));
                }
            } else {
                static bool embedFailureLogged = false;
                if (!embedFailureLogged) {
                    embedFailureLogged = true;
                    log::warn("beauty-swap", "identity embedding failed: " + swapScorer_.error());
                }
            }
        }
        const auto& snaps = faceTracker_->tracks();
        tracks.reserve(snaps.size());
        for (size_t i = 0; i < snaps.size(); ++i) {
            const auto& s = snaps[i];
            beauty::FaceSwapTrack track;
            track.id = s.id; track.cx = s.cx; track.cy = s.cy; track.hw = s.hw; track.hh = s.hh;
            track.score = s.score; track.presence = s.presence;
            const auto pose = swapPoseFromShapes(faceTracker_->shapesSnapshot(), i);
            track.yaw = pose.first; track.pitch = pose.second;
            if (const auto it = swapIdentityCache_.find(s.id); it != swapIdentityCache_.end()) {
                track.identityKnown = true;
                track.identity = it->second;
            }
            tracks.push_back(track);
        }
        const bool identityMode = swapPack_.hasEmbeddings() && swapScorer_.ready();
        swapGate_.configure(settings->swapMatch, identityMode);
        const uint32_t lockedBefore = swapLockedId_;
        const auto decision = swapGate_.update(tracks, beautyMinConfidence());
        if (decision.slot >= 0 && lockedBefore == 0) {
            log::info("beauty-swap", "target locked: id=" + std::to_string(decision.id) +
                " identity=" + std::to_string(decision.identity));
        }
        if (decision.slot >= 0) {
            swapLockedId_ = decision.id;
            swapLockedIdentity_ = decision.identity;
        } else if (!swapGate_.locked()) {
            swapLockedId_ = 0;
            swapLockedIdentity_ = -1.0f;
        }
        if (identityMode) {
            // Queue identity crops for eligible tracks without a score yet
            // (at most two in flight, largest first).
            std::vector<int> order;
            for (int i = 0; i < int(tracks.size()); ++i) {
                const auto& t = tracks[size_t(i)];
                if (t.identityKnown || t.presence < 0.8f || std::fabs(t.yaw) > 0.45f || std::fabs(t.pitch) > 0.45f) continue;
                bool pending = false;
                for (const auto& roi : swapRois_) if (roi.pending && roi.trackId == t.id) pending = true;
                if (!pending) order.push_back(i);
            }
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                return tracks[size_t(a)].hw * tracks[size_t(a)].hh > tracks[size_t(b)].hw * tracks[size_t(b)].hh;
            });
            const uint32_t bpp = source->GetDesc().Format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : 8;
            int queued = 0;
            for (const int index : order) {
                if (queued >= 2) break;
                auto& roi = swapRois_[size_t(swapRoiNext_)];
                swapRoiNext_ ^= 1;
                if (roi.pending) continue;
                const auto& s = snaps[size_t(index)];
                // Template alignment: similarity fit live5 -> ArcFace 112 template,
                // inverted for sampling (crop px -> frame px).
                const auto& lmAll = faceTracker_->landmarksSnapshot();
                if (lmAll.size() < (size_t(index) + 1) * 468) continue;
                const std::vector<std::array<float, 2>> lmFace(lmAll.begin() + size_t(index) * 468,
                                                               lmAll.begin() + (size_t(index) + 1) * 468);
                std::array<std::array<float, 2>, 5> live5{};
                if (!beauty::faceSwapLiveFive(lmFace, float(srcW), float(srcH), live5)) continue;
                const auto tpl = beauty::faceSwapTemplate(112.0f);
                const std::vector<std::array<float, 2>> dst5(tpl.begin(), tpl.end());
                const std::vector<std::array<float, 2>> live5v(live5.begin(), live5.end());
                std::array<float, 6> fwd{};
                if (!beauty::faceSwapFitSimilarity(live5v, dst5, fwd)) continue;
                const float det = fwd[0] * fwd[3] - fwd[1] * fwd[2];
                if (std::fabs(det) < 1e-12f) continue;
                const float i00 = fwd[3] / det, i01 = -fwd[1] / det, i10 = -fwd[2] / det, i11 = fwd[0] / det;
                float sidePx = std::max(2.0f * s.hw * float(srcW), 2.0f * s.hh * float(srcH)) * beauty::kFaceSwapCropScale;
                sidePx = std::min(sidePx * 1.25f, 640.0f);
                const float centreX = s.cx * float(srcW), centreY = s.cy * float(srcH);
                const int32_t left = std::clamp(int32_t(std::lround(centreX - sidePx * 0.5f)), 0, int32_t(srcW) - 1);
                const int32_t top = std::clamp(int32_t(std::lround(centreY - sidePx * 0.5f)), 0, int32_t(srcH) - 1);
                const uint32_t width = std::min(uint32_t(sidePx), srcW - uint32_t(left));
                const uint32_t height = std::min(uint32_t(sidePx), srcH - uint32_t(top));
                if (!width || !height) continue;
                const uint32_t rowPitch = swapAlignUp(width * bpp, 256);
                if (!roi.readback) {
                    D3D12_HEAP_PROPERTIES hp{};
                    hp.Type = D3D12_HEAP_TYPE_READBACK;
                    D3D12_RESOURCE_DESC bd{};
                    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                    bd.Width = UINT64(640) * swapAlignUp(640 * 16, 256);
                    bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
                    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    if (FAILED(context_.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&roi.readback)))) continue;
                }
                D3D12_TEXTURE_COPY_LOCATION dst{};
                dst.pResource = roi.readback.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint.Offset = 0;
                dst.PlacedFootprint.Footprint = {source->GetDesc().Format, width, height, 1, rowPitch};
                D3D12_TEXTURE_COPY_LOCATION src{};
                src.pResource = source;
                src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                src.SubresourceIndex = 0;
                D3D12_BOX box{uint32_t(left), uint32_t(top), 0, uint32_t(left) + width, uint32_t(top) + height, 1};
                tracker_.transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
                tracker_.transition(list, source, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                roi.left = uint32_t(left); roi.top = uint32_t(top); roi.width = width; roi.height = height;
                roi.rowPitch = rowPitch; roi.bytesPerPixel = bpp; roi.trackId = s.id;
                roi.invM = {i00, i01, i10, i11, -(i00 * fwd[4] + i01 * fwd[5]), -(i10 * fwd[4] + i11 * fwd[5])};
                roi.hdr = desc_.hdrWorking();
                roi.pending = true;
                ++queued;
            }
        }
    }
    // Per-frame target refresh from the latest collected snapshot (slot order
    // is the buffer order the passes read).
    swapLockedSlot_ = -1;
    if (swapLockedId_ && faceTracker_) {
        const auto& snaps = faceTracker_->tracks();
        for (size_t i = 0; i < snaps.size(); ++i) {
            if (snaps[i].id != swapLockedId_) continue;
            swapLockedSlot_ = int(i);
            const auto pose = swapPoseFromShapes(faceTracker_->shapesSnapshot(), i);
            float distance = 0;
            swapLockedEntry_ = beauty::pickFaceSwapEntry(swapPack_, pose.first, pose.second, distance);
            swapLockedFade_ = beauty::faceSwapPoseFade(distance, settings->swapMaxPose);
            break;
        }
    }
    // ---- GAN swap (inswapper): consume the ring-slot crop from a full ring
    // cycle ago (fence-safe by the ring argument), queue this frame's crop,
    // upload the newest worker result. Inference runs on the FaceSwapper
    // worker thread, never on the engine thread.
    if (swapper_.ready() && swapGanTex_) {
        const uint32_t ganCrop = swapper_.cropSize();
        std::array<uint8_t, beauty::FaceSwapper::kMaxCrop * beauty::FaceSwapper::kMaxCrop * 4> rgba;
        uint64_t seq = 0;
        bool haveOut = false;
        while (swapper_.poll(rgba, seq)) haveOut = true;
        if (haveOut && seq > swapGanSeqApplied_) {
            swapGanSeqApplied_ = seq;
            auto& up = swapGanUploads_[size_t(swapGanUploadNext_)];
            void* mapped = nullptr;
            D3D12_RANGE none{0, 0};
            if (SUCCEEDED(up->Map(0, &none, &mapped)) && mapped) {
                std::memcpy(mapped, rgba.data(), size_t(ganCrop) * ganCrop * 4);
                up->Unmap(0, &none);
                swapGanUploadDirty_ = swapGanUploadNext_;
            }
            swapGanUploadNext_ = (swapGanUploadNext_ + 1) % 3;
            swapGanActive_ = true;
        }
        auto& gr = swapGanRois_[size_t(frameSlot < 0 ? 0 : frameSlot % 4)];
        if (gr.roi.pending) {
            gr.roi.pending = false;
            if ((gr.hasEmbedding || gr.hasSourceFrame) && gr.roi.readback) {
                void* mapped = nullptr;
                D3D12_RANGE range{0, SIZE_T(gr.roi.rowPitch) * gr.roi.height};
                if (SUCCEEDED(gr.roi.readback->Map(0, &range, &mapped)) && mapped) {
                    const auto* base = static_cast<const uint8_t*>(mapped);
                    const auto& roi = gr.roi;
                    const float white = roi.hdr ? 80.0f / 203.0f : 1.0f;
                    std::array<uint8_t, beauty::FaceSwapper::kMaxCrop * beauty::FaceSwapper::kMaxCrop * 3> rgb{};
                    for (uint32_t vy = 0; vy < ganCrop; ++vy) {
                        for (uint32_t vx = 0; vx < ganCrop; ++vx) {
                            const float px = roi.invM[0] * (float(vx) + 0.5f) + roi.invM[1] * (float(vy) + 0.5f) + roi.invM[4];
                            const float py = roi.invM[2] * (float(vx) + 0.5f) + roi.invM[3] * (float(vy) + 0.5f) + roi.invM[5];
                            float lin[3];
                            {
                                const float fx = std::clamp(px - float(roi.left), 0.0f, float(roi.width - 1));
                                const float fy = std::clamp(py - float(roi.top), 0.0f, float(roi.height - 1));
                                const int x0 = int(fx), y0 = int(fy);
                                const int x1 = std::min(x0 + 1, int(roi.width - 1)), y1 = std::min(y0 + 1, int(roi.height - 1));
                                const float tx = fx - float(x0), ty = fy - float(y0);
                                const auto pxAt = [&](int xx, int yy, int channel) {
                                    const uint8_t* at = base + yy * roi.rowPitch + xx * roi.bytesPerPixel + channel * (roi.bytesPerPixel / 4);
                                    if (roi.bytesPerPixel == 16) {
                                        float v;
                                        std::memcpy(&v, at, 4);
                                        return v;
                                    }
                                    uint16_t hv;
                                    std::memcpy(&hv, at, 2);
                                    return swapHalfToFloat(hv);
                                };
                                for (int c = 0; c < 3; ++c) {
                                    const float top = pxAt(x0, y0, c) * (1 - tx) + pxAt(x1, y0, c) * tx;
                                    const float bottom = pxAt(x0, y1, c) * (1 - tx) + pxAt(x1, y1, c) * tx;
                                    lin[c] = top * (1 - ty) + bottom * ty;
                                }
                            }
                            for (int c = 0; c < 3; ++c) {
                                const float disp = std::clamp(lin[c] * white, 0.0f, 1.0f);
                                const float srgb = disp <= 0.0031308f ? disp * 12.92f : 1.055f * std::pow(disp, 1.0f / 2.4f) - 0.055f;
                                rgb[(vy * ganCrop + vx) * 3 + c] = uint8_t(std::lround(std::clamp(srgb, 0.0f, 1.0f) * 255.0f));
                            }
                        }
                    }
                    D3D12_RANGE none{0, 0};
                    gr.roi.readback->Unmap(0, &none);
                    swapper_.submit(rgb, gr.sourceEmbedding, gr.sourceFrame, gr.hasSourceFrame, gr.liveMean, gr.liveStd, gr.hasLiveStats, ++swapGanSeqSubmitted_);
                }
            }
        }
        // Queue this frame's template crop for the locked face into the same
        // ring slot (consumed a full cycle later, before the next overwrite).
        if (swapLockedSlot_ >= 0 && swapLockedEntry_ >= 0 && size_t(swapLockedEntry_) < swapPack_.entries.size()) {
            const auto& entry = swapPack_.entries[size_t(swapLockedEntry_)];
            const auto& snaps = faceTracker_->tracks();
            const bool uniface = swapper_.kind() == beauty::FaceSwapperKind::Uniface;
            const bool entryOk = uniface ? entry.hasSourceFfhq : entry.hasSourceEmbedding;
            if (entryOk && size_t(swapLockedSlot_) < snaps.size()) {
                const auto& s = snaps[size_t(swapLockedSlot_)];
                const auto& lmAll = faceTracker_->landmarksSnapshot();
                if (lmAll.size() >= (size_t(swapLockedSlot_) + 1) * 468) {
                    const std::vector<std::array<float, 2>> lmFace(lmAll.begin() + size_t(swapLockedSlot_) * 468,
                                                                   lmAll.begin() + (size_t(swapLockedSlot_) + 1) * 468);
                    std::array<std::array<float, 2>, 5> live5{};
                    if (beauty::faceSwapLiveFive(lmFace, float(srcW), float(srcH), live5)) {
                        const auto tpl = uniface ? beauty::faceSwapFfhqTemplate(float(ganCrop)) : beauty::faceSwapTemplate(128.0f);
                        const std::vector<std::array<float, 2>> dst5(tpl.begin(), tpl.end());
                        const std::vector<std::array<float, 2>> live5v(live5.begin(), live5.end());
                        std::array<float, 6> fwd{};
                        if (beauty::faceSwapFitSimilarity(live5v, dst5, fwd)) {
                            const float det = fwd[0] * fwd[3] - fwd[1] * fwd[2];
                            if (std::fabs(det) >= 1e-12f) {
                                const float i00 = fwd[3] / det, i01 = -fwd[1] / det, i10 = -fwd[2] / det, i11 = fwd[0] / det;
                                float sidePx = std::max(2.0f * s.hw * float(srcW), 2.0f * s.hh * float(srcH)) * beauty::kFaceSwapCropScale;
                                sidePx = std::min(sidePx * 1.25f, 640.0f);
                                const float centreX = s.cx * float(srcW), centreY = s.cy * float(srcH);
                                const int32_t left = std::clamp(int32_t(std::lround(centreX - sidePx * 0.5f)), 0, int32_t(srcW) - 1);
                                const int32_t top = std::clamp(int32_t(std::lround(centreY - sidePx * 0.5f)), 0, int32_t(srcH) - 1);
                                const uint32_t width = std::min(uint32_t(sidePx), srcW - uint32_t(left));
                                const uint32_t height = std::min(uint32_t(sidePx), srcH - uint32_t(top));
                                if (width && height) {
                                    const uint32_t bpp = source->GetDesc().Format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : 8;
                                    const uint32_t rowPitch = swapAlignUp(width * bpp, 256);
                                    auto& roi = gr.roi;
                                    bool allocOk = roi.readback != nullptr;
                                    if (!allocOk) {
                                        D3D12_HEAP_PROPERTIES hp{};
                                        hp.Type = D3D12_HEAP_TYPE_READBACK;
                                        D3D12_RESOURCE_DESC bd{};
                                        bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
                                        bd.Width = UINT64(640) * swapAlignUp(640 * 16, 256);
                                        bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1;
                                        bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                                        allocOk = SUCCEEDED(context_.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&roi.readback)));
                                    }
                                    if (allocOk) {
                                        D3D12_TEXTURE_COPY_LOCATION dst{};
                                        dst.pResource = roi.readback.Get();
                                        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                                        dst.PlacedFootprint.Offset = 0;
                                        dst.PlacedFootprint.Footprint = {source->GetDesc().Format, width, height, 1, rowPitch};
                                        D3D12_TEXTURE_COPY_LOCATION src{};
                                        src.pResource = source;
                                        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                                        src.SubresourceIndex = 0;
                                        D3D12_BOX box{uint32_t(left), uint32_t(top), 0, uint32_t(left) + width, uint32_t(top) + height, 1};
                                        tracker_.transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE);
                                        list->CopyTextureRegion(&dst, 0, 0, 0, &src, &box);
                                        tracker_.transition(list, source, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                                        roi.left = uint32_t(left); roi.top = uint32_t(top); roi.width = width; roi.height = height;
                                        roi.rowPitch = rowPitch; roi.bytesPerPixel = bpp; roi.trackId = s.id;
                                        roi.invM = {i00, i01, i10, i11, -(i00 * fwd[4] + i01 * fwd[5]), -(i10 * fwd[4] + i11 * fwd[5])};
                                        roi.hdr = desc_.hdrWorking();
                                        roi.pending = true;
                                        gr.sourceEmbedding = entry.sourceEmbedding;
                                        gr.hasEmbedding = entry.hasSourceEmbedding;
                                        gr.hasSourceFrame = false;
                                        gr.hasLiveStats = false;
                                        if (const auto it = swapLiveStatsCache_.find(s.id); it != swapLiveStatsCache_.end()) {
                                            gr.liveMean = it->second.mean;
                                            gr.liveStd = it->second.stddev;
                                            gr.hasLiveStats = true;
                                        }
                                        if (uniface && entry.hasSourceFfhq) {
                                            for (size_t i = 0; i < size_t(256) * 256; ++i) {
                                                gr.sourceFrame[i * 3 + 0] = entry.sourceFfhqRgba[i * 4 + 0];
                                                gr.sourceFrame[i * 3 + 1] = entry.sourceFfhqRgba[i * 4 + 1];
                                                gr.sourceFrame[i * 3 + 2] = entry.sourceFfhqRgba[i * 4 + 2];
                                            }
                                            gr.hasSourceFrame = true;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if (swapGanUploadDirty_ >= 0) {
            tracker_.transition(list, swapGanTex_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = swapGanTex_.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = 0;
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = swapGanUploads_[size_t(swapGanUploadDirty_)].Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = 0;
            src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, ganCrop, ganCrop, 1, ganCrop * 4};
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            tracker_.transition(list, swapGanTex_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            swapGanUploadDirty_ = -1;
        }
    }
}

void EnhanceGraph::applySwapTarget(BeautyPass& pass)
{
    if (swapLockedSlot_ < 0 || swapLockedEntry_ < 0 || !swapArray_ || !faceTracker_) {
        pass.setSwapTarget(-1, 0, {}, 0.0f);
        pass.setSwapGan(false);
        return;
    }
    const auto& snaps = faceTracker_->tracks();
    if (size_t(swapLockedSlot_) >= snaps.size()) {
        pass.setSwapTarget(-1, 0, {}, 0.0f);
        pass.setSwapGan(false);
        return;
    }
    const auto& t = snaps[size_t(swapLockedSlot_)];
    // Landmark-fitted warp when the mesh outlines are available (eyes + mouth
    // aligned exactly); the box affine otherwise. The mesh outline blocks are
    // named by subject side (64 = subject-left = image-right eye, 80 =
    // subject-right = image-left eye), matching the enrollment landmarks
    // (image-left eye first).
    std::array<float, 6> affine = beauty::faceSwapAffine(t.cx, t.cy, t.hw, t.hh, t.cosRoll, t.sinRoll,
                                                          float(pass.width()), float(pass.height()));
    const beauty::FaceSwapEntry* entry = swapLockedEntry_ >= 0 && size_t(swapLockedEntry_) < swapPack_.entries.size()
        ? &swapPack_.entries[size_t(swapLockedEntry_)] : nullptr;
    // GAN swap: when a fresh GAN result is in the texture, the affine
    // maps node pixels into the crop's UV space (template fit / crop size) and
    // the shader samples the GAN texture instead of the enrolled crop.
    bool ganMode = false;
    const bool uniface = swapper_.kind() == beauty::FaceSwapperKind::Uniface;
    if (swapper_.ready() && swapGanActive_ && entry && (uniface ? entry->hasSourceFfhq : entry->hasSourceEmbedding)) {
        const auto& lmAll = faceTracker_->landmarksSnapshot();
        if (lmAll.size() >= (size_t(swapLockedSlot_) + 1) * 468) {
            const std::vector<std::array<float, 2>> lmFace(lmAll.begin() + size_t(swapLockedSlot_) * 468,
                                                           lmAll.begin() + (size_t(swapLockedSlot_) + 1) * 468);
            std::array<std::array<float, 2>, 5> live5{};
            const float w = float(pass.width()), h = float(pass.height());
            if (beauty::faceSwapLiveFive(lmFace, w, h, live5)) {
                const float ganCrop = float(swapper_.cropSize());
                const auto tpl = uniface ? beauty::faceSwapFfhqTemplate(ganCrop) : beauty::faceSwapTemplate(128.0f);
                const std::vector<std::array<float, 2>> dst5(tpl.begin(), tpl.end());
                const std::vector<std::array<float, 2>> live5v(live5.begin(), live5.end());
                std::array<float, 6> fwd{};
                if (beauty::faceSwapFitSimilarity(live5v, dst5, fwd)) {
                    affine = fwd;
                    for (float& v : affine) v /= ganCrop;
                    ganMode = true;
                }
            }
        }
    }
    if (!ganMode && entry && entry->hasLandmarks && entry->points.size() == 468) {
        const auto& outlines = faceTracker_->shapesSnapshot();
        const size_t base = size_t(swapLockedSlot_) * 128;
        if (outlines.size() >= base + 128 && outlines[base][0] >= 0.5f) {
            const float w = float(pass.width()), h = float(pass.height());
            // Least-squares fit over the feature points only (lips/eyes/brows,
            // outline entries 36..107): robust to per-point detector noise and
            // centroid bias, unlike an exact 3-point fit, and not pulled by the
            // contour, where the two detectors disagree systematically.
            std::vector<std::array<float, 2>> livePx, srcUv;
            livePx.reserve(72);
            srcUv.reserve(72);
            for (uint32_t i = 36; i < 108; ++i) {
                const auto& lp = outlines[base + 8 + i];
                livePx.push_back({lp[0] * w, lp[1] * h});
                srcUv.push_back(entry->points[beauty::kFaceSwapOutline[i]]);
            }
            std::array<float, 6> fitted{};
            if (beauty::faceSwapFitAffine(livePx, srcUv, fitted)) {
                affine = fitted;
            } else {
                const auto centre = [&](uint32_t offset, uint32_t count) {
                    double x = 0, y = 0;
                    for (uint32_t i = 0; i < count; ++i) { x += outlines[base + offset + i][0]; y += outlines[base + offset + i][1]; }
                    return std::pair{x / count, y / count};
                };
                const auto liveLeft = centre(80, 16), liveRight = centre(64, 16), liveMouth = centre(44, 20);
                const auto& lm = entry->sourceLandmarks;
                const std::array<std::array<float, 2>, 3> live3{{
                    {float(liveLeft.first * w), float(liveLeft.second * h)},
                    {float(liveRight.first * w), float(liveRight.second * h)},
                    {float(liveMouth.first * w), float(liveMouth.second * h)},
                }};
                const std::array<std::array<float, 2>, 3> src3{{
                    {lm[0], lm[1]},
                    {lm[2], lm[3]},
                    {(lm[6] + lm[8]) * 0.5f, (lm[7] + lm[9]) * 0.5f},
                }};
                if (beauty::faceSwapLandmarkAffine(live3, src3, fitted)) {
                    affine = fitted;
                } else if (beauty::faceSwapSimilarityAffine(live3[0], live3[1], src3[0], src3[1], fitted)) {
                    affine = fitted;
                }
            }
        }
    }
    // Per-channel gain: live face mean (from the identity ROI) over the enrolled
    // source crop mean, so the swapped face sits in the scene's light.
    std::array<float, 3> gain{1.0f, 1.0f, 1.0f};
    if (!ganMode && swapLockedEntry_ >= 0 && size_t(swapLockedEntry_) < swapPack_.entries.size()) {
        if (const auto it = swapLiveMeanCache_.find(swapLockedId_); it != swapLiveMeanCache_.end()) {
            const auto& sourceMean = swapPack_.entries[size_t(swapLockedEntry_)].sourceMeanLinear;
            for (int c = 0; c < 3; ++c) {
                if (sourceMean[size_t(c)] > 1e-4f) {
                    gain[size_t(c)] = std::clamp(it->second[size_t(c)] / sourceMean[size_t(c)], 0.3f, 4.0f);
                }
            }
        }
    }
    pass.setSwapTarget(swapLockedSlot_, swapLockedEntry_, affine, swapLockedFade_, gain,
                       entry && entry->hasLandmarks ? beauty::faceSwapEllipse(entry->sourceLandmarks)
                                                    : std::array<float, 4>{0.5f, 0.5f, 10.0f, 10.0f});
    pass.setSwapGan(ganMode);
    // The triangle warp stays off: live points come from the mesh network while
    // enrollment used the MediaPipe tasks landmarker, and the per-point
    // differences between the two smear dense triangulations (measured on the
    // GPU swap case). The centroid-fitted affine below is robust to that.
    // Revisit if the live points ever come from the same detector family.
    pass.setSwapTriangles(0, 0, 0);
}

// Shared by every beauty node: the tracker (the detector loads once per graph and
// costs a few milliseconds), the faces buffer and the original's texture.
bool EnhanceGraph::createBeautyShared(){
    beautyNotice_.clear();beautyOriginalSource_=nullptr;
    if(!beautyNodesActive_)return true;
    if(colorActive_){
        beautyOriginal_=makeTexture(context_.device(),srcW_,srcH_,DXGI_FORMAT_R16G16B16A16_FLOAT,false);
        if(!beautyOriginal_)return false;
        beautyOriginalSource_=beautyOriginal_.Get();
    }else beautyOriginalSource_=preGradeRgba_?preGradeRgba_.Get():srcRgba_.Get();
    const auto model=desc_.beautyModelPath.empty()?beauty::locateFaceModel():std::filesystem::path(desc_.beautyModelPath);
    faceTracker_=std::make_unique<beauty::FaceTracker>();
    std::string error;
    if(!faceTracker_->initialize(context_.device(),model,ring_->slotCount(),error)){
        veyra::log::error("beauty-detect",std::format("face detector unavailable ({}); beauty nodes see no faces",error));
        faceTracker_.reset();
        if(desc_.beautyRequireDetector)return false;
        beautyNotice_=model.empty()?L"美颜：人脸模型文件缺失，人脸原画保护与人脸区域美颜暂不生效"
                                   :L"美颜：人脸识别初始化失败，人脸原画保护与人脸区域美颜暂不生效";
    }else{
        faceTracker_->configure(desc_.beautyDetection,beautyMinConfidence());
        if(!faceTracker_->meshReady())beautyNotice_=L"美颜：人脸网格模型缺失，人脸区域按椭圆近似，五官不单独排除";
        if(swapAnyActive()){
            faceTracker_->setSwapReadback(true);
            if(!ensureSwapPack())faceTracker_->setSwapReadback(false);
        }
    }
    if(!faceTracker_){
        // Zeroed stand-ins: no faces, no outlines.
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=beauty::FaceTracker::kFaceEntries*64;
        bd.Height=1;bd.DepthOrArraySize=1;bd.MipLevels=1;bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(FAILED(context_.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&beautyFacesFallback_))))return false;
        bd.Width=beauty::FaceMeshGpu::kShapeBytes;
        if(FAILED(context_.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&beautyShapesFallback_))))return false;
    }
    veyra::log::info("beauty",std::format("shared: original={} detector={} mesh={} quality={} faces<={} stability={:.2f}",
        colorActive_?"ungraded copy":preGradeRgba_?"pre-grade input":"converted input",faceTracker_?"ready":"unavailable",
        faceTracker_&&faceTracker_->meshReady()?"ready":"unavailable",
        int(desc_.beautyDetection.quality),int(desc_.beautyDetection.maxFaces),desc_.beautyDetection.stability));
    return true;
}

void EnhanceGraph::bindSlotPassInput(const SlotPass& pass,ID3D12Resource* input){
    if(pass.type==engine::EffectType::Color)nodeColorInstances_[pass.parameter]->createViews(context_.device(),stager_,input,pass.output);
    else if(pass.type==engine::EffectType::AntiAliasing){
        auto& d=dlaa_[pass.parameter];
        if(d.width){
            d.input=input; // NGX takes resources; only the HDR restore needs views
            bindSignedHdrRestore(d.hdr,input,pass.output);
        }
        else antiAliasPasses_[pass.parameter]->createViews(context_.device(),stager_,input,pass.output);
    }
    else if(pass.type==engine::EffectType::Beauty)
        beautyPasses_[pass.parameter]->createViews(context_.device(),stager_,input,pass.output,beautyOriginalSource_,beautyFaces(),beautyShapes(),swapArray_.Get(),swapTrisBuf_.Get(),swapPtsBuf_.Get(),faceTracker_?faceTracker_->landmarks():nullptr,swapGanTex_.Get());
    else if(pass.type==engine::EffectType::VideoDenoise){
        videoDenoiseInput_=input;
        stager_.stageSrv(input,nullptr,videoDenoisePass_.heap.Get(),0);
        makeUav(context_.device(),pass.output,DXGI_FORMAT_R16G16B16A16_FLOAT,cpuHandleOf(videoDenoisePass_,1));
    }
}

// Binds one slot's passes in plan order: each reads the previous output.
ID3D12Resource* EnhanceGraph::chainSlotViews(const std::vector<SlotPass>& passes,ID3D12Resource* input,const char* where){
    for(const auto& pass:passes){
        bindSlotPassInput(pass,input);
        input=pass.output;
        veyra::log::info("node-dispatch",std::format("{} {} step={} parameter={} resource={} input={}x{} output={}x{}",
            where,engine::effectTypeName(pass.type),pass.step,pass.parameter,pass.resource,pass.width,pass.height,pass.width,pass.height));
    }
    return input;
}

bool EnhanceGraph::dispatchSlotPasses(ID3D12GraphicsCommandList* list,const std::vector<SlotPass>& passes,unsigned slot,const char* where,bool log,bool reset){
    for(const auto& pass:passes){
        if(pass.type==engine::EffectType::Color){
            gpuTimer_.mark(list,diagnostics::colorNodeStage(pass.parameter));
            if(!nodeColorInstances_[pass.parameter]->dispatch(list,tracker_,slot,pass.width,pass.height,desc_.hdrWorking()))return false;
            gpuTimer_.mark(list,diagnostics::colorNodeStage(pass.parameter),true);
        }else if(pass.type==engine::EffectType::AntiAliasing){
            gpuTimer_.mark(list,diagnostics::aaNodeStage(pass.parameter));
            if(dlaa_[pass.parameter].width){if(!dispatchDlaa(list,pass,reset))return false;}
            else if(!antiAliasPasses_[pass.parameter]->dispatch(list,tracker_,desc_.hdrWorking(),reset))return false;
            gpuTimer_.mark(list,diagnostics::aaNodeStage(pass.parameter),true);
        }else if(pass.type==engine::EffectType::Beauty){
            gpuTimer_.mark(list,diagnostics::beautyNodeStage(pass.parameter));
            if(swapArray_)applySwapTarget(*beautyPasses_[pass.parameter]);
            if(!beautyPasses_[pass.parameter]->dispatch(list,tracker_,desc_.hdrWorking(),beautyOriginalValid_))return false;
            gpuTimer_.mark(list,diagnostics::beautyNodeStage(pass.parameter),true);
        }else if(pass.type==engine::EffectType::VideoDenoise){
            gpuTimer_.mark(list,GpuStage::VideoDenoise);
            tracker_.queueTransition(list,videoDenoiseInput_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(list,pass.output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            tracker_.flushBarriers(list);
            const float constants[8]={uintBits(pass.width),uintBits(pass.height),desc_.videoDenoise.luma,
                desc_.videoDenoise.chroma,desc_.hdrWorking()?1.0f:0.0f};
            videoDenoisePass_.bind(list,constants,gpuHandleOf(videoDenoisePass_,0).ptr,gpuHandleOf(videoDenoisePass_,1).ptr);
            list->Dispatch((pass.width+15)/16,(pass.height+15)/16,1);
            tracker_.uavBarrier(list,pass.output);
            gpuTimer_.mark(list,GpuStage::VideoDenoise,true);
        }
        if(log)veyra::log::info("node-dispatch",std::format("recorded {} {} step={} parameter={} resource={}",where,engine::effectTypeName(pass.type),pass.step,pass.parameter,pass.resource));
    }
    return true;
}

bool EnhanceGraph::supersededAt(const char* stage)
{
    if(!supersededCheck_||!supersededCheck_())return false;
    supersededAbort_=true;failedBackend_=engine::FailedBackend::None;
    // An NGX core created for this build stays in the device session's cache: the
    // newest settings need it too (R1), and recreating it costs about 2 s.
    if(coreCache_&&coreHost_&&coreHost_->healthy()&&!coreCache_->owns(coreHost_))coreCache_->publish(coreHost_);
    veyra::log::info("graph",std::format("initialization superseded by a newer settings request at {}; the partial graph is discarded (not a backend failure)",stage));
    return true;
}

bool EnhanceGraph::initialize(const EnhanceGraphDesc& desc, const std::atomic<bool>* rdna3StartupCancel)
{
    supersededAbort_=false;
    fgInitResult_=0;
    nrModelLabFailed_ = false;
    nrModelLabModels_ = nrModelLabInstalled_ = 0;
    driverRequirementNotice_.clear();
    failedBackend_=engine::FailedBackend::Infrastructure;
    if(const auto error=desc.validateFixedExecutionPlan();!error.empty()){
        veyra::log::error("graph",std::format("execution plan rejected before GPU allocation: {}",error));return false;
    }
    if(desc.fixedExecutionPlan){
        const auto& plan=*desc.fixedExecutionPlan;
        veyra::log::info("graph",std::format("fixed execution plan accepted: steps={} nr={} output={}x{}; fixed base with node pre-NR/tail Color; mode={}",
            plan.stepCount,plan.resourceCounts[size_t(engine::EffectType::NrEnhance)],plan.output.width,plan.output.height,
            desc.runtimeNodeOrder?"node":"list"));
        for(uint32_t i=0;i<plan.stepCount;++i){
            const auto& step=plan.steps[i];
            if(step.type==engine::EffectType::NrEnhance)
                veyra::log::info("graph",std::format("fixed plan NR parameter={} resource={} input={}x{} processing={}x{} output={}x{}",
                    step.parameterIndex,step.resourceIndex,step.input.width,step.input.height,
                    step.processing.width,step.processing.height,step.output.width,step.output.height));
        }
    }
    if(desc.additionalColorCount>desc.additionalColors.size()||!desc.color.validate().empty())return false;
    for(unsigned i=0;i<desc.additionalColorCount;++i)if(!desc.additionalColors[i].validate().empty())return false;
    if(!desc.protection.validate().empty())return false;
    if(desc.hudProtect>engine::HudProtectMode::Regions)return false;
    if(const auto error=desc.exclusion.validate();!error.empty()){
        log::error("exclusion",error);return false;
    }
    if (desc.enableFg && !desc.noFeatures && !desc.stillImage && !desc.ngxCoreOnly &&
        desc.frameGenerationBackend == engine::FrameGenerationBackend::Rife && desc.hdrOutput) {
        failedBackend_ = engine::FailedBackend::Fg;
        log::error("rife", "RIFE requires SDR output; graph rejected before resource allocation");
        return false;
    }
    if(desc.compatibilityPreflight&&!desc.compatibilityPreflight(desc,context_)){
        failedBackend_=engine::FailedBackend::Fg;
        veyra::log::error("graph","FG compatibility preflight failed; see fg-probe log");return false;
    }
    if(desc.fgMotionProbe){
        const auto d=desc.fgMotionProbe->GetDesc();ComPtr<ID3D12Device> device;
        if(!desc.enableFg||desc.noFeatures||desc.noNgx||d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||d.Width!=desc.workWidth||d.Height!=desc.workHeight||d.Format!=DXGI_FORMAT_R16G16_FLOAT||d.DepthOrArraySize!=1||d.MipLevels!=1||d.SampleDesc.Count!=1||(d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)||FAILED(desc.fgMotionProbe->GetDevice(IID_PPV_ARGS(&device)))||device.Get()!=context_.device())return false;
    }
    if(desc.srMotionProbe){
        const auto d=desc.srMotionProbe->GetDesc();ComPtr<ID3D12Device> device;
        if(!desc.enableSr||desc.noFeatures||desc.noNgx||d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||d.Width!=desc.workWidth||d.Height!=desc.workHeight||d.Format!=DXGI_FORMAT_R16G16_FLOAT||d.DepthOrArraySize!=1||d.MipLevels!=1||d.SampleDesc.Count!=1||(d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)||FAILED(desc.srMotionProbe->GetDevice(IID_PPV_ARGS(&device)))||device.Get()!=context_.device()){
            veyra::log::error("graph","invalid diagnostic SR motion resource/feature/device contract");return false;
        }
        veyra::log::info("graph","diagnostic SR motion override active; no product entry point enables this");
    }
    desc_ = desc;
    desc_.videoSrQuality=engine::currentVideoSrQuality(desc.videoSrQuality);
    desc_.dualSrQuality=engine::currentVideoSrQuality(desc.dualSrQuality);
    lastSourceColor_={};tracker_={};prevValid_=false;fgHistorySkipped_=false;fgMotionFallbackToZero_=false;hasBaseFlow_=false;cadence_.reset();scene_.reset();sceneLastSourceId_=0;previousLuma_.clear();
    if(!engine::validVideoSrQuality(desc.videoSrQuality)){veyra::log::error("graph",std::format("invalid video SR quality value={}",desc.videoSrQuality));return false;}
    srcW_ = desc.sourceWidth;
    srcH_ = desc.sourceHeight;
    workW_ = desc.workWidth;
    workH_ = desc.workHeight;
    nrW_=desc.nrWidth?desc.nrWidth:workW_; nrH_=desc.nrHeight?desc.nrHeight:workH_;
    // Layer count comes from the description: one entry (the default) keeps the
    // single-layer product path unchanged, more entries stack further NR passes.
    nrLayerCount_=desc.nrLayersModel.empty()?1u:uint32_t(desc.nrLayersModel.size());
    if(nrLayerCount_>engine::kMaxNrInstances)nrLayerCount_=engine::kMaxNrInstances;
    if(desc_.nrResidualStack(0)){
        veyra::log::error("resolution","NR residual stack requires a preceding inference layer");return false;
    }
    if(!desc_.nrLayersExtent.empty()&&desc_.nrLayersExtent.size()!=nrLayerCount_){
        veyra::log::error("resolution","NR layer extent count mismatch");return false;
    }
    if(desc_.nrLayersExtent.empty())desc_.nrLayersExtent.assign(nrLayerCount_,Extent{nrW_,nrH_});
    for(size_t i=0;i<desc_.nrLayersExtent.size();++i){
        const auto extent=desc_.nrLayersExtent[i],full=desc_.nrFullExtent(i);
        if(!extent.valid()||extent.width>full.width||extent.height>full.height){
            veyra::log::error("resolution","invalid NR layer extent");return false;
        }
    }
    if((desc.flowWidth==0)!=(desc.flowHeight==0)){veyra::log::error("resolution","partial flow extent is invalid");return false;}
    nvofW_ = desc.flowWidth?desc.flowWidth:srcW_;
    nvofH_ = desc.flowHeight?desc.flowHeight:srcH_;
    if(!Extent{srcW_,srcH_}.valid()||!Extent{workW_,workH_}.valid()){
        veyra::log::error("resolution","source/output exceeds D3D12 texture dimensions or is empty");return false;
    }
    // NR before SR still reads the source. Double SR or a supersample shrink can
    // produce a smaller work texture, so its output is not the bound for that NR input.
    const auto nrFull=desc_.nrFullExtent(0);
    if(!Extent{nrW_,nrH_}.valid()||nrW_>nrFull.width||nrH_>nrFull.height){
        veyra::log::error("resolution",std::format("invalid NR extent {}x{} for stage input {}x{}",nrW_,nrH_,nrFull.width,nrFull.height));return false;
    }
    if(!Extent{nvofW_,nvofH_}.valid()||nvofW_>srcW_||nvofH_>srcH_){veyra::log::error("resolution","invalid source-space flow extent");return false;}
    if((desc.srInputWidth==0)!=(desc.srInputHeight==0)||(desc.srOutputWidth==0)!=(desc.srOutputHeight==0)){veyra::log::error("resolution","partial SR extent is invalid");return false;}
    // Display-size reduction writes the working texture independently of SR.
    // Its planned working input must not activate an SR prescale.
    srInW_=!desc.previewDisplayReduced&&desc.srInputWidth?desc.srInputWidth:srcW_;
    srInH_=!desc.previewDisplayReduced&&desc.srInputHeight?desc.srInputHeight:srcH_;
    srOutW_=desc.srOutputWidth?desc.srOutputWidth:workW_;srOutH_=desc.srOutputHeight?desc.srOutputHeight:workH_;
    const bool nativeDeblur=desc.enableSr&&engine::deblurVideoSr(desc.videoSrQuality);
    if(nativeDeblur&&(srInW_!=srcW_||srInH_!=srcH_||srOutW_!=srcW_||srOutH_!=srcH_)){
        veyra::log::error("resolution","1:1 Deblur requires source-sized SR input and output");return false;
    }
    if(desc.dualSr&&(nativeDeblur||engine::deblurVideoSr(desc.dualSrQuality)||
       !engine::validVideoSrQuality(desc.videoSrQuality)||!engine::validVideoSrQuality(desc.dualSrQuality)||
       !Extent{desc.firstSrWidth,desc.firstSrHeight}.valid()||!srPrescaleActive())){
        veyra::log::error("dual-sr","invalid independent SR stages or missing reduction");return false;
    }
    if(!nativeDeblur&&(srPrescaleActive()||srResolveActive())){
        // Staged SR: double SR reduces before its second pass; supersampling
        // enlarges with RTX Video SR and then shrinks into the work extent.
        if(!Extent{srInW_,srInH_}.valid()||!Extent{srOutW_,srOutH_}.valid()||srInW_>(desc.dualSr?desc.firstSrWidth:srcW_)||srInH_>(desc.dualSr?desc.firstSrHeight:srcH_)||
           srOutW_<workW_||srOutH_<workH_||srOutW_<=srInW_||srOutH_<=srInH_){veyra::log::error("resolution","invalid staged SR extent");return false;}
        // Double SR runs any SR backend; the supersample shrink only RTX Video SR.
        if(!desc.enableSr||(!desc.dualSr&&!engine::rtxVideoSr(desc.videoSrQuality))){veyra::log::error("resolution","supersampled SR runs on RTX Video SR only");return false;}
    }
    const auto vendor=context_.adapter().vendorId;
    vsr183Directory_ = (vendor == 0x10DE) ? resolveVsr183Directory(desc_.runtimeAbsPath) : std::wstring{};
    vsr183Native_ = !vsr183Directory_.empty();
    static const bool legacyHdrSr = GetEnvironmentVariableW(L"VEYRA_TEST_HDR_SR_LEGACY", nullptr, 0) > 0;
    hdrVideoSrPq10_ = desc_.hdrWorking() && vsr183Native_ && !legacyHdrSr;
    if (vsr183Native_ && desc.enableSr && engine::rtxVideoSr(finalVideoSrQuality(desc_))) {
        veyra::log::info("video-sr", std::format("native D3D12 NGX v1.8.3.0 enabled (zero CUDA interop, hdrPq10={}) dir={}",
            hdrVideoSrPq10_ ? 1 : 0, utf8Of(vsr183Directory_)));
    }
    const bool intelXess=vendor==0x8086&&(xessEnabled()||(desc_.enableSr&&
        (desc_.finalSrQuality()==engine::kVideoSrXess||desc_.firstSrRuns(engine::kVideoSrXess)||
         desc_.finalSrQuality()==engine::kVideoSrFsr4||desc_.firstSrRuns(engine::kVideoSrFsr4))));
    if((vendor==0x1002||intelXess)&&desc_.opticalFlowBackend==engine::OpticalFlowBackend::Nvidia)
        desc_.opticalFlowBackend=engine::OpticalFlowBackend::AmdFidelityFx;
    if(desc_.opticalFlowBackend==engine::OpticalFlowBackend::AmdFidelityFx&&desc.amdFlowHalfResolution&&!desc_.borderGuardOwnHalfFlow){
        nvofW_=std::max(2u,(nvofW_/2u)&~1u);
        nvofH_=std::max(2u,(nvofH_/2u)&~1u);
    }else if(desc_.opticalFlowBackend==engine::OpticalFlowBackend::GpuDis&&desc.amdFlowHalfResolution){
        // half resolution also for GPU DIS (dense, sub-pixel): at 1080p it costs
        // ~12.8 ms on an RX 9070 XT, about a quarter of that at 960x540, still finer than
        // FidelityFX's 8x8 integer grid (240x135 vectors at 1080p).
        nvofW_=std::max(32u,nvofW_/2u);
        nvofH_=std::max(32u,nvofH_/2u);
    }
    diagnostics::DiagnosticEvent initDiagnostic;initDiagnostic.stage="initialize";initDiagnostic.identity={epoch_+1,desc.settingsRevision,0};initDiagnostic.resolution.source={srcW_,srcH_};initDiagnostic.resolution.base=initDiagnostic.resolution.fg=initDiagnostic.resolution.output={workW_,workH_};initDiagnostic.resolution.nr={nrW_,nrH_};initDiagnostic.resolution.flow={nvofW_,nvofH_};initDiagnostic.flowApplied=std::to_string(unsigned(desc.flowQuality));initDiagnostic.runtimeHash="unverified-user-replaceable";Logger::diagnosticContext(initDiagnostic);
    veyra::log::info("resolution",std::format("source={}x{} base={}x{} nr={}x{} flow={}x{} fg={}x{} output={}x{}",srcW_,srcH_,workW_,workH_,nrW_,nrH_,nvofW_,nvofH_,workW_,workH_,workW_,workH_));
    veyra::log::info("pipeline-order",desc.splitNrAcrossSr()?"NR(source) -> SR -> NR(work) -> FG (node preview)":desc.nrBeforeSr?"NR -> residual(source) -> SR -> FG (experimental preview)":"SR -> NR -> residual -> FG");
    if(!desc.videoHdr.valid()||(desc.hdrOutput&&!desc.hdrInput&&!desc.convertVideoHdr())){veyra::log::error("hdr","HDR output requires native HDR input or explicit Video HDR conversion");return false;}
    const bool videoRestore=(vsr183Native_&&nativeDeblur)||(!desc.stillImage&&engine::ngxVideoSr(desc.videoSrQuality));
    srEnabled_ = desc.enableSr && (srcW_ != workW_ || srcH_ != workH_ || videoRestore || srPrescaleActive() || srResolveActive());
    // Smart SR: a single RTX Video SR (NGX) without the double SR reduction or the
    // supersample shrink, on SDR or on HDR10 kept as HDR (SmartSrCoding per frame).
    // The detected render extent is descaled and enlarged; until a verdict settles,
    // and for native frames, SR keeps the whole source. HDR tone-mapped at ingest is
    // no longer what the source's scaler enlarged.
    smartSrAuto_=smartSrSettled_=false;smartSrX_={};smartSrY_={};smartSrW_=smartSrH_=0;smartSrProbeAxes_.clear();
    smartSrScaler_=SmartSrScaler::Bilinear;
    smartSrProbeFrames_=smartSrProbeCount_=0;smartSrProbeTarget_={};smartSrProbeStreak_=0;smartSrVerdict_={};smartSrProbeCursor_=0;
    smartSrKeptVotes_=smartSrNoneVotes_=smartSrOtherVotes_=smartSrFlatProbes_=0;
    if(desc.smartSrBlocked)veyra::log::info("smart-sr","not running: a stage ahead of SR changes the picture (NR, denoise, anti-aliasing or beauty)");
    // SR has to read the converted source itself (describeStages keeps it so).
    if(srEnabled_&&desc.smartSr&&!desc.dualSr&&!(desc.hdrInput&&!desc.hdrWorking())&&!srPrescaleActive()&&!srResolveActive()&&
       !desc.nrBeforeSr&&!desc.sourcePostActive()&&engine::ngxVideoSr(finalVideoSrQuality(desc_))){
        smartSrAuto_=true;
        uint32_t candidates=0;
        for(const uint32_t h:kSmartSrCandidates){
            const auto e=smartSrRenderExtent({srcW_,srcH_},h);
            smartSrProbeAxes_.push_back(e.valid()?smartSrInverseAxis(srcW_,e.width):SmartSrAxis{});
            candidates+=e.valid();
        }
        const auto half=smartSrRenderExtent({srcW_,srcH_},srcH_/2);
        smartSrProbeAxes_.push_back(half.valid()&&half.height*2==srcH_?smartSrInverseAxis(srcW_,half.width,SmartSrScaler::Aligned2x):SmartSrAxis{});
        veyra::log::info("smart-sr",std::format("auto: {} candidate heights{}, {} rows every {} frames, source={}x{} work={}x{} coding={}; {} until {} equal verdicts",
            candidates,smartSrProbeAxes_.back().taps.empty()?"":" and aligned 2x",kSmartSrProbeRows,kSmartSrProbeInterval,srcW_,srcH_,workW_,workH_,desc.hdrInput?"PQ (HDR10)":"sRGB",
            desc.smartSrNativeCopy?"pass-through":"whole-source SR",kSmartSrProbeStreak));
    }
    lmxxfNr_ = context_.adapter().vendorId == 0x1002 || desc.nrRuntime == engine::NrRuntime::LmxxfAmd;
    nrEnabled_ = desc.enableNr && !desc.noFeatures && (!desc.noNgx || lmxxfNr_);
    fgEnabled_ = desc.enableFg && !desc.noFeatures && !desc.stillImage &&
        desc.frameGenerationBackend != engine::FrameGenerationBackend::XeSS &&
        (!desc.noNgx || engine::fsrFrameGeneration(desc.frameGenerationBackend)||desc.frameGenerationBackend==engine::FrameGenerationBackend::Vfg||desc.frameGenerationBackend==engine::FrameGenerationBackend::Anr||
         desc.frameGenerationBackend==engine::FrameGenerationBackend::AmdFrc||desc.frameGenerationBackend==engine::FrameGenerationBackend::Rife||desc.frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg);
    nvofStandalone_ = desc.enableNvofStandalone && !desc.noFeatures;
    wchar_t refine[4]{};
    const bool refineDisabled=GetEnvironmentVariableW(L"VEYRA_TEST_FLOW_REFINE",refine,4)&&refine[0]==L'0';
    const bool nvidiaFlow=desc_.opticalFlowBackend==engine::OpticalFlowBackend::Nvidia,
        fidelityFlow=desc_.opticalFlowBackend==engine::OpticalFlowBackend::AmdFidelityFx;
    // FG motion refinement (FlowRefine/FlowFill with the occlusion check) for every FG that
    // takes optical-flow motion: the XeSS present sink and graph DLSS/FSR/ANR (2026-11-13).
    flowRefine_=(presentSinkFg()||fgEnabled_)&&desc_.fgUsesFlow()&&desc_.fgMotionRefine&&(nvidiaFlow||fidelityFlow)&&!refineDisabled;
    // the AMD NR Fast History reads motion too. Without refinement it gets
    // FidelityFX's 8x8 integer vector copied to every pixel of the block; the refined
    // and filled flow follows edges and fills disocclusions. Refine for AMD NR as well
    // (same "Edge Aegis" switch) and adapt every shared consumer (NR, SR) from it.
    // VEYRA_NR_FLOW_SOURCE=densified keeps the block-copied flow for comparison.
    wchar_t nrFlowSource[16]{};
    const bool densifiedOnly=GetEnvironmentVariableW(L"VEYRA_NR_FLOW_SOURCE",nrFlowSource,16)&&std::wstring_view(nrFlowSource)==L"densified";
    // Scoped to RDNA4, the hardware these changes were measured on and the only one that
    // runs the lmxxf runtime (RDNA3 routes to RedDuke, which takes no host motion).
    // NVIDIA, Intel and RDNA3 keep upstream's flow: validated block flow for NR/SR/DLAA,
    // integer refined flow for FG, no median or sub-pixel passes.
    const auto& adapter=context_.adapter();
    amdRdna4Flow_=fidelityFlow&&isAmdRdna4(adapter.vendorId,adapter.deviceId,adapter.description);
    amdNrMotionRefine_=amdRdna4Flow_&&nrEnabled_&&lmxxfNr_&&nvofStandalone_&&desc_.fgMotionRefine&&!refineDisabled&&!densifiedOnly;
    if(amdNrMotionRefine_)flowRefine_=true;
    refinedSharedFlow_=amdRdna4Flow_&&flowRefine_&&!densifiedOnly;
    {wchar_t source[16]{};srDensifiedFlow_=GetEnvironmentVariableW(L"VEYRA_SR_FLOW_SOURCE",source,16)&&std::wstring_view(source)==L"densified";}
    // sub-pixel Lucas-Kanade on top of the integer FidelityFX vectors
    // (FlowSubpixel.hlsl). VEYRA_FLOW_SUBPIXEL=0 keeps the integer refined flow.
    wchar_t subpixel[4]{};
    subpixelFlow_=flowRefine_&&amdRdna4Flow_&&!(GetEnvironmentVariableW(L"VEYRA_FLOW_SUBPIXEL",subpixel,4)&&subpixel[0]==L'0');
    wchar_t consistency[4]{};
    const bool occlusionCheck=flowRefine_&&!(GetEnvironmentVariableW(L"VEYRA_TEST_FLOW_CONSISTENCY",consistency,4)&&consistency[0]==L'0');
    flowConsistency_=occlusionCheck&&nvidiaFlow;
    flowClaims_=occlusionCheck&&fidelityFlow;
    if (!prepareNvofGrid()) { failedBackend_=engine::FailedBackend::OpticalFlow; return false; }
    rawW_ = (nvofW_ + nvofGrid_ - 1) / nvofGrid_;
    rawH_ = (nvofH_ + nvofGrid_ - 1) / nvofGrid_;
    const uint32_t defaultGrid = engine::kDefaultNvidiaFlowGrid;
    const uint64_t defaultGridPixels = uint64_t((nvofW_ + defaultGrid - 1) / defaultGrid) *
                                     ((nvofH_ + defaultGrid - 1) / defaultGrid);
    const uint64_t extraGridBytes = (uint64_t(rawW_) * rawH_ - defaultGridPixels) * (flowConsistency_ ? 10u : 5u);
    uint64_t budget=0,usage=0;
    // Every NR layer allocates its own full set of textures, and a stabilised
    // layer adds two history/guide pairs on top. The stack is bounded (16 nodes),
    // so a deep chain can genuinely exhaust a small adapter; the estimate has to
    // count the layers or the check would pass and allocation would fail later.
    uint64_t nrTextureBytes=0;
    uint64_t fullLayerBytes=0,temporalBytes=0;
    for(size_t i=0;i<desc_.nrLayersExtent.size();++i){
        const auto full=desc_.nrFullExtent(i);const uint64_t pixels=uint64_t(full.width)*full.height;
        fullLayerBytes+=pixels*8;
        if(desc_.nrResidualStack(i))continue;
        const auto extent=desc_.nrLayersExtent[i];
        nrTextureBytes+=uint64_t(extent.width)*extent.height*(extent.width==nrW_&&extent.height==nrH_?32u:36u);
        if(i<desc_.nrLayersTemporal.size()?desc_.nrLayersTemporal[i]:desc_.nrTemporal)temporalBytes+=pixels*40;
    }
    uint64_t tailColorBytes=0;
    for(uint32_t i=0;i<engine::kMaxColorInstances;++i)if(desc_.nodeColor(i))tailColorBytes+=uint64_t(workW_)*workH_*8;
    uint64_t interProtectionBytes=0;
    if(const auto target=desc_.interNrProtectionTarget();target<engine::kMaxNrInstances){
        const auto extent=desc_.nrFullExtent(target);interProtectionBytes=uint64_t(extent.width)*extent.height*8;
    }
    const bool vfgDml=vfgShouldUseDml();
    const bool vfg=fgEnabled_&&desc_.frameGenerationBackend==engine::FrameGenerationBackend::Vfg&&!vfgDml;
    const uint64_t vfgSharedBytes=vfg?uint64_t((workW_*4u+255u)&~255u)*workH_*(2u+2u*(desc_.fgMultiplier-1u)):0;
    const uint32_t dmlVfgQuality=(desc_.frameGenerationBackend==engine::FrameGenerationBackend::Vfg&&desc_.vfgQuality==1u)?1u:2u;
    const uint32_t dmlVfgFlowRes=(dmlVfgQuality==1u)?desc_.vfgFlowResolution:desc_.vfgHighFlowResolution;
    const uint64_t amdVfgBytes=vfgDml&&!desc_.ngxCoreOnly?VfgAmdDmlBackend::estimatedVramBytes(workW_,workH_,dmlVfgFlowRes,dmlVfgQuality):0;
    const unsigned generatedTextures=fgEnabled_?(fsrEnabled()?2u:(vfg||vfgDml)?2u*(desc_.fgMultiplier-1u):10u):0;
    // Constant depth / zero motion for the temporal SR passes: the source extent
    // for a single FSR pass, the largest DLSS SR / FSR input or motion extent of
    // a double SR (a first DLSS pass takes motion at its result, a second DLSS
    // pass at the work extent, a second FSR pass renders at the SR input).
    const bool lowResolutionMotionSinglePass=srEnabled_&&!desc_.dualSr&&engine::lowResolutionMotionSr(desc_.videoSrQuality);
    const bool temporalDual=srEnabled_&&desc_.dualSr&&(temporalSrQuality(desc_.videoSrQuality)||temporalSrQuality(desc_.dualSrQuality));
    fsrAuxW_=fsrAuxH_=0;
    if(lowResolutionMotionSinglePass||temporalDual){
        fsrAuxW_=srcW_;fsrAuxH_=srcH_;
        const auto grow=[this](uint32_t w,uint32_t h){fsrAuxW_=std::max(fsrAuxW_,w);fsrAuxH_=std::max(fsrAuxH_,h);};
        if(desc_.firstSrRuns(0))grow(desc_.firstSrWidth,desc_.firstSrHeight);
        if(desc_.dualSr&&temporalSrQuality(desc_.dualSrQuality))grow(srInW_,srInH_);
        if(desc_.dualSr&&desc_.dualSrQuality==0)grow(workW_,workH_);
    }
    const bool firstVideoSr=desc_.dualSr&&engine::rtxVideoSr(desc_.videoSrQuality);
    const auto firstSrMotion=firstSrMotionExtent();
    const uint64_t firstSrMotionBytes=uint64_t(firstSrMotion.width)*firstSrMotion.height*4u;
    const uint64_t firstSrPixels=uint64_t(desc_.firstSrWidth)*desc_.firstSrHeight;
    const uint64_t firstResultBytes=(desc_.firstSrEnlarges()||firstVideoSr)?firstSrPixels*8u:0;
    const uint64_t dualBytes=desc_.dualSr?firstResultBytes+(firstVideoSr?(firstSrPixels+uint64_t(srcW_)*srcH_)*4u:0)+
        (engine::lowResolutionMotionSr(desc_.dualSrQuality)?uint64_t(srInW_)*srInH_*4u:0)+
        (temporalDual?uint64_t(fsrAuxW_)*fsrAuxH_*8u:0):0;
    // Supersampling keeps the larger RGBA8 SR result beside the work textures.
    const uint64_t supersampleBytes=!desc_.dualSr&&srResolveActive()?uint64_t(srOutW_)*srOutH_*4u:0;
    const bool stagedSr=desc_.dualSr||supersampleBytes>0;
    // Each legacy Video Effects SR pass keeps a shared CUDA input and output buffer (0 when native D3D12 NGX 1.8.3.0 handles it).
    const bool vfxFinal=srEnabled_&&!vsr183Native_&&engine::vfxVideoSr(finalVideoSrQuality(desc_));
    const bool vfxFirst=srEnabled_&&vfxFirstSrPass(desc_,vsr183Native_);
    const uint64_t vfxSrBytes=(vfxFinal?uint64_t(srInW_)*srInH_*4u+uint64_t(srOutW_)*srOutH_*4u:0)+
        (vfxFirst?uint64_t(srcW_)*srcH_*4u+uint64_t(desc_.firstSrWidth)*desc_.firstSrHeight*4u:0);
    // A bypass still needs its output, but owns neither guidance nor a model.
    unsigned dlaaInstances=0, dlaaCopies=0;
    const bool canRunDlaa=context_.adapter().isNvidia&&!desc_.stillImage&&!desc_.noFeatures&&!desc_.noNgx;
    for(const auto& aa:desc_.antiAlias){
        if(!aa.enabled||!aa.usesDlaa())continue;
        if(canRunDlaa)++dlaaInstances;else ++dlaaCopies;
    }
    const uint64_t dlaaPixels=uint64_t(std::max(workW_,srcW_))*std::max(workH_,srcH_);
    // Output, depth, zero/optional adapted motion, and raw HDR output.
    const uint64_t dlaaBytes=dlaaPixels*(dlaaCopies*8u+dlaaInstances*(desc_.hdrWorking()?28u:20u));
    const uint64_t temporalHdrBytes=desc_.hdrWorking()&&srEnabled_?
        (temporalSrQuality(desc_.finalSrQuality())?uint64_t(workW_)*workH_*8u:0)+
        ((desc_.firstSrRuns(0)||desc_.firstSrRuns(engine::kVideoSrFsr)||desc_.firstSrRuns(engine::kVideoSrXess)||desc_.firstSrRuns(engine::kVideoSrFsr4))?
            uint64_t(desc_.firstSrWidth)*desc_.firstSrHeight*8u:0):0;
    // NR inference reuse keeps one inferred chain output and input plus motion
    // at the flow extent (createNrReusePass); only a preview graph asks for it.
    const bool reuseRequested=desc_.nrReusePreview&&desc_.enableNr&&desc_.nrReuse!=engine::NrReuseMode::Off;
    const uint64_t reuseBytes=reuseRequested?uint64_t(desc_.finalNrAfterSr()?workW_:srcW_)*(desc_.finalNrAfterSr()?workH_:srcH_)*16u+
        uint64_t(nvofW_)*nvofH_*20u:0;
    const unsigned outputBytes=desc_.hdrOutput&&!hdr10Output()?8u:4u;
    const auto protectRegions=engine::hudProtectRegions(desc_.hudProtect,desc_.exclusion);
    const auto hudBounds=HudProtect::regionBounds(workW_,workH_,protectRegions);
    const bool hasHud=(desc_.hudAllEffects||fgEnabled_||presentSinkFg())&&hudBounds.right>hudBounds.left;
    const uint64_t hudBytes=hasHud?
        uint64_t(workW_)*workH_*(2*outputBytes+(desc_.fgUsesFlow()?4u:0u)+
            (presentSinkFg()?(desc_.writesProtectedOutput()?0u:4*outputBytes):0u))+
        uint64_t(hudBounds.right-hudBounds.left)*(hudBounds.bottom-hudBounds.top)*
            (18u+(presentSinkFg()?0u:outputBytes)):0;
    const auto spatialBytes = [&](uint32_t quality, Extent input, Extent output) -> uint64_t {
        if (!srEnabled_) return 0;
        if (quality == engine::kVideoSrNis) {
            const auto prepared = NisScaler::inputExtent(input, output);
            return !desc_.hdrWorking() || prepared != input ? uint64_t(prepared.width) * prepared.height * 8 : 0;
        }
        if (engine::amdVideoSr(quality))
            return (uint64_t(input.width) * input.height + uint64_t(output.width) * output.height) * (desc_.hdrWorking()?8u:16u);
        return 0;
    };
    const uint64_t spatialSrBytes =
        spatialBytes(desc_.finalSrQuality(), {srInW_, srInH_}, {srOutW_, srOutH_}) +
        (desc_.dualSr && desc_.firstSrEnlarges() ?
            spatialBytes(desc_.videoSrQuality, {srcW_, srcH_}, {desc_.firstSrWidth, desc_.firstSrHeight}) : 0);
    // Video denoise: one RGBA16F output at the source extent (createVideoDenoise).
    const uint64_t videoDenoiseBytes=desc_.videoDenoiseEnabled?uint64_t(srcW_)*srcH_*8u:0;
    const uint64_t rifeBytes=fgEnabled_&&rifeEnabled()&&!desc_.ngxCoreOnly?
        gfx::RifeDmlBackend::estimatedVramBytes(workW_,workH_,desc_.fgMultiplier):0;
    const uint64_t borderGuardBytes=(fgEnabled_&&!presentSinkFg()&&desc_.fgBorderGuard&&!desc_.stillImage&&!desc_.noFeatures)?
        BorderGuard::estimatedVramBytes(workW_,workH_,outputFormat(),nvofW_,nvofH_):0;
    const uint64_t fgAntiFlickerBytes=(fgEnabled_&&!presentSinkFg()&&desc_.fgAntiFlicker&&!desc_.stillImage&&!desc_.noFeatures)?
        FgAntiFlicker::estimatedVramBytes(workW_,workH_,outputFormat()):0;
    const uint64_t estimate=videoDenoiseBytes+rifeBytes+amdVfgBytes+borderGuardBytes+fgAntiFlickerBytes+((desc_.restoresHud()||(desc_.subtitleHold&&(fgEnabled_||presentSinkFg())))?uint64_t(workW_)*workH_*outputBytes*2:0)+hudBytes+spatialSrBytes+reuseBytes+temporalHdrBytes+dlaaBytes+vfxSrBytes+firstSrMotionBytes+dualBytes+supersampleBytes+uint64_t(workW_)*workH_*(76u+4u*generatedTextures)+vfgSharedBytes
        +nrTextureBytes+fullLayerBytes+extraGridBytes
        +uint64_t(srcW_)*srcH_*(32u+(desc_.protectionBeforeSr()?8u:0u))+temporalBytes+tailColorBytes+interProtectionBytes
        +(flowRefine_?uint64_t(nvofW_)*nvofH_*(flowConsistency_?13u:flowClaims_?18u:12u)+uint64_t(workW_)*workH_*4u:0)
        // Two real outputs + generated scratch; XeSS also holds two graph UI
        // textures and two presenter composition targets (estimated at work size).
        +(desc_.writesProtectedOutput()?uint64_t(workW_)*workH_*outputBytes*(presentSinkFg()?7u:3u):0);
    if(context_.videoMemoryInfo(budget,usage)){
        veyra::log::info("memory",std::format("graph lower-bound={}MiB budget={}MiB usage={}MiB; SDK allocations additional",estimate>>20,budget>>20,usage>>20));
        // Keep measured WDDM headroom for SDK-owned allocations. There is no
        // resolution cap or silent resize: reject the transaction when its
        // conservative reservation cannot fit, preserving the previous graph.
        // The new reservation belongs to the staged graphs (double SR and the
        // supersample shrink). Keep the existing single-pass admission policy,
        // including ordinary 8K.
        // 256 MiB per loaded SR model: the NGX feature (shared by its passes),
        // each Video Effects instance, and each DLSS SR feature / FSR context of a
        // double SR. An estimate, not a measured SDK peak.
        const unsigned temporalModels=srEnabled_?unsigned(temporalSrQuality(finalVideoSrQuality(desc_)))+
            unsigned(desc_.firstSrRuns(0))+unsigned(desc_.firstSrRuns(engine::kVideoSrFsr))+
            unsigned(desc_.firstSrRuns(engine::kVideoSrXess))+unsigned(desc_.firstSrRuns(engine::kVideoSrFsr4)):0u;
        const uint64_t srModels=std::max(1u,unsigned(vfxFinal)+unsigned(vfxFirst)+unsigned(srEnabled_&&ngxVideoSrPass(desc_,vsr183Native_))+temporalModels);
        const uint64_t stagedReserve=stagedSr?((nrEnabled_?(1024ull<<20):0)+
            (vfg?uint64_t(workW_)*workH_*128u:0)+srModels*(256ull<<20)):0;
        const uint64_t sdkReserve=stagedReserve+dlaaInstances*(256ull<<20);
        const uint64_t required=estimate+sdkReserve;
        const uint64_t available=budget>usage?budget-usage:0;
        veyra::log::info("memory",std::format("admission textures={}MiB sdkReserve={}MiB available={}MiB headroom={}%",estimate>>20,sdkReserve>>20,available>>20,stagedSr?20:0));
        const uint64_t limit = stagedSr ? available*4/5 : available;
        if (usage >= budget || required > limit) {
            if (rifeBytes && required - rifeBytes <= limit && usage < budget) {
                failedBackend_ = engine::FailedBackend::Fg;
                veyra::log::error("rife",std::format("insufficient adapter budget for {}X: RIFE resources require {} MiB",desc_.fgMultiplier,rifeBytes>>20));
            }
            veyra::log::error("memory","insufficient adapter budget for requested graph and SDK reservation; dimensions unchanged");
            return false;
        }
    }
    Status st = Status::Ok;

    lumaPitch_ = (static_cast<size_t>(srcW_)*(desc_.wideYuvInput()?2:1) + 255) & ~size_t(255);
    chromaPitch_ = lumaPitch_;
    lumaSize_ = lumaPitch_ * srcH_;
    chromaSize_ = chromaPitch_ * desc_.chromaHeight(srcH_);
    dPitch_ = (static_cast<size_t>(workW_) * 4 + 255) & ~size_t(255);
    const size_t dSize = dPitch_ * workH_;
    nv12Buf_.resize(lumaSize_ + chromaSize_);

    hasGraphState_=true;
    if(!gpuTimer_.initialize(context_.device(),ring_->queue()))veyra::log::warn("gpu-timestamp","GPU timing unavailable");
    if (!initHudProtect()) return false;
    if (!initHudLock()) return false;
    if(desc_.subtitleHold&&(fgEnabled_||presentSinkFg()||desc_.hudAllEffects)){
        auto pass=std::make_unique<SubtitleHold>();
        ID3D12Resource* shared[2]={hudLock_&&hudLock_->input(0)?hudLock_->input(0):(hudProtect_?hudProtect_->input(0):nullptr),
                                   hudLock_&&hudLock_->input(1)?hudLock_->input(1):(hudProtect_?hudProtect_->input(1):nullptr)};
        if(pass->initialize(context_.device(),workW_,workH_,outputFormat(),hdr10Output()?2u:desc_.hdrOutput?1u:0u,shared[0]?shared:nullptr))
            subtitleHold_=std::move(pass);
    }
    if(desc_.ngxCoreOnly){
        // R5 (deep-perf 2026-11-30): the NGX core alone, for the device session's cache; the
        // next graph in this session borrows it (about 2 s at the first effect build).
        if(!initNgxFeatures(rdna3StartupCancel)||!coreHost_)return false;
        initialized_=true;failedBackend_=engine::FailedBackend::None;
        if(coreCache_)coreCache_->publish(coreHost_);
        veyra::log::info("graph","NGX core initialized alone (prewarm); no resources or features");
        return true;
    }
    if (!createResources()) return false;
    if (!initZeroAndDepthTextures()) return false;
    if (supersededAt("before-optical-flow")) return false;
    if (!initNvof()) { failedBackend_=engine::FailedBackend::OpticalFlow; return false; }
    if (!createFgMotionResources()) return false;
    if (!initFsrSr()) return false;
    if (!initXessSr()) return false;
    if (!initFsr4Sr()) return false;
    if (!initSpatialSr()) return false;
    if (!initFsrFg()) return false;
    if (!initVfg()) return false;
    if (!initAmdVfg()) return false;
    if (!initAmfFrc()) return false;
    if (!initRife()) return false;
    if (supersededAt("after-frame-generation")) return false;
    if(nrEnabled_&&GetEnvironmentVariableW(L"VEYRA_TEST_NR_INIT_FAILURE",nullptr,0)){
        failedBackend_=engine::FailedBackend::Nr;
        veyra::log::error("backend-recovery-test","test-only NR initialization rejection before SDK call; not a hardware failure");return false;
    }
    if (!initNgxFeatures(rdna3StartupCancel)) return false;
    // A parked session this graph did not take although it runs NR (other model or
    // runtime) would otherwise hold its model and buffers in VRAM until playback
    // closes. With NR switched off it stays parked: turning NR straight back on (A/B)
    // then costs no reopen and warm-up.
    if (desc_.nrSessionParking && nrEnabled_) LmxxfNrBackend::releaseParked("not reused by the new graph");
    if (supersededAt("after-ngx-features")) return false;
    if (!initBorderGuard()) return false;
    if (!initFgAntiFlicker()) return false;
    failedBackend_=engine::FailedBackend::Infrastructure;
    if(desc_.hdrWorking()){
        const bool finalTemporal=fsrSrBackend_||xessSrBackend_||fsr4SrBackend_||(srBackend_&&srBackend_->created());
        const bool firstTemporal=firstFsrSrBackend_||firstXessSrBackend_||firstFsr4SrBackend_||(firstDlssSrBackend_&&firstDlssSrBackend_->created());
        if(finalTemporal&&!createSignedHdrRestore(srHdrRestore_,workW_,workH_))return false;
        if(firstTemporal&&!createSignedHdrRestore(firstSrHdrRestore_,desc_.firstSrWidth,desc_.firstSrHeight))return false;
    }
    if (!createComputePasses()) return false;

    initialized_ = true;
    failedBackend_=engine::FailedBackend::None;
    if(coreCache_)coreCache_->publish(coreHost_);
    veyra::log::info("graph", std::format("initialized src={}x{} work={}x{} sr={} nr={} fg={} nvof={}",
        srcW_, srcH_, workW_, workH_, srEnabled_ ? 1 : 0, nrEnabled_ ? 1 : 0,
        fgEnabled_ ? 1 : 0, (nvof_ && nvof_->initialized()) ? 1 : 0));
    veyra::log::info("motion-policy",std::format("sr={} nr={} fg={} standalone={} hdrOutput={}",
        desc_.srUsesFlow()?"flow":"zero",desc_.nrUsesFlow()?"flow":"zero",effectiveFgUsesFlow()?"flow":"zero",
        desc_.enableNvofStandalone,hdr10Output()?"HDR10":desc_.hdrOutput?"scRGB":"SDR"));
    return true;
}

bool EnhanceGraph::createResources()
{
    fgDisableInit_=makeUploadBuffer(context_.device(),4);
    if(!fgDisableInit_)return false;
    void* initial=nullptr;if(FAILED(fgDisableInit_->Map(0,nullptr,&initial)))return false;
    *static_cast<uint32_t*>(initial)=1;fgDisableInit_->Unmap(0,nullptr);
    for(unsigned i=0;i<kGeneratedPoolSlots;++i){
        D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=4;bd.Height=1;bd.DepthOrArraySize=1;bd.MipLevels=1;bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;bd.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
        HRESULT hr=context_.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&fgDisable_[i]));
        if(FAILED(hr)){veyra::log::error("fg-status",std::format("allocate UAV hr=0x{:X}",unsigned(hr)));return false;}
        hp.Type=D3D12_HEAP_TYPE_READBACK;bd.Flags=D3D12_RESOURCE_FLAG_NONE;
        hr=context_.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&fgDisableReadback_[i]));
        if(FAILED(hr)){veyra::log::error("fg-status",std::format("allocate readback hr=0x{:X}",unsigned(hr)));return false;}
    }
    // NV12 CPU upload keeps UPLOAD-heap BUFFERS (upload-heap textures are
    // size-limited) with persistent mapping, but the GPU ingestion is now a
    // PLACED_FOOTPRINT CopyTextureRegion instead of the retired RAW-buffer
    // SRV dispatch - the RAW SRV was the one descriptor kind that tripped the
    // injected layer (device removal / blocked NVOF; r33b evidence 2026-09-06).
    upLuma_[0] = makeUploadBuffer(context_.device(), lumaSize_);
    upLuma_[1] = makeUploadBuffer(context_.device(), lumaSize_);
    upChroma_[0] = makeUploadBuffer(context_.device(), chromaSize_);
    upChroma_[1] = makeUploadBuffer(context_.device(), chromaSize_);
    const bool needDepthTex=presentSinkFg()||(fgEnabled_&&(desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss||desc_.frameGenerationBackend==engine::FrameGenerationBackend::Anr||fsrEnabled()));
    const bool needZeroDepthTex=nrEnabled_||(srEnabled_&&desc_.finalSrQuality()==0);
    const bool needZeroMotionTex=nrEnabled_||srEnabled_||presentSinkFg()||(fgEnabled_&&(desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss||desc_.frameGenerationBackend==engine::FrameGenerationBackend::Anr||fsrEnabled()));
    const auto guidanceUploadBytes=[&](bool full)->size_t{return full?(dPitch_*workH_):size_t(256);};
    upDepth_ = makeUploadBuffer(context_.device(), guidanceUploadBytes(needDepthTex));
    upZeroDepth_ = makeUploadBuffer(context_.device(), guidanceUploadBytes(needZeroDepthTex));
    upZeroMotion_ = makeUploadBuffer(context_.device(), guidanceUploadBytes(needZeroMotionTex));
    lumaTex_ = makeTexture(context_.device(), srcW_, srcH_, desc_.wideYuvInput()?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R8_UNORM, true);
    chromaTex_ = makeTexture(context_.device(), (srcW_+1) / 2, desc_.chromaHeight(srcH_), desc_.wideYuvInput()?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R8G8_UNORM, true);
    if(desc_.rgbInput||desc_.yuy2Input||desc_.packedInput){
        if((desc_.yuy2Input||desc_.packedInput==4||desc_.packedInput==5||desc_.packedInput==8)&&srcW_%2)return false;
        if(desc_.rgbInput&&(desc_.yuy2Input||desc_.packedInput))return false;
        const unsigned packedWidth=desc_.packedInput?packedIngressTexels(desc_.packedInput,srcW_):desc_.yuy2Input?srcW_/2:srcW_;
        rgbPitch_=(size_t(packedWidth)*4+255)&~size_t(255);
        rgbTex_=makeTexture(context_.device(),packedWidth,srcH_,DXGI_FORMAT_R8G8B8A8_UNORM,false);
        if(!rgbTex_)return false;
        for(unsigned i=0;i<2;++i){upRgb_[i]=makeUploadBuffer(context_.device(),rgbPitch_*srcH_);
            if(!upRgb_[i]||FAILED(upRgb_[i]->Map(0,nullptr,reinterpret_cast<void**>(&mappedRgb_[i]))))return false;
        }
    }
    srcRgba_ = makeTexture(context_.device(), srcW_, srcH_, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    if(desc_.convertVideoHdr()){
        videoHdrInput_=makeTexture(context_.device(),workW_,workH_,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        videoHdrOutput_=makeTexture(context_.device(),workW_,workH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        if(!videoHdrInput_||!videoHdrOutput_)return false;
    }
    // RTX Video SR reads/writes native 10-bit PQ (R10G10B10A2_UNORM) on HDR with v1.8.3.0,
    // or RGBA8 on SDR / legacy v1.6.0.0.
    const DXGI_FORMAT videoSrFmt = hdrVideoSrPq10_ ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    if(srEnabled_&&engine::rtxVideoSr(finalVideoSrQuality(desc_))){videoSrInput_=makeTexture(context_.device(),srInW_,srInH_,videoSrFmt,true);videoSrOutput_=makeTexture(context_.device(),srOutW_,srOutH_,videoSrFmt,true);if(!videoSrInput_||!videoSrOutput_)return false;}
    // Three-step SR: the linear SR input after Lanczos-2 AA.
    // Smart SR keeps srIn at the source extent: its render extent is the top-left of these.
    if(srEnabled_&&(srPrescaleActive()||smartSrAuto_)&&!(srPrescaled_=makeTexture(context_.device(),srInW_,srInH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true)))return false;
    if(smartSrAuto_&&!(smartSrMid_=makeTexture(context_.device(),srInW_,srcH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true)))return false;
    if(smartSrAuto_){
        auto makeBuffer=[&](uint64_t bytes,D3D12_HEAP_TYPE heapType,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state){
            D3D12_HEAP_PROPERTIES hp{};hp.Type=heapType;
            D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;bd.Height=1;bd.DepthOrArraySize=1;
            bd.MipLevels=1;bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;bd.Flags=flags;
            ComPtr<ID3D12Resource> r;
            return SUCCEEDED(context_.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,state,nullptr,IID_PPV_ARGS(&r)))?r:nullptr;
        };
        const uint64_t statsBytes=kSmartSrProbes*kSmartSrProbeRows*16;
        smartSrProbeReduced_=makeTexture(context_.device(),srcW_,kSmartSrProbeRows,DXGI_FORMAT_R32_FLOAT,true);
        smartSrProbeStats_=makeBuffer(statsBytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COMMON);
        smartSrProbeReadback_=makeBuffer(statsBytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST);
        smartSrProbePending_=false;smartSrProbeFence_=0;
        if(!smartSrProbeReduced_||!smartSrProbeStats_||!smartSrProbeReadback_)return false;
    }
    if(srEnabled_&&desc_.dualSr){
        const bool firstVideoSr=engine::rtxVideoSr(desc_.videoSrQuality);
        // A bypassed first pass can feed its input directly into the reduction.
        if(desc_.firstSrEnlarges()||firstVideoSr){
            firstSrLinear_=makeTexture(context_.device(),desc_.firstSrWidth,desc_.firstSrHeight,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
            if(!firstSrLinear_)return false;
        }
        if(firstVideoSr){
            firstSrInput_=makeTexture(context_.device(),srcW_,srcH_,videoSrFmt,true);
            firstSrOutput_=makeTexture(context_.device(),desc_.firstSrWidth,desc_.firstSrHeight,videoSrFmt,true);
            if(!firstSrInput_||!firstSrOutput_)return false;
        }
        if(engine::lowResolutionMotionSr(desc_.dualSrQuality)&&!(secondSrFlow_=makeTexture(context_.device(),srInW_,srInH_,DXGI_FORMAT_R16G16_FLOAT,true)))return false;
    }
    if(const auto extent=firstSrMotionExtent();extent.valid()){
        firstSrFlow_=makeTexture(context_.device(),extent.width,extent.height,DXGI_FORMAT_R16G16_FLOAT,true);
        if(!firstSrFlow_){
            if(desc_.firstSrRuns(0))return false;
            log::warn("fsr-sr","unable to allocate render-size motion; using zero motion for the source pass");
        }else if(!desc_.firstSrRuns(0)){
            log::info("fsr-sr",std::format("adapting optical flow {}x{} to render extent {}x{}",nvofW_,nvofH_,extent.width,extent.height));
        }
    }
    // FSR upscaling needs a render-extent depth; Veyra has no source-resolution
    // depth source, so this is the same explicit constant far depth the
    // frame-generation path uses. It limits disocclusion quality and must not
    // be described as engine-native depth. Double SR DLSS SR passes use it too
    // (fsrAuxW_ x fsrAuxH_, sized in initialize()).
    if(fsrAuxW_&&fsrAuxH_){
        fsrSrDepth_=makeTexture(context_.device(),fsrAuxW_,fsrAuxH_,DXGI_FORMAT_R32_FLOAT,false);
        fsrSrZeroMotion_=makeTexture(context_.device(),fsrAuxW_,fsrAuxH_,DXGI_FORMAT_R16G16_FLOAT,false);
        if(!fsrSrDepth_||!fsrSrZeroMotion_)return false;
        fsrSrDepthPitch_=(size_t(fsrAuxW_)*sizeof(float)+255)&~size_t(255);
        upFsrSrDepth_=makeUploadBuffer(context_.device(),fsrSrDepthPitch_*fsrAuxH_);
        upFsrSrZeroMotion_=makeUploadBuffer(context_.device(),fsrSrDepthPitch_*fsrAuxH_);
        if(!upFsrSrDepth_||!upFsrSrZeroMotion_)return false;
    }
    const bool directBase=!srEnabled_&&srcW_==workW_&&srcH_==workH_&&!desc_.splitNrAcrossSr()&&!desc_.sourcePostActive();
    workRgba_=directBase?srcRgba_:makeTexture(context_.device(),workW_,workH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    // G12: Only allocate comparison/HUD source references eagerly when exclusion/HUD/subtitle
    // features require them up front. Otherwise allocate lazily on first comparison toggle
    // (saves 132-264 MiB VRAM at 4K on normal playback).
    const bool eagerRefs=desc_.writesProtectedOutput()||desc_.subtitleHold||desc_.hudLock||desc_.dynamicHud||
        desc_.hudProtect!=engine::HudProtectMode::Off||exclusionUi_[0]!=nullptr;
    if(eagerRefs&&!ensureComparisonReferences())return false;
    // The residual composite runs once, after the last NR layer, at the working
    // extent (or the source extent in the NR-first preview order). Use a 1x1
    // placeholder when NR is off to save up to 64 MiB at 4K.
    residualRgba_=makeTexture(context_.device(),nrEnabled_?(desc_.finalNrAfterSr()?workW_:srcW_):1u,nrEnabled_?(desc_.finalNrAfterSr()?workH_:srcH_):1u,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    if(desc_.protectionBeforeSr()){
        preSrProtectionRgba_=makeTexture(context_.device(),srcW_,srcH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        if(!preSrProtectionRgba_)return false;
    }
    if(const auto target=desc_.interNrProtectionTarget();target<engine::kMaxNrInstances){
        const auto extent=desc_.nrFullExtent(target);
        interNrProtectionRgba_=makeTexture(context_.device(),extent.width,extent.height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        if(!interNrProtectionRgba_)return false;
    }
    const bool needNrFlowTex=nrEnabled_&&(desc_.nrUsesFlow()||nrReusePass_!=nullptr);
    nrFlow_=makeTexture(context_.device(),needNrFlowTex?nrW_:1u,needNrFlowTex?nrH_:1u,DXGI_FORMAT_R16G16_FLOAT,true);
    if(presentSinkFg())for(auto& motion:presentMotion_){motion=makeTexture(context_.device(),workW_,workH_,DXGI_FORMAT_R16G16_FLOAT,false);if(!motion)return false;}
    if(!residualRgba_||!nrFlow_)return false;
    // Colour grade tables (v4): only allocated when the stage is enabled.
    colorActive_=desc_.color.enabled&&!desc_.nodeColor(0);
    if(colorActive_){
        if(!createColorResources())return false;
        refreshColorTables();
        // Load the optional .cube the settings reference; a LUT that cannot be
        // resolved disables the lookup instead of sampling a placeholder.
        if(desc_.color.hasLut()){
            // Plan v5.2: the declared input space must match the content domain.
            // A display-referred (sRGB) LUT on HDR content, or a PQ LUT on SDR
            // content, is refused here instead of being applied silently with
            // values that mean something else than the LUT author assumed.
            const bool hdrContent=desc_.hdrInput;
            const int space=desc_.color.lutInputSpace;
            const bool mismatch=hdrContent?(space==engine::ColorSettings::kLutInputSrgb):(space==engine::ColorSettings::kLutInputPq);
            if(mismatch){
                colorLutNotice_=hdrContent?L"LUT 已禁用：HDR 内容不能使用 sRGB 显示参考输入空间（改选 Cineon Log 或 PQ）"
                                        :L"LUT 已禁用：SDR 内容不能使用 PQ 输入空间（改选 Cineon Log 或 sRGB 显示参考）";
                desc_.color.lutStrength=0.0f;
                refreshColorTables();
                veyra::log::warn("color-grade",std::format("lut input space rejected space={} hdrContent={} name bytes={} (grade continues without the lookup)",space,hdrContent?1:0,desc_.color.lutNameString().size()));
            }else{
                colorLutNotice_.clear();
                engine::ColorLutData lut;
                const engine::ColorLutStore store(runtime::userDataDirectory());
                if(store.resolve(desc_.color.lutNameString(),lut)&&lut.valid()&&setColorLut(lut.rgb.data(),unsigned(lut.size))){
                    // The name must be converted once: building the log argument
                    // from lutNameString().begin() and .end() created two
                    // different temporaries, so the range constructor computed a
                    // bogus distance and read past both buffers (crash in the LUT
                    // load path, reproduced by the GPU contract test).
                    veyra::log::info("color-grade",std::format("lut loaded name={} size={}",utf8Of(desc_.color.lutNameString()),lut.size));
                }else{
                    desc_.color.lutStrength=0.0f;
                    refreshColorTables();
                    veyra::log::warn("color-grade","referenced lut unavailable; colour grade continues without it");
                }
            }
        }
        veyra::log::info("color-grade",std::format("stage enabled tables={}/{}/{} lutInputSpace={} lut={}",
            ColorGradeTables::kCurveEntries,ColorGradeTables::kHueEntries,ColorGradeTables::kLumEntries,
            desc_.color.lutInputSpace,desc_.color.hasLut()?1:0));
    }
    if(!createAdditionalColorResources())return false;
    if(!createNodeColorResources())return false;
    if(!createBeautyShared())return false;
    videoFrame_[0] = makeTexture(context_.device(), workW_, workH_, outputFormat(), true);
    videoFrame_[1] = makeTexture(context_.device(), workW_, workH_, outputFormat(), true);
    if(desc_.restoresHud()||subtitleHold_){
        for(auto& texture:hudDetectionSource_){
            texture=makeTexture(context_.device(),workW_,workH_,outputFormat(),true);
            if(!texture)return false;
        }
    }
    if(desc_.writesProtectedOutput()){
        for(auto& texture:exclusionVideo_){
            texture=makeTexture(context_.device(),workW_,workH_,outputFormat(),true);
            if(!texture)return false;
        }
        // Generated frames write in-place to genFrame_[slot], so exclusionScratch_
        // is only needed as a 1x1 dummy UAV when an unused output slot is bound.
        exclusionScratch_=makeTexture(context_.device(),1,1,outputFormat(),true);
        if(!exclusionScratch_)return false;
    }
    if(presentSinkFg()&&(desc_.writesProtectedOutput()||hudProtect_||subtitleHold_)){
        // The UI-only pass binds a spare UAV for the unused real output.
        if(!exclusionScratch_)exclusionScratch_=makeTexture(context_.device(),1,1,outputFormat(),true);
        if(!exclusionScratch_)return false;
        for(auto& texture:exclusionUi_){
            texture=makeTexture(context_.device(),workW_,workH_,outputFormat(),true);
            if(!texture)return false;
        }
    }
    confTex_ = makeTexture(context_.device(), nvofW_, nvofH_, DXGI_FORMAT_R8_UNORM, true);
    flowTex_ = makeTexture(context_.device(), nvofW_, nvofH_, DXGI_FORMAT_R16G16_FLOAT, true);
    depthTex_ = makeTexture(context_.device(), needDepthTex?workW_:1u, needDepthTex?workH_:1u, DXGI_FORMAT_R32_FLOAT, false);
    // Valid placeholder descriptors keep disabled FG inexpensive. Enabling it
    // is a graph rebuild, so no in-flight descriptor is resized in place.
    for(size_t i=0;i<kGeneratedPoolSlots;++i){
        // DLSS compatibility binds ten full-sized resources even at 2X.
        // VFG/RIFE own only the selected multiplier's outputs; FSR/AMF FRC own one pair.
        const unsigned usedCount=(fsrEnabled()||desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdFrc)?2u:
            (desc_.frameGenerationBackend==engine::FrameGenerationBackend::Vfg||desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg||desc_.frameGenerationBackend==engine::FrameGenerationBackend::Rife)?2u*(desc_.fgMultiplier-1u):10u;
        const bool used=fgEnabled_&&i<usedCount;
        genFrame_[i]=makeTexture(context_.device(),used?workW_:1,used?workH_:1,outputFormat(),true);
        if(!genFrame_[i])return false;
    }
    nrZeroMotion_ = makeTexture(context_.device(), needZeroMotionTex?workW_:1u, needZeroMotionTex?workH_:1u, DXGI_FORMAT_R16G16_FLOAT, false);
    nrZeroDepth_ = makeTexture(context_.device(), needZeroDepthTex?workW_:1u, needZeroDepthTex?workH_:1u, DXGI_FORMAT_R32_FLOAT, false);
    nvofRawTex_ = makeTexture(context_.device(), rawW_, rawH_, DXGI_FORMAT_R16G16_SINT, false);
    nvofCostTex_ = makeTexture(context_.device(), rawW_, rawH_, DXGI_FORMAT_R8_UINT, false);
    if(flowConsistency_){
        nvofReverseTex_=makeTexture(context_.device(),rawW_,rawH_,DXGI_FORMAT_R16G16_SINT,false);
        nvofReverseCostTex_=makeTexture(context_.device(),rawW_,rawH_,DXGI_FORMAT_R8_UINT,false);
        if(!nvofReverseTex_||!nvofReverseCostTex_)return false;
    }
    nvofInA_ = makeTexture(context_.device(), nvofW_, nvofH_, DXGI_FORMAT_B8G8R8A8_UNORM, true);
    nvofInB_ = makeTexture(context_.device(), nvofW_, nvofH_, DXGI_FORMAT_B8G8R8A8_UNORM, true);

    if (!upLuma_[0] || !upLuma_[1] || !upChroma_[0] || !upChroma_[1] ||
        !upDepth_ || !upZeroDepth_ || !upZeroMotion_ ||
        !lumaTex_ || !chromaTex_ || !srcRgba_ || !workRgba_ ||
        !videoFrame_[0] || !videoFrame_[1] ||
        !flowTex_ || !depthTex_ || !genFrame_[0] || !genFrame_[1] ||
        !nrZeroMotion_ || !nrZeroDepth_ || !nvofRawTex_ || !nvofCostTex_ ||
        !nvofInA_ || !nvofInB_ || !confTex_) {
        veyra::log::error("graph", "resource allocation failed");
        return false;
    }

    // Each NR layer must have allocated its own texture set; a partial
    // allocation means a layer would run with another layer's history.
    for (auto& layer : nrInstances_) {
        if (!layer->outputFull()) { veyra::log::error("graph", "NR layer allocation failed"); return false; }
    }

    // Persistent mapping of the NV12 upload ring (before any views).
    bool uploadsMapped = true;
    for (int i = 0; i < 2; ++i) {
        if (FAILED(upLuma_[i]->Map(0, nullptr, reinterpret_cast<void**>(&mappedLuma_[i]))) ||
            FAILED(upChroma_[i]->Map(0, nullptr, reinterpret_cast<void**>(&mappedChroma_[i])))) {
            uploadsMapped = false;
        }
    }
    if (!uploadsMapped) {
        veyra::log::error("graph", "NV12 upload persistent map failed");
        return false;
    }
    veyra::log::info("graph", "NV12 upload ring persistently mapped (2 buffer sets)");
    return true;
}

bool EnhanceGraph::initZeroAndDepthTextures()
{
    // Depth constants uploaded once (copies are safe before views exist).
    const auto depthDesc = depthTex_->GetDesc();
    const auto zeroDepthDesc = nrZeroDepth_->GetDesc();
    const auto zeroMotionDesc = nrZeroMotion_->GetDesc();
    const size_t depthPitch = (size_t(depthDesc.Width) * 4 + 255) & ~size_t(255);
    const size_t zeroDepthPitch = (size_t(zeroDepthDesc.Width) * 4 + 255) & ~size_t(255);
    const size_t zeroMotionPitch = (size_t(zeroMotionDesc.Width) * 4 + 255) & ~size_t(255);
    uint8_t* d = nullptr; uint8_t* zd = nullptr; uint8_t* zm = nullptr;
    uint8_t* fd = nullptr;
    upDepth_->Map(0, nullptr, reinterpret_cast<void**>(&d));
    upZeroDepth_->Map(0, nullptr, reinterpret_cast<void**>(&zd));
    upZeroMotion_->Map(0, nullptr, reinterpret_cast<void**>(&zm));
    if(upFsrSrDepth_!=nullptr)upFsrSrDepth_->Map(0,nullptr,reinterpret_cast<void**>(&fd));
    for (uint32_t y = 0; y < depthDesc.Height; ++y) {
        float* dRow = reinterpret_cast<float*>(d + y * depthPitch);
        std::fill_n(dRow, size_t(depthDesc.Width), 0.9f); // explicit constant far depth (video content)
    }
    for (uint32_t y = 0; y < zeroDepthDesc.Height; ++y) {
        float* zdRow = reinterpret_cast<float*>(zd + y * zeroDepthPitch);
        std::fill_n(zdRow, size_t(zeroDepthDesc.Width), 0.5f); // NR zero-depth explicit fallback
    }
    std::memset(zm, 0, zeroMotionPitch * zeroMotionDesc.Height);
    upDepth_->Unmap(0, nullptr);
    upZeroDepth_->Unmap(0, nullptr);
    upZeroMotion_->Unmap(0, nullptr);
    if(upFsrSrDepth_!=nullptr){
        for(uint32_t y=0;y<fsrAuxH_;++y){
            float* row=reinterpret_cast<float*>(fd+size_t(y)*fsrSrDepthPitch_);
            for(uint32_t x=0;x<fsrAuxW_;++x)row[x]=0.9f;
        }
        upFsrSrDepth_->Unmap(0,nullptr);
    }

    Status st = Status::Ok;
    ID3D12GraphicsCommandList* list = ring_->acquire(0, st);
    if (list == nullptr) return false;
    auto uploadTex = [&](ID3D12Resource* tex, const ComPtr<ID3D12Resource>& up, DXGI_FORMAT fmt,uint32_t width=0,uint32_t height=0,size_t pitch=0) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition.pResource = tex;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = tex;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource = up.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint.Format = fmt;
        src.PlacedFootprint.Footprint.Width = width?width:workW_;
        src.PlacedFootprint.Footprint.Height = height?height:workH_;
        src.PlacedFootprint.Footprint.Depth = 1;
        src.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(pitch?pitch:dPitch_);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        D3D12_RESOURCE_BARRIER back{};
        back.Transition.pResource = tex;
        back.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        back.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        back.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1, &back);
    };
    uploadTex(depthTex_.Get(), upDepth_, DXGI_FORMAT_R32_FLOAT, uint32_t(depthDesc.Width), depthDesc.Height, depthPitch);
    uploadTex(nrZeroDepth_.Get(), upZeroDepth_, DXGI_FORMAT_R32_FLOAT, uint32_t(zeroDepthDesc.Width), zeroDepthDesc.Height, zeroDepthPitch);
    uploadTex(nrZeroMotion_.Get(), upZeroMotion_, DXGI_FORMAT_R16G16_FLOAT, uint32_t(zeroMotionDesc.Width), zeroMotionDesc.Height, zeroMotionPitch);
    // These are separate native-size resources, not aliases of NR guidance.
    // Keep uploads alive through the existing one-time initialization fence.
    std::vector<ComPtr<ID3D12Resource>> dlaaUploads;
    for(const auto& instance:dlaa_){
        if(!instance.width||instance.copy)continue;
        const size_t pitch=(size_t(instance.width)*4+255)&~size_t(255);
        for(bool depth:{false,true}){
            auto upload=makeUploadBuffer(context_.device(),pitch*instance.height);
            void* bytes=nullptr;
            if(!upload||FAILED(upload->Map(0,nullptr,&bytes))||!bytes)return false;
            std::memset(bytes,0,pitch*instance.height);
            if(depth)for(uint32_t y=0;y<instance.height;++y){
                auto* row=reinterpret_cast<float*>(static_cast<uint8_t*>(bytes)+y*pitch);
                std::fill_n(row,instance.width,0.9f);
            }
            upload->Unmap(0,nullptr);
            uploadTex(depth?instance.depth.Get():instance.zeroMotion.Get(),upload,
                depth?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R16G16_FLOAT,instance.width,instance.height,pitch);
            dlaaUploads.push_back(std::move(upload));
        }
        veyra::log::info("anti-alias",std::format("DLAA guidance initialized extent={}x{} depth=0.9 motion=0",instance.width,instance.height));
    }
    if(fsrSrZeroMotion_){void* data=nullptr;D3D12_RANGE read{0,0};if(FAILED(upFsrSrZeroMotion_->Map(0,&read,&data))||!data)return false;std::memset(data,0,fsrSrDepthPitch_*fsrAuxH_);upFsrSrZeroMotion_->Unmap(0,nullptr);uploadTex(fsrSrZeroMotion_.Get(),upFsrSrZeroMotion_,DXGI_FORMAT_R16G16_FLOAT,fsrAuxW_,fsrAuxH_,fsrSrDepthPitch_);}
    if(fsrSrDepth_!=nullptr&&upFsrSrDepth_!=nullptr){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition.pResource=fsrSrDepth_.Get();
        b.Transition.StateBefore=D3D12_RESOURCE_STATE_COMMON;
        b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=fsrSrDepth_.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource=upFsrSrDepth_.Get();
        src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint.Format=DXGI_FORMAT_R32_FLOAT;
        src.PlacedFootprint.Footprint.Width=fsrAuxW_;
        src.PlacedFootprint.Footprint.Height=fsrAuxH_;
        src.PlacedFootprint.Footprint.Depth=1;
        src.PlacedFootprint.Footprint.RowPitch=static_cast<UINT>(fsrSrDepthPitch_);
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter=D3D12_RESOURCE_STATE_COMMON;
        list->ResourceBarrier(1,&b);
    }
    // Keep recording/fence ownership in the ring. Closing this list directly
    // left slot 0 marked recording, so graph rebuild/shutdown closed it again.
    // This is the existing one-time initialization wait, never a per-pass wait.
    if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;
    // One-time static upload buffers are no longer needed once the GPU copy finishes.
    upDepth_.Reset();
    upZeroDepth_.Reset();
    upZeroMotion_.Reset();
    upFsrSrDepth_.Reset();
    upFsrSrZeroMotion_.Reset();
    veyra::log::info("graph", "depth/zero guidance textures initialized");
    return true;
}

bool EnhanceGraph::borderGuardUsesOwnFastFlow() const
{
    // On NVIDIA GPUs with dedicated Optical Flow Accelerator (OFA) silicon, NVOF runs off-SM
    // and measured faster than SM compute at 4K60 2X (75.09 vs 71.36 fps on RTX 5070).
    // Use direct-queue BorderGuardFastFlow automatically when hardware NVOF is not used
    // (AMD/Intel or non-NVIDIA optical flow backend), or when explicitly requested via env.
    static const bool forceBorderNvof = GetEnvironmentVariableW(L"VEYRA_TEST_BORDER_GUARD_NVOF", nullptr, 0) > 0;
    static const bool forceBorderFast = GetEnvironmentVariableW(L"VEYRA_BORDER_GUARD_FAST", nullptr, 0) > 0;
    if (forceBorderNvof) return false;
    const bool hasNvidiaOfa = (context_.adapter().vendorId == 0x10DE) &&
        (desc_.opticalFlowBackend == engine::OpticalFlowBackend::Nvidia);
    if (hasNvidiaOfa && !forceBorderFast) return false;
    return fgEnabled_ && !presentSinkFg() && desc_.fgBorderGuard &&
        desc_.borderGuardOwnHalfFlow && !desc_.stillImage && !desc_.noFeatures;
}

bool EnhanceGraph::ensureComparisonReferences()
{
    if (sourceReferences_[0] && sourceReferences_[1] && baseReferences_[0] && baseReferences_[1]) return true;
    const bool directBase = (workRgba_.Get() == srcRgba_.Get());
    const bool anyColor = desc_.color.enabled || std::any_of(desc_.additionalColors.begin(),
        desc_.additionalColors.begin() + desc_.additionalColorCount, [](const auto& s) { return s.enabled; });
    for (unsigned i = 0; i < 2; ++i) {
        if (!sourceReferences_[i]) sourceReferences_[i] = makeTexture(context_.device(), srcW_, srcH_, DXGI_FORMAT_R16G16B16A16_FLOAT, false);
        if (!baseReferences_[i]) baseReferences_[i] = (directBase && !anyColor) ? sourceReferences_[i] : makeTexture(context_.device(), workW_, workH_, DXGI_FORMAT_R16G16B16A16_FLOAT, false);
        if (!sourceReferences_[i] || !baseReferences_[i]) return false;
    }
    return true;
}

bool EnhanceGraph::amdObjectFlowActive() const
{
    return amdPyr_ && amdPyr_->objectMask() && amdPyr_->motion();
}

bool EnhanceGraph::amdPlaneMotionActive() const
{
    return amdPyr_ && amdPyr_->motion() != nullptr;
}

bool EnhanceGraph::createFgMotionResources()
{
    // Issue #391 plane/object flow supplies a complete FG field (48px plain or
    // masked blur); disable generic FlowRefine/FlowClaim whenever it is active,
    // or when init-time pyramid fallback kept saved zero motion, unless RDNA4
    // AMD NR Fast History itself needs the refined shared flow.
    if((amdPlaneMotionActive()||fgMotionFallbackToZero_)&&!amdNrMotionRefine_)
        flowRefine_=flowConsistency_=flowClaims_=refinedSharedFlow_=subpixelFlow_=false;
    const bool needBaseFlow=(!flowRefine_&&!amdPlaneMotionActive()&&effectiveFgUsesFlow()&&(presentSinkFg()||fgEnabled_||hudProtect_!=nullptr))||
        (srEnabled_&&desc_.srUsesFlow()&&desc_.finalSrQuality()==0);
    baseFlow_=makeTexture(context_.device(),needBaseFlow?workW_:1u,needBaseFlow?workH_:1u,DXGI_FORMAT_R16G16_FLOAT,true);
    if(!baseFlow_)return false;
    hasBaseFlow_=needBaseFlow;
    if(flowRefine_){
        fgFlowRefined_=makeTexture(context_.device(),nvofW_,nvofH_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        fgFlowFilled_=makeTexture(context_.device(),nvofW_,nvofH_,DXGI_FORMAT_R16G16_FLOAT,true);
        fgBaseFlow_=makeTexture(context_.device(),workW_,workH_,DXGI_FORMAT_R16G16_FLOAT,true);
        if(!fgFlowRefined_||!fgFlowFilled_||!fgBaseFlow_)return false;
        if(subpixelFlow_){
            fgFlowSubpixel_=makeTexture(context_.device(),nvofW_,nvofH_,DXGI_FORMAT_R16G16_FLOAT,true);
            if(!fgFlowSubpixel_)return false;
        }
        if(flowClaims_){
            fgFlowClaims_=makeTexture(context_.device(),nvofW_,nvofH_,DXGI_FORMAT_R32_UINT,true);
            fgFlowAgreement_=makeTexture(context_.device(),nvofW_,nvofH_,DXGI_FORMAT_R16_FLOAT,true);
            if(!fgFlowClaims_||!fgFlowAgreement_)return false;
        }
    }
    if(presentSinkFg()||(fgEnabled_&&desc_.frameGenerationBackend!=engine::FrameGenerationBackend::Vfg&&desc_.frameGenerationBackend!=engine::FrameGenerationBackend::AmdVfg))
        veyra::log::info("graph",std::format("{} FG motion: {}",presentSinkFg()?"present-sink":"graph",
            amdObjectFlowActive()?(amdPyr_->objectMaskBlurActive()?"AMD object flow (48px masked blur)":"AMD object flow (plain blur)"):
            amdPlaneMotionActive()?(amdPyr_->planeBlurActive()?"AMD plane flow (48px plain blur)":"AMD plane flow"):
            !effectiveFgUsesFlow()?"zero":
            flowConsistency_?"refined NVOF (FlowRefine+FlowFill, forward-backward)":
            flowClaims_?"refined FidelityFX (FlowRefine+FlowClaim+FlowFill)":!flowRefine_?"validated flow":
            desc_.opticalFlowBackend==engine::OpticalFlowBackend::AmdFidelityFx?"refined FidelityFX (FlowRefine+FlowFill)":"refined NVOF (FlowRefine+FlowFill)"));
    if(nrEnabled_&&lmxxfNr_)
        veyra::log::info("graph",std::format("AMD NR motion: {}{}",!nvofStandalone_||!desc_.nrUsesFlow()?"none":refinedSharedFlow_?"refined FidelityFX (FlowRefine+FlowClaim+FlowFill)":"densified flow (block vectors)",
            refinedSharedFlow_&&subpixelFlow_?" + sub-pixel LK":""));
    if(srEnabled_&&desc_.srUsesFlow()&&nvofStandalone_)
        veyra::log::info("graph",std::format("SR motion: {}",refinedSharedFlow_&&!srDensifiedFlow_?(subpixelFlow_?"refined FidelityFX + sub-pixel LK":"refined FidelityFX"):"densified flow (block vectors)"));
    return true;
}

bool EnhanceGraph::needsExternalFlow() const
{
    // FSR needs external flow even with NR/SR and standalone guidance off.
    // Keep the zero-motion, VFG, and sole-consumer fast-border-guard paths free of an unused optical-flow session.
    const bool inGraphFgFlow=fgEnabled_&&desc_.fgUsesFlow()&&
        (desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss||desc_.frameGenerationBackend==engine::FrameGenerationBackend::Anr||engine::fsrFrameGeneration(desc_.frameGenerationBackend));
    // DirectML VFG (NVIDIA vfgPerfOptimized & AMD VFG) keeps its warps off the source's dark rim
    // inside VfgAmdFinalMerge/VfgAmdMedFinalWarp using the model's own 4-tap dense flow, so it
    // needs no external NVOF pass for the border guard.
    const bool dmlVfgNativeBorder=fgEnabled_&&(amdVfgEnabled()||(desc_.frameGenerationBackend==engine::FrameGenerationBackend::Vfg&&vfgShouldUseDml()));
    const bool borderGuardFlow=fgEnabled_&&!presentSinkFg()&&desc_.fgBorderGuard&&!dmlVfgNativeBorder&&!desc_.stillImage&&!borderGuardUsesOwnFastFlow();
    // DLAA takes its motion from the same flow.
    return !desc_.noFeatures && !desc_.stillImage && (nvofStandalone_ ||
        (presentSinkFg() && desc_.fgUsesFlow()) || inGraphFgFlow || borderGuardFlow ||
        (srEnabled_ && desc_.srUsesFlow() && temporalSrPass(desc_)) || dlaaRequested());
}

bool EnhanceGraph::prepareNvofGrid()
{
    nvofGrid_ = engine::kDefaultNvidiaFlowGrid;
    if (desc_.opticalFlowBackend != engine::OpticalFlowBackend::Nvidia ||
        !context_.adapter().isNvidia || !needsExternalFlow()) return true;
    uint32_t requested = desc_.nvidiaFlowGrid;
    // Keep the existing diagnostic override for the bounded GPU experiments.
    wchar_t overrideGrid[4]{};
    if (GetEnvironmentVariableW(L"VEYRA_TEST_NVOF_GRID", overrideGrid, 4) == 1) {
        const auto value = static_cast<uint32_t>(overrideGrid[0] - L'0');
        if (engine::validNvidiaFlowGrid(value)) requested = value;
    }
    if (!engine::validNvidiaFlowGrid(requested)) return false;
    if (requested == nvofGrid_) return true;
    nvof_ = std::make_unique<ngx::NvOfSession>();
    Status status = Status::Ok;
    if (!nvof_->prepare(context_.device(), nvofW_, nvofH_, requested, status, true)) return false;
    nvofGrid_ = nvof_->caps().selectedGrid;
    return true;
}

bool EnhanceGraph::initNvof()
{
    if(desc_.stillImage){mvecSource_="single-image (no temporal motion)";return true;}
    if (!needsExternalFlow()) {
        mvecSource_="zero motion (no external flow consumer)";
        veyra::log::info("graph", "optical-flow session skipped: no external motion consumer");
        return true;
    }
    if(desc_.opticalFlowBackend==engine::OpticalFlowBackend::GpuDis){
        gpuDis_=std::make_unique<guidance::GpuDisOpticalFlow>();
        if(!gpuDis_->initialize(context_.device(),nvofW_,nvofH_))return false;
        mvecSource_="gpu-dis FAST + bidirectional/photometric confidence";
        return true;
    }
    if(desc_.opticalFlowBackend==engine::OpticalFlowBackend::AmdFidelityFx){
        amdOf_=std::make_unique<guidance::AmdOpticalFlow>();
        if(!amdOf_->initialize(context_.device(),nvofW_,nvofH_))return false;
        amdRawVectors_=amdOf_->vectors();
        nvofRawTex_=amdRawVectors_;rawW_=amdOf_->width();rawH_=amdOf_->height();selectedGrid_=8;
        mvecSource_="amd-fidelityfx + photometric confidence";
        wchar_t envPyr[4]{}, envPlane[4]{};
        const bool fgWantsFlow=(presentSinkFg()||fgEnabled_)&&desc_.fgUsesFlow();
        const bool wantPyr=desc_.amdFlowPyramid||(GetEnvironmentVariableW(L"VEYRA_AMD_FLOW_PYRAMID",envPyr,4)>0&&envPyr[0]==L'1');
        const bool wantPlane=fgWantsFlow||(GetEnvironmentVariableW(L"VEYRA_AMD_FLOW_PLANE",envPlane,4)>0&&envPlane[0]==L'1');
        const bool wantObject=desc_.amdFlowObject&&(presentSinkFg()||fgEnabled_)&&desc_.fgUsesFlow();
        if(wantObject&&desc_.amdObjectShaderRequired&&!desc_.amdObjectShader)
            veyra::log::info("amd-object-flow","background shader pending or unavailable; falling back to plain 48px plane flow");
        if(wantObject&&(!desc_.amdObjectShaderRequired||desc_.amdObjectShader)){
            auto object=std::make_unique<AmdFlowPyramid>();
            if(object->initialize(context_.device(),nvofW_,nvofH_,rawW_,rawH_,nvofInA_.Get(),nvofInB_.Get(),amdRawVectors_,true)&&
               object->enablePlane(workW_,workH_,desc_.amdObjectShader.get())&&object->objectMask()&&object->objectConfidence()){
                std::array<ComPtr<ID3D12Resource>,2> masks,confidence;
                bool ready=true;
                if(presentSinkFg()){
                    const auto maskDesc=object->objectMask()->GetDesc();
                    for(unsigned i=0;i<masks.size();++i){
                        masks[i]=makeTexture(context_.device(),uint32_t(maskDesc.Width),maskDesc.Height,DXGI_FORMAT_R8_UNORM,false);
                        confidence[i]=makeTexture(context_.device(),1,1,DXGI_FORMAT_R32G32B32A32_FLOAT,false);
                        ready=ready&&masks[i]&&confidence[i];
                    }
                }
                if(ready){
                    amdPyr_=std::move(object);
                    amdPyrFrames_=0;
                    amdObjectMask_=std::move(masks);
                    amdObjectConfidence_=std::move(confidence);
                    // Unconditional (matches obj8 line 4254): feed pyramid-stabilized block
                    // vectors to NR, HudProtect and BorderGuard instead of raw FidelityFX.
                    nvofRawTex_=amdPyr_->output();
                    mvecSource_+=amdPyr_->planeBlurActive()
                        ? (amdPyr_->objectMaskBlurActive()
                            ? " + foreground motion (object-8)"
                            : " + foreground motion (object-8, plain 48px blur)")
                        : " + foreground motion (object-8, blur off)";
                    veyra::log::info("amd-object-flow",std::format("active flow={}x{} work={}x{} xessDepth={} blur={} maskBlur={}",
                        nvofW_,nvofH_,workW_,workH_,presentSinkFg(),amdPyr_->planeBlurActive(),amdPyr_->objectMaskBlurActive()));
                    return true;
                }
            }
            veyra::log::warn("amd-object-flow",std::format("unavailable at {}x{}; trying plain 48px plane flow",nvofW_,nvofH_));
        }
        // Run plain-blur AmdFlowPyramid when explicitly requested OR as graceful fallback
        // while amdFlowObject PSO compiles or when object extent exceeds AmdThinGrow limits.
        if(wantPyr||wantObject){
            amdPyr_=std::make_unique<AmdFlowPyramid>();amdPyrFrames_=0;
            if(amdPyr_->initialize(context_.device(),nvofW_,nvofH_,rawW_,rawH_,nvofInA_.Get(),nvofInB_.Get(),amdRawVectors_,false)){
                nvofRawTex_=amdPyr_->output();
                mvecSource_+=" + flow pyramid";
                if(wantPlane&&amdPyr_->enablePlane(workW_,workH_)){
                    mvecSource_+=amdPyr_->planeBlurActive()
                        ? " + affine planes + 48px plain blur"
                        : " + affine planes";
                }
            }else{
                amdPyr_.reset();
            }
            veyra::log::info("amd-of",std::format("flow pyramid (phase correlation 1024 + windows 512/256/128/64 + temporal, plane={} blur={}) {}",
                amdPlaneMotionActive(),amdPyr_&&amdPyr_->planeBlurActive(),amdPyr_?"enabled":"unavailable"));
        }
        if(!amdPlaneMotionActive()&&desc_.fgMotionFallback&&
           !engine::motionUsesFlow(*desc_.fgMotionFallback,desc_.frameGenerationBackend)){
            fgMotionFallbackToZero_=true;
            veyra::log::warn("amd-of","AMD pyramid unavailable at this extent; keeping saved zero FG motion instead of raw FidelityFX");
        }
        return true;
    }
    if (!nvof_) nvof_ = std::make_unique<ngx::NvOfSession>();
    if (nvofOutFence_ == nullptr) {
        if (FAILED(context_.device()->CreateFence(0, D3D12_FENCE_FLAG_NONE,
                IID_PPV_ARGS(&nvofOutFence_)))) {
            veyra::log::error("graph", "NVOF out fence creation failed");
            return false;
        }
    }
    if (nvofOutEvent_ == nullptr) {
        nvofOutEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    ngx::NvOfSession::Desc nd{};
    nd.width = nvofW_; nd.height = nvofH_;
    nd.inFence = context_.fence();
    nd.outFence = nvofOutFence_.Get();
    nd.gridSize = nvofGrid_;
    nd.quality = uint32_t(desc_.borderGuardOwnHalfFlow ? engine::FlowQuality::Performance : desc_.flowQuality);
    // s6 contract: B8G8R8A8 inputs, raw R16G16_SINT + R8_UINT cost at grid
    // extent, passed explicitly; allocation failure = fail closed.
    if(flowConsistency_){nd.reverseFlow=nvofReverseTex_.Get();nd.reverseCost=nvofReverseCostTex_.Get();}
    Status st = Status::Ok;
    if (!nvof_->initialize(context_.device(), nvofInA_.Get(), nvofInB_.Get(),
            nvofRawTex_.Get(), nvofCostTex_.Get(), nd, st)) {
        veyra::log::error("graph", "NVOF init failed");
        return false;
    }
    selectedGrid_ = nvof_->caps().selectedGrid;
    veyra::log::info("graph", std::format("NVIDIA optical-flow grid requested={} active={} raw={}x{}",
        desc_.nvidiaFlowGrid, selectedGrid_, rawW_, rawH_));
    return true;
}

Extent EnhanceGraph::firstSrMotionExtent() const
{
    if(!srEnabled_)return {};
    if(desc_.firstSrRuns(0))return {desc_.firstSrWidth,desc_.firstSrHeight};
    const bool usesSourceMotion=desc_.dualSr?
        (desc_.firstSrRuns(engine::kVideoSrFsr)||desc_.firstSrRuns(engine::kVideoSrXess)||desc_.firstSrRuns(engine::kVideoSrFsr4)):
        engine::lowResolutionMotionSr(desc_.videoSrQuality);
    // FSR, XeSS and FSR4 expect motion vectors in render-resolution pixels.
    if(usesSourceMotion&&desc_.srUsesFlow()&&(nvofW_!=srcW_||nvofH_!=srcH_))return {srcW_,srcH_};
    return {};
}

bool EnhanceGraph::fsrSrEnabled() const
{
    // Every requested FSR pass exists (double SR may run FSR in either pass).
    const bool finalFsr=desc_.finalSrQuality()==engine::kVideoSrFsr,firstFsr=desc_.firstSrRuns(engine::kVideoSrFsr);
    if(!finalFsr&&!firstFsr)return false;
    return (!finalFsr||(fsrSrBackend_!=nullptr&&fsrSrBackend_->created()))&&
           (!firstFsr||(firstFsrSrBackend_!=nullptr&&firstFsrSrBackend_->created()));
}

bool EnhanceGraph::fsr4SrEnabled() const
{
    const bool finalF=desc_.finalSrQuality()==engine::kVideoSrFsr4,firstF=desc_.firstSrRuns(engine::kVideoSrFsr4);
    if(!finalF&&!firstF)return false;
    return (!finalF||(fsr4SrBackend_!=nullptr&&fsr4SrBackend_->created()))&&
           (!firstF||(firstFsr4SrBackend_!=nullptr&&firstFsr4SrBackend_->created()));
}

void EnhanceGraph::applyAdaMfgUnlock()
{
    const auto& adapter = context_.adapter();
    // Hard architecture gate: 50 series keeps its native multi-frame path and is
    // never patched, and no other architecture is in scope either.
    // VEYRA_TEST_FORCE_ADA_UNLOCK runs the same patch on a non-Ada host so the
    // edit itself can be checked without 40-series hardware; never a product path.
    wchar_t forced[2]{};
    const bool forceOnAnyAdapter=GetEnvironmentVariableW(L"VEYRA_TEST_FORCE_ADA_UNLOCK",forced,2)>0;
    if (!forceOnAnyAdapter&&!ngx::AdaMfgUnlock::adapterIsAda(adapter.vendorId, adapter.deviceId)) {
        return;
    }
    wchar_t disabled[2]{};
    if (GetEnvironmentVariableW(L"VEYRA_DISABLE_ADA_MFG_UNLOCK", disabled, 2) > 0) {
        veyra::log::warn("ada-mfg", "multi-frame unlock disabled by VEYRA_DISABLE_ADA_MFG_UNLOCK");
        return;
    }
    const auto modulePath = std::filesystem::path(desc_.runtimeAbsPath) / L"nvngx_dlssg.dll";
HMODULE module = fgCompatibility_ ? fgCompatibility_->provider() : nullptr;
    if (module == nullptr) {
        veyra::log::warn("ada-mfg", std::format("DLSS-G runtime could not be opened for the unlock (path={} win32={})",
                                                veyra::runtime::pathUtf8(modulePath), GetLastError()));
        return;
    }
    const auto scan = ngx::AdaMfgUnlock::scan(module);
    if (!scan.moduleValid || scan.archGateSites < ngx::AdaMfgUnlock::kMinArchGateSites ||
        scan.archGateSites > ngx::AdaMfgUnlock::kMaxArchGateSites ||
        scan.mfgGateSites != ngx::AdaMfgUnlock::kExpectedMfgGateSites || !scan.mfgGateValid ||
        scan.descriptorSlots == 0 ||
        scan.ptxBytes != ngx::AdaMfgUnlock::kExpectedPtxBytes ||
        scan.midpointCount != ngx::AdaMfgUnlock::kExpectedMidpoints || !scan.joinLabelUnique) {
        veyra::log::warn("ada-mfg", std::format("unlock refused: runtime build does not match the audited structure ({})",
                                                scan.detail));
        return;
    }
    const auto state = ngx::AdaMfgUnlock::apply(module, true);
    veyra::log::info("ada-mfg", std::format("adapter deviceId=0x{:04X} unlock applied={} gates={} mfgGate={} descriptors={} kernel={} ({})",
                                            adapter.deviceId, state.applied ? 1 : 0, state.archGateSites,
                                            state.mfgGatePatched ? 1 : 0, state.descriptorSlots,
                                            state.kernelPatched ? 1 : 0,
                                            std::string(state.detail.begin(), state.detail.end())));
}

// Must run before the NGX core initializes the DLSS-G provider: the provider
// resolves NvAPI_GPU_GetArchInfo once during its own initialization and caches
// the resulting architecture decision, so installing the spoof afterwards has
// no effect (measured 2026-09-17 on the local 5070: the cached entry was
// already populated and the capability verdict stayed unchanged).
void EnhanceGraph::prepareAmpereFgSpoof()
{
    if (!fgEnabled_ || desc_.frameGenerationBackend != engine::FrameGenerationBackend::Dlss) {
        return;
    }
    wchar_t disabled[2]{};
    if (GetEnvironmentVariableW(L"VEYRA_DISABLE_AMPERE_MFG_UNLOCK", disabled, 2) > 0) {
        return;
    }
    const auto& adapter = context_.adapter();
    wchar_t forced[2]{};
    const bool forceOnAnyAdapter = GetEnvironmentVariableW(L"VEYRA_TEST_FORCE_AMPERE_UNLOCK", forced, 2) > 0;
    if (!forceOnAnyAdapter && !ngx::AmpereMfgUnlock::adapterIsAmpere(adapter.vendorId, adapter.deviceId)) {
        return;
    }

    const auto modulePath = std::filesystem::path(desc_.runtimeAbsPath) / L"nvngx_dlssg.dll";
HMODULE module = fgCompatibility_ ? fgCompatibility_->provider() : nullptr;
    if (module == nullptr) {
        veyra::log::warn("ampere-mfg", std::format("DLSS-G runtime could not be preloaded for the architecture spoof (path={} win32={})",
                                                   veyra::runtime::pathUtf8(modulePath), GetLastError()));
        return;
    }
    // Preserve real architecture for DL4RT's hardware-specific network choice.
    // Upstream changes capability policy independently of the NVAPI query.
    // Architecture substitution remains available only for diagnostic tests.
    uint32_t spoofArchitecture = 0;
    {
        wchar_t overrideText[16]{};
        if (GetEnvironmentVariableW(L"VEYRA_TEST_NVAPI_SPOOF_ARCH", overrideText, 16) > 0) {
            spoofArchitecture = static_cast<uint32_t>(std::wcstoul(overrideText, nullptr, 0));
        }
    }
    if (spoofArchitecture == 0) {
        veyra::log::info("ampere-mfg", "preserving real NVAPI architecture; applying scoped compatibility policy only");
        return;
    }
    ampereSpoofed_ = ngx::NvapiArchSpoof::install(module, spoofArchitecture);
    if (!ampereSpoofed_) {
        const auto state = ngx::NvapiArchSpoof::snapshot();
        veyra::log::warn("ampere-mfg", std::format("NVAPI architecture spoof unavailable ({}); the arch-gate retarget will be used instead",
                                                   std::string(state.detail.begin(), state.detail.end())));
    }
}

void EnhanceGraph::applyAmpereMfgUnlock()
{
    const auto& adapter = context_.adapter();
    // Hard architecture gate: only RTX 30 (Ampere GA10x) takes this path. Ada
    // keeps its own unlock and Blackwell keeps its native multi-frame path.
    // VEYRA_TEST_FORCE_AMPERE_UNLOCK exists so the patch itself can be checked
    // on a non-Ampere host; it is not enabled in a product session.
    wchar_t forced[2]{};
    const bool forceOnAnyAdapter=GetEnvironmentVariableW(L"VEYRA_TEST_FORCE_AMPERE_UNLOCK",forced,2)>0;
    if (!forceOnAnyAdapter&&!ngx::AmpereMfgUnlock::adapterIsAmpere(adapter.vendorId, adapter.deviceId)) {
        return;
    }
    wchar_t disabled[2]{};
    if (GetEnvironmentVariableW(L"VEYRA_DISABLE_AMPERE_MFG_UNLOCK", disabled, 2) > 0) {
        veyra::log::warn("ampere-mfg", "RTX 30 sm_86 unlock disabled by VEYRA_DISABLE_AMPERE_MFG_UNLOCK");
        return;
    }
    const auto modulePath = std::filesystem::path(desc_.runtimeAbsPath) / L"nvngx_dlssg.dll";
HMODULE module = fgCompatibility_ ? fgCompatibility_->provider() : nullptr;
    if (module == nullptr) {
        veyra::log::warn("ampere-mfg", std::format("DLSS-G runtime could not be opened for the RTX 30 unlock (path={} win32={})",
                                                   veyra::runtime::pathUtf8(modulePath), GetLastError()));
        return;
    }
    const auto scan = ngx::AmpereMfgUnlock::scan(module);
    if (!scan.moduleValid || !scan.identityMatched ||
        scan.slotRuns != ngx::AmpereMfgUnlock::kExpectedSlotRuns ||
        scan.slotPointers != ngx::AmpereMfgUnlock::kExpectedSlotRuns *
                                 ngx::AmpereMfgUnlock::kExpectedSlotsPerRun ||
        scan.programFatbins != ngx::AmpereMfgUnlock::kExpectedProgramFatbins ||
        scan.networkFatbins != ngx::AmpereMfgUnlock::kExpectedRdataNetworkFatbins ||
        scan.auxFatbins != ngx::AmpereMfgUnlock::kExpectedAuxFatbins ||
        scan.leaSites != ngx::AmpereMfgUnlock::kExpectedLeaSites ||
        scan.archGateSites < ngx::AmpereMfgUnlock::kMinArchGateSites ||
        scan.archGateSites > ngx::AmpereMfgUnlock::kMaxArchGateSites ||
        !scan.temporalSlotUnique) {
        veyra::log::warn("ampere-mfg", std::format("unlock refused: runtime build does not match the audited structure ({})",
                                                   scan.detail));
        return;
    }
    // The spoof was installed before the provider was initialized (see
    // prepareAmpereFgSpoof). When it is active the provider's own 0x1b0 compare
    // must stay byte-identical so the reported architecture matches it; only
    // the kernel rewrite runs here. Without the spoof the old retarget is kept.
    const auto spoofState = ngx::NvapiArchSpoof::snapshot();
    const bool spoofed = ampereSpoofed_ && spoofState.installed;
    const auto state = ngx::AmpereMfgUnlock::apply(module, !spoofed, adapter.luid);
    veyra::log::info("ampere-mfg", std::format("adapter deviceId=0x{:04X} unlock applied={} spoofed={} reportedArch=0x{:X} runs={} slots={} inventoryFatbins={} inventoryLea={} gates={} ({})",
                                               adapter.deviceId, state.applied ? 1 : 0,
                                               spoofed ? 1 : 0, spoofState.reportedArchitecture, state.slotRuns,
                                               state.slotPointers,
                                               state.programFatbins + state.networkFatbins + state.auxFatbins,
                                               state.leaSites, state.archGateSites,
                                               std::string(state.detail.begin(), state.detail.end())));
}

bool EnhanceGraph::initSpatialSr()
{
    if (!srEnabled_ || desc_.noFeatures) return true;
    const auto create = [&](unsigned index, uint32_t quality, Extent input, Extent output) {
        if (quality == engine::kVideoSrNis) {
            nisSr_[index] = std::make_unique<NisScaler>();
            return nisSr_[index]->initialize(context_.device(), *ring_, input, output, desc_.hdrWorking(), desc_.nisSharpness);
        }
        if (engine::amdVideoSr(quality)) {
            if (context_.adapter().vendorId != 0x1002) {
                veyra::log::error("amf-video-sr", "the graph must run on an AMD adapter");
                return false;
            }
            auto* device=context_.device();
            amfSr_[index] = std::make_unique<gfx::AmfVideoSrBackend>();
            if(!amfSr_[index]->initialize(device,ring_->queue(),input.width,input.height,output.width,output.height,false))
                return false;
            // AMF VideoSR SDR filtering works on sRGB codes. Retain FP16
            // storage to preserve precision through the paired transfers.
            if(desc_.hdrWorking())return true;
            constexpr auto format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            amfSrCodedInput_[index]=makeTexture(device,input.width,input.height,format,true);
            amfSrCodedOutput_[index]=makeTexture(device,output.width,output.height,format,false);
            if(!amfSrCodedInput_[index]||!amfSrCodedOutput_[index])return false;
            if(amfSrTransfer_.heap)return true;
            std::vector<uint8_t> bytes;
            return amfSrTransfer_.loadShader("ScaleBlit.dxil",bytes)&&
                   amfSrTransfer_.create(device,bytes,ring_->slotCount()*4,1,1);
        }
        return true;
    };
    if ((desc_.dualSr && desc_.firstSrEnlarges() &&
         !create(0, desc_.videoSrQuality, {srcW_, srcH_}, {desc_.firstSrWidth, desc_.firstSrHeight})) ||
        !create(1, desc_.finalSrQuality(), {srInW_, srInH_}, {srOutW_, srOutH_})) {
        failedBackend_ = engine::FailedBackend::Sr;
        return false;
    }
    return true;
}

void EnhanceGraph::transferAmfSdr(ID3D12GraphicsCommandList* list,unsigned slot,
                                  ID3D12Resource* source,ID3D12Resource* destination,bool encode) {
    // A list may decode stage 1 and then encode stage 2 before submission.
    const unsigned table=slot*4+(encode?0:2);
    stager_.stageSrv(source,nullptr,amfSrTransfer_.heap.Get(),table);
    makeUav(context_.device(),destination,destination->GetDesc().Format,cpuHandleOf(amfSrTransfer_,table+1));
    tracker_.transition(list,source,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker_.transition(list,destination,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const auto extent=destination->GetDesc();
    const float w=uintBits(uint32_t(extent.Width)),h=uintBits(extent.Height);
    const float constants[8]={w,h,w,h,encode?1.f:-1.f,0,0,0};
    amfSrTransfer_.bind(list,constants,gpuHandleOf(amfSrTransfer_,table).ptr,gpuHandleOf(amfSrTransfer_,table+1).ptr);
    list->Dispatch((uint32_t(extent.Width)+15)/16,(extent.Height+15)/16,1);
    tracker_.transition(list,destination,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}

bool EnhanceGraph::initFsrSr()
{
    if (!fsrSrRequested()) return true;
    // The provider generation is chosen at creation time; the inventory and the
    // requested mode are logged by the backend so an artifact report is diagnosable.
    veyra::log::info("fsr-sr", std::format("requested version={}", uint32_t(desc_.fsrSrVersion)));
    if (desc_.noFeatures) {
        veyra::log::warn("fsr-sr", "feature-disabled configuration: AMD FSR upscaling skipped");
        return true;
    }
    // HDR (field report 2026-11-08: an HDR source turned FSR SR off). The
    // working color is linear BT.709 scRGB FP16, 1 = 80 nits, the same texture
    // DLSS SR takes with its HDR flag; FSR takes it with its high-dynamic-range
    // flag and returns the same linear contract (checked against the source by
    // exact-area reduction, out-of-BT.709 colours included:
    // docs/RECORD_HDR_DLAA_2026-11-08.md).
    const bool hdr=desc_.hdrWorking();
    failedBackend_=engine::FailedBackend::Sr;
    // Double SR may run FSR in either pass, each with its own context and history:
    // the final pass renders the reduced first result, the first pass the source.
    const bool finalFsr=desc_.finalSrQuality()==engine::kVideoSrFsr,firstFsr=desc_.firstSrRuns(engine::kVideoSrFsr);
    const uint32_t renderW=desc_.dualSr?srInW_:srcW_,renderH=desc_.dualSr?srInH_:srcH_;
    const auto versionMode=static_cast<gfx::FsrSrVersionMode>(uint32_t(desc_.fsrSrVersion));
    const auto create=[&](std::unique_ptr<gfx::FsrSrBackend>& backend,uint32_t inW,uint32_t inH,uint32_t outW,uint32_t outH,const char* pass){
        backend=std::make_unique<gfx::FsrSrBackend>();
        if(!backend->initialize(context_.device(),inW,inH,outW,outH,hdr,versionMode)){
            backend.reset();
            // The engine checks fsrSrRequested() && !fsrSrEnabled() after the graph
            // is created and disables the stage with a user-visible warning, so a
            // missing local runtime never blocks basic playback.
            veyra::log::error("fsr-sr", std::format("AMD FSR upscaling unavailable{}; the engine will disable the stage",pass));
            return false;
        }
        veyra::log::info("fsr-sr", std::format("selected{} render={}x{} output={}x{} provider={} hdr={}",pass,inW,inH,outW,outH,backend->providerVersion(),hdr));
        return true;
    };
    if(finalFsr&&!create(fsrSrBackend_,renderW,renderH,workW_,workH_,desc_.dualSr?" second pass":"")){failedBackend_=engine::FailedBackend::None;return true;}
    if(firstFsr&&!create(firstFsrSrBackend_,srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight," first pass")){failedBackend_=engine::FailedBackend::None;return true;}
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::initXessSr()
{
    if(!srEnabled_||desc_.noFeatures||desc_.stillImage)return true;
    const bool final=desc_.finalSrQuality()==engine::kVideoSrXess;
    const bool first=desc_.firstSrRuns(engine::kVideoSrXess);
    if(!final&&!first)return true;
    failedBackend_=engine::FailedBackend::Sr;
    const auto create=[this](std::unique_ptr<gfx::XessSrBackend>& backend,uint32_t inW,uint32_t inH,uint32_t outW,uint32_t outH){
        auto pending=std::make_unique<gfx::XessSrBackend>();
        if(!pending->initialize(context_.device(),inW,inH,outW,outH))return false;
        backend=std::move(pending);
        return true;
    };
    if(final&&!create(xessSrBackend_,desc_.dualSr?srInW_:srcW_,desc_.dualSr?srInH_:srcH_,workW_,workH_))return false;
    if(first&&!create(firstXessSrBackend_,srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight))return false;
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::initFsr4Sr()
{
    if (!fsr4SrRequested()) return true;
    if (desc_.noFeatures) {
        veyra::log::warn("fsr4-sr", "feature-disabled configuration: FSR4 upscaling skipped");
        return true;
    }
    const bool hdr=desc_.hdrWorking();
    failedBackend_=engine::FailedBackend::Sr;
    const bool finalF=desc_.finalSrQuality()==engine::kVideoSrFsr4,firstF=desc_.firstSrRuns(engine::kVideoSrFsr4);
    const uint32_t renderW=desc_.dualSr?srInW_:srcW_,renderH=desc_.dualSr?srInH_:srcH_;
    const auto create=[&](std::unique_ptr<gfx::Fsr4SrBackend>& backend,uint32_t inW,uint32_t inH,uint32_t outW,uint32_t outH,const char* pass){
        backend=std::make_unique<gfx::Fsr4SrBackend>();
        if(!backend->initialize(context_.device(),inW,inH,outW,outH,hdr)){
            backend.reset();
            veyra::log::error("fsr4-sr",std::format("FSR4 upscaling unavailable{}; the engine will disable the stage",pass));
            return false;
        }
        veyra::log::info("fsr4-sr",std::format("selected{} render={}x{} output={}x{} provider={} hdr={}",pass,inW,inH,outW,outH,backend->providerVersion(),hdr));
        return true;
    };
    if(finalF&&!create(fsr4SrBackend_,renderW,renderH,workW_,workH_,desc_.dualSr?" second pass":"")){failedBackend_=engine::FailedBackend::None;return true;}
    if(firstF&&!create(firstFsr4SrBackend_,srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight," first pass")){failedBackend_=engine::FailedBackend::None;return true;}
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::fsrActive() const { return fsrFgBackend_&&fsrFgBackend_->available(); }
const char* EnhanceGraph::fsrProviderVersion() const { return fsrFgBackend_?fsrFgBackend_->providerVersion():""; }
const char* EnhanceGraph::fsrSrProviderVersion() const {
    if (fsrSrBackend_ && fsrSrBackend_->created()) return fsrSrBackend_->providerVersion();
    if (firstFsrSrBackend_ && firstFsrSrBackend_->created()) return firstFsrSrBackend_->providerVersion();
    if (fsr4SrBackend_ && fsr4SrBackend_->created()) return fsr4SrBackend_->providerVersion();
    if (firstFsr4SrBackend_ && firstFsr4SrBackend_->created()) return firstFsr4SrBackend_->providerVersion();
    return "";
}
bool EnhanceGraph::initFsrFg() {
    if(!fsrEnabled()||!fgEnabled_)return true;
    failedBackend_=engine::FailedBackend::Fg;
    if(desc_.fgMultiplier!=2){
        veyra::log::error("fsr-fg","FSR frame generation requires 2X");return false;
    }
    fsrFgBackend_=std::make_unique<gfx::FsrFgPresenter>();
    if(!fsrFgBackend_->initializeIndependent(context_.device(),workW_,workH_,outputFormat(),
            desc_.frameGenerationBackend==engine::FrameGenerationBackend::Fsr4))return false;
    failedBackend_=engine::FailedBackend::None;
    return true;
}

// Live HUD Lock (HudLock.h, ported from PushFPS). Graph frame generation only (XeSS
// generates inside its presenter); a pass that cannot be created leaves frame
// generation as it was and reports state 2.
bool EnhanceGraph::initHudProtect() {
    hudProtect_.reset();
    if(!desc_.hudAllEffects&&!fgEnabled_&&!presentSinkFg())return true;
    const auto regions=engine::hudProtectRegions(desc_.hudProtect,desc_.exclusion);
    if(HudProtect::regionBounds(workW_,workH_,regions).right==0)return true;
    auto pass=std::make_unique<HudProtect>();
    if(!pass->initialize(context_.device(),outputFormat(),workW_,workH_,
                         hdr10Output()?2u:desc_.hdrOutput?1u:0u,regions,desc_.fgUsesFlow(),
                         fgEnabled_&&!presentSinkFg()?kGeneratedPoolSlots:0)){
        log::error("hud-protect","could not allocate HUD protection passes");
        return false;
    }
    pass->setRegionFeather(desc_.exclusion.featherPixels);
    hudProtect_=std::move(pass);
    return true;
}

ID3D12Resource* EnhanceGraph::fgInput(unsigned slot) const {
    if(subtitleHold_)return subtitleHold_->input(slot%2);
    if(hudLock_&&hudLock_->input(slot%2))return hudLock_->input(slot%2);
    return hudProtect_?hudProtect_->input(slot%2):unmaskedVideo(slot);
}

ID3D12Resource* EnhanceGraph::hudBackgroundMotion(unsigned slot) const {
    return hudProtect_?hudProtect_->motion(slot%2):nullptr;
}

ID3D12Resource* EnhanceGraph::hudProtectionCounters(unsigned slot) const {
    return hudProtect_?hudProtect_->counters(slot%2):nullptr;
}

void EnhanceGraph::composeHudProtect(ID3D12GraphicsCommandList* list,unsigned slot,unsigned parity,
                                     unsigned subframe,unsigned multiplier) {
    if(subtitleHold_)subtitleHold_->compose(list,tracker_,slot,parity,float(subframe)/multiplier);
    if(!hudProtect_)return;
    const auto stage=GpuStage(unsigned(GpuStage::HudCompose1)+subframe-1);
    gpuTimer_.mark(list,stage);
    hudProtect_->compose(list,tracker_,slot,genFrame_[slot].Get(),parity,subframe*2<=multiplier?1-parity:parity);
    gpuTimer_.mark(list,stage,true);
}

bool EnhanceGraph::initBorderGuard() {
    borderGuard_.reset();
    if (!desc_.fgBorderGuard || desc_.stillImage || desc_.noFeatures) return true;
    if (presentSinkFg()) {
        veyra::log::info("fg-border", "skipped backend=xess reason=\"present-sink FG unsupported\"");
        return true;
    }
    if (!fgEnabled_ || !fgCreated()) return true;
    if (amdVfgBackend_) {
        veyra::log::info("fg-border", "handled natively by DirectML VFG final merge (rim-inset warp); skipping external NVOF splat");
        return true;
    }
    const char* backendName = vfgBackend_ ? "vfg" : amdVfgBackend_ ? "amd-vfg" : fsrFgBackend_ ? "fsr" : amfFrc_ ? "amf-frc" : rife_ ? "rife"
        : desc_.frameGenerationBackend == engine::FrameGenerationBackend::Anr ? "anr" : "dlss";
    const char* cutMode = ((vfgBackend_ && vfgBackend_->shotChangeResults()) || (amdVfgBackend_ && amdVfgBackend_->shotChangeResults())) ? "predicate"
        : (!fsrFgBackend_ && !vfgBackend_ && !amdVfgBackend_ && !amfFrc_ && !rife_ ? "disable-flag" : "reset-only");
    const bool useOwnFast = borderGuardUsesOwnFastFlow() || !flowTex_;
    auto pass = std::make_unique<BorderGuard>();
    if (!pass->initialize(context_.device(), outputFormat(), workW_, workH_, nvofW_, nvofH_,
                          hdr10Output() ? 2u : desc_.hdrOutput ? 1u : 0u,
                          kGeneratedPoolSlots, backendName, desc_.borderGuardOwnHalfFlow, cutMode,
                          useOwnFast)) {
        veyra::log::warn("fg-border", "could not allocate border guard passes; frame generation runs without it");
        return true;
    }
    borderGuard_ = std::move(pass);
    return true;
}

void EnhanceGraph::composeBorderGuard(ID3D12GraphicsCommandList* list, unsigned generatedSlot, unsigned parity,
                                      unsigned subframe, unsigned multiplier,
                                      ID3D12Resource* predicationBuffer, UINT64 predicationOffset,
                                      ID3D12Resource* disableFlag) {
    if (!borderGuard_) return;
    const auto stage = GpuStage(unsigned(GpuStage::BorderGuard1) + subframe - 1);
    const auto& sample = gpuTimer_.last().gpu[size_t(stage)];
    if (sample.state == diagnostics::SampleState::Measured && sample.milliseconds) {
        borderGuard_->recordGpuMs(*sample.milliseconds);
    }
    gpuTimer_.mark(list, stage);
    borderGuard_->compose(list, tracker_, generatedSlot, genFrame_[generatedSlot].Get(), parity,
                          float(subframe) / float(multiplier),
                          predicationBuffer, predicationOffset, disableFlag, contextFence());
    gpuTimer_.mark(list, stage, true);
}

bool EnhanceGraph::initFgAntiFlicker() {
    fgAntiFlicker_.reset();
    if (!desc_.fgAntiFlicker || desc_.stillImage || desc_.noFeatures) return true;
    if (presentSinkFg()) {
        veyra::log::info("fg-antiflicker", "skipped backend=xess reason=\"present-sink FG unsupported\"");
        return true;
    }
    if (!fgEnabled_ || !fgCreated()) return true;
    const char* backendName = vfgBackend_ ? "vfg" : amdVfgBackend_ ? "amd-vfg" : fsrFgBackend_ ? "fsr" : amfFrc_ ? "amf-frc" : rife_ ? "rife"
        : desc_.frameGenerationBackend == engine::FrameGenerationBackend::Anr ? "anr" : "dlss";
    auto pass = std::make_unique<FgAntiFlicker>();
    if (!pass->initialize(context_.device(), outputFormat(), workW_, workH_,
                          hdr10Output() ? 2u : desc_.hdrOutput ? 1u : 0u,
                          kGeneratedPoolSlots, backendName)) {
        veyra::log::warn("fg-antiflicker", "could not allocate anti-flicker passes; frame generation runs without it");
        return true;
    }
    fgAntiFlicker_ = std::move(pass);
    return true;
}

void EnhanceGraph::composeFgAntiFlicker(ID3D12GraphicsCommandList* list, unsigned generatedSlot, unsigned parity,
                                        unsigned subframe, unsigned multiplier,
                                        ID3D12Resource* predicationBuffer, UINT64 predicationOffset,
                                        ID3D12Resource* disableFlag) {
    if (!fgAntiFlicker_) return;
    if (subframe == 1u) gpuTimer_.mark(list, GpuStage::FgAntiFlicker);
    fgAntiFlicker_->compose(list, tracker_, generatedSlot, genFrame_[generatedSlot].Get(), parity,
                            float(subframe) / float(multiplier),
                            predicationBuffer, predicationOffset, disableFlag);
    if (subframe == 1u) gpuTimer_.mark(list, GpuStage::FgAntiFlicker, true);
}

bool EnhanceGraph::initHudLock() {
    hudLock_.reset();
    if((!desc_.hudLock&&!desc_.dynamicHud)||(!desc_.hudAllEffects&&(!fgEnabled_||presentSinkFg())))return true;
    auto pass=std::make_unique<HudLock>();
    ID3D12Resource* shared[2]={hudProtect_?hudProtect_->input(0):nullptr,hudProtect_?hudProtect_->input(1):nullptr};
    const bool prepareFg=fgEnabled_&&!presentSinkFg();
    if(!pass->initialize(context_.device(),workW_,workH_,outputFormat(),
                         hdr10Output()?2u:desc_.hdrOutput?1u:0u,desc_.hudLock,desc_.dynamicHud,!desc_.hudAllEffects,
                         shared[0]?shared:nullptr,prepareFg)){
        veyra::log::error("hud-lock",std::format("Live HUD Lock unavailable at {}x{}; frame generation runs without it",workW_,workH_));
        return true;
    }
    hudLock_=std::move(pass);
    return true;
}
void EnhanceGraph::composeHudLock(ID3D12GraphicsCommandList* list,unsigned generatedSlot,unsigned heldParity,bool useNewerHud,float t){
    if(!desc_.hudAllEffects&&hudLock_&&!hudLock_->compose(list,tracker_,generatedSlot,heldParity,useNewerHud,t))
        veyra::log::warn("hud-lock",std::format("compose skipped slot={} held={}",generatedSlot,heldParity));
}

bool EnhanceGraph::vfgShouldUseDml() const
{
    if(!fgEnabled_||desc_.noFeatures||desc_.stillImage)return false;
    if(desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg)return true;
    if(desc_.frameGenerationBackend!=engine::FrameGenerationBackend::Vfg)return false;
    if(context_.adapter().vendorId==0x1002u)return desc_.vfgQuality==1u||desc_.vfgQuality==2u;
    // NVIDIA: when Perf Optimized ("性能优化版") is ON, route High (2) and Medium (1) to DirectML + HLSL.
    // Low (0) and Mixed (3/4/5) remain on native CUDA VfgBackend.
    return context_.adapter().vendorId==0x10DEu&&desc_.vfgPerfOptimized&&(desc_.vfgQuality==2u||desc_.vfgQuality==1u);
}

bool EnhanceGraph::initVfg()
{
    if(!fgEnabled_||desc_.frameGenerationBackend!=engine::FrameGenerationBackend::Vfg)return true;
    failedBackend_=engine::FailedBackend::Fg;
    if(vfgShouldUseDml()){
        const uint32_t dmlQuality=(desc_.vfgQuality==1u)?1u:2u;
        const uint32_t dmlFlowRes=(dmlQuality==1u)?desc_.vfgFlowResolution:desc_.vfgHighFlowResolution;
        amdVfgBackend_=std::make_unique<VfgAmdDmlBackend>();
        if(amdVfgBackend_->initialize(context_,ring_->queue(),desc_.runtimeAbsPath,workW_,workH_,outputFormat(),desc_.fgMultiplier,dmlFlowRes,dmlQuality)){
            fgCapsAvailable_=true;fgMultiFrameMax_=int(FrameBatch::Capacity)-1;
            failedBackend_=engine::FailedBackend::None;
            return true;
        }
        amdVfgBackend_.reset();
        if(context_.adapter().vendorId!=0x10DEu)return false;
        veyra::log::warn("vfg","VFG DirectML+HLSL optimized engine unavailable or failed on NVIDIA; falling back to native CUDA VFG");
    }
    if(context_.adapter().vendorId!=0x10DEu){
        veyra::log::error("vfg",std::format("refused native CUDA VFG on non-NVIDIA adapter vendor={}",context_.adapter().vendorIdHex));
        return false;
    }
    vfgBackend_=std::make_unique<VfgBackend>();
    if(!vfgBackend_->initialize(context_,desc_.runtimeAbsPath,workW_,workH_,outputFormat(),desc_.fgMultiplier,desc_.vfgQuality,desc_.vfgAsyncSubmission,desc_.vfgFastFallback,desc_.vfgFlowResolution,desc_.vfgHighFlowResolution))return false;
    fgCapsAvailable_=true;fgMultiFrameMax_=int(FrameBatch::Capacity)-1;
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::amdVfgActive() const { return amdVfgBackend_&&amdVfgBackend_->created(); }
int64_t EnhanceGraph::vfgCudaRunStartHost100ns() const { return vfgBackend_?vfgBackend_->cudaRunStartHost100ns():0; }
bool EnhanceGraph::initAmdVfg()
{
    if(!fgEnabled_||!amdVfgEnabled())return true;
    failedBackend_=engine::FailedBackend::Fg;
    if(context_.adapter().vendorId!=0x1002u){
        veyra::log::error("amd-vfg",std::format("refused legacy AmdVfg backend on non-AMD adapter vendor={}",context_.adapter().vendorIdHex));
        return false;
    }
    amdVfgBackend_=std::make_unique<VfgAmdDmlBackend>();
    if(!amdVfgBackend_->initialize(context_,ring_->queue(),desc_.runtimeAbsPath,workW_,workH_,outputFormat(),desc_.fgMultiplier,desc_.vfgHighFlowResolution))return false;
    fgCapsAvailable_=true;fgMultiFrameMax_=int(FrameBatch::Capacity)-1;
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::amfFrcActive() const { return amfFrc_&&amfFrc_->ready(); }
bool EnhanceGraph::initAmfFrc()
{
    if(!fgEnabled_||!amfFrcEnabled())return true;
    failedBackend_=engine::FailedBackend::Fg;
    if(desc_.fgMultiplier!=2){veyra::log::error("amf-frc","AMD FRC generates one frame per pair (2X only)");return false;}
    // APUs (little dedicated memory) take the downscaled motion search AMD suggests for them.
    const bool lowPower=context_.adapter().dedicatedVideoMemoryBytes<(uint64_t(2)<<30);
    amfFrc_=std::make_unique<gfx::AmfFrcBackend>();
    if(!amfFrc_->initialize(context_.device(),ring_->queue(),workW_,workH_,outputFormat(),lowPower))return false;
    fgCapsAvailable_=true;fgMultiFrameMax_=1;
    failedBackend_=engine::FailedBackend::None;
    return true;
}
bool EnhanceGraph::rifeActive() const { return rife_&&rife_->ready(); }
bool EnhanceGraph::initRife()
{
    if(!fgEnabled_||!rifeEnabled())return true;
    failedBackend_=engine::FailedBackend::Fg;
    rife_=std::make_unique<gfx::RifeDmlBackend>();
    if(!rife_->initialize(context_.device(),ring_->queue(),workW_,workH_,outputFormat(),desc_.fgMultiplier))return false;
    fgCapsAvailable_=true;fgMultiFrameMax_=int(desc_.fgMultiplier)-1;
    failedBackend_=engine::FailedBackend::None;
    return true;
}

bool EnhanceGraph::initNgxFeatures(const std::atomic<bool>* rdna3StartupCancel)
{
    const bool anr=fgEnabled_&&desc_.frameGenerationBackend==engine::FrameGenerationBackend::Anr;
    if(anr){
        failedBackend_=engine::FailedBackend::Fg;
        fgBackend_=std::make_unique<ngx::DlssFgBackend>();unsigned maximum=0;
        if(!fgBackend_->openAnr(context_.device(),desc_.runtimeAbsPath,maximum))return false;
        fgCapsAvailable_=true;fgMultiFrameMax_=int(maximum);
        if(desc_.fgMultiplier<2||desc_.fgMultiplier>maximum+1){log::error("anr","requested multiplier exceeds actual provider capability");return false;}
    }
    Status st = Status::Ok;
    failedBackend_=engine::FailedBackend::NgxCore;
    const bool dlssFg=fgEnabled_&&desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss;
    const bool legacyFgCompatibility=dlssFg&&
        ngx::FgCompatibilitySession::requested(context_.adapter().vendorId,context_.adapter().deviceId);
    // DLSS-G performance mode: its runtime directory is searched before the
    // default one, so the NGX core (and its cache key) depends on it.
    dlssgLiteState_=0;dlssgDirectory_.clear();
    if(dlssFg&&desc_.dlssgLite){
        const auto vendor=context_.adapter().vendorId;
        const auto device=context_.adapter().deviceId;
        // Official Ada frame generation is 2x. Higher multipliers, and every
        // Ampere request, stay on the stock DLL the unlock is audited against.
        const bool adaNative2x=ngx::AdaMfgUnlock::adapterIsAda(vendor,device)&&desc_.fgMultiplier<=2;
        dlssgLiteState_=ngx::admitDlssgLite(true,ngx::dlssgLiteRuntimePresent(desc_.runtimeAbsPath),
            legacyFgCompatibility,adaNative2x);
        if(dlssgLiteState_==ngx::kDlssgLiteActive)
            dlssgDirectory_=std::filesystem::absolute(ngx::dlssgLiteDirectory(desc_.runtimeAbsPath)).lexically_normal().wstring();
        veyra::log::info("dlssg-lite",std::format("requested=1 state={} ({}) multiplier={} directory={}",dlssgLiteState_,
            ngx::dlssgLiteStateName(dlssgLiteState_),desc_.fgMultiplier,utf8Of(dlssgDirectory_)));
    }
    if(coreCache_){
        ngx::NgxCoreCache::Key key;
        key.device=context_.device();key.dlssgDirectory=dlssgDirectory_;key.vsrDirectory=vsr183Directory_;
        key.runtimeDirectory=std::filesystem::absolute(desc_.runtimeAbsPath).lexically_normal().wstring();
        key.nrRuntime=int(engine::currentNrRuntime(desc_.nrRuntime));
        // Only DLSS frame generation lives in the NGX core. With any other FG
        // backend (VFG, FSR, AMD FRC, RIFE, ANR, XeSS) the core is the same for
        // every multiplier and for FG on/off, so a VFG 3X→4X switch or turning FG
        // on keeps the core (2026-11-30: −1.9…2.7 s per switch with NR/SR on).
        static const bool legacyKey=GetEnvironmentVariableW(L"VEYRA_TEST_NGX_CORE_KEY_LEGACY",nullptr,0)!=0;
        const bool fgInCore=legacyKey||dlssFg;
        key.frameGeneration=fgInCore&&desc_.enableFg;
        key.fgBackend=fgInCore?int(desc_.frameGenerationBackend):0;key.fgMultiplier=fgInCore?desc_.fgMultiplier:1;
        // Compatibility state belongs to the graph that opens it. On entry
        // to a patched DLSS-G graph, prepare() closes any parked plain core.
        const bool enabled=!legacyFgCompatibility&&
            !GetEnvironmentVariableW(L"VEYRA_TEST_DISABLE_NGX_CORE_REUSE",nullptr,0);
        if(!coreCache_->prepare(std::move(key),enabled))return false;
    }
    if(desc_.convertVideoHdr()&&(desc_.noNgx||desc_.noFeatures)){failedBackend_=engine::FailedBackend::VideoHdr;return false;}
    if ((desc_.noNgx && !lmxxfNr_ && !anr) || desc_.noFeatures || (!nrEnabled_&&!srEnabled_&&!fgEnabled_&&!desc_.convertVideoHdr()&&!dlaaRequested())) {
        veyra::log::info("graph", "NGX core/features skipped by disabled-feature configuration");
        return true;
    }
    // FSR upscaling is a FidelityFX effect: a session whose only feature is
    // FSR SR must not require (or fail on) the NGX core.
    const bool needNgxCore = (nrEnabled_ && !lmxxfNr_) || (fgEnabled_ && !fsrEnabled() && !vfgBackend_ && !amdVfgBackend_ && !anr && !amfFrc_ && !rife_) || desc_.convertVideoHdr() ||
        (srEnabled_ && (desc_.finalSrQuality()==0 || desc_.firstSrRuns(0) || ngxVideoSrPass(desc_, vsr183Native_))) || dlaaRequested();
    if (!needNgxCore) {
        veyra::log::info("graph", "NGX core skipped: lmxxf NR / AMD FSR stages use their own runtimes");
    }
    if(needNgxCore){
    // Read the local NGX identity (same loader contract as the probes).
    std::ifstream ids(std::wstring(desc_.runtimeAbsPath) + L"\\..\\config\\ngx-local.json",
        std::ios::binary);
    std::string idText((std::istreambuf_iterator<char>(ids)), std::istreambuf_iterator<char>());
    std::string projectId, engineVersion;
    {
        auto scan = [&idText](const char* key) {
            const std::string needle = std::string("\"") + key + "\"";
            size_t p = idText.find(needle);
            if (p == std::string::npos) return std::string();
            p = idText.find('"', idText.find(':', p + needle.size()));
            if (p == std::string::npos) return std::string();
            return idText.substr(p + 1, idText.find('"', p + 1) - p - 1);
        };
        projectId = scan("ngxProjectId");
        engineVersion = scan("engineVersion");
    }
    if (projectId.empty()) {
        veyra::log::error("graph", "ngx-local.json missing");
        return false;
    }

    // Publish the programs before Init: the provider can register/cache CUDA
    // programs and capabilities during Init, before GetCapabilityParameters.
    if(!ngx::FgCompatibilitySession::processHealthy()){
        failedBackend_=engine::FailedBackend::NgxCore;
        log::error("graph","compatibility rollback was not verified; restart required before NGX initialization");
        return false;
    }
    // The performance runtime is a different DLL. Do not patch it, and do not
    // open the stock-DLL session while NGX is pointed at it. A rejection falls
    // back through this same opener onto the audited stock path.
    auto openFgCompatibility=[&]()->bool{
        if(fgCompatibility_||dlssgLiteState_==ngx::kDlssgLiteActive)return true;
        if(!legacyFgCompatibility)return true;
        failedBackend_=engine::FailedBackend::Fg;
        fgCompatibility_=std::make_unique<ngx::FgCompatibilitySession>();
        if(!fgCompatibility_->open(context_.device(),context_.adapter().vendorId,context_.adapter().deviceId,desc_.runtimeAbsPath))return false;
        // The 310.9.1 provider was patched by DlssgTransfusion inside open();
        // the audited-310.7 unlocks only apply to the 310.7 provider.
        if(!fgCompatibility_->transfusionProfile()){
        prepareAmpereFgSpoof();
        applyAdaMfgUnlock();
        applyAmpereMfgUnlock();
        }
        if(!fgCompatibility_->prepareDriver(desc_.runtimeAbsPath,projectId.c_str(),engineVersion.c_str()))return false;
        std::array<ID3D12Resource*,2> real={videoFrame_[0].Get(),videoFrame_[1].Get()};
        std::array<ID3D12Resource*,10> generated{};
        for(size_t i=0;i<generated.size();++i)generated[i]=genFrame_[i].Get();
        return fgCompatibility_->bindResources(real,generated);
    };
    if(!openFgCompatibility())return false;

    if(supersededAt("before-ngx-core"))return false;
    failedBackend_=engine::FailedBackend::NgxCore;
    coreHost_ = coreCache_?coreCache_->borrow():nullptr;
    st = Status::Ok;
    bool coreCreatedHere=false;
    // One retry after a successful Init whose capability query rejects this
    // GPU. Shutdown1 runs first. State leaves Active, so this cannot call itself.
    auto switchToStockDlssg=[&]()->bool{
        veyra::log::warn("dlssg-lite","performance runtime rejected; using the standard DLSS-G runtime");
        if(coreHost_){coreHost_->shutdown();coreHost_.reset();}
        dlssgDirectory_.clear();
        dlssgLiteState_=ngx::kDlssgLiteRejectedUseStock;
        if(!openFgCompatibility())return false;
        coreHost_=std::make_shared<ngx::NgxCoreHost>();
        coreCreatedHere=true;
        if(fgCompatibility_&&!fgCompatibility_->beginInitialization())return false;
        const bool initialized=coreHost_->initialize(context_.device(),desc_.runtimeAbsPath.c_str(),
            projectId.c_str(),engineVersion.c_str(),st,{},vsr183Directory_);
        const bool restored=!fgCompatibility_||fgCompatibility_->endInitialization(initialized);
        if(!initialized||!restored){veyra::log::error("dlssg-lite","standard runtime retry failed");return false;}
        veyra::log::info("dlssg-lite","standard DLSS-G runtime initialized after the performance runtime was rejected");
        return true;
    };
    if(!coreHost_){
    // A cold NGX initialization can outlast several UI requests. Finish
    // this graph once it starts, so a change of runtime or FG key cannot
    // discard that work and immediately pay for another cold graph.
    supersededCheck_={};
    coreCreatedHere=true;
    coreHost_ = std::make_shared<ngx::NgxCoreHost>();
    if(fgCompatibility_&&!fgCompatibility_->beginInitialization())return false;
    const bool initialized=coreHost_->initialize(context_.device(), desc_.runtimeAbsPath.c_str(),
            projectId.c_str(), engineVersion.c_str(), st, dlssgDirectory_, vsr183Directory_);
    const bool initRestored=!fgCompatibility_||fgCompatibility_->endInitialization(initialized);
    if (!initialized || !initRestored) {
        return false;
    }
    }

    if(supersededAt("after-ngx-core"))return false;
    if(desc_.ngxCoreOnly)return true;
    if(!vfgBackend_&&!amdVfgBackend_&&!anr&&!amfFrc_&&!rife_){fgCapsAvailable_ = false;fgMultiFrameMax_ = 0;}
    if (fgEnabled_ && desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss) {
    failedBackend_=engine::FailedBackend::Fg;
    fgBackend_ = std::make_unique<ngx::DlssFgBackend>();
    fgBackend_->setCompatibility(fgCompatibility_.get());
    ngx::DlssFgBackend::Capability fgCaps{};
    bool fgAvailable = fgBackend_->queryCapability(*coreHost_, fgCaps, st);
    // The performance DLL can load and still refuse this GPU or this
    // multiplier. Drop it and bring up the stock runtime before any feature
    // is created on the core. A borrowed cache core is left alone.
    const bool liteTooSmall=desc_.fgMultiplier>1&&fgCaps.multiFrameCountMax+1<desc_.fgMultiplier;
    const bool retryableLite=dlssgLiteState_==ngx::kDlssgLiteActive&&coreCreatedHere&&
        ngx::FgCompatibilitySession::requested(context_.adapter().vendorId,context_.adapter().deviceId);
    if(retryableLite&&(!fgAvailable||liteTooSmall)){
        fgBackend_.reset();
        if(!switchToStockDlssg())return false;
        fgBackend_=std::make_unique<ngx::DlssFgBackend>();
        fgBackend_->setCompatibility(fgCompatibility_.get());
        fgCaps={};
        fgAvailable=fgBackend_->queryCapability(*coreHost_,fgCaps,st);
    }
    fgInitResult_=uint64_t(fgCaps.featureInitResult);
    driverRequirementNotice_.clear();
    if(!fgAvailable){
        if(fgCaps.needsUpdatedDriver){
            if(fgCaps.minDriverVersionMajor>0&&fgCaps.minDriverVersionMinor>=0)
                driverRequirementNotice_=std::format(L"当前 DLSS 补帧运行库要求至少 {}.{:02} 驱动（NGX 能力查询）",fgCaps.minDriverVersionMajor,fgCaps.minDriverVersionMinor);
            else driverRequirementNotice_=L"DLSS 补帧需要更新 NVIDIA 驱动";
        }else if(fgCaps.hagsRegistryMode==1){
            driverRequirementNotice_=L"硬件加速 GPU 计划已关闭。请到 Windows 设置 → 系统 → 显示 → 图形开启并重启电脑";
        }else if(uint64_t(fgCaps.featureInitResult)==uint64_t(NVSDK_NGX_Result_FAIL_FeatureNotSupported)){
            driverRequirementNotice_=L"当前显卡和运行库组合不支持 DLSS 补帧";
        }
    }
    if (!fgAvailable) {
        veyra::log::error("graph", "FG capability startup failed; see native results and compatibility stage above");
        return false;
    }
        // Publish the capability before validating the request so a rejected
        // multiplier still teaches the caller what this GPU supports.
        fgCapsAvailable_ = fgCaps.available;
        fgMultiFrameMax_ = fgCaps.multiFrameCountMax;
        if (ngx::AdaMfgUnlock::applied() && fgMultiFrameMax_ <= 1) {
            veyra::log::warn("ada-mfg", std::format("provider patch installed, but startup maximum remains {}; inspect provider generation and capability query", fgMultiFrameMax_));
        }
        // Test-only capability override: lets the Ada (40-series) ceiling and the
        // capability-driven UI/recovery paths be exercised on a 50-series host
        // without touching the runtime. Never set by the product UI.
        {
            wchar_t overrideText[16]{};
            if(GetEnvironmentVariableW(L"VEYRA_TEST_FG_MULTIFRAME_MAX",overrideText,16)>0){
                const int forced=_wtoi(overrideText);
                if(forced>=0&&forced<=5){
                    fgMultiFrameMax_=forced;fgCaps.multiFrameCountMax=uint32_t(forced);
                    veyra::log::warn("capability",std::format("test-only FG MultiFrameCountMax override={}",forced));
                }
            }
        }
        veyra::log::info("graph", std::format("FG capability available={} multiFrameMax={}",
            fgCaps.available, fgCaps.multiFrameCountMax));
        // Test-only research path for the Ada (40-series) MFG unlock: with
        // VEYRA_TEST_FG_FORCE_MULTIPLIER=1 the reported capability no longer
        // rejects the request, so a 40-series host can show whether the runtime
        // generates real frames (or repeats/black) when the gate is bypassed at
        // the caller. Never reachable from the product UI.
        const bool forceAboveCapability=GetEnvironmentVariableW(L"VEYRA_TEST_FG_FORCE_MULTIPLIER",nullptr,0)>0;
        const bool aboveCapability=desc_.enableFg&&fgCaps.multiFrameCountMax<desc_.fgMultiplier-1;
        if(aboveCapability&&forceAboveCapability){
            veyra::log::warn("capability",std::format("test-only FG multiplier forced above capability request={} maxGeneratedFrames={}",desc_.fgMultiplier,fgCaps.multiFrameCountMax));
        }
        if(desc_.enableFg&&(desc_.fgMultiplier<2||desc_.fgMultiplier>6||(aboveCapability&&!forceAboveCapability))){veyra::log::error("graph",std::format("requested MFG multiplier unsupported request={} maxGeneratedFrames={}",desc_.fgMultiplier,fgCaps.multiFrameCountMax));return false;}
    }

    if(nrEnabled_ && !lmxxfNr_){
    failedBackend_=engine::FailedBackend::Nr;
    if(!engine::validNrRuntime(desc_.nrRuntime))return false;
    const auto selectedNr=engine::currentNrRuntime(desc_.nrRuntime);
    auto nrDirectory=std::filesystem::path(desc_.runtimeAbsPath);
    if(selectedNr==engine::NrRuntime::Ampere)nrDirectory/=L"nr-ampere";
    if(selectedNr==engine::NrRuntime::NvidiaOriginal)nrDirectory/=L"nr-original";
    veyra::log::info("nr-runtime",std::format("selected={} requestedId={} path={}",engine::nrRuntimeName(selectedNr),int(desc_.nrRuntime),veyra::runtime::pathUtf8(nrDirectory)));
    nrAdapter_ = std::make_unique<ngx::DlssNrRuntimeAdapter>();
    if (!nrAdapter_->load(nrDirectory.wstring(), st) ||
        !nrAdapter_->installCallerCompatibility(st) ||
        (selectedNr==engine::NrRuntime::Ampere && !nrAdapter_->installAmpereCompatibility(context_.device(), st))) {
        veyra::log::error("graph", "NR snippet loader or caller compatibility failed");
        return false;
    }
    // Prepare the LockResource IAT hook before InitExt on Model Lab-capable
    // runtimes so live neural weight tuning can hot-reload in-place later
    // without unloading the DLL or tearing down SR/VFG/NVOF.
    if (selectedNr == engine::NrRuntime::Ampere) {
        Status hookSt = Status::Ok;
        (void)nrAdapter_->prepareWeightOverrideHook(hookSt);
    }
    for (const auto model : {ngx::NrWeightModel::A, ngx::NrWeightModel::B}) {
        const auto edits = desc_.nrModelLab.active(model);
        if (edits.empty()) continue;
        const auto prepareStart = std::chrono::steady_clock::now();
        const auto weight = static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(model);
        std::string patchErr;
        size_t hostBytes = 0;
        const bool ok = nrAdapter_->updateWeightOverrideInPlace(
            weight, true,
            [&](uint8_t* dst, std::span<const uint8_t> stock, bool dstInit) {
                hostBytes = stock.size();
                return ngx::applyNrModelWeightDelta(dst, stock, model, {}, edits, dstInit, patchErr);
            },
            st);
        if (!ok) {
            nrModelLabFailed_ = true;
            veyra::log::warn("nr-model-lab", std::format("model={} axes={} preparation failed {}", int(model), edits.size(), patchErr));
            return false;
        }
        nrModelLabInstalled_ |= engine::NrModelLabSettings::modelBit(model);
        log::info("nr-model-lab", std::format("model={} axes={} hostBytes={} prepareMs={:.1f}", int(model), edits.size(),
            hostBytes, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-prepareStart).count()));
    }
    if (!nrAdapter_->snippetInitExt(context_.device(), nrDirectory.c_str(), nrResult_, nrSeh_) ||
        nrResult_ != static_cast<uint64_t>(NVSDK_NGX_Result_Success)) {
        nrModelLabFailed_ = nrModelLabInstalled_ != 0;
        veyra::log::error("graph", std::format("NR snippet init failed 0x{:X}", nrResult_));
        return false;
    }
    nrSnippetInitialized_ = true;
    }
    failedBackend_=engine::FailedBackend::NgxCore;
    ngxParams_ = coreHost_->allocateParameters(st);
    if (ngxParams_ == nullptr) return false;

    srBackend_ = std::make_unique<ngx::DlssSrBackend>();
    if(desc_.convertVideoHdr()){
        auto* list=ring_->acquire(0,st);if(!list)return false;
        failedBackend_=engine::FailedBackend::VideoHdr;
        videoHdrBackend_=std::make_unique<ngx::TrueHdrBackend>();
        if(!videoHdrBackend_->create(*coreHost_,list,desc_.runtimeAbsPath))return false;
        failedBackend_=engine::FailedBackend::Infrastructure;
        if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;
    }

    } // needNgxCore

    // NR layers: one instance per requested layer, each owning its textures and
    // history. The snippet session is shared (one adapter, one IAT shim), which
    // is exactly the structure Magpie uses for its multi-pass DLSSNR.
    if (nrEnabled_) {
        const size_t layers = nrLayerCount_;
        nrInstances_.clear();
        nrInstances_.reserve(layers);
        for (size_t index = 0; index < layers; ++index) {
            auto instance = std::make_unique<NrInstance>();
            const auto extent=desc_.nrLayersExtent[index];
            const auto full=desc_.nrFullExtent(index);
            const uint32_t fullW=full.width,fullH=full.height;
            if(const auto* stack=desc_.nrResidualStack(index)){
                if(!instance->createResidualStack(context_.device(),fullW,fullH))return false;
                instance->residualSettings=index<desc_.nrLayersResidual.size()?desc_.nrLayersResidual[index]:desc_.residual;
                const auto base=desc_.nrResidualStackBase(index);
                veyra::log::info("nr-stack",std::format("layer={} composite={}x{} baseLayer={} bypass={} strength={}",
                    index+1,fullW,fullH,base+1,base==index,stack->strength));
                nrInstances_.push_back(std::move(instance));
                continue;
            }
            // Only a single layer may alias the graph's stage input, and only
            // when the extents already match: that is what the original graph
            // did, and the path has to stay byte-identical. Extra layers read
            // the previous layer's output, which the downsample produces.
            ID3D12Resource* borrowed = nullptr;
            if (layers == 1) {
                const bool sameExtent = extent.width==fullW&&extent.height==fullH;
                if (sameExtent) borrowed = nrBaseInput();
            }
            auto* motion=extent.width==nrW_&&extent.height==nrH_?nrFlow_.Get():nullptr;
            const bool lastLayer = index + 1 == layers;
            const bool stackProtectionNeeded = layers > 1 && (desc_.protection.enabled || preSrProtectionRgba_ || interNrProtectionRgba_);
            const bool allocateOutputFull = !lastLayer || stackProtectionNeeded;
            if (!instance->create(context_.device(), extent.width, extent.height, fullW, fullH,
                                  nrZeroMotion_.Get(), nrZeroDepth_.Get(), borrowed, motion, allocateOutputFull)) {
                veyra::log::error("graph", std::format("NR layer {} texture allocation failed", index + 1));
                return false;
            }
            // Parameters are seeded once, here. Layer 0 mirrors the flat product
            // settings; extra layers take their entry from the description, so a
            // stacked chain is configured the same way a single layer is.
            instance->model = index < desc_.nrLayersModel.size() ? desc_.nrLayersModel[index] : desc_.model;
            instance->residualSettings = index < desc_.nrLayersResidual.size() ? desc_.nrLayersResidual[index] : desc_.residual;
            instance->protection = index < desc_.nrLayersProtection.size() ? desc_.nrLayersProtection[index] : desc_.protection;
            instance->temporalEnabled = index < desc_.nrLayersTemporal.size() ? desc_.nrLayersTemporal[index] : desc_.nrTemporal;
            const auto& correction=instance->residualSettings.correction;
            veyra::log::info("nr-correction",std::format("build layer={} gain={} mode={} temporal={} hdr={} style={} amount={} manual={}/{}/{}/{}/{}/{}/{}/{}/{}",
                index+1,instance->residualSettings.total,correction.enabled?(correction.automatic?"auto":"manual"):"off",
                instance->temporalEnabled,desc_.hdrWorking(),instance->model.style,correction.autoAmount,
                correction.hue,correction.chroma,correction.highlight,correction.compression,correction.stability,
                correction.neutral,correction.colorKeep,correction.lumaKeep,correction.shadow));
            if(lmxxfNr_){
                failedBackend_=engine::FailedBackend::Nr;
                // The upstream ABI is linear SDR. HDR uses a bounded proxy and
                // restores its delta over the untouched HDR base before the
                // same shared residual/protection/temporal composite.
                if(desc_.hdrWorking()&&!instance->createAmdHdrProxy(context_.device()))return false;
                if(amdNrProvider(context_.adapter().vendorId,context_.adapter().deviceId,context_.adapter().description)==AmdNrProvider::RedDukeRdna3){
                    auto backend=std::make_unique<Rdna3NrBackend>();
                    const auto directory=std::filesystem::path(desc_.runtimeAbsPath)/L".."/L"amd-nr-rdna3";
                    const auto runtime=directory.lexically_normal();
                    const bool deferred=desc_.deferRdna3Init;
                    const bool background=desc_.backgroundRdna3Init&&rdna3StartupCancel&&!deferred;
                    const bool opened=deferred||background?
                        backend->openAsync(runtime,context_.device(),ring_->queue(),extent.width,extent.height,instance->model.performance):
                        backend->open(runtime,context_.device(),ring_->queue(),extent.width,extent.height,instance->model.performance,rdna3StartupCancel);
                    if(!opened||(background&&!backend->waitForPreparation(rdna3StartupCancel)))return false;
                    nrPreparing_=deferred;
                    pendingNrEnabled_=deferred;
                    instance->amd=std::move(backend);
                }else{
                    const auto directory=(std::filesystem::path(desc_.runtimeAbsPath)/L".."/L"amd-nr").lexically_normal();
                    // reuse the session the previous graph parked (same device,
                    // queue, runtime and model) instead of reopening and warming up HIP.
                    auto backend=index==0&&desc_.nrSessionParking?LmxxfNrBackend::takeParked({context_.device(),ring_->queue(),directory,instance->model.performance}):nullptr;
                    if(!backend){
                        backend=std::make_unique<LmxxfNrBackend>();
                        if(!backend->open(directory,context_.device(),ring_->queue(),context_.adapter().vendorId,instance->model.performance))return false;
                    }
                    instance->amd=std::move(backend);
                }
                if(!nrPreparing_&&!instance->amd->admits(extent.width,extent.height))return false;
            }
            veyra::log::info("resolution",std::format("NR layer={} internal={}x{} composite={}x{} sharedMotion={}",
                index+1,extent.width,extent.height,fullW,fullH,motion!=nullptr));
            nrInstances_.push_back(std::move(instance));
        }
        veyra::log::info("graph", std::format("NR layers={} extent={}x{}", layers, nrW_, nrH_));
    }

    // NR feature create (8.5 create parameter contract), one handle per layer.
    for (size_t layerIndex = 0; nrEnabled_ && !lmxxfNr_ && layerIndex < nrInstances_.size(); ++layerIndex) {
        auto* layer = nrInstances_[layerIndex].get();
        if(!layer->created())continue;
        if(supersededAt("nr-feature"))return false;
        if(!createNrFeature(*layer))return false;
    }
    if(desc_.nrAutoPoolLayer&&!createAutoNrPool())return false;

    // Legacy Video Effects SR passes (CUDA interop) only run when nvngx_vsr 1.8.3.0 native D3D12 is unavailable or disabled.
    if(srEnabled_&&!desc_.noFeatures&&vfxVideoSrPasses(desc_,vsr183Native_)){
        failedBackend_=engine::FailedBackend::Sr;
        if(engine::vfxVideoSr(finalVideoSrQuality(desc_))){
            vfxSrBackend_=std::make_unique<VfxSrBackend>();
            if(!vfxSrBackend_->initialize(context_,desc_.runtimeAbsPath,srInW_,srInH_,srOutW_,srOutH_,finalVideoSrQuality(desc_)))return false;
            veyra::log::info("video-sr",std::format("selected quality={} runtime=video-effects input={}x{} output={}x{}{}",finalVideoSrQuality(desc_),srcW_,srcH_,workW_,workH_,
                desc_.dualSr?std::format(" dual reduce={}x{} evaluate={}x{}",srInW_,srInH_,srOutW_,srOutH_):
                srResolveActive()?std::format(" supersample evaluate={}x{} output={}x{}",srOutW_,srOutH_,workW_,workH_):std::string()));
        }
        if(vfxFirstSrPass(desc_,vsr183Native_)){
            firstVfxSrBackend_=std::make_unique<VfxSrBackend>();
            if(!firstVfxSrBackend_->initialize(context_,desc_.runtimeAbsPath,srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight,desc_.videoSrQuality))return false;
        }
        failedBackend_=engine::FailedBackend::Infrastructure;
    }
    const bool dlssFinal=desc_.finalSrQuality()==0,dlssFirst=desc_.firstSrRuns(0);
    const auto usesNgxSr=[&](uint32_t q){return engine::ngxVideoSr(q)||(vsr183Native_&&(engine::vfxVideoSr(q)||engine::deblurVideoSr(q)));};
    if (srEnabled_ && !desc_.noFeatures && (dlssFinal||dlssFirst||ngxVideoSrPass(desc_,vsr183Native_))) {
        // DLSS SR: the final pass reads the source, or under double SR the reduced
        // first result; a first DLSS pass enlarges the source into the first result.
        ngx::DlssSrBackend::CreateDesc sd{};
        sd.inputWidth = desc_.dualSr?srInW_:srcW_; sd.inputHeight = desc_.dualSr?srInH_:srcH_;
        sd.outputWidth = workW_; sd.outputHeight = workH_;
        sd.perfQuality = 1; sd.enableOutputSubrects = false; sd.model = desc_.dlssSrModel;
        ID3D12GraphicsCommandList* list = ring_->acquire(0, st);
        if (list == nullptr) { failedBackend_=engine::FailedBackend::Infrastructure; return false; }
        failedBackend_=engine::FailedBackend::Sr;
        if(usesNgxSr(finalVideoSrQuality(desc_))){videoSrBackend_=std::make_unique<ngx::VideoSrBackend>();if(!videoSrBackend_->create(*coreHost_,list,desc_.dualSr?srInW_:0,desc_.dualSr?srInH_:0,desc_.dualSr?srOutW_:0,desc_.dualSr?srOutH_:0))return false;veyra::log::info("video-sr",std::format("selected quality={} runtime={} input={}x{} output={}x{}{}",finalVideoSrQuality(desc_),vsr183Native_?"ngx-d3d12-1.8.3":"ngx-d3d12-1.6",srInW_,srInH_,srOutW_,srOutH_,
        desc_.dualSr?std::format(" dual first={}x{}",desc_.firstSrWidth,desc_.firstSrHeight):
        srResolveActive()?std::format(" resize output={}x{}",workW_,workH_):std::string()));}
        if(desc_.dualSr&&usesNgxSr(desc_.videoSrQuality)){firstVideoSrBackend_=std::make_unique<ngx::VideoSrBackend>();if(!firstVideoSrBackend_->create(*coreHost_,list,srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight)){
                // A shared create key reuses the final pass's feature; without one there is no fallback.
                if(!videoSrBackend_||!firstVideoSrBackend_->duplicateCreation())return false;
                firstVideoSrBackend_.reset();
                veyra::log::info("dual-sr","SDK create key shared; two ordered evaluations with separate textures");
            }
            if(firstVideoSrBackend_&&videoSrBackend_&&firstVideoSrBackend_->identity()==videoSrBackend_->identity()){veyra::log::error("dual-sr","runtime aliased the independent feature handles");return false;}
        }
        if(dlssFinal&&(!srBackend_->create(*coreHost_, list, ngxParams_, sd, st) || !srBackend_->created())) {
            veyra::log::error("graph", "SR create failed");
            return false;
        }
        if(dlssFirst){
            // Its own feature and history: the two DLSS SR passes differ in size.
            ngx::DlssSrBackend::CreateDesc first=sd;
            first.inputWidth=srcW_;first.inputHeight=srcH_;first.outputWidth=desc_.firstSrWidth;first.outputHeight=desc_.firstSrHeight;
            firstDlssSrBackend_=std::make_unique<ngx::DlssSrBackend>();
            if(!firstDlssSrBackend_->create(*coreHost_,list,ngxParams_,first,st)||!firstDlssSrBackend_->created()){
                veyra::log::error("dual-sr","first DLSS SR create failed");
                return false;
            }
        }
        failedBackend_=engine::FailedBackend::Infrastructure;
        if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;
    }

    if(srEnabled_&&!desc_.noFeatures&&desc_.dualSr){
        // At the source size a first Video Effects / DLSS SR / FSR pass is a copy;
        // the standard family restores there too.
        const char* first=desc_.firstSrEnlarges()||engine::rtxVideoSr(desc_.videoSrQuality)?srRuntimeName(desc_.videoSrQuality):"passthrough";
        veyra::log::info("dual-sr",std::format("passes=2 source={}x{} first={}x{} shrink={}x{} second={}x{} output={}x{} firstQuality={} secondQuality={} firstRuntime={} secondRuntime={}",srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight,srInW_,srInH_,srOutW_,srOutH_,workW_,workH_,desc_.videoSrQuality,desc_.dualSrQuality,
            first,srRuntimeName(desc_.dualSrQuality)));
    }

    // DLAA instances: one DLSS feature each at its own size, with the DLSS SR
    // model. One that cannot be created passes the picture through with a
    // notice; playback and every other effect go on.
    for(uint32_t i=0;i<dlaa_.size();++i){
        auto& d=dlaa_[i];
        if(!d.width||d.copy)continue;
        ngx::DlssSrBackend::CreateDesc dd{};
        dd.inputWidth=dd.outputWidth=d.width;dd.inputHeight=dd.outputHeight=d.height;
        dd.perfQuality=1;dd.enableOutputSubrects=false;dd.model=desc_.dlssSrModel;dd.nativeResolution=true;
        ID3D12GraphicsCommandList* list=ring_->acquire(0,st);
        if(list==nullptr){failedBackend_=engine::FailedBackend::Infrastructure;return false;}
        d.backend=std::make_unique<ngx::DlssSrBackend>();
        const bool created=d.backend->create(*coreHost_,list,ngxParams_,dd,st)&&d.backend->created();
        if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;
        if(!created){
            d.backend.reset();d.copy=true;st=Status::Ok;
            antiAliasNotice_+=std::format(L"抗锯齿实例 {} DLAA 创建失败，画面原样通过。",i+1);
            veyra::log::error("anti-alias",std::format("instance={} DLAA create failed; the instance passes the picture through",i));
            continue;
        }
        veyra::log::info("anti-alias",std::format("instance={} DLAA feature {}x{} model={}",i,d.width,d.height,desc_.dlssSrModel));
    }

    // Still images have no temporal pair and must not depend on FG support.
    // FG create + warm-up evaluate BEFORE descriptor views (the runtime
    // allocates internals at the first evaluate and would fail after views
    // exist on this system).
    if (fgEnabled_ && (desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss||anr)) {
        ngx::DlssFgBackend::CreateDesc fd{};
        fd.width = workW_; fd.height = workH_;
        fd.renderWidth = workW_; fd.renderHeight = workH_;
        fd.backbufferFormat = outputFormat();
        fd.lite = dlssgLiteState_==ngx::kDlssgLiteActive;
        ID3D12GraphicsCommandList* list = ring_->acquire(0, st);
        if (list == nullptr) { failedBackend_=engine::FailedBackend::Infrastructure; return false; }
        failedBackend_=engine::FailedBackend::Fg;
        if (!fgBackend_->create(list, ngxParams_, fd, st) || !fgBackend_->created()) {
            veyra::log::error("graph", std::format("FG create failed 0x{:X}", fgBackend_->createResult()));
            return false;
        }
        failedBackend_=engine::FailedBackend::Infrastructure;
        if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;

        ID3D12GraphicsCommandList* wlist = ring_->acquire(0, st);
        if (wlist == nullptr) return false;
        D3D12_RESOURCE_BARRIER b[4]{};
        for (int i = 0; i < 4; ++i) {
            b[i].Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
            b[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        }
        b[0].Transition.pResource = videoFrame_[0].Get();
        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        b[1].Transition.pResource = nrZeroMotion_.Get();
        b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        b[2].Transition.pResource = depthTex_.Get();
        b[2].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        b[3].Transition.pResource = genFrame_[0].Get();
        b[3].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        wlist->ResourceBarrier(4, b);
        ngx::DlssFgBackend::EvalDesc fe{};
        fe.backbuffer = videoFrame_[0].Get();
        fe.depth = depthTex_.Get();
        fe.mvecs = nrZeroMotion_.Get();
        fe.outputInterpolated = genFrame_[0].Get();
        fe.reset = true;fe.hdr=hdr10Output();
        fe.multiFrameCount=desc_.enableFg?desc_.fgMultiplier-1:1;fe.multiFrameIndex=1;
        fe.frameId = 0; // warm-up has its own identity; product IDs start at 1
        fe.mvecScaleX = 1.0f;
        fe.mvecScaleY = 1.0f;
        bool warmOk = true;
        for(uint32_t sub=1;sub<=fe.multiFrameCount;++sub){
            fe.multiFrameIndex=sub;
            if (!fgBackend_->evaluate(wlist,ngxParams_,fe,st)) { warmOk=false; break; }
            D3D12_RESOURCE_BARRIER u{};u.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;u.UAV.pResource=fe.outputInterpolated;wlist->ResourceBarrier(1,&u);
        }
        if(!warmOk){failedBackend_=engine::FailedBackend::Fg;return false;}
        for (int i = 0; i < 4; ++i) b[i].Transition.StateBefore = b[i].Transition.StateAfter;
        b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        b[2].Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        b[3].Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
        wlist->ResourceBarrier(4, b);
        if (!ring_->submitAndSignal(0) || !ring_->waitIdle()) return false;
        veyra::log::info("graph", std::format("FG warm-up evaluate done ok={} result=0x{:X}",
            warmOk ? 1 : 0, fgBackend_->createResult()));
    }
    return true;
}

// Stage-5 output stabiliser. It reads the graph's NR result and the image that
// fed NR, writes into its own ping-pong, and the caller copies the result back
// into residualRgba_. Copying back is deliberate: every downstream reader
// (SR, FG, tail colour, diagnostic views) keeps binding the same texture, so
// enabling the stabiliser cannot silently mis-bind a consumer.
bool EnhanceGraph::reloadNrModelLab(const engine::EnhancementSettings& requested, const EnhanceGraphDesc& nextDesc) {
    if (!nrEnabled_ || lmxxfNr_ || !nrAdapter_ || !nrSnippetInitialized_ ||
        !nrAdapter_->weightOverrideHookInstalled() || nrAutoPoolReady_ ||
        nrInstances_.empty() || desc_.nrRuntime != nextDesc.nrRuntime ||
        desc_.nrLayersModel.size() != nextDesc.nrLayersModel.size()) {
        return false;
    }
    const auto tStart = std::chrono::steady_clock::now();
    uint8_t changedMask = 0;
    for (const auto model : {ngx::NrWeightModel::A, ngx::NrWeightModel::B}) {
        if (!std::ranges::equal(desc_.nrModelLab.active(model), nextDesc.nrModelLab.active(model)))
            changedMask |= engine::NrModelLabSettings::modelBit(model);
    }
    if (changedMask == 0) {
        desc_.nrModelLab = nextDesc.nrModelLab;
        desc_.settingsRevision = nextDesc.settingsRevision;
        return applySettings(requested);
    }
    if (!ring_->waitIdle()) return false;

    std::vector<NrInstance*> affected;
    uint8_t affectedModelMask = 0;
    for (size_t i = 0; i < nrInstances_.size(); ++i) {
        auto* layer = nrInstances_[i].get();
        if (!layer || desc_.nrResidualStack(i)) continue;
        const auto m = engine::nrLabModel(desc_.nrRuntime, layer->model);
        if (!m) continue;
        const uint8_t bit = engine::NrModelLabSettings::modelBit(*m);
        if ((changedMask & bit) != 0) {
            affected.push_back(layer);
            affectedModelMask |= bit;
        }
    }
    if (affected.empty()) {
        desc_.nrModelLab = nextDesc.nrModelLab;
        desc_.settingsRevision = nextDesc.settingsRevision;
        return applySettings(requested);
    }

    // Validate and delta-patch weights BEFORE releasing live handles so an invalid
    // candidate never disturbs running features and rolls back cleanly.
    const auto tPrepStart = std::chrono::steady_clock::now();
    std::array<uint64_t, 2> readsBefore{};
    Status st = Status::Ok;
    uint8_t nextInstalled = nrModelLabInstalled_;
    for (const auto model : {ngx::NrWeightModel::A, ngx::NrWeightModel::B}) {
        const uint8_t bit = engine::NrModelLabSettings::modelBit(model);
        if ((changedMask & bit) == 0) continue;
        const size_t idx = static_cast<size_t>(int(model) - 1);
        const auto weight = static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(model);
        readsBefore[idx] = nrAdapter_->weightOverrideReads(weight);
        const auto prevEdits = desc_.nrModelLab.active(model);
        const auto nextEdits = nextDesc.nrModelLab.active(model);
        std::string patchErr;
        const bool active = !nextEdits.empty();
        const bool ok = nrAdapter_->updateWeightOverrideInPlace(
            weight, active,
            [&](uint8_t* dst, std::span<const uint8_t> stock, bool dstInit) {
                return ngx::applyNrModelWeightDelta(dst, stock, model, prevEdits, nextEdits, dstInit, patchErr);
            },
            st);
        if (!ok) {
            nrModelLabFailed_ = true;
            log::warn("nr-model-lab", std::format("hot-reload model={} delta patch failed: {}", int(model), patchErr));
            return false;
        }
        if (active) nextInstalled |= bit;
        else nextInstalled &= static_cast<uint8_t>(~bit);
    }
    nrModelLabInstalled_ = nextInstalled;
    const double prepareMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tPrepStart).count();

    for (auto* layer : affected) {
        if (layer->handle()) {
            uint64_t r = 0; uint32_t seh = 0;
            const bool ok = nrAdapter_->snippetReleaseFeature(layer->handle(), r, seh);
            layer->setHandle(nullptr);
            if (!ok || r != uint64_t(NVSDK_NGX_Result_Success) || seh != 0) return false;
        }
        if (layer->parameters() && coreHost_ && coreHost_->initialized()) {
            coreHost_->destroyParameters(layer->parameters());
            layer->setParameters(nullptr);
        }
    }

    const auto tCreateStart = std::chrono::steady_clock::now();
    for (auto* layer : affected) {
        if (!createNrFeature(*layer)) return false;
    }
    const double createMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tCreateStart).count();

    // Verify that NGX CreateFeature genuinely re-read the patched resource bytes.
    uint64_t totalNewReads = 0;
    for (const auto model : {ngx::NrWeightModel::A, ngx::NrWeightModel::B}) {
        const uint8_t bit = engine::NrModelLabSettings::modelBit(model);
        if ((affectedModelMask & bit) == 0) continue;
        if (nextDesc.nrModelLab.active(model).empty()) continue;
        const size_t idx = static_cast<size_t>(int(model) - 1);
        const auto weight = static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(model);
        const uint64_t readsAfter = nrAdapter_->weightOverrideReads(weight);
        if (readsAfter <= readsBefore[idx]) {
            log::warn("nr-model-lab", std::format("hot-reload model={} CreateFeature did not re-read weights (reads={}); falling back to full rebuild", int(model), readsAfter));
            return false;
        }
        totalNewReads += (readsAfter - readsBefore[idx]);
    }

    desc_.nrModelLab = nextDesc.nrModelLab;
    desc_.settingsRevision = nextDesc.settingsRevision;
    // Clear changed bits so nrModelLabModels_ reflects actual GPU evaluation of the new weights.
    nrModelLabModels_ &= static_cast<uint8_t>(~changedMask);
    nrModelLabFailed_ = false;
    failedBackend_ = engine::FailedBackend::None;
    (void)applySettings(requested);
    const double totalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tStart).count();
    log::info("nr-model-lab", std::format("hot-reload ok revision={} changedMask={} layers={} prepareMs={:.2f} createMs={:.1f} totalMs={:.1f} newReads={}",
        nextDesc.settingsRevision, int(changedMask), affected.size(), prepareMs, createMs, totalMs, totalNewReads));
    return true;
}

bool EnhanceGraph::createNrFeature(NrInstance& layer) {
    Status st=Status::Ok;const uint32_t nrW=layer.width(),nrH=layer.height();
    failedBackend_=engine::FailedBackend::Nr;
    layer.setParameters(coreHost_->allocateParameters(st));if(!layer.parameters())return false;
    namespace p=ngx::dlssnr;ngx::ParameterBlock pb(layer.parameters());
    pb.setU32(p::kWidth,nrW);pb.setU32(p::kHeight,nrH);
    pb.setU32(p::kInputWidth,nrW);pb.setU32(p::kInputHeight,nrH);
    pb.setU32(p::kOutputWidth,nrW);pb.setU32(p::kOutputHeight,nrH);
    pb.setU32(p::kOutputDotWidth,nrW);pb.setU32(p::kOutputDotHeight,nrH);
    pb.setU32(p::kUpscaling,0);pb.setF32(p::kScale,1.0f);pb.setF32(p::kScalingRatio,1.0f);
    pb.setVoid(p::kComputeScalingRatioCallback,reinterpret_cast<void*>(&ngx::DlssNrRuntimeAdapter::scalingRatioCallback));
    const auto preset=engine::nrRenderPreset(desc_.nrRuntime,layer.model);
    pb.setI32(p::kHintRenderPreset,preset);pb.setU32(p::kStdWidth,nrW);pb.setU32(p::kStdHeight,nrH);
    log::info("nr-model",std::format("runtime={} preset={} performance={} internal={}x{}",
        engine::nrRuntimeName(engine::currentNrRuntime(desc_.nrRuntime)),preset,
        engine::currentNrRuntime(desc_.nrRuntime)==engine::NrRuntime::Ampere&&layer.model.performance,nrW,nrH));
    pb.setI32(p::kPerfQualityValue,1);pb.setU32(p::kCreationNodeMask,1);pb.setU32(p::kVisibilityNodeMask,1);
    auto* list=ring_->acquire(0,st);
    if(!list){failedBackend_=engine::FailedBackend::Infrastructure;return false;}
    NVSDK_NGX_Handle* created=nullptr;
    if(!nrAdapter_->snippetCreateFeature(list,layer.parameters(),&created,nrResult_,nrSeh_)||
       nrResult_!=uint64_t(NVSDK_NGX_Result_Success)||!created){
        nrModelLabFailed_ = nrModelLabInstalled_ != 0;
        log::error("graph",std::format("NR {}x{} create failed 0x{:X} seh={}",nrW,nrH,nrResult_,nrSeh_));return false;
    }
    layer.setHandle(created);failedBackend_=engine::FailedBackend::Infrastructure;
    if(!ring_->submitAndSignal(0)||!ring_->waitIdle())return false;
    if (nrModelLabInstalled_ != 0) {
        const auto model=engine::nrLabModel(desc_.nrRuntime,layer.model);
        if (model && (nrModelLabInstalled_ & engine::NrModelLabSettings::modelBit(*model)) &&
            nrAdapter_->weightOverrideReads(static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(*model))==0) {
            failedBackend_=engine::FailedBackend::Nr;
            nrModelLabFailed_=true;
            log::error("nr-model-lab","NR feature creation did not read the selected model override");
            return false;
        }
    }
    return true;
}

bool EnhanceGraph::createAutoNrPool() {
    if(GetEnvironmentVariableW(L"VEYRA_TEST_NR_AUTO_POOL_REFUSE",nullptr,0)>0){
        failedBackend_=engine::FailedBackend::Nr;log::warn("nr-auto-pool","test-only API refusal; no allocation or pressure injected");return false;
    }
    const auto index=*desc_.nrAutoPoolLayer;
    const bool admitted=nrEnabled_&&!srEnabled_&&!fgEnabled_&&!lmxxfNr_&&!desc_.hdrWorking()&&!desc_.stillImage&&
        !desc_.noFeatures&&!desc_.noNgx&&!desc_.runtimeNodeOrder&&!desc_.nrTemporal&&desc_.nrHoldStrength==0&&
        engine::currentNrRuntime(desc_.nrRuntime)==engine::NrRuntime::Ampere&&desc_.opticalFlowBackend==engine::OpticalFlowBackend::Nvidia&&
        context_.adapter().deviceId==0x2f04&&context_.adapter().isNvidia&&index<nrInstances_.size()&&nrInstances_.size()+4<=8&&
        workW_==1920&&workH_==1080&&desc_.nrLayersExtent[index]==Extent{1920,1080}&&
        std::none_of(nrInstances_.begin(),nrInstances_.end(),[](const auto& layer){return layer->temporalEnabled;});
    if(!admitted){failedBackend_=engine::FailedBackend::Nr;log::error("nr-auto-pool","experimental admission refused; product entry points do not request this pool");return false;}
    uint64_t budget=0,usage=0;const auto start=std::chrono::steady_clock::now();
    const auto& initial=*nrInstances_[index];
    constexpr unsigned percents[5]={100,85,70,55,40};
    uint64_t extraTextureBytes=0;
    for(unsigned level=1;level<5;++level){const uint32_t w=(1920*percents[level]/100)&~1u,h=(1080*percents[level]/100)&~1u;
        extraTextureBytes+=uint64_t(w)*h*36+uint64_t(workW_)*workH_*8;}
    if(!context_.videoMemoryInfo(budget,usage)||budget<=usage||extraTextureBytes>(budget-usage)/2||usage+extraTextureBytes>=budget/3){
        failedBackend_=engine::FailedBackend::Nr;log::error("nr-auto-pool","insufficient measured headroom; refusing extra pool");return false;}
    const auto beforeUsage=usage;
    for(unsigned level=1;level<5;++level) {
        const uint32_t w=(1920*percents[level]/100)&~1u,h=(1080*percents[level]/100)&~1u;
        auto layer=std::make_unique<NrInstance>();
        if(!layer->create(context_.device(),w,h,workW_,workH_,nrZeroMotion_.Get(),nrZeroDepth_.Get()))return false;
        layer->model=initial.model;layer->residualSettings=initial.residualSettings;layer->protection=initial.protection;
        nrAutoPool_[level]=std::move(layer);if(!createNrFeature(*nrAutoPool_[level]))return false;
        if(!context_.videoMemoryInfo(budget,usage)||budget<=usage||usage>=budget/3){
            failedBackend_=engine::FailedBackend::Nr;log::error("nr-auto-pool","SDK pool exceeds conservative measured headroom; refusing activation");return false;}
        log::info("nr-auto-pool",std::format("event=created level={} internal={}x{} usageMiB={}",level,w,h,usage>>20));
    }
    nrAutoLevel_=0;nrAutoPoolReady_=true;
    log::info("nr-auto-pool",std::format("event=ready layer={} handles={} createMs={:.3f} extraMiB={}",index,nrInstances_.size()+4,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(),(usage-beforeUsage)>>20));
    return true;
}

bool EnhanceGraph::selectAutoNrLevel(unsigned level) {
    if(!nrAutoPoolReady_||!desc_.nrAutoPoolLayer||level>=nrAutoPool_.size())return false;
    if(level==nrAutoLevel_)return true;
    // The host must retire every presentation/CPU lease at this boundary.
    if(!realLeases_[0].expired()||!realLeases_[1].expired()||!nrAutoPool_[level])return false;
    const auto start=std::chrono::steady_clock::now();
    if(!ring_->drainQueue()||!ring_->discardRecording())return false;
    const auto index=*desc_.nrAutoPoolLayer,prior=nrAutoLevel_;const auto previousDesc=desc_;
    auto& old=*nrInstances_[index];auto& next=*nrAutoPool_[level];
    next.model=old.model;next.residualSettings=old.residualSettings;next.protection=old.protection;next.enabled=old.enabled;
    nrAutoPool_[prior]=std::move(nrInstances_[index]);nrInstances_[index]=std::move(nrAutoPool_[level]);
    const Extent extent{next.width(),next.height()};desc_.nrLayersExtent[index]=extent;
    if(desc_.fixedExecutionPlan)for(unsigned i=0;i<desc_.fixedExecutionPlan->stepCount;++i){auto& step=desc_.fixedExecutionPlan->steps[i];
        if(step.type==engine::EffectType::NrEnhance&&step.resourceIndex==index)step.processing=extent;}
    if(!createViews()){
        nrAutoPool_[level]=std::move(nrInstances_[index]);nrInstances_[index]=std::move(nrAutoPool_[prior]);desc_=previousDesc;
        const bool restored=createViews();log::error("nr-auto-pool",std::format("descriptor switch failed restored={}",restored));return false;
    }
    nrAutoLevel_=level;nrAutoResetPending_=true;invalidatePausedResidualCache();
    for(auto& layer:nrInstances_){layer->historyValid=false;layer->inputRevision=1;}
    log::info("nr-auto-pool",std::format("event=switch from={} to={} internal={}x{} switchMs={:.3f} reset=true",prior,level,extent.width,extent.height,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()));
    return true;
}

bool EnhanceGraph::createNrHoldPass()
{
    nrHoldPass_.reset();
    // An independent node may be connected while NR itself is bypassed.
    // No NR output exists to stabilise in that case; never read an unwritten residual.
    if(desc_.nrHoldStrength<=0.0f||!nrEnabled_||!nrCreated())return true;
    if(!residualRgba_)return false;
    auto pass=std::make_unique<NrHoldPass>();
    // Take the extent from the texture we actually stabilise rather than
    // recomputing it from the plan: the two must agree or the dispatch grid
    // would not cover the image.
    const auto resolved=residualRgba_->GetDesc();
    const auto width=uint32_t(resolved.Width),height=resolved.Height;
    // The base the shader compares against is the same image NR consumed.
    if(!pass->initialize(context_.device(),width,height,residualRgba_.Get(),nrBaseInput())){
        veyra::log::warn("nr-hold","output stabiliser unavailable; continuing without it");
        return true; // a missing stabiliser must not fail the graph
    }
    nrHoldPass_=std::move(pass);
    veyra::log::info("nr-hold",std::format("output stabiliser active extent={}x{} strength={:.3f} tolerance={:.3f}",
        width,height,desc_.nrHoldStrength,desc_.nrHoldTolerance));
    return true;
}

// The first version carries one finished chain output on the source side of
// SR. Anything that would make that output depend on more than this frame's
// chain input is refused with a reason instead of guessed at.
std::string EnhanceGraph::nrReuseIneligibility() const
{
    if(!desc_.nrReusePreview)return "not a realtime preview graph";
    if(desc_.stillImage)return "still image";
    if(!nrEnabled_||!nrCreated())return "NR not created";
    if(lmxxfNr_){
        for(const auto& layer:nrInstances_)if(layer->created()&&(!layer->amd||!layer->amd->ready()))return "AMD NR backend not ready";
    }else{
        if(!context_.adapter().isNvidia)return "NVIDIA NGX NR or AMD NR only";
        for(const auto& layer:nrInstances_)if(layer->created()&&(layer->amd||layer->handle()==nullptr))return "NVIDIA NGX NR or AMD NR only";
    }
    if(desc_.hdrWorking())return "SDR only";
    if(!desc_.nrUsesFlow()||!nvofStandalone_)return "NR motion must use optical flow";
    if(desc_.splitNrAcrossSr())return "NR split across SR";
    if(preSrProtectionRgba_||interNrProtectionRgba_)return "protection between NR stages";
    if(desc_.runtimeNodeOrder)return "node mode";
    if(desc_.nrAutoPoolLayer)return "automatic NR size pool";
    if(!residualRgba_||!flowTex_||!nrFlow_)return "missing graph textures";
    return {};
}

bool EnhanceGraph::nrReuseLimited() const {
    return std::any_of(nrInstances_.begin(),nrInstances_.end(),[](const auto& layer){
        const auto& fine=layer->residualSettings.fineTune;
        return fine.enabled&&(fine.maxBrighten>0||fine.maxDarken>0||fine.maxChroma>0);
    });
}

bool EnhanceGraph::createNrReusePass()
{
    nrReusePass_.reset();nrReuseScheduler_.reset();nrReuseKeyValid_=false;nrReuseUnavailable_.clear();
    if(desc_.nrReuse==engine::NrReuseMode::Off||!desc_.nrReusePreview)return true;
    if(auto reason=nrReuseIneligibility();!reason.empty()){
        nrReuseUnavailable_=reason;
        veyra::log::info("nr-reuse",std::format("requested mode={} inactive reason=\"{}\"",int(desc_.nrReuse),reason));
        return true; // the preview keeps inferring every frame
    }
    std::vector<NrReusePass::MotionTarget> targets{{nrFlow_.Get(),nrW_,nrH_}};
    for(const auto& layer:nrInstances_)
        if(layer->motion()&&layer->motion()!=nrFlow_.Get())targets.push_back({layer->motion(),layer->width(),layer->height()});
    auto* source=nrBaseInput();
    const auto extent=residualRgba_->GetDesc();
    auto pass=std::make_unique<NrReusePass>();
    if(!pass->initialize(context_.device(),uint32_t(extent.Width),extent.Height,nvofW_,nvofH_,
                         source,residualRgba_.Get(),flowTex_.Get(),targets)){
        nrReuseUnavailable_="reuse resources unavailable";
        veyra::log::warn("nr-reuse","resources unavailable; the preview keeps inferring every frame");
        return true; // never fail the graph for an optional speed-up
    }
    nrReusePass_=std::move(pass);
    nrReuseScheduler_.setLevel(NrReuseScheduler::levelFor(desc_.nrReuse));
    veyra::log::info("nr-reuse",std::format("active mode={} level={} framesPerReuse={} chain={}x{} flow={}x{} layers={} motionTargets={} bytes={}MiB",
        int(desc_.nrReuse),nrReuseScheduler_.level(),NrReuseScheduler::framesPerReuse(nrReuseScheduler_.level()),
        uint32_t(extent.Width),extent.Height,nvofW_,nvofH_,nrInstances_.size(),targets.size(),nrReusePass_->bytes()>>20));
    return true;
}

void EnhanceGraph::setNrReuseLevel(unsigned level)
{
    if(!nrReuseAutomatic())return;
    const unsigned previous=nrReuseScheduler_.level();
    nrReuseScheduler_.setLevel(level);
    if(nrReuseScheduler_.level()!=previous)
        veyra::log::info("nr-reuse",std::format("automatic level={} framesPerReuse={} previous={}",
            nrReuseScheduler_.level(),NrReuseScheduler::framesPerReuse(nrReuseScheduler_.level()),previous));
}

bool EnhanceGraph::createComputePasses()
{
    std::vector<uint8_t> cs;
    if((desc_.writesProtectedOutput()||exclusionUi_[0])&&(!exclusionPass_.loadShader("EffectExclusion.dxil",cs)||
       !exclusionPass_.create(context_.device(),cs,kOutputPoolSlots*24,10,2,36,0,true)))return false;
    for(auto& instance:additionalColorInstances_)if(instance&&!instance->createPass(context_.device()))return false;
    for(auto& instance:nodeColorInstances_)if(instance&&!instance->createPass(context_.device()))return false;
    {
        const UINT downsampleLayers=UINT(std::max<size_t>(1,nrInstances_.size()));
        const UINT downsampleRate=2*downsampleLayers;   // one (source, target) pair per layer
        if(!downsamplePass_.loadShader("NrDownsample.dxil",cs)||
           !downsamplePass_.create(context_.device(),cs,2*downsampleRate,downsampleRate,downsampleRate))return false;
        if(!lmxxfNr_&&!nrInstances_.empty()&&
           (!downsampleEncodePass_.loadShader("NrDownsampleEncode.dxil",cs)||
            !downsampleEncodePass_.create(context_.device(),cs,3*downsampleLayers,1,2))){
            downsampleEncodePass_={};
            veyra::log::warn("graph","using separate NR downsample and proxy encode passes");
        }
        // Exact 2:1 specialization (4K->1080p, 1440p->720p): 11.2 KB LDS vs 32.2 KB for 3x SM occupancy.
        if(downsampleEncodePass_.pso&&
           (!downsampleEncode2xPass_.loadShader("NrDownsampleEncode2x.dxil",cs)||
            !downsampleEncode2xPass_.create(context_.device(),cs,3*downsampleLayers,1,2))){
            downsampleEncode2xPass_={};
        }
        const bool mayReduceThreeToTwo=std::any_of(nrInstances_.begin(),nrInstances_.end(),[](const auto& layer){
            return 2u*layer->fullWidth()==3u*layer->width()&&2u*layer->fullHeight()==3u*layer->height();
        });
        constexpr auto shaderThreeToTwo="NrDownsampleEncode3To2.dxil";
        std::error_code shaderError;
        if(downsampleEncodePass_.pso&&mayReduceThreeToTwo&&
           std::filesystem::is_regular_file(runtime::shaderDirectory()/shaderThreeToTwo,shaderError)){
            if(downsampleEncode3To2Pass_.loadShader(shaderThreeToTwo,cs)&&
               downsampleEncode3To2Pass_.create(context_.device(),cs,3*downsampleLayers,1,2))
                veyra::log::info("graph","enabled exact 3:2 NR input reducer");
            else downsampleEncode3To2Pass_={};
        }
    }
    // The residual composite runs once per layer: layer 0 uses the fixed slots
    // (base, NR input, decoded output), later layers get a three-slot group each.
    // Two trailing UAV slots bind videoFrame_[0..1] for fused final-layer direct output.
    {
        const UINT residualLayers=UINT(std::max<size_t>(1,nrInstances_.size()));
        if(!residualPass_.loadShader("NrResidualComposite.dxil",cs)||
           !residualPass_.create(context_.device(),cs,4*residualLayers+2,3*residualLayers,1,engine::kNrResidualConstantCount))return false;
        // The existing residual shader can mask the complete stack against its
        // original base. No extra texture: the final layer owns outputFull().
        if(nrInstances_.size()>1&&!stackProtectionPass_.create(context_.device(),cs,4,3,1,engine::kNrResidualConstantCount))return false;
    }
    // Sets: 0 source flow, 1 NR, 2 work, 3.. NR layers, then the double SR pass motions.
    if(!flowAdaptPass_.loadShader("FlowAdapt.dxil",cs)||!flowAdaptPass_.create(context_.device(),cs,dlaaFlowSet(UINT(dlaa_.size())),1,1))return false;
    {
        // NrMotionMedian.hlsl; VEYRA_NR_MOTION_MEDIAN=0 hands the raw flow on.
        wchar_t median[4]{};
        const bool medianOff=GetEnvironmentVariableW(L"VEYRA_NR_MOTION_MEDIAN",median,4)&&median[0]==L'0';
        if(amdRdna4Flow_&&lmxxfNr_&&nvofStandalone_&&!nrInstances_.empty()&&nrInstances_.front()->motion()&&!medianOff){
            // Own byte vector: fgFlowAdaptPass_ below is created from `cs` still holding
            // FlowAdapt; loading the median into it handed FG the median shader.
            std::vector<uint8_t> medianCs;
            if(!amdMotionMedianPass_.loadShader("NrMotionMedian.dxil",medianCs)||!amdMotionMedianPass_.create(context_.device(),medianCs,2,1,1))return false;
            amdNrMotion_=makeTexture(context_.device(),nrInstances_.front()->width(),nrInstances_.front()->height(),DXGI_FORMAT_R16G16_FLOAT,true);
            if(!amdNrMotion_)return false;
        }
    }
    if(flowRefine_){
        if(!fgFlowAdaptPass_.create(context_.device(),cs,2,1,1))return false;
        if(!flowRefinePass_.loadShader("FlowRefine.dxil",cs)||!flowRefinePass_.create(context_.device(),cs,12,5,1))return false;
        if(!flowFillPass_.loadShader("FlowFill.dxil",cs)||!flowFillPass_.create(context_.device(),cs,8,3,1))return false;
        if(flowClaims_&&(!flowClaimPass_.loadShader("FlowClaim.dxil",cs)||!flowClaimPass_.create(context_.device(),cs,3,1,2)))return false;
        // 0 filled flow, 1 previous, 2 current; 3 sub-pixel flow (two sets for flowSwap). Bilinear sampler s1.
        if(subpixelFlow_&&(!flowSubpixelPass_.loadShader("FlowSubpixel.dxil",cs)||!flowSubpixelPass_.create(context_.device(),cs,8,3,1,8,0,true)))return false;
    }
    // Stage-5 output stabiliser. Only allocated when the setting is non-zero:
    // a default session never pays for it and the dispatch is skipped below, so
    // the disabled path stays byte-identical to a build without this pass.
    // Always called: with the stabiliser off this releases a pass left by the
    // previous graph, which otherwise kept copying its last frame over the
    // live output (picture frozen after turning it off, 2026-10-02).
    if(!createNrHoldPass())return false;
    // NR inference reuse: like the stabiliser, always called so a rebuild
    // without it releases the previous graph's pass.
    if(!createNrReusePass())return false;
    // Keep the legacy ingress root signature when no independent colour grade
    // needs the FP32 side output. The extra UAV is part of the R5.3 contract
    // only for graphs that actually allocate preGradeRgba_.
    const UINT ingressUavCount = preGradeRgba_ ? 2u : 1u;
    // extraSrvCount covers t8..t14: the five colour-grade tables plus the three
    // Dolby Vision profile 7 enhancement layer planes (luma, chroma, curve).
    if (!yuvPass_.loadShader(desc_.p210Input?"P210ToLinearRgb.dxil":"YuvToLinearRgb.dxil", cs) || !yuvPass_.create(context_.device(), cs, 16, 2, ingressUavCount, 12+kColorGradeConstantCount+kDolbyVisionP5ConstantCount, 7)) return false;
    const char* rgbShader=desc_.packedInput==8?"Y210ToLinearRgb.dxil":
        desc_.packedInput?"PackedCaptureToLinear.dxil":desc_.yuy2Input?"Yuy2ToLinear.dxil":"RgbToLinear.dxil";
    if((desc_.rgbInput||desc_.yuy2Input||desc_.packedInput)&&(!rgbPass_.loadShader(rgbShader,cs)||!rgbPass_.create(context_.device(),cs,12,1,ingressUavCount,(desc_.packedInput?12:8)+kColorGradeConstantCount,4)))return false;
    // Descriptor budget grows with the NR stack: encode needs one SRV+UAV pair
    // per layer, decode needs three SRVs and one UAV per layer. The base 8
    // slots the single-layer graph always used are kept as the floor.
    const UINT nrLayerSlots = UINT(std::max<size_t>(1, nrInstances_.size()));
    if (!encPass_.loadShader("ParityEncode.dxil", cs) || !encPass_.create(context_.device(), cs, 2 * nrLayerSlots, nrLayerSlots, nrLayerSlots)) return false;
    if (!decPass_.loadShader("ParityDecode.dxil", cs) || !decPass_.create(context_.device(), cs, 4 * nrLayerSlots, 3 * nrLayerSlots, nrLayerSlots)) return false;
    if(lmxxfNr_&&desc_.hdrWorking()&&!nrInstances_.empty()){
        if(!amdHdrEncodePass_.loadShader("HdrAmdNrEncode.dxil",cs)||!amdHdrEncodePass_.create(context_.device(),cs,2*nrLayerSlots,1,1))return false;
        if(!amdHdrRestorePass_.loadShader("HdrAmdNrRestore.dxil",cs)||!amdHdrRestorePass_.create(context_.device(),cs,4*nrLayerSlots,3,1))return false;
    }
    if (!blitPass_.loadShader("ScaleBlit.dxil", cs) || !blitPass_.create(context_.device(), cs, 31, 1, 1)) return false;
    // Nv12Upload stays: frame-time CopyTextureRegion is poisoned by the
    // injected layer (SEH in NGX evaluate, r33-final3 evidence); the compute
    // upload is the proven frame-path ingestion on this system.
    if (!uploadPass_.loadShader("Nv12Upload.dxil", cs) || !uploadPass_.create(context_.device(), cs, 4, 1, 2)) return false;
    if (!densifyPass_.loadShader("NvofDensify.dxil", cs) ||
        !densifyPass_.create(context_.device(), cs, 14, 5, 2)) return false;
    if(desc_.hdrWorking()&&videoSrInput_&&(!hdrVideoSrPass_.loadShader("HdrVideoSrRestore.dxil",cs)||!hdrVideoSrPass_.create(context_.device(),cs,10,3,1)))return false;
    // Three-step SR: Lanczos-2 AA before and after RTX Video SR.
    if(srPrescaled_&&(!srPrescalePass_.loadShader("NrDownsample.dxil",cs)||!srPrescalePass_.create(context_.device(),cs,2,1,1)))return false;
    if(desc_.previewDisplayReduced&&
       (!workReducePass_.loadShader("NrDownsample.dxil",cs)||!workReducePass_.create(context_.device(),cs,2,1,1)))return false;
    if(smartSrAuto_&&(!smartSrPass_.loadShader("SmartSrReduce.dxil",cs)||!smartSrPass_.create(context_.device(),cs,4,1,1,kSmartSrConstants)))return false;
    if(smartSrAuto_&&(!smartSrProbeReducePass_.loadShader("SmartSrProbeReduce.dxil",cs)||!smartSrProbeReducePass_.create(context_.device(),cs,2,1,1,kSmartSrConstants)||
                      !smartSrProbeResidualPass_.loadShader("SmartSrProbeResidual.dxil",cs)||!smartSrProbeResidualPass_.create(context_.device(),cs,3,2,1,16)))return false;
    srResolveSrgb_=false;
    if(videoSrOutput_&&srResolveActive()){
        D3D12_FEATURE_DATA_D3D12_OPTIONS3 caps{};
        srResolveSrgb_=!desc_.hdrWorking()&&SUCCEEDED(context_.device()->CheckFeatureSupport(
            D3D12_FEATURE_D3D12_OPTIONS3,&caps,sizeof(caps)))&&caps.CastingFullyTypedFormatSupported;
        const char* shader = srOutW_ == 2*workW_ && srOutH_ == 2*workH_ ? "SrResolve2x.dxil" : "SrResolve.dxil";
        if(!srResolvePass_.loadShader(shader,cs)||!srResolvePass_.create(context_.device(),cs,10,3,1))return false;
    }
    if(firstSrInput_&&desc_.hdrWorking()&&(!firstSrRestorePass_.loadShader("HdrVideoSrRestore.dxil",cs)||!firstSrRestorePass_.create(context_.device(),cs,4,3,1)))return false;
    if (!stager_.initialize(context_.device(), 128)) {
        veyra::log::error("graph", "descriptor stager init failed");
        return false;
    }
    return true;
}

bool EnhanceGraph::submitGraph(uint32_t slot) {
    if(!ring_->submitAndSignal(slot))return false;
    if(activeGpuDirectFrame_){
        activeGpuDirectFrame_->gpuRead(context_.fence(),ring_->lastSignaledValue());
        activeGpuDirectFrame_=nullptr;
    }
    for(auto& backend:amfSr_)if(backend&&!backend->retireSubmitted()){failedBackend_=engine::FailedBackend::Sr;return false;}
    for(auto& layer:nrInstances_)if(layer->amd && !layer->amd->retireSubmitted()) { failedBackend_=engine::FailedBackend::Nr; return false; }
    return true;
}

bool EnhanceGraph::createViews()
{
    bindSignedHdrRestore(firstSrHdrRestore_,srStageInput(),firstSrLinear_.Get());
    bindSignedHdrRestore(srHdrRestore_,desc_.dualSr?srPrescaled_.Get():srStageInput(),workRgba_.Get());
    if(hudLock_||hudProtect_||subtitleHold_){
        ID3D12Resource* const real[2]={videoFrame_[0].Get(),videoFrame_[1].Get()};
        std::array<ID3D12Resource*,kGeneratedPoolSlots> generated{};
        for(size_t i=0;i<kGeneratedPoolSlots;++i)generated[i]=genFrame_[i].Get();
        ID3D12Resource* const detection[2]={hudDetectionSource_[0]?hudDetectionSource_[0].Get():real[0],
                                             hudDetectionSource_[1]?hudDetectionSource_[1].Get():real[1]};
        if(subtitleHold_)subtitleHold_->createViews(context_.device(),stager_,real,generated.data(),fgEnabled_&&!presentSinkFg()?unsigned(generated.size()):0u,detection);
        if(hudLock_)hudLock_->createViews(context_.device(),stager_,real,generated.data(),fgEnabled_&&!presentSinkFg()?unsigned(generated.size()):0u,desc_.hudAllEffects?detection:real);
        if(hudProtect_)hudProtect_->createViews(context_.device(),stager_,real,generated.data(),
            effectiveFgUsesFlow()?(amdPlaneMotionActive()?amdPyr_->motion():flowRefine_?fgBaseFlow_.Get():hasBaseFlow_?baseFlow_.Get():nullptr):nullptr,
            desc_.hudAllEffects?detection:real);
    }
    if(borderGuard_){
        ID3D12Resource* const real[2]={fgInput(0),fgInput(1)};
        std::array<ID3D12Resource*,kGeneratedPoolSlots> generated{};
        for(size_t i=0;i<kGeneratedPoolSlots;++i)generated[i]=genFrame_[i].Get();
        const bool hasDisable=!fsrFgBackend_&&!vfgBackend_&&!amdVfgBackend_&&!amfFrc_&&!rife_;
        ID3D12Resource* const disables[2]={hasDisable?fgDisable_[0].Get():nullptr,hasDisable?fgDisable_[1].Get():nullptr};
        // Feed flowTex_ directly at native flow extent (eliminates 4K FlowAdapt + 128 MiB work-res history).
        borderGuard_->createViews(context_.device(),stager_,flowTex_.Get(),confTex_.Get(),real,generated.data(),disables);
    }
    if(fgAntiFlicker_){
        ID3D12Resource* const real[2]={fgInput(0),fgInput(1)};
        std::array<ID3D12Resource*,kGeneratedPoolSlots> generated{};
        for(size_t i=0;i<kGeneratedPoolSlots;++i)generated[i]=genFrame_[i].Get();
        const bool hasDisable=!fsrFgBackend_&&!vfgBackend_&&!amdVfgBackend_&&!amfFrc_&&!rife_;
        ID3D12Resource* const disables[2]={hasDisable?fgDisable_[0].Get():nullptr,hasDisable?fgDisable_[1].Get():nullptr};
        fgAntiFlicker_->createViews(context_.device(),stager_,real,generated.data(),disables);
    }
    // Descriptor initialization is DEFAULT ON since the RAW-upload-SRV removal
    // (2026-09-06): texture SRV/UAV views keep the device alive and NVOF
    // executing (r33b-tu: 599/599 executes, real motion/confidence, 0
    // removals) and eliminate the uninitialized-slot dispatches behind GBV
    // id=938. VEYRA_VIEWS_OFF preserves the legacy behavior for A/B.
    const bool viewsOn = GetEnvironmentVariableW(L"VEYRA_VIEWS_OFF", nullptr, 0) == 0;
    const bool viewsTex = viewsOn;
    const bool viewsUav = viewsOn;
    if (!viewsOn) {
        veyra::log::warn("graph", "static views DISABLED (VEYRA_VIEWS_OFF; legacy behavior)");
        return true;
    }
    auto cpu = [this](const ComputePass& p, UINT slot) { return cpuHandleOf(p, slot); };
    auto gpu = [this](const ComputePass& p, UINT slot) { return gpuHandleOf(p, slot); };
    (void)gpu;
    // SRVs must go through the staging heap (CopyDescriptorsSimple into the
    // visible heap): direct CreateShaderResourceView writes into visible
    // heaps trigger the fabricated device-removed on this system (bare
    // stage 9 evidence; the safe path is proven 600/600).
    auto stagedSrv = [this](ID3D12Resource* resource, DXGI_FORMAT fmt,
                            ComputePass& pass, UINT slot) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = fmt;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MostDetailedMip = 0;
        srv.Texture2D.MipLevels = 1;
        srv.Texture2D.PlaneSlice = 0;
        srv.Texture2D.ResourceMinLODClamp = 0.0f;
        stager_.stageSrv(resource, &srv, pass.heap.Get(), slot);
    };

    if(!sourcePostPasses_.empty())(void)chainSlotViews(sourcePostPasses_,srcRgba_.Get(),"source-size");
    if(!preNrPasses_.empty())(void)chainSlotViews(preNrPasses_,workRgba_.Get(),"pre-NR");
    for(size_t layer=1;layer<nrInstances_.size()&&layer<interNrPasses_.size();++layer){
        if(interNrPasses_[layer].empty())continue;
        auto* input=interNrProtectionRgba_&&layer==desc_.interNrProtectionTarget()?interNrProtectionRgba_.Get():nrInstances_[layer-1]->fullTarget();
        (void)chainSlotViews(interNrPasses_[layer],input,"inter-NR");
    }
    if(!preSrPasses_.empty())(void)chainSlotViews(preSrPasses_,preSrBaseInput(),"pre-SR");
    stagedSrv(srcRgba_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, blitPass_, 15);
    // Layer 0 downsamples the stage input; later layers downsample the previous
    // layer's result, so each gets its own slot-0 source.
    // Downsample descriptors, one (source, target) pair per layer that needs
    // one: a borrowing layer is skipped entirely. Layer 0 reads the stage input;
    // later layers read the previous layer's full-extent output. Slots 0/1 keep
    // the original arrangement so the single-layer graph is unchanged.
    {
        const UINT layers = UINT(std::max<size_t>(1, nrInstances_.size()));
        for (size_t layerIndex = 0; layerIndex < nrInstances_.size(); ++layerIndex) {
            auto* layer = nrInstances_[layerIndex].get();
            if(!layer->created())continue;
            const UINT k = UINT(layerIndex);
            ID3D12Resource* source = nrLayerBase(layerIndex);
            stagedSrv(source, DXGI_FORMAT_R16G16B16A16_FLOAT, downsamplePass_, 2 * k);
            if (!layer->inputIsBorrowed()) {
                makeUav(context_.device(), layer->input(), DXGI_FORMAT_R16G16B16A16_FLOAT, cpu(downsamplePass_, 2 * layers + 2 * k));
                if (layer->proxy()) {
                    for(auto* pass:{&downsampleEncodePass_,&downsampleEncode2xPass_,&downsampleEncode3To2Pass_}) {
                        if(!pass->pso)continue;
                        stagedSrv(source, DXGI_FORMAT_R16G16B16A16_FLOAT, *pass, k);
                        makeUav(context_.device(), layer->input(), DXGI_FORMAT_R16G16B16A16_FLOAT,
                                cpu(*pass, layers + 2 * k));
                        makeUav(context_.device(), layer->proxy(), DXGI_FORMAT_R8G8B8A8_UNORM,
                                cpu(*pass, layers + 2 * k + 1));
                    }
                }
            }
        }
    }
    // The residual composite runs once per layer. Layer 0 keeps the original
    // slot triple (base, NR input, decoded output); every later layer owns the
    // group starting at 3k, whose base is the previous layer's finished result.
    //
    // Each layer also needs its OWN output descriptor. A single shared u0 meant
    // every layer's composite landed in the same texture while the barrier after
    // it named a different resource: layer 1 read a texture nothing had written,
    // which is what turned a two-layer stack black.
    for(size_t layerIndex=0;layerIndex<nrInstances_.size();++layerIndex){
        const UINT k=UINT(layerIndex);
        // The shader reads base (t0), the NR-extent input (t1) and the neural
        // result (t2); the heap keeps those three per layer, in order.
        ID3D12Resource* base=nrLayerBase(layerIndex);
        const auto& layer=*nrInstances_[layerIndex];
        stagedSrv(base,DXGI_FORMAT_R16G16B16A16_FLOAT,residualPass_,3*k+0);
        stagedSrv(layer.created()?layer.input():nrLayerBase(desc_.nrResidualStackBase(layerIndex)),
                  DXGI_FORMAT_R16G16B16A16_FLOAT,residualPass_,3*k+1);
        stagedSrv(layer.created()?layer.finalRgba():base,DXGI_FORMAT_R16G16B16A16_FLOAT,residualPass_,3*k+2);
    }
    // Temporal stabilisation belongs to a layer, and its output is that layer's
    // composite target: what the residual pass writes, what the next layer reads,
    // and — for the last layer — what the output blit consumes. Initialising it
    // with the residual target keeps one destination per layer; a previous
    // version only ever initialised the single-layer case, so turning the switch
    // on in a stacked chain did nothing at all.
    {
        const UINT residualLayers = UINT(std::max<size_t>(1, nrInstances_.size()));
        for (size_t layerIndex = 0; layerIndex < nrInstances_.size(); ++layerIndex) {
            auto* layer = nrInstances_[layerIndex].get();
            const bool last = layerIndex + 1 == nrInstances_.size();
            // A stabilised layer composites into the temporal pass's raw input;
            // the pass then writes the layer's full-extent target. Either way
            // `fullTarget()` is the finished image the next layer reads.
            layer->stabilised = layer->temporalEnabled;
            ID3D12Resource* target = (last && !layer->outputFull()) ? residualRgba_.Get() : layer->outputFull();
            layer->setFullTarget(target);
            ID3D12Resource* base = nrLayerBase(layerIndex);
            // Initialisation MUST come before the descriptor write: it is what
            // allocates the raw input the descriptor names. Writing the
            // descriptor first bound a null resource, so the composite went
            // nowhere and the final texture was never touched.
            if (layer->stabilised &&
                // With inference reuse the stabiliser reads the reuse pass's motion: the
                // ordinary flow after an inferred frame, the chained motion after a
                // reused one, so its history is always reprojected from where it was made.
                !layer->temporal().initialize(context_.device(), base, nrReusePass_?nrReusePass_->motion():flowTex_.Get(), target,
                    layerIndex < desc_.nrLayersAntiFlicker.size()
                        ? desc_.nrLayersAntiFlicker[layerIndex] : desc_.nrAntiFlicker)) return false;
            makeUav(context_.device(),
                    layer->stabilised ? layer->temporal().raw() : target,
                    DXGI_FORMAT_R16G16B16A16_FLOAT, cpu(residualPass_, 3 * residualLayers + UINT(layerIndex)));
        }
        // Direct-output UAV slots for fused final NR residual -> videoFrame_[0..1] (Wave 9D-F2).
        for (UINT p = 0; p < 2; ++p) {
            makeUav(context_.device(), videoFrame_[p].Get(), outputFormat(), cpu(residualPass_, 4 * residualLayers + p));
        }
    }
    if(nrInstances_.size()>1 && (interNrProtectionRgba_ || preSrProtectionRgba_ || desc_.protection.enabled)){
        auto* original=nrBaseInput();
        stagedSrv(original,DXGI_FORMAT_R16G16B16A16_FLOAT,stackProtectionPass_,0);
        stagedSrv(original,DXGI_FORMAT_R16G16B16A16_FLOAT,stackProtectionPass_,1);
        auto* protectedInput=interNrProtectionRgba_?nrInstances_[desc_.interNrProtectionTarget()-1]->fullTarget():
            (preSrProtectionRgba_?nrInstances_[desc_.nrBeforeSrLayerCount()-1]->fullTarget():nrInstances_.back()->fullTarget());
        stagedSrv(protectedInput,DXGI_FORMAT_R16G16B16A16_FLOAT,stackProtectionPass_,2);
        auto* protectionOutput=interNrProtectionRgba_?interNrProtectionRgba_.Get():(preSrProtectionRgba_?preSrProtectionRgba_.Get():residualRgba_.Get());
        makeUav(context_.device(),protectionOutput,DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(stackProtectionPass_,3));
    }
    // NR/SR motion from the refined + filled flow when available.
    stagedSrv(refinedSharedFlow_&&fgFlowFilled_?(fgFlowSubpixel_?fgFlowSubpixel_.Get():fgFlowFilled_.Get()):flowTex_.Get(),DXGI_FORMAT_R16G16_FLOAT,flowAdaptPass_,0);
    makeUav(context_.device(),nrFlow_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,1));
    if(amdNrMotion_){
        stagedSrv(nrInstances_.front()->motion(),DXGI_FORMAT_R16G16_FLOAT,amdMotionMedianPass_,0);
        makeUav(context_.device(),amdNrMotion_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(amdMotionMedianPass_,1));
    }
    makeUav(context_.device(),baseFlow_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,2));
    for(size_t i=0;i<nrInstances_.size();++i)if(nrInstances_[i]->motion())
        makeUav(context_.device(),nrInstances_[i]->motion(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,3+UINT(i)));
    if(firstSrFlow_)makeUav(context_.device(),firstSrFlow_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,firstSrFlowSet()));
    if(secondSrFlow_)makeUav(context_.device(),secondSrFlow_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,secondSrFlowSet()));
    for(UINT i=0;i<dlaa_.size();++i)if(dlaa_[i].adaptedMotion)
        makeUav(context_.device(),dlaa_[i].adaptedMotion.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowAdaptPass_,dlaaFlowSet(i)));
    if(flowRefine_){
        // FlowRefine: 0 raw grid vectors, 1 previous, 2 current, 3 NVOF backward grid vectors,
        // 4 FidelityFX scene changes (3/4 null when unused); 5 refined. FlowClaim: 0 refined;
        // 1 claims, 2 disagreement. FlowFill: 0 refined, 1 current, 2 FlowClaim disagreement
        // (null without); 3 filled. Adapt: 0 filled; 1 work-extent XeSS motion.
        D3D12_SHADER_RESOURCE_VIEW_DESC raw{};raw.Format=DXGI_FORMAT_R16G16_SINT;raw.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        raw.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;raw.Texture2D.MipLevels=1;
        D3D12_SHADER_RESOURCE_VIEW_DESC single=raw;single.Format=DXGI_FORMAT_R32_UINT;
        for(UINT swap=0;swap<2;++swap){
            const UINT rBase=swap*6;
            auto* prevRes=swap?nvofInB_.Get():nvofInA_.Get();
            auto* curRes=swap?nvofInA_.Get():nvofInB_.Get();
            stager_.stageSrv(nvofRawTex_.Get(),&raw,flowRefinePass_.heap.Get(),rBase+0);
            stagedSrv(prevRes,DXGI_FORMAT_B8G8R8A8_UNORM,flowRefinePass_,rBase+1);
            stagedSrv(curRes,DXGI_FORMAT_B8G8R8A8_UNORM,flowRefinePass_,rBase+2);
            stager_.stageSrv(nvofReverseTex_.Get(),&raw,flowRefinePass_.heap.Get(),rBase+3);
            stager_.stageSrv(amdOf_?amdOf_->sceneChanges():nullptr,&single,flowRefinePass_.heap.Get(),rBase+4);
            makeUav(context_.device(),fgFlowRefined_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(flowRefinePass_,rBase+5));
        }
        if(flowClaims_){
            stagedSrv(fgFlowRefined_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,flowClaimPass_,0);
            makeUav(context_.device(),fgFlowClaims_.Get(),DXGI_FORMAT_R32_UINT,cpu(flowClaimPass_,1));
            makeUav(context_.device(),fgFlowAgreement_.Get(),DXGI_FORMAT_R16_FLOAT,cpu(flowClaimPass_,2));
        }
        single.Format=DXGI_FORMAT_R16_FLOAT;
        for(UINT swap=0;swap<2;++swap){
            const UINT fBase=swap*4;
            auto* curRes=swap?nvofInA_.Get():nvofInB_.Get();
            stagedSrv(fgFlowRefined_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,flowFillPass_,fBase+0);
            stagedSrv(curRes,DXGI_FORMAT_B8G8R8A8_UNORM,flowFillPass_,fBase+1);
            stager_.stageSrv(fgFlowAgreement_.Get(),&single,flowFillPass_.heap.Get(),fBase+2);
            makeUav(context_.device(),fgFlowFilled_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowFillPass_,fBase+3));
        }
        if(fgFlowSubpixel_){
            for(UINT swap=0;swap<2;++swap){
                const UINT sBase=swap*4;
                auto* prevRes=swap?nvofInB_.Get():nvofInA_.Get();
                auto* curRes=swap?nvofInA_.Get():nvofInB_.Get();
                stagedSrv(fgFlowFilled_.Get(),DXGI_FORMAT_R16G16_FLOAT,flowSubpixelPass_,sBase+0);
                stagedSrv(prevRes,DXGI_FORMAT_B8G8R8A8_UNORM,flowSubpixelPass_,sBase+1);
                stagedSrv(curRes,DXGI_FORMAT_B8G8R8A8_UNORM,flowSubpixelPass_,sBase+2);
                makeUav(context_.device(),fgFlowSubpixel_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(flowSubpixelPass_,sBase+3));
            }
        }
        stagedSrv(fgFlowSubpixel_?fgFlowSubpixel_.Get():fgFlowFilled_.Get(),DXGI_FORMAT_R16G16_FLOAT,fgFlowAdaptPass_,0);
        makeUav(context_.device(),fgBaseFlow_.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(fgFlowAdaptPass_,1));
    }
    const DXGI_FORMAT videoSrFmt = hdrVideoSrPq10_ ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    if(desc_.hdrWorking()&&videoSrInput_){
        stagedSrv(srcRgba_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,hdrVideoSrPass_,0);
        stagedSrv(videoSrInput_.Get(),videoSrFmt,hdrVideoSrPass_,1);
        stagedSrv(videoSrOutput_.Get(),videoSrFmt,hdrVideoSrPass_,2);
        makeUav(context_.device(),workRgba_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(hdrVideoSrPass_,3));
        stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,hdrVideoSrPass_,4);
        stagedSrv(videoSrInput_.Get(),videoSrFmt,hdrVideoSrPass_,5);
        stagedSrv(videoSrOutput_.Get(),videoSrFmt,hdrVideoSrPass_,6);
        if(srPrescaled_){
            stagedSrv(srPrescaled_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,hdrVideoSrPass_,7);
            stagedSrv(videoSrInput_.Get(),videoSrFmt,hdrVideoSrPass_,8);
            stagedSrv(videoSrOutput_.Get(),videoSrFmt,hdrVideoSrPass_,9);
        }
    }
    // G2b: source stage -> smaller working texture (0 SRV, 1 UAV).
    if(workReducePass_.pso){
        stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,workReducePass_,0);
        makeUav(context_.device(),workRgba_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(workReducePass_,1));
    }
    // Three-step SR. Prescale: 0 resolved SR input, 1 shrunk input (UAV); ScaleBlit
    // encodes the shrunk input from blit slot 21. Resolve uses hdrVideoSrPass_'s
    // layout: (base, encoded input, SR result) at 0 source / 4 resolved SR input /
    // 7 shrunk input, 3 the work texture (UAV).
    if(srPrescaled_){
        stagedSrv(srPrescaleInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,srPrescalePass_,0);
        makeUav(context_.device(),srPrescaled_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(srPrescalePass_,1));
        if(smartSrAuto_){
            // Rows: linear source -> smartSrMid_ (coded); columns: smartSrMid_ -> srPrescaled_ (linear).
            stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,smartSrPass_,0);
            makeUav(context_.device(),smartSrMid_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(smartSrPass_,1));
            stagedSrv(smartSrMid_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,smartSrPass_,2);
            makeUav(context_.device(),srPrescaled_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(smartSrPass_,3));
        }
        stagedSrv(srPrescaled_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,blitPass_,21);
        if(smartSrAuto_){
            stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,smartSrProbeReducePass_,0);
            makeUav(context_.device(),smartSrProbeReduced_.Get(),DXGI_FORMAT_R32_FLOAT,cpu(smartSrProbeReducePass_,1));
            stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,smartSrProbeResidualPass_,0);
            stagedSrv(smartSrProbeReduced_.Get(),DXGI_FORMAT_R32_FLOAT,smartSrProbeResidualPass_,1);
            D3D12_UNORDERED_ACCESS_VIEW_DESC stats{};
            stats.Format=DXGI_FORMAT_UNKNOWN;stats.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
            stats.Buffer.NumElements=UINT(kSmartSrProbes*kSmartSrProbeRows);stats.Buffer.StructureByteStride=16;
            context_.device()->CreateUnorderedAccessView(smartSrProbeStats_.Get(),nullptr,&stats,cpu(smartSrProbeResidualPass_,2));
        }
    }
    if(firstSrInput_){
        stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,blitPass_,22);
        makeUav(context_.device(),firstSrLinear_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(blitPass_,25));
        makeUav(context_.device(),firstSrInput_.Get(),videoSrFmt,cpu(blitPass_,23));
        stagedSrv(firstSrOutput_.Get(),videoSrFmt,blitPass_,24);
        if(desc_.hdrWorking()){
            stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,firstSrRestorePass_,0);
            stagedSrv(firstSrInput_.Get(),videoSrFmt,firstSrRestorePass_,1);
            stagedSrv(firstSrOutput_.Get(),videoSrFmt,firstSrRestorePass_,2);
            makeUav(context_.device(),firstSrLinear_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(firstSrRestorePass_,3));
        }
    }
    if(videoSrOutput_&&srResolveActive()){
        ID3D12Resource* bases[3]={srcRgba_.Get(),srStageInput(),srPrescaled_?srPrescaled_.Get():srcRgba_.Get()};
        const UINT sets[3]={0,4,7};
        for(size_t i=0;i<3;++i){
            stagedSrv(bases[i],DXGI_FORMAT_R16G16B16A16_FLOAT,srResolvePass_,sets[i]);
            stagedSrv(videoSrInput_.Get(),videoSrFmt,srResolvePass_,sets[i]+1);
            const auto format=srResolveSrgb_?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:videoSrFmt;
            stagedSrv(videoSrOutput_.Get(),format,srResolvePass_,sets[i]+2);
        }
        makeUav(context_.device(),workRgba_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(srResolvePass_,3));
    }
    // Immutable per-resource views.
    if(desc_.rgbInput||desc_.yuy2Input||desc_.packedInput){
        stagedSrv(rgbTex_.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,rgbPass_,0);
        if(desc_.rgbInput){
            // Hardware TMU component swizzle for BGR0/BGRA/RGB0 capture frames:
            // eliminates 4K CPU byte-swizzle into write-combined upload memory.
            auto stageRgbMapping=[&](UINT slot,UINT mapping){
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
                srv.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
                srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
                srv.Shader4ComponentMapping=mapping;
                srv.Texture2D.MipLevels=1;
                stager_.stageSrv(rgbTex_.Get(),&srv,rgbPass_.heap.Get(),slot);
            };
            stageRgbMapping(5,D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2,1,0,D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)); // BGR0
            stageRgbMapping(6,D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2,1,0,3)); // BGRA
            stageRgbMapping(7,D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0,1,2,D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1)); // RGB0
        }
        makeUav(context_.device(),srcRgba_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(rgbPass_,1));
        if(preGradeRgba_)makeUav(context_.device(),preGradeRgba_.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpu(rgbPass_,2));
    }
    if (viewsTex) stagedSrv(lumaTex_.Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R8_UNORM, yuvPass_, 0);
    if (viewsTex) stagedSrv(chromaTex_.Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R8G8_UNORM, yuvPass_, 1);
    if (viewsUav) {
        makeUav(context_.device(), srcRgba_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, cpu(yuvPass_, 2));
        if(preGradeRgba_)makeUav(context_.device(),preGradeRgba_.Get(),DXGI_FORMAT_R32G32B32A32_FLOAT,cpu(yuvPass_,3));
    }
    // NR encode/decode descriptors are per layer. Each layer gets the same
    // slot layout inside its own ranges, so one shader pair serves every layer:
    // slot 0 = the layer's input, slot 1 = its proxy (encode) or neural output
    // (decode), slot 2 = its neural output (decode), slot 3 = its decoded RGBA.
    {
        // Encode: SRV k = the layer's input, UAV (L+k) = its proxy.
        // Decode: SRVs 3k..3k+2 = input/proxy/neural, UAV (3L+k) = its decoded
        // output. The heap puts every SRV before every UAV, so the UAV index
        // carries the layer count.
        const UINT layers = UINT(std::max<size_t>(1, nrInstances_.size()));
        for (size_t layerIndex = 0; layerIndex < nrInstances_.size(); ++layerIndex) {
            auto* layer = nrInstances_[layerIndex].get();
            if(!layer->created())continue;
            const UINT k = UINT(layerIndex);
            if (viewsTex) stagedSrv(layer->input(), DXGI_FORMAT_R16G16B16A16_FLOAT, encPass_, k);
            if (viewsUav) makeUav(context_.device(), layer->proxy(), DXGI_FORMAT_R8G8B8A8_UNORM, cpu(encPass_, layers + k));
            if (viewsTex) stagedSrv(layer->input(), DXGI_FORMAT_R16G16B16A16_FLOAT, decPass_, 3 * k + 0);
            if (viewsTex) stagedSrv(layer->proxy(), DXGI_FORMAT_R8G8B8A8_UNORM, decPass_, 3 * k + 1);
            if (viewsTex) stagedSrv(layer->neural(), DXGI_FORMAT_R8G8B8A8_UNORM, decPass_, 3 * k + 2);
            if (viewsUav) makeUav(context_.device(), layer->finalRgba(), DXGI_FORMAT_R16G16B16A16_FLOAT, cpu(decPass_, 3 * layers + k));
            if(layer->amdHdrProxy()){
                if(viewsTex){
                    stagedSrv(layer->input(),DXGI_FORMAT_R16G16B16A16_FLOAT,amdHdrEncodePass_,2*k);
                    stagedSrv(layer->input(),DXGI_FORMAT_R16G16B16A16_FLOAT,amdHdrRestorePass_,4*k);
                    stagedSrv(layer->amdHdrProxy(),DXGI_FORMAT_R16G16B16A16_FLOAT,amdHdrRestorePass_,4*k+1);
                    stagedSrv(layer->amdHdrNeural(),DXGI_FORMAT_R16G16B16A16_FLOAT,amdHdrRestorePass_,4*k+2);
                }
                if(viewsUav){
                    makeUav(context_.device(),layer->amdHdrProxy(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(amdHdrEncodePass_,2*k+1));
                    makeUav(context_.device(),layer->finalRgba(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(amdHdrRestorePass_,4*k+3));
                }
            }
        }
    }
    if (viewsUav) makeUav(context_.device(), lumaTex_.Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R8_UNORM, cpu(uploadPass_, 2));
    if (viewsUav) makeUav(context_.device(), chromaTex_.Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R8G8_UNORM, cpu(uploadPass_, 3));
    // Software NV12 ingestion uses plane copies; no raw-SRV dispatch.
    // Blit pass layout (all static; per-use offsets chosen at bind time):
    //  0: srcRgba SRV        1: workRgba UAV      (SR bypass / NR-off blit)
    //  2: finalRgba SRV      3/4: videoFrame UAV  (section 5)
    //  5: nvofInB SRV        6: nvofInA UAV       (NVOF A:=B)
    //  7/8: videoFrame SRV   9: nvofInB UAV       (NVOF B:=video)
    // 10: genTex SRV        11/12: videoFrame SRV (presents)
    // 13/14: genTex SRV (slot 2)
    // 18: resolved SR input (pre-SR NR/protection/color, or original source)
    if(videoSrInput_&&viewsUav)makeUav(context_.device(),videoSrInput_.Get(),videoSrFmt,cpu(blitPass_,16));
    if(videoSrOutput_&&viewsTex)stagedSrv(videoSrOutput_.Get(),videoSrFmt,blitPass_,17);
    if (viewsTex) stagedSrv(srStageInput(),DXGI_FORMAT_R16G16B16A16_FLOAT,blitPass_,18);
    if(videoHdrInput_&&viewsUav)makeUav(context_.device(),videoHdrInput_.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,cpu(blitPass_,19));
    if(videoHdrOutput_&&viewsTex)stagedSrv(videoHdrOutput_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,blitPass_,20);
    if (viewsTex) stagedSrv(srcRgba_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, blitPass_, 0);
    // Colour-grade tables: four SRVs at the extra table's fixed register base.
    if(colorActive_){
        D3D12_SHADER_RESOURCE_VIEW_DESC lutSrv{};
        lutSrv.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
        lutSrv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;
        lutSrv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        lutSrv.Texture3D.MipLevels=1;
        for(auto* pass:{&yuvPass_,&rgbPass_}){
            if(!pass->heap)continue;
            stager_.stageSrv(colorCurveTex_.Get(),nullptr,pass->heap.Get(),8);
            stager_.stageSrv(colorHueTex_.Get(),nullptr,pass->heap.Get(),9);
            stager_.stageSrv(colorLumTex_.Get(),nullptr,pass->heap.Get(),10);
            stager_.stageSrv(colorLutTex_.Get(),&lutSrv,pass->heap.Get(),11);
        }
    }
    unsigned colorOrdinal=0;
    // When the ingress grade is disabled, independent instances must consume
    // the FP32 pre-grade conversion. Reading srcRgba_ here would quantize to
    // FP16 before the non-linear standalone grade and recreate the HDR drift.
    auto* colorInput=preGradeRgba_ ? preGradeRgba_.Get() : srcRgba_.Get();
    for(auto& instance:additionalColorInstances_)if(instance){
        // The last pass can write back to ingress once its input is scratch.
        // A single standalone pass uses one GPU CopyResource after dispatch.
        auto* target=(colorOrdinal+1==additionalColorActiveCount_&&colorOrdinal>0)?srcRgba_.Get():colorScratch_[colorOrdinal%2].Get();
        instance->createViews(context_.device(),stager_,colorInput,target);
        colorInput=target;++colorOrdinal;
    }
    if (viewsUav) makeUav(context_.device(), workRgba_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, cpu(blitPass_, 1));
    auto* finalInput=nrEnabled_&&desc_.finalNrAfterSr()?residualRgba_.Get():(preNrColorOutput_?preNrColorOutput_:workRgba_.Get());
    if(!tailPasses_.empty()){
        finalInput=chainSlotViews(tailPasses_,finalInput,"tail");
        tailColorOutput_=finalInput;
    }
    for(unsigned parity=0;parity<2;++parity)if(hudDetectionSource_[parity]){
        if(viewsTex)stagedSrv(sourceReferences_[parity].Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,blitPass_,27+parity);
        if(viewsUav)makeUav(context_.device(),hudDetectionSource_[parity].Get(),outputFormat(),cpu(blitPass_,29+parity));
    }
    if (viewsTex) stagedSrv(finalInput, DXGI_FORMAT_R16G16B16A16_FLOAT, blitPass_, 2);
    if (viewsUav) makeUav(context_.device(), videoFrame_[0].Get(), outputFormat(), cpu(blitPass_, 3));
    if (viewsUav) makeUav(context_.device(), videoFrame_[1].Get(), outputFormat(), cpu(blitPass_, 4));
    if (viewsTex) stagedSrv(nvofInB_.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, blitPass_, 5);
    if (viewsUav) makeUav(context_.device(), nvofInA_.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, cpu(blitPass_, 6));
    if (viewsTex) stagedSrv(videoFrame_[0].Get(), outputFormat(), blitPass_, 7);
    if (viewsTex) stagedSrv(videoFrame_[1].Get(), outputFormat(), blitPass_, 8);
    if (viewsUav) makeUav(context_.device(), nvofInB_.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, cpu(blitPass_, 9));
    if (viewsTex) stagedSrv(genFrame_[0].Get(), outputFormat(), blitPass_, 10);
    if (viewsTex) stagedSrv(genFrame_[1].Get(), outputFormat(), blitPass_, 13);
    if (viewsTex) stagedSrv(videoFrame_[0].Get(), outputFormat(), blitPass_, 11);
    if (viewsTex) stagedSrv(videoFrame_[1].Get(), outputFormat(), blitPass_, 12);

    // Densify pass views (two ping-pong sets, stride 7): 0=rawFlow SRV(int2) 1=cost SRV(uint)
    // 2=previous RGB,3=current RGB,4=AMD SCD;5=flow UAV,6=confidence UAV.
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC rf{};
        rf.Format = DXGI_FORMAT_R16G16_SINT;
        rf.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        rf.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        rf.Texture2D.MostDetailedMip = 0;
        rf.Texture2D.MipLevels = 1;
        rf.Texture2D.PlaneSlice = 0;
        rf.Texture2D.ResourceMinLODClamp = 0.0f;
        D3D12_SHADER_RESOURCE_VIEW_DESC rc{};
        rc.Format = DXGI_FORMAT_R8_UINT;
        rc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        rc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        rc.Texture2D.MostDetailedMip = 0;
        rc.Texture2D.MipLevels = 1;
        rc.Texture2D.PlaneSlice = 0;
        rc.Texture2D.ResourceMinLODClamp = 0.0f;
        D3D12_SHADER_RESOURCE_VIEW_DESC scd = rc;
        scd.Format = DXGI_FORMAT_R32_UINT;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uf{};
        uf.Format = DXGI_FORMAT_R16G16_FLOAT;
        uf.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uc{};
        uc.Format = DXGI_FORMAT_R8_UNORM;
        uc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        for (UINT swap = 0; swap < 2; ++swap) {
            const UINT dBase = swap * 7;
            auto* prevRes = swap ? nvofInB_.Get() : nvofInA_.Get();
            auto* curRes = swap ? nvofInA_.Get() : nvofInB_.Get();
            if (viewsTex) {
                stager_.stageSrv(nvofRawTex_.Get(), &rf, densifyPass_.heap.Get(), dBase + 0);
                stager_.stageSrv(nvofCostTex_.Get(), &rc, densifyPass_.heap.Get(), dBase + 1);
                stagedSrv(prevRes, DXGI_FORMAT_B8G8R8A8_UNORM, densifyPass_, dBase + 2);
                stagedSrv(curRes, DXGI_FORMAT_B8G8R8A8_UNORM, densifyPass_, dBase + 3);
                stager_.stageSrv(amdOf_ ? amdOf_->sceneChanges() : nullptr, &scd, densifyPass_.heap.Get(), dBase + 4);
            }
            context_.device()->CreateUnorderedAccessView(flowTex_.Get(), nullptr, &uf, cpu(densifyPass_, dBase + 5));
            context_.device()->CreateUnorderedAccessView(confTex_.Get(), nullptr, &uc, cpu(densifyPass_, dBase + 6));
        }
    }
    if(exclusionPass_.heap){
        const unsigned outputs=desc_.writesProtectedOutput()&&fgEnabled_&&!presentSinkFg()?kOutputPoolSlots:2;
        for(unsigned output=0;output<outputs;++output){
            const bool isGenerated=output>=2;
            auto* enhanced=isGenerated?genFrame_[output-2].Get():videoFrame_[output].Get();
            // Generated frames run in-place UAV RMW directly on genFrame_[output-2] (no scratch copy).
            auto* destination=isGenerated?enhanced:(exclusionVideo_[output]?exclusionVideo_[output].Get():exclusionScratch_.Get());
            for(unsigned raw=0;raw<2;++raw){
                const unsigned base=(output*2+raw)*12;
                if(viewsTex){
                    stagedSrv(isGenerated?nullptr:enhanced,outputFormat(),exclusionPass_,base);
                    stagedSrv(sourceReferences_[raw].Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,exclusionPass_,base+1);
                    stagedSrv(videoFrame_[output<2?1-raw:raw].Get(),outputFormat(),exclusionPass_,base+2);
                    stagedSrv(hudProtect_?hudProtect_->mask(raw):nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,exclusionPass_,base+3);
                    stagedSrv(hudLock_?hudLock_->stillState():nullptr,DXGI_FORMAT_R16G16B16A16_FLOAT,exclusionPass_,base+4);
                    stagedSrv(hudLock_?hudLock_->dynamicMask():nullptr,DXGI_FORMAT_R8_UNORM,exclusionPass_,base+5);
                    stagedSrv(sourceReferences_[1-raw].Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,exclusionPass_,base+6);
                    stagedSrv(hudProtect_?hudProtect_->mask(1-raw):nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,exclusionPass_,base+7);
                    stagedSrv(subtitleHold_?subtitleHold_->maskTexture(raw):nullptr,DXGI_FORMAT_R16_FLOAT,exclusionPass_,base+8);
                    stagedSrv(subtitleHold_?subtitleHold_->maskTexture(1-raw):nullptr,DXGI_FORMAT_R16_FLOAT,exclusionPass_,base+9);
                }
                if(viewsUav){
                    auto* ui=exclusionUi_[raw]?exclusionUi_[raw].Get():destination;
                    makeUav(context_.device(),destination,outputFormat(),cpu(exclusionPass_,base+10));
                    makeUav(context_.device(),ui,outputFormat(),cpu(exclusionPass_,base+11));
                }
            }
        }
    }
    if(nrPreparing_&&!setNrEnabled(pendingNrEnabled_))return false;
    return true;
}

// ---------------------------------------------------------------------------
// process: the per-frame chain (verbatim from the probe lambda).
// ---------------------------------------------------------------------------

// Custom (P5): copy the enhancement layer luma plane into its own texture. The EL
// arrives as a CPU frame (software decode) at half the base resolution, so this is
// one row-wise copy per frame; no parity slot is needed because the upload and the
// dispatch that reads it are submitted in the same command list.
bool EnhanceGraph::uploadElLuma(ID3D12GraphicsCommandList* list, const AVFrame* frame, uint32_t parity) {
    if (list == nullptr || frame == nullptr || frame->data[0] == nullptr) return false;
    const auto w = uint32_t(frame->width), h = uint32_t(frame->height);
    if (w == 0 || h == 0) return false;
    const uint32_t rowBytes = w * 2u;
    const uint32_t dstPitch = (rowBytes + 255u) & ~255u;
    if (!elLumaTexture_ || elLumaW_ != w || elLumaH_ != h) {
        elLumaTexture_ = makeTexture(context_.device(), w, h, DXGI_FORMAT_R16_UINT, false);
        if (!elLumaTexture_) return false;
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = uint64_t(dstPitch) * h;
        rd.Height = 1;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_UNKNOWN;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (uint32_t i = 0; i < 2; ++i) {
            if (FAILED(context_.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&elLumaUpload_[i])))) {
                elLumaTexture_.Reset();
                elLumaUpload_[0].Reset(); elLumaUpload_[1].Reset();
                return false;
            }
        }
        elLumaW_ = w;
        elLumaH_ = h;
        elLumaPitch_ = dstPitch;
        veyra::log::info("dovi-el-gpu", std::format("enhancement layer texture {}x{} r16_uint pitch={}", w, h, dstPitch));
    }
    auto& upload = elLumaUpload_[parity & 1u];
    const uint32_t srcPitch = uint32_t(frame->linesize[0]);
    void* mapped = nullptr;
    if (FAILED(upload->Map(0, nullptr, &mapped)) || mapped == nullptr) return false;
    for (uint32_t y = 0; y < h; ++y)
        std::memcpy(static_cast<uint8_t*>(mapped) + size_t(y) * elLumaPitch_,
                    frame->data[0] + size_t(y) * srcPitch, rowBytes);
    upload->Unmap(0, nullptr);
    tracker_.transition(list, elLumaTexture_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = elLumaTexture_.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = upload.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R16_UINT;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = elLumaPitch_;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    tracker_.transition(list, elLumaTexture_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return true;
}

bool EnhanceGraph::uploadElChroma(ID3D12GraphicsCommandList* list, const AVFrame* frame, uint32_t parity) {
    if (list == nullptr || frame == nullptr || frame->data[1] == nullptr || frame->data[2] == nullptr) return false;
    const auto w = uint32_t((frame->width + 1) / 2), h = uint32_t((frame->height + 1) / 2);
    if (w == 0 || h == 0) return false;
    const uint32_t rowBytes = w * 4u;
    const uint32_t dstPitch = (rowBytes + 255u) & ~255u;
    if (!elChromaTexture_ || elChromaW_ != w || elChromaH_ != h) {
        elChromaTexture_ = makeTexture(context_.device(), w, h, DXGI_FORMAT_R16G16_UINT, false);
        if (!elChromaTexture_) return false;
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = uint64_t(dstPitch) * h;
        rd.Height = 1;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_UNKNOWN;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (uint32_t i = 0; i < 2; ++i) {
            if (FAILED(context_.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&elChromaUpload_[i])))) {
                elChromaTexture_.Reset();
                elChromaUpload_[0].Reset(); elChromaUpload_[1].Reset();
                return false;
            }
        }
        elChromaW_ = w;
        elChromaH_ = h;
        elChromaPitch_ = dstPitch;
        veyra::log::info("dovi-el-gpu", std::format("enhancement layer chroma texture {}x{} r16g16_uint pitch={}", w, h, dstPitch));
    }
    auto& upload = elChromaUpload_[parity & 1u];
    void* mapped = nullptr;
    if (FAILED(upload->Map(0, nullptr, &mapped)) || mapped == nullptr) return false;
    for (uint32_t y = 0; y < h; ++y) {
        const auto* srcU = reinterpret_cast<const uint16_t*>(frame->data[1] + size_t(y) * size_t(frame->linesize[1]));
        const auto* srcV = reinterpret_cast<const uint16_t*>(frame->data[2] + size_t(y) * size_t(frame->linesize[2]));
        auto* row = reinterpret_cast<uint16_t*>(static_cast<uint8_t*>(mapped) + size_t(y) * elChromaPitch_);
        for (uint32_t x = 0; x < w; ++x) {
            row[x * 2 + 0] = srcU[x];
            row[x * 2 + 1] = srcV[x];
        }
    }
    upload->Unmap(0, nullptr);
    tracker_.transition(list, elChromaTexture_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = elChromaTexture_.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = upload.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R16G16_UINT;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = elChromaPitch_;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    tracker_.transition(list, elChromaTexture_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return true;
}

bool EnhanceGraph::uploadElCurve(ID3D12GraphicsCommandList* list, uint32_t parity) {
    constexpr uint32_t kWidth = uint32_t(kDoviP7Components * kDoviP7CurveVec4);
    constexpr uint32_t kHeight = 1;
    constexpr uint32_t kRowPitch = (kWidth * 16u + 255u) & ~255u;
    if (!elCurveTexture_) {
        elCurveTexture_ = makeTexture(context_.device(), kWidth, kHeight, DXGI_FORMAT_R32G32B32A32_FLOAT, false);
        if (!elCurveTexture_) return false;
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = uint64_t(kRowPitch) * kHeight;
        rd.Height = 1;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_UNKNOWN;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (uint32_t i = 0; i < 2; ++i) {
            if (FAILED(context_.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&elCurveUpload_[i])))) {
                elCurveTexture_.Reset();
                elCurveUpload_[0].Reset(); elCurveUpload_[1].Reset();
                return false;
            }
        }
    }
    float packed[kDoviP7Components * kDoviP7CurveVec4][4] = {};
    for (int c = 0; c < kDoviP7Components; ++c)
        for (int v = 0; v < kDoviP7CurveVec4; ++v)
            for (int k = 0; k < 4; ++k) packed[c * kDoviP7CurveVec4 + v][k] = p7Curve_[c][v][k];
    auto& upload = elCurveUpload_[parity & 1u];
    void* mapped = nullptr;
    if (FAILED(upload->Map(0, nullptr, &mapped)) || mapped == nullptr) return false;
    std::memcpy(mapped, packed, sizeof(packed));
    upload->Unmap(0, nullptr);
    tracker_.transition(list, elCurveTexture_.Get(), D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = elCurveTexture_.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = upload.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    src.PlacedFootprint.Footprint.Width = kWidth;
    src.PlacedFootprint.Footprint.Height = kHeight;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = kRowPitch;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    tracker_.transition(list, elCurveTexture_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return true;
}

void EnhanceGraph::composeExclusion(ID3D12GraphicsCommandList* list,unsigned output,unsigned rawParity,
                                    bool ui,bool historyValid,bool newerHud) {
    if(!desc_.writesProtectedOutput()&&!ui)return;
    const bool generated=output>=2;
    auto* enhanced=generated?genFrame_[output-2].Get():videoFrame_[output].Get();
    auto* destination=generated?enhanced:(exclusionVideo_[output]?exclusionVideo_[output].Get():exclusionScratch_.Get());
    auto* original=sourceReferences_[rawParity].Get();
    auto* held=videoFrame_[generated?rawParity:1-rawParity].Get();
    const bool rawHud=desc_.restoresHud();
    const bool overlayHud=hudProtect_&&(ui||rawHud);
    const unsigned hudParity=newerHud?1-rawParity:rawParity;
    const unsigned flags=(ui?1u:0u)|(generated?2u:0u)|(desc_.writesProtectedOutput()?4u:0u)|
                         (overlayHud?8u:0u)|(historyValid?16u:0u)|(rawHud?32u:0u)|(newerHud?64u:0u)|(generated?128u:0u);
    constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
    if(generated)tracker_.queueUavAccess(list,enhanced);
    else{
        tracker_.queueTransition(list,enhanced,read);
        if(desc_.writesProtectedOutput())tracker_.queueTransition(list,destination,write);
    }
    if(desc_.writesProtectedOutput())tracker_.queueTransition(list,original,read);
    if(historyValid)tracker_.queueTransition(list,held,read);
    if(ui)tracker_.queueTransition(list,exclusionUi_[rawParity].Get(),write);
    if(overlayHud)tracker_.queueTransition(list,hudProtect_->mask(hudParity),read);
    if(rawHud&&newerHud)tracker_.queueTransition(list,sourceReferences_[hudParity].Get(),read);
    if(rawHud&&hudLock_){
        tracker_.queueTransition(list,hudLock_->stillState(),read);
        if(hudLock_->dynamicMask())tracker_.queueTransition(list,hudLock_->dynamicMask(),read);
    }
    float constants[36]={uintBits(workW_),uintBits(workH_),desc_.exclusion.featherPixels,
        hdr10Output()?2.f:desc_.hdrOutput?1.f:0.f,desc_.hdrOutput&&!desc_.hdrInput?203.f/80.f:1.f,
        outputDitherStep(),uintBits(flags),uintBits(engine::exclusionModes(desc_.exclusion))};
    if(desc_.exclusion.enabled){
        for(unsigned i=0;i<4;++i){
            const auto region=engine::protectionConstants(desc_.exclusion.regions[i]);
            std::copy(region.begin(),region.end(),constants+8+i*4);
        }
    }
    if(overlayHud){
        const auto& b=hudProtect_->bounds();
        constants[24]=uintBits(b.left);constants[25]=uintBits(b.top);
        constants[26]=uintBits(b.right);constants[27]=uintBits(b.bottom);
    }
    if(subtitleHold_&&(rawHud||ui)){
        const auto zone=subtitleHold_->zone();
        constants[32]=uintBits(zone.x);constants[33]=uintBits(zone.y);
        constants[34]=uintBits(zone.x+zone.w);constants[35]=uintBits(zone.y+zone.h);
        tracker_.queueTransition(list,subtitleHold_->maskTexture(hudParity),read);
    }
    tracker_.flushBarriers(list);
    const bool staticHud=rawHud&&hudLock_&&desc_.hudLock;
    const uint32_t dynamicCell=rawHud&&hudLock_?hudLock_->dynamicCell():0u;
    constants[28]=uintBits(staticHud?1u:0u);
    constants[29]=uintBits(dynamicCell);
    // Outside localized exclusions, HUD masks and subtitle masks, the real output is a
    // plain copy and the generated texture stays untouched. Static/dynamic HUD lock
    // can affect the entire image, and XeSS requires a cleared UI layer outside the masks.
    static const bool fullFrame=GetEnvironmentVariableW(L"VEYRA_TEST_EXCLUSION_FULL_FRAME",nullptr,0)!=0;
    bool limited=!fullFrame&&desc_.writesProtectedOutput()&&!ui&&!staticHud&&dynamicCell==0;
    uint32_t x0=0,y0=0,x1=workW_,y1=workH_;
    if(limited){
        x0=workW_;y0=workH_;x1=0;y1=0;
        const auto addBounds=[&](uint32_t left,uint32_t top,uint32_t right,uint32_t bottom){
            if(right<=left||bottom<=top)return;
            x0=std::min(x0,left);y0=std::min(y0,top);
            x1=std::max(x1,right);y1=std::max(y1,bottom);
        };
        if(overlayHud){
            const auto& b=hudProtect_->bounds();
            addBounds(b.left,b.top,b.right,b.bottom);
        }
        if(rawHud&&subtitleHold_){
            const auto zone=subtitleHold_->zone();
            addBounds(zone.x,zone.y,zone.x+zone.w,zone.y+zone.h);
        }
        const auto modes=engine::exclusionModes(desc_.exclusion);
        for(unsigned i=0;i<4;++i){
            const unsigned mode=(modes>>(i*2))&3u;
            if(!(mode==0||(mode==1&&generated)))continue;
            const auto q=engine::protectionConstants(desc_.exclusion.regions[i]);
            float left=std::min(q[0],q[2])*float(workW_),right=std::max(q[0],q[2])*float(workW_);
            float top=q[1]*float(workH_),bottom=q[3]*float(workH_);
            if(!(right>left)||!(bottom>top))continue;
            const auto clampX=[&](float v){return uint32_t(std::clamp(v,0.0f,float(workW_)));};
            const auto clampY=[&](float v){return uint32_t(std::clamp(v,0.0f,float(workH_)));};
            const uint32_t bx0=clampX(std::floor(left)-1),bx1=clampX(std::ceil(right)+1);
            const uint32_t by0=clampY(std::floor(top)-1),by1=clampY(std::ceil(bottom)+1);
            addBounds(bx0,by0,bx1,by1);
        }
        if(x1<=x0||y1<=y0){x0=y0=0;x1=y1=0;}
        // Large or far-apart boxes leave little work to skip. Avoid adding a
        // full-surface copy to the real frame when much of it still needs a pass.
        if(!generated&&2*uint64_t(x1-x0)*(y1-y0)>=uint64_t(workW_)*workH_){
            limited=false;
            x0=y0=0;x1=workW_;y1=workH_;
        }
    }
    if(limited&&!generated){
        // Outside the boxes the real frame is the enhanced frame: copy it whole first.
        tracker_.queueTransition(list,enhanced,D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker_.queueTransition(list,destination,D3D12_RESOURCE_STATE_COPY_DEST);
        tracker_.flushBarriers(list);
        list->CopyResource(destination,enhanced);
        tracker_.queueTransition(list,enhanced,read);
        tracker_.queueTransition(list,destination,write);
        tracker_.flushBarriers(list);
    }
    constants[30]=uintBits(x0);constants[31]=uintBits(y0);
    const auto base=(output*2+rawParity)*12;
    if(x1>x0&&y1>y0){
        exclusionPass_.bind(list,constants,gpuHandleOf(exclusionPass_,base).ptr,gpuHandleOf(exclusionPass_,base+10).ptr);
        list->Dispatch((x1-x0+15)/16,(y1-y0+15)/16,1);
    }
    tracker_.queueTransition(list,enhanced,common);
    if(desc_.writesProtectedOutput()){
        if(!generated)tracker_.queueTransition(list,destination,common);
        tracker_.queueTransition(list,original,common);
    }
    if(subtitleHold_&&(rawHud||ui))tracker_.queueTransition(list,subtitleHold_->maskTexture(hudParity),common);
    if(overlayHud)tracker_.queueTransition(list,hudProtect_->mask(hudParity),common);
    if(rawHud&&newerHud)tracker_.queueTransition(list,sourceReferences_[hudParity].Get(),common);
    if(rawHud&&hudLock_){
        tracker_.queueTransition(list,hudLock_->stillState(),common);
        if(hudLock_->dynamicMask())tracker_.queueTransition(list,hudLock_->dynamicMask(),common);
    }
    if(historyValid)tracker_.queueTransition(list,held,common);
    if(ui)tracker_.queueTransition(list,exclusionUi_[rawParity].Get(),common);
    tracker_.flushBarriers(list);
}

bool EnhanceGraph::process(const AVFrame* frame, double ptsMs, bool reset, FrameOutputs& out, uint64_t sourceFrameId, const ColorDescription* color, const HardwareSurfaceInput* hardwareSurface, bool retainReferences, const FgAdmission& admitFg, unsigned previewMultiplier, bool pausedResidualRefresh, const std::function<void()>& previewCheckpoint, const AVFrame* doviEl, const DoviP7Constants* doviP7,
                           bool deferVfgBorderFlow)
{
    doviElFrame_ = doviEl;   // Custom (P5): borrowed for this frame only
    p7Ready_ = doviP7 != nullptr && doviP7->ready;
    if (p7Ready_) {
        std::memcpy(p7Params_, doviP7->params, sizeof(p7Params_));
        std::memcpy(p7Curve_, doviP7->curve, sizeof(p7Curve_));
    }
    retainReferences=retainReferences||desc_.writesProtectedOutput()||bool(subtitleHold_);
    if(nrPreparing_){
        bool pending=false;
        for(auto& layer:nrInstances_){
            if(!layer->amd)continue;
            switch(layer->amd->pollPreparation()){
            case NrPreparation::Ready: break;
            case NrPreparation::Pending: pending=true; break;
            case NrPreparation::Failed:
                failedBackend_=engine::FailedBackend::Nr;
                return false;
            }
        }
        if(!pending){
            // Rebinding the source views is a one-time transition. Retire the
            // base frames before replacing descriptors still used by the GPU.
            if(!ring_->drainQueue()){failedBackend_=engine::FailedBackend::Infrastructure;return false;}
            nrPreparing_=false;
            if(!setNrEnabled(pendingNrEnabled_))return false;
            if(!createNrHoldPass()||!createNrReusePass())return false;
            reset=true;
        }
    }

    reset=reset||nrAutoResetPending_;nrAutoResetPending_=false;
    frameFlowValid_=false;
    // Whole-chain duplicate reuse failed the unchanged-output experiment.
    // This narrower path only handles repeated edits of the SAME paused
    // frame, after one complete reset evaluation under this configuration.
    const bool pausedEligible=pausedResidualRefresh&&reset&&context_.adapter().isNvidia&&nrEnabled_&&nrInstances_.size()==1&&
        !nrInstances_[0]->temporalEnabled&&!nrInstances_[0]->stabilised&&!lmxxfNr_&&
        desc_.nrRuntime==engine::NrRuntime::Original&&!desc_.enableSr&&!desc_.enableFg&&
        !srEnabled_&&!fgEnabled_&&!desc_.videoHdr.enabled&&!desc_.hdrInput&&!desc_.hdrOutput&&
        !colorGradeActive()&&!tailColorActiveCount_&&!preNrColorActiveCount_&&
        !preSrColorActiveCount_&&!interNrColorActiveCount_&&!slotPassesActive()&&!desc_.writesProtectedOutput()&&!subtitleHold_&&desc_.nrHoldStrength==0&&
        (!hardwareSurface||!hardwareSurface->present())&&
        !GetEnvironmentVariableW(L"VEYRA_TEST_DISABLE_PAUSED_NR_RESIDUAL_REUSE",nullptr,0);
    const bool reusePausedNr=pausedEligible&&pausedNrCacheValid_&&pausedNrResidualOnly_&&
        frame==pausedNrFrame_&&sourceFrameId==pausedNrSourceId_&&ptsMs==pausedNrPts_;
    if(pausedResidualRefresh&&realFrameIndex_<3)log::info("paused-nr-cache",std::format("event=eligibility eligible={} valid={} residualOnly={} sameFrame={} sameId={} samePts={} layers={} temporal={} stabilised={} sr={} fg={} color={} hdr={} hold={} applied={}",pausedEligible,pausedNrCacheValid_,pausedNrResidualOnly_,frame==pausedNrFrame_,sourceFrameId==pausedNrSourceId_,ptsMs==pausedNrPts_,nrInstances_.size(),nrInstances_.empty()?false:nrInstances_[0]->temporalEnabled,nrInstances_.empty()?false:nrInstances_[0]->stabilised,srEnabled_,fgEnabled_,colorGradeActive(),desc_.hdrWorking(),desc_.nrHoldStrength,bool(lastAppliedSettings_)));
    pausedNrCacheValid_=false; // Every failure path remains an invalid cache.
    diagnostics::CpuStallTrace cpuTrace("graph-cpu-stall",sourceFrameId,30.0);
    failedBackend_=engine::FailedBackend::Infrastructure;
    out = FrameOutputs{};
    out.ptsMs = ptsMs;
    if(!sourceFrameId)sourceFrameId=realFrameIndex_+1;
    // The per-frame diagnostic context is only consumed when a warning or
    // error is logged; reuse one member event and refresh the cheap fields
    // (the string members are set once per graph, sweep 2026-09-22 A4).
    diagnostics::DiagnosticEvent& diagnostic=frameDiagnostic_;
    if(diagnostic.stage.empty()){diagnostic.stage="frame";diagnostic.runtimeHash="unverified-user-replaceable";}
    diagnostic.identity={epoch_+uint64_t(reset),desc_.settingsRevision,sourceFrameId};diagnostic.batch=realFrameIndex_+1;
    diagnostic.resolution.source={srcW_,srcH_};diagnostic.resolution.base={workW_,workH_};diagnostic.resolution.nr={nrW_,nrH_};diagnostic.resolution.flow={nvofW_,nvofH_};diagnostic.resolution.fg=diagnostic.resolution.output={workW_,workH_};
    if(diagnosticFlowPerf_!=actualFlowPerf()){diagnosticFlowPerf_=actualFlowPerf();diagnostic.flowApplied=std::to_string(diagnosticFlowPerf_);}
    if(diagnostic.fallbackReason!=mvecSource_)diagnostic.fallbackReason=mvecSource_;
    Logger::diagnosticContext(diagnostic);
    static const bool graphOff = GetEnvironmentVariableW(L"VEYRA_GRAPH_OFF", nullptr, 0) != 0;
    const bool captureWarmup=captureWarmupHeap_!=nullptr;
    if ((!frame&&!captureWarmup)||!initialized_||!std::isfinite(ptsMs)) return false;
    // Reject before CPU plane access, swscale, or command-slot acquisition.
    // Source-side resize handling must rebuild the graph before submitting a
    // new extent; all upload sizes/strides still belong to this graph's extent.
    if (!captureWarmup&&(frame->width <= 0 || frame->height <= 0 || uint32_t(frame->width) != srcW_ || uint32_t(frame->height) != srcH_ || !av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame->format)))) {
        veyra::log::error("graph", std::format("frame contract rejected: expected={}x{} actual={}x{} format={}", srcW_, srcH_, frame->width, frame->height, frame->format));
        return false;
    }
    const auto resolved=captureWarmup?ColorDescription{}:resolveFrameColor(*frame,color?*color:ColorDescription{});
    lastSourceColor_=resolved;
    if(resolved.isHdrPath()&&!desc_.hdrOutput&&!toneMapPeakNits_){
        const auto peak=hdrToneMapPeak(resolved);toneMapPeakNits_=peak.nits;
        log::info("hdr-tone-map",std::format("method=BT2390-luminance sourcePeakNits={} peakSource={} targetPeakNits=203 blackNits=0 gamut=neutral-ray-soft-knee staticPerGraph=1",peak.nits,peak.source));
    }
    if(!captureWarmup&&desc_.hdrInput&&!resolved.isHdrPath()){
        veyra::log::error("hdr","HDR source transfer changed to SDR; reopen/rebuild required");return false;
    }
    if(resolved.matrix==YuvMatrix::BT2020CL){veyra::log::error("graph","BT.2020 constant-luminance requires a dedicated conversion; refusing NCL substitution");return false;}
    if(resolved.isHdrPath()&&!resolved.scRgb&&(resolved.matrix!=YuvMatrix::BT2020NCL||resolved.primaries!=ColorPrimaries::BT2020)){
        veyra::log::error("hdr","Unsupported PQ/HLG colorimetry: requires signaled/fallback BT2020 NCL and BT2020 primaries");return false;
    }
    if(!captureWarmup&&(reset||!realFrameIndex_))veyra::log::info("color",std::format("range={} assumed={} matrix={} assumed={} transfer={} assumed={} display709={} preserveSdrCodes={} workingTransfer={}",int(resolved.range),resolved.rangeAssumed,int(resolved.matrix),resolved.matrixAssumed,int(resolved.transfer),resolved.transferAssumed,resolved.displayReferred709,resolved.preserveSdrCodeValues,workingTransferCode(resolved)));
    if(resolved.isHdrPath()&&!resolved.scRgb&&(reset||!realFrameIndex_)){
        veyra::log::info("hdr-route",std::format("input={} range={} matrix=BT2020-NCL primaries=BT2020 decode={} working={} output={} toneMap={} hdrReferenceWhiteNits=203 hlgReferencePeakNits=1000; SDR workingTransfer field is unused for PQ/HLG",
            resolved.transfer==TransferFunction::HLG?"HLG":"PQ",resolved.range==ColorRange::Full?"full":"limited",
            resolved.transfer==TransferFunction::HLG?"inverse-OETF+OOTF-gamma1.2":"ST2084-EOTF-absolute-nits",
            desc_.hdrWorking()?"linear-BT709-scRGB-1=80nits":"linear-BT709-SDR-relative",
            hdr10Output()?"PQ-BT2020-RGB10":desc_.hdrOutput?"scRGB-FP16":"sRGB-RGB8",
            desc_.hdrOutput?"none":"BT2390-luminance+neutral-ray-gamut-compression"));
    }
    const bool gpuRgb=frame&&desc_.rgbInput&&frame->format==AV_PIX_FMT_D3D11&&hardwareSurface&&hardwareSurface->present();
    if(resolved.scRgb&&(!gpuRgb||resolved.transfer!=TransferFunction::Linear||resolved.primaries!=ColorPrimaries::BT709||hardwareSurface->texture->GetDesc().Format!=DXGI_FORMAT_R16G16B16A16_FLOAT))return false;
    const bool packedHdr=desc_.packedInput==6||desc_.packedInput==7||desc_.packedInput==8;
    if (resolved.isHdrPath()&&(!desc_.hdrInput||(!resolved.scRgb&&desc_.rgbInput)||desc_.yuy2Input||(desc_.packedInput&&!packedHdr))) {
        veyra::log::error("graph", "HDR input requires an explicit YUV HDR contract; RGB/YUY2 HDR ingress is unsupported"); return false;
    }
    if(std::abs(ptsMs)>9e13){veyra::log::error("timeline","PTS outside representable range");return false;}
    if(prevValid_&&(std::llround(ptsMs*10000)-std::llround(prevPtsMs_*10000)<4||ptsMs-prevPtsMs_>1000)){
        out.detectedReset=ResetReason::PtsDiscontinuity;
        reset=true;veyra::log::info("timeline","non-monotonic or discontinuous PTS; atomic history reset");
    }
    if (reset) { prevValid_ = false; scene_.reset(); sceneLastSourceId_=0; previousLuma_.clear();cadence_.reset(); }

    const uint32_t parity = static_cast<uint32_t>(realFrameIndex_ % 2);
    if(!realLeases_[parity].expired()||!generatedLeases_[parity].expired()){
        veyra::log::error("frame-pool",std::format("slot={} still leased; refusing overwrite, batch={}",parity,realFrameIndex_+1));return false;
    }
    for(unsigned i=parity;i<kGeneratedPoolSlots;i+=2)if(!generatedLeases_[i].expired()){veyra::log::error("frame-pool","generated subframe still leased; refusing overwrite");return false;}
    if (graphOff) {
        if (amdPyr_) { amdPyr_->resetHistory(); amdPyrFrames_ = 0; }
        prevPtsMs_ = ptsMs;
        prevValid_ = true;
        ++realFrameIndex_;
        out.realFrameIndex = realFrameIndex_;
        out.videoSlot = parity;
        out.passthrough = true;
        return true;
    }
    uint32_t slot = 0;
    cpuTrace.mark("validate");
    const bool uploadComplete=!uploadFences_[parity]||context_.waitForFenceValue(uploadFences_[parity]);
    cpuTrace.mark("uploadFence");
    if(!uploadComplete)return false;
    // Presentation returns the shared output to COMMON before this parity
    // can be written again. Direct graph callers also need the GPU dependency.
    const bool traceDependency=presentationFences_[parity]&&diagnostics::detailedTimingTraceActive();
    const auto completedPresent=traceDependency?presentationFences_[parity]->GetCompletedValue():0;
    const auto waitBegin=traceDependency?diagnostics::traceHostNow():0;
    const HRESULT presentWait=presentationFences_[parity]?
        ring_->queue()->Wait(presentationFences_[parity].Get(),presentationValues_[parity]):S_OK;
    cpuTrace.mark("presentFenceEnqueue");
    if(traceDependency){
        diagnostics::FrameTraceEvent event{};
        event.kind=diagnostics::TraceKind::GpuDependency;
        event.identity={epoch_,desc_.settingsRevision,sourceFrameId};
        event.stage="GraphWaitPresent";
        event.fence=presentationValues_[parity];
        event.sourceA=completedPresent;
        event.host100ns=waitBegin;
        event.processHost=diagnostics::traceHostNow();
        event.detail=unsigned(presentWait);
        diagnostics::recordPrivateFrame(event);
    }
    if(FAILED(presentWait)){veyra::log::error("graph",std::format("presentation handoff wait hr=0x{:X}",unsigned(presentWait)));return false;}
    hardwareInputFrames_[parity].reset();
    // Set when this frame's own upload buffer feeds the GPU copy (see
    // CaptureUploadFrame.h); its read fence is recorded on the FIRST submit
    // after the copy so the capture buffer is released immediately instead of
    // waiting behind multi-millisecond NR/FG work.
    CaptureUploadFrame* gpuDirectFrame=nullptr;
    struct ClearDirectFrame { CaptureUploadFrame*& slot; ~ClearDirectFrame(){ slot=nullptr; } } clearDirectFrame{activeGpuDirectFrame_};
    activeGpuDirectFrame_=nullptr;
    rgbSrvSlot_=0;
    if(frame&&(frame->format==AV_PIX_FMT_D3D12||frame->format==AV_PIX_FMT_D3D11)){
        auto* retained=av_frame_clone(frame);
        if(!retained)return false;
        hardwareInputFrames_[parity]=std::shared_ptr<AVFrame>(retained,[](AVFrame* value){av_frame_free(&value);});
    }
    cpuTrace.mark("retainInput");
    Status st = Status::Ok;

    // 1. Source NV12: D3D12VA texture directly (GPU) or CPU upload.
    ID3D12Resource* nv12Texture = nullptr;
    ID3D12GraphicsCommandList* list = ring_->acquireNext(slot, st);
    cpuTrace.mark("acquire");
    if (list == nullptr) { veyra::log::error("graph", "ring acquire"); return false; }
    // The ring handed this slot out after its fence: the face status it carried is ready.
    if(faceTracker_)faceTracker_->collect(slot);
    if(smartSrAuto_)collectSmartSrProbe();
    cpuTrace.mark("collectProbe");
    if(!captureWarmup){
        gpuTimer_.frame({epoch_,desc_.settingsRevision,realFrameIndex_+1},ring_->fence());
        ring_->traceNextSubmission(slot,{epoch_,desc_.settingsRevision,sourceFrameId},"GraphColor","real");
    }
    gpuTimer_.mark(list,GpuStage::Color);

    // Both CPU source layouts feed the same bounded scene/cadence history.
    auto analyzeLuma = [&](std::vector<uint8_t>& sample) {
        auto& hist=lumaHistogram_;std::fill(hist.begin(),hist.end(),0.0);double sad=0;
        for(auto v:sample)hist[v]+=1.0/sample.size();
        if(previousLuma_.size()==sample.size())for(size_t i=0;i<sample.size();++i)sad+=std::abs(int(sample[i])-int(previousLuma_[i]))/(255.0*sample.size());
        cadence_.observe(ptsMs,sad,previousLuma_.size()==sample.size());
        out.measuredContentRate=cadence_.confirmedRate(desc_.contentRate);
        if(cadence_.conflicts(desc_.contentRate)&&realFrameIndex_%60==0)veyra::log::warn("cadence","requested content-rate identification conflicts with observed motion; preserving source timestamps");
        // This sample once also marked a pair a duplicate (SAD < 0.0001) and
        // discarded its generated frame after it was computed. 64x36 points
        // miss small real changes the whole-picture dedup keeps (PictureCompare.h):
        // a still screen ran at 30 real + 15 generated fps (field log 2026-11-02),
        // and a pair of equal pictures generates an equal picture anyway.
        // Source ids advance per received/decoded frame, including frames the
        // engine skipped or the capture mailbox replaced; normalise by that step.
        const uint64_t sourceStep=sceneLastSourceId_&&sourceFrameId>sceneLastSourceId_?sourceFrameId-sceneLastSourceId_:1;
        sceneLastSourceId_=sourceFrameId;
        const auto analysis=scene_.analyze(realFrameIndex_,hist,sad,static_cast<uint64_t>(std::max(0.0,ptsMs)*1000),sourceStep);
        if(analysis.isSceneCut||analysis.isCadenceBreak){
            if(out.detectedReset==ResetReason::None)out.detectedReset=analysis.isSceneCut?ResetReason::SceneCut:ResetReason::CadenceBreak;
            reset=true;prevValid_=false;if(analysis.isSceneCut)++metrics_.sceneCutCount;
            veyra::log::info("scene",std::format("history boundary frame={} ptsMs={} cutCandidate={} cadenceBreak={} sad={} histogramDistance={}",
                realFrameIndex_,ptsMs,analysis.isSceneCut,analysis.isCadenceBreak,analysis.sadScore,analysis.histogramDistance));
        }
        std::swap(previousLuma_,sample);
    };

    if(captureWarmup){
        // The conversion below writes an owned texture without a source lease.
    }else if(gpuRgb){
        auto* texture=hardwareSurface->texture;const auto td=texture->GetDesc();
        if(td.Width!=srcW_||td.Height!=srcH_||(td.Format!=DXGI_FORMAT_B8G8R8A8_UNORM&&td.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT))return false;
        if(hardwareSurface->waitFence&&FAILED(ring_->queue()->Wait(hardwareSurface->waitFence,hardwareSurface->waitValue)))return false;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};srv.Format=td.Format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
        stager_.stageSrv(texture,&srv,rgbPass_.heap.Get(),3+parity);
        tracker_.transition(list,texture,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }else if(desc_.rgbInput||desc_.yuy2Input||desc_.packedInput){
        const bool packed=desc_.packedInput!=0;
        if(packed?frame->format!=packedIngressFormat(desc_.packedInput):(desc_.yuy2Input?frame->format!=AV_PIX_FMT_YUYV422:(frame->format!=AV_PIX_FMT_RGBA&&frame->format!=AV_PIX_FMT_BGRA&&frame->format!=AV_PIX_FMT_RGB0&&frame->format!=AV_PIX_FMT_BGR0))){
            veyra::log::error("graph",std::format("direct capture input contract mismatch packing={} frameFormat={}",desc_.packedInput,int(frame->format)));return false;
        }
        const unsigned ingressRowBytes=packed?packedIngressRowBytes(desc_.packedInput,srcW_):srcW_*(desc_.yuy2Input?2:4);
        if(frame->width!=int(srcW_)||frame->height!=int(srcH_)||!frame->data[0]||std::abs(int64_t(frame->linesize[0]))<int64_t(ingressRowBytes))return false;
        const unsigned ingressTexels=packed?packedIngressTexels(desc_.packedInput,srcW_):desc_.yuy2Input?srcW_/2:srcW_;
        // Live capture frame already in an upload buffer of this device
        // (CaptureUploadFrame.h): the GPU copies from the frame's own buffer.
        const unsigned expectedPixelBytes=packed?(desc_.packedInput>=6?4u:desc_.packedInput==1?3u:2u):(desc_.yuy2Input?2u:4u);
        if(auto* upload=captureUploadFrame(frame);upload&&upload->direct&&upload->proxyValid&&upload->planes==1&&
           upload->device.Get()==context_.device()&&frame->data[0]==upload->mapped&&upload->width==srcW_&&upload->height==srcH_&&
           upload->pitch>=ingressTexels*4&&upload->pixelBytes==expectedPixelBytes)gpuDirectFrame=upload;
        activeGpuDirectFrame_=gpuDirectFrame;
        if(desc_.rgbInput){
            if(frame->format==AV_PIX_FMT_BGR0)rgbSrvSlot_=5;
            else if(frame->format==AV_PIX_FMT_BGRA)rgbSrvSlot_=6;
            else if(frame->format==AV_PIX_FMT_RGB0)rgbSrvSlot_=7;
            else rgbSrvSlot_=0;
        }
        if(!gpuDirectFrame){
            if(frame->linesize[0]==int(rgbPitch_)&&ingressRowBytes==rgbPitch_)
                std::memcpy(mappedRgb_[parity],frame->data[0],size_t(rgbPitch_)*srcH_);
            else for(uint32_t y=0;y<srcH_;++y){
                auto* dst=mappedRgb_[parity]+y*rgbPitch_;const auto* src=frame->data[0]+ptrdiff_t(y)*frame->linesize[0];
                std::memcpy(dst,src,size_t(ingressRowBytes));
            }
        }
        if(!desc_.stillImage){
            auto& sample=lumaSample_;sample.clear();sample.reserve(64*36);
            const bool bgr=frame->format==AV_PIX_FMT_BGRA||frame->format==AV_PIX_FMT_BGR0;
            // Upload-backed frames carry the same 64x36 pixels, sampled by the
            // capture callback; the write-combined buffer is never read here.
            const uint8_t* sampleData=gpuDirectFrame?gpuDirectFrame->proxy:frame->data[0];
            const ptrdiff_t samplePitch=gpuDirectFrame?ptrdiff_t(gpuDirectFrame->proxyPitch()):ptrdiff_t(frame->linesize[0]);
            for(unsigned y=0;y<36;++y)for(unsigned x=0;x<64;++x){
                const unsigned sx=gpuDirectFrame?x:x*srcW_/64,sy=gpuDirectFrame?y:y*srcH_/36;
                if(packed)sample.push_back(packedIngressLuma(sampleData,samplePitch,desc_.packedInput,sx,sy));
                else{const auto* p=sampleData+ptrdiff_t(sy)*samplePitch+sx*(desc_.yuy2Input?2:4);
                    sample.push_back(desc_.yuy2Input?p[0]:uint8_t((54*unsigned(p[bgr?2:0])+183*unsigned(p[1])+19*unsigned(p[bgr?0:2])+128)>>8));}
            }
            analyzeLuma(sample);
        }
        tracker_.transition(list,rgbTex_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=rgbTex_.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource=gpuDirectFrame?gpuDirectFrame->resource.Get():upRgb_[parity].Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint={DXGI_FORMAT_R8G8B8A8_UNORM,ingressTexels,srcH_,1,gpuDirectFrame?gpuDirectFrame->pitch:UINT(rgbPitch_)};
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        tracker_.transition(list,rgbTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    } else if (frame->format == AV_PIX_FMT_D3D12 || frame->format == AV_PIX_FMT_D3D11) {
        // Two hardware sources feed the same import: D3D12VA hands the surface
        // over inside the AVFrame, D3D11VA through the packet (NT-handle shared
        // texture + D3D11 fence). Both become one NV12/P010 D3D12 texture plus
        // one GPU-side wait; the shader samples by texel index inside the
        // visible extent, so decoder allocation padding is never read.
        ID3D12Fence* waitFence = nullptr;
        uint64_t waitValue = 0;
        UINT nv12Slice = 0;
        if (frame->format == AV_PIX_FMT_D3D12) {
            auto* d3dFrame = reinterpret_cast<AVD3D12VAFrame*>(frame->data[0]);
            if (d3dFrame == nullptr || d3dFrame->texture == nullptr) {
                veyra::log::error("graph", "null d3d12va frame");
                return false;
            }
            nv12Texture = d3dFrame->texture;
            nv12Slice = static_cast<UINT>(d3dFrame->subresource_index);
            waitFence = d3dFrame->sync_ctx.fence;
            waitValue = d3dFrame->sync_ctx.fence_value;
        } else {
            if (hardwareSurface == nullptr || !hardwareSurface->present()) {
                veyra::log::error("graph", "d3d11va frame has no hardware surface view");
                return false;
            }
            nv12Texture = hardwareSurface->texture;
            nv12Slice = hardwareSurface->subresourceIndex;
            waitFence = hardwareSurface->waitFence;
            waitValue = hardwareSurface->waitValue;
        }
        if (waitFence != nullptr) {
            if (FAILED(ring_->queue()->Wait(waitFence, waitValue))) {
                veyra::log::error("graph", "nv12 fence wait");
                return false;
            }
        }
        const bool isArray = nv12Texture->GetDesc().DepthOrArraySize > 1;
        D3D12_SHADER_RESOURCE_VIEW_DESC lumaSrv{};
        lumaSrv.Format = nv12Texture->GetDesc().Format==DXGI_FORMAT_P010?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R8_UNORM;
        lumaSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        lumaSrv.Texture2D.MostDetailedMip = 0;
        lumaSrv.Texture2D.MipLevels = 1;
        lumaSrv.Texture2D.ResourceMinLODClamp = 0.0f;
        if (isArray) {
            lumaSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            lumaSrv.Texture2DArray.MostDetailedMip = 0;
            lumaSrv.Texture2DArray.MipLevels = 1;
            lumaSrv.Texture2DArray.FirstArraySlice = nv12Slice;
            lumaSrv.Texture2DArray.ArraySize = 1;
            lumaSrv.Texture2DArray.PlaneSlice = 0;
        } else {
            lumaSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            lumaSrv.Texture2D.MostDetailedMip = 0;
            lumaSrv.Texture2D.MipLevels = 1;
            lumaSrv.Texture2D.PlaneSlice = 0;
        }
        // Slots 0/1 remain the CPU-upload views. Hardware views rotate with
        // hardwareInputFrames_/uploadFences_; never overwrite an in-flight SRV.
        stager_.stageSrv(nv12Texture, &lumaSrv, yuvPass_.heap.Get(), 3 + parity * 2);
        D3D12_SHADER_RESOURCE_VIEW_DESC chromaSrv{};
        chromaSrv.Format = nv12Texture->GetDesc().Format==DXGI_FORMAT_P010?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R8G8_UNORM;
        chromaSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        chromaSrv.Texture2D.MostDetailedMip = 0;
        chromaSrv.Texture2D.MipLevels = 1;
        chromaSrv.Texture2D.ResourceMinLODClamp = 0.0f;
        if (isArray) {
            chromaSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            chromaSrv.Texture2DArray.MostDetailedMip = 0;
            chromaSrv.Texture2DArray.MipLevels = 1;
            chromaSrv.Texture2DArray.FirstArraySlice = nv12Slice;
            chromaSrv.Texture2DArray.ArraySize = 1;
            chromaSrv.Texture2DArray.PlaneSlice = 1;
        } else {
            chromaSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            chromaSrv.Texture2D.MostDetailedMip = 0;
            chromaSrv.Texture2D.MipLevels = 1;
            chromaSrv.Texture2D.PlaneSlice = 1;
        }
        stager_.stageSrv(nv12Texture, &chromaSrv, yuvPass_.heap.Get(), 4 + parity * 2);
        tracker_.transition(list, nv12Texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    } else {
        const auto uploadFormat=desc_.p210Input?AV_PIX_FMT_P210LE:
            desc_.captureBitDepth==16?AV_PIX_FMT_P016:desc_.wideYuvInput()?AV_PIX_FMT_P010:AV_PIX_FMT_NV12;
        if(desc_.p210Input&&frame->format!=uploadFormat){
            veyra::log::error("graph","P210 graph received a different pixel format");return false;
        }
        const auto chromaRows=desc_.chromaHeight(srcH_);
        const bool sameLayout=frame->format==uploadFormat;
        const unsigned sampleBytes=desc_.wideYuvInput()?2u:1u;
        const bool directUpload=sameLayout||(!desc_.wideYuvInput()&&(frame->format==AV_PIX_FMT_YUV420P||frame->format==AV_PIX_FMT_YUVJ420P));
        uint8_t* planes[4] = { directUpload?mappedLuma_[parity]:nv12Buf_.data(), directUpload?mappedChroma_[parity]:nv12Buf_.data() + lumaSize_ };
        const int strides[4] = { static_cast<int>(lumaPitch_), static_cast<int>(chromaPitch_) };
        // Live capture frame already in an upload buffer of this device: no
        // CPU copy at all, the GPU copies from the frame's own buffer.
        if(auto* upload=sameLayout?captureUploadFrame(frame):nullptr;upload&&upload->direct&&upload->proxyValid&&upload->device.Get()==context_.device()&&
           frame->data[0]==upload->mapped&&upload->width==srcW_&&upload->height==srcH_&&upload->planes==2&&upload->pixelBytes==sampleBytes)gpuDirectFrame=upload;
        activeGpuDirectFrame_=gpuDirectFrame;
        if(gpuDirectFrame){
        }else if(sameLayout){
            // Native semiplanar capture already matches the upload textures.
            // Copy rows once, preserving every code value and signed stride.
            const size_t rowBytes[2]={size_t(srcW_)*sampleBytes,size_t((srcW_+1)/2)*2*sampleBytes};
            const unsigned rows[2]={srcH_,chromaRows};
            for(unsigned plane=0;plane<2;++plane){
                const auto pitch=int64_t(frame->linesize[plane]);
                if(!frame->data[plane]||uint64_t(pitch<0?-pitch:pitch)<rowBytes[plane]){
                    veyra::log::error("color","Invalid native YUV plane or row stride");return false;
                }
            }
            for(unsigned plane=0;plane<2;++plane){
                // Capture frames are allocated with the upload pitch: copy the
                // whole plane in one streaming memcpy (all but the last row's
                // padding is a superset of rowBytes).
                if(frame->linesize[plane]==int(strides[plane])&&rows[plane]>1)
                    std::memcpy(planes[plane],frame->data[plane],size_t(strides[plane])*(rows[plane]-1)+rowBytes[plane]);
                else for(unsigned y=0;y<rows[plane];++y)
                    std::memcpy(planes[plane]+size_t(y)*strides[plane],frame->data[plane]+ptrdiff_t(y)*frame->linesize[plane],rowBytes[plane]);
            }
        }else{
        nv12Ctx_ = sws_getCachedContext(nv12Ctx_, frame->width, frame->height,
            static_cast<AVPixelFormat>(frame->format),
            frame->width, frame->height, uploadFormat, SWS_POINT,
            nullptr, nullptr, nullptr);
        if (nv12Ctx_ == nullptr) { veyra::log::error("graph", "sws"); return false; }
        const int colorSpace=resolved.matrix==YuvMatrix::BT2020NCL?SWS_CS_BT2020:resolved.matrix==YuvMatrix::BT601?SWS_CS_ITU601:SWS_CS_ITU709;
        const int* coefficients=sws_getCoefficients(colorSpace);
        const int full=resolved.range==ColorRange::Full?1:0;
        if(sws_setColorspaceDetails(nv12Ctx_,coefficients,full,coefficients,full,0,1<<16,1<<16)<0)return false;
        if(sws_scale(nv12Ctx_, frame->data, frame->linesize, 0, frame->height, planes, strides)!=frame->height){veyra::log::error("color","Software plane conversion failed");return false;}
        }
        // Analyze CPU luma, never write-combined upload memory. The high byte
        // of P010/P016 retains the existing 8-bit scene/cadence proxy exactly.
        const auto* sampleLuma=directUpload?frame->data[0]:planes[0];
        const auto samplePitch=directUpload?ptrdiff_t(frame->linesize[0]):ptrdiff_t(lumaPitch_);
        auto& sample=lumaSample_;sample.clear();sample.reserve(64*36);
        static_assert(CaptureUploadFrame::kProxyWidth==64&&CaptureUploadFrame::kProxyHeight==36);
        // Same 64x36 points, sampled by the capture callback from the driver
        // sample: the upload buffer is write-combined and is never read here.
        if(gpuDirectFrame)for(unsigned i=0;i<64*36;++i)sample.push_back(gpuDirectFrame->proxy[i*sampleBytes+(sampleBytes-1)]);
        else for(unsigned y=0;y<36;++y)for(unsigned x=0;x<64;++x)
            sample.push_back(sampleLuma[ptrdiff_t(y*srcH_/36)*samplePitch+(x*srcW_/64)*sampleBytes+(sampleBytes-1)]);
        analyzeLuma(sample);
        if(!directUpload){for (uint32_t y = 0; y < srcH_; ++y)
            std::memcpy(mappedLuma_[parity] + size_t(y) * lumaPitch_, planes[0] + size_t(y) * lumaPitch_, size_t(srcW_)*(desc_.wideYuvInput()?2:1));
        for (uint32_t y = 0; y < chromaRows; ++y)
            std::memcpy(mappedChroma_[parity] + size_t(y) * chromaPitch_, planes[1] + size_t(y) * chromaPitch_, size_t((srcW_+1)/2)*(desc_.wideYuvInput()?4:2));}
        auto copyPlane = [&](ID3D12Resource* texture, ID3D12Resource* upload,
                             DXGI_FORMAT format, UINT width, UINT height, UINT pitch, UINT64 offset = 0) {
            tracker_.transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
            dst.pResource = texture;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource = upload;
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint.Offset = offset;
            src.PlacedFootprint.Footprint = {format, width, height, 1, pitch};
            list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        };
        copyPlane(lumaTex_.Get(), gpuDirectFrame?gpuDirectFrame->resource.Get():upLuma_[parity].Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16_UNORM:DXGI_FORMAT_R8_UNORM,
                  srcW_, srcH_, gpuDirectFrame?gpuDirectFrame->pitch:static_cast<UINT>(lumaPitch_));
        copyPlane(chromaTex_.Get(), gpuDirectFrame?gpuDirectFrame->resource.Get():upChroma_[parity].Get(), desc_.wideYuvInput()?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R8G8_UNORM,
                  (srcW_+1)/2, chromaRows, gpuDirectFrame?gpuDirectFrame->pitch:static_cast<UINT>(chromaPitch_), gpuDirectFrame?gpuDirectFrame->chromaOffset:0);
        tracker_.transition(list, lumaTex_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list, chromaTex_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    if (desc_.stageMark) desc_.stageMark("upload");
    cpuTrace.mark("upload");
    if(previewCheckpoint&&!reset)previewCheckpoint();

    // 2. YUV -> RGBA16F.
    if(colorActive_&&colorDirty_&&!uploadColorTables(list,slot))return false;
    auto convertInput=[&](bool grade, ID3D12Resource* target, UINT uavSlot){
    tracker_.transition(list, target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if(captureWarmup){
        const bool packed=desc_.rgbInput||desc_.yuy2Input||desc_.packedInput;
        const auto& pass=packed?rgbPass_:yuvPass_;
        const auto gpu=gpuHandleOf(pass,(packed?1:2)+uavSlot);
        const auto cpu=captureWarmupHeap_->GetCPUDescriptorHandleForHeapStart();
        makeUav(context_.device(),target,target->GetDesc().Format,cpu);
        ID3D12DescriptorHeap* heaps[]={pass.heap.Get()};list->SetDescriptorHeaps(1,heaps);
        constexpr float neutral[]={0.18f,0.18f,0.18f,1.0f};
        list->ClearUnorderedAccessViewFloat(gpu,cpu,target,neutral,0,nullptr);
    }else if(desc_.rgbInput||desc_.yuy2Input||desc_.packedInput){
        float c[12+kColorGradeConstantCount]={uintBits(srcW_),uintBits(srcH_),uintBits(resolved.transfer==TransferFunction::PQ?4u:resolved.transfer==TransferFunction::HLG?5u:workingTransferCode(resolved)),uintBits(resolved.range==ColorRange::Limited?1u:0u),
            resolved.range==ColorRange::Full?0.0f:1.0f,resolved.matrix==YuvMatrix::BT2020NCL?2.0f:resolved.matrix==YuvMatrix::BT601?0.0f:1.0f,resolved.primaries==ColorPrimaries::BT2020?1.0f:0.0f,uintBits(desc_.packedInput)};
        if(desc_.packedInput){
            c[8]=desc_.hdrWorking()?1.f:0.f;c[9]=toneMapPeakNits_;c[10]=203.f;
            if(desc_.packedInput==8){
                if(resolved.range==ColorRange::Limited&&resolved.fullRangeChroma)c[4]=2.f;
                c[11]=uintBits(unsigned(resolved.chromaLocation));
            }
        }
        if(grade)packColorGradeConstants(colorTables_,c+(desc_.packedInput?12:8));
        if(resolved.scRgb){c[4]=desc_.hdrWorking()?1.f:2.f;c[5]=toneMapPeakNits_;}
        rgbPass_.bind(list,c,gpuHandleOf(rgbPass_,gpuRgb?3+parity:rgbSrvSlot_).ptr,gpuHandleOf(rgbPass_,1+uavSlot).ptr,gpuHandleOf(rgbPass_,8).ptr);
        list->Dispatch((srcW_+15)/16,(srcH_+15)/16,1);
    }else{
        // 0 full range, 1 limited, 2 limited luma with full-range chroma (Elgato non-MK.2 P010).
        float constants[12+kColorGradeConstantCount+kDolbyVisionP5ConstantCount] = { resolved.range==ColorRange::Full?0.0f:resolved.fullRangeChroma?2.0f:1.0f,
            resolved.matrix==YuvMatrix::BT2020NCL?2.0f:resolved.matrix==YuvMatrix::BT601?0.0f:1.0f,
            resolved.transfer==TransferFunction::HLG?5.0f:resolved.transfer==TransferFunction::PQ?4.0f:float(workingTransferCode(resolved)), (nv12Texture?(nv12Texture->GetDesc().Format==DXGI_FORMAT_P010?1.0f:0.0f):(desc_.captureBitDepth==16?2.0f:desc_.wideYuvInput()?1.0f:0.0f)),
            uintBits(srcW_), uintBits(srcH_), uintBits((desc_.hdrWorking()?1u:0u)|(resolved.primaries==ColorPrimaries::BT2020?2u:0u)),
            uintBits(resolved.reconstructChroma?std::max(1u,unsigned(resolved.chromaLocation)):0u),toneMapPeakNits_,203.0f,0,0 };
        if(grade)packColorGradeConstants(colorTables_,constants+12);
        // Dolby Vision profile 5: written on every frame because the enable flag
        // lives inside the block, so switching source content back to ordinary
        // video clears it without any extra graph state.
        packDolbyVisionP5Constants(resolved.dolbyVisionP5,constants+12+kColorGradeConstantCount);
        // Custom (P5): when this frame's RPU is expressible, the same lanes carry
        // the reconstruction parameters (profile 5 and 7 are exclusive) and the
        // enhancement layer luma goes to t12.
        if (doviElFrame_ != nullptr) {
            static unsigned p7Dbg = 0;
            if (++p7Dbg <= 3 || p7Dbg % 200 == 0)
                veyra::log::info("dovi-el-gpu", std::format("dbg p7Ready={} el={}x{} fmt={}",
                    p7Ready_ ? 1 : 0, doviElFrame_->width, doviElFrame_->height, int(doviElFrame_->format)));
        }
        bool p7Bound = false;
        if (p7Ready_ && doviElFrame_ != nullptr && uploadElLuma(list, doviElFrame_, parity) &&
            uploadElChroma(list, doviElFrame_, parity) && uploadElCurve(list, parity)) {
            std::memcpy(constants + 12 + kColorGradeConstantCount, p7Params_, sizeof(p7Params_));
            // Custom (P7) diagnostic: dv3.x asks the shader to show the reconstruction gap.
            static const bool p7Dump = std::getenv("VEYRA_DOVI_P7_DUMP") != nullptr;
            if (p7Dump) constants[12 + kColorGradeConstantCount + 27] = 3.0f;
            D3D12_SHADER_RESOURCE_VIEW_DESC elSrvDesc{};
            elSrvDesc.Format = DXGI_FORMAT_R16_UINT;
            elSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            elSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            elSrvDesc.Texture2D.MipLevels = 1;
            stager_.stageSrv(elLumaTexture_.Get(), &elSrvDesc, yuvPass_.heap.Get(), 12);
            D3D12_SHADER_RESOURCE_VIEW_DESC elChromaSrvDesc{};
            elChromaSrvDesc.Format = DXGI_FORMAT_R16G16_UINT;
            elChromaSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            elChromaSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            elChromaSrvDesc.Texture2D.MipLevels = 1;
            stager_.stageSrv(elChromaTexture_.Get(), &elChromaSrvDesc, yuvPass_.heap.Get(), 13);
            D3D12_SHADER_RESOURCE_VIEW_DESC elCurveSrvDesc{};
            elCurveSrvDesc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            elCurveSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            elCurveSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            elCurveSrvDesc.Texture2D.MipLevels = 1;
            stager_.stageSrv(elCurveTexture_.Get(), &elCurveSrvDesc, yuvPass_.heap.Get(), 14);
            p7Bound = true;
        }
        yuvPass_.bind(list, constants, gpuHandleOf(yuvPass_, nv12Texture ? 3 + parity * 2 : 0).ptr, gpuHandleOf(yuvPass_, 2+uavSlot).ptr,gpuHandleOf(yuvPass_,8).ptr);
        {
            static unsigned p7BoundCount = 0;
            const unsigned before = p7BoundCount;
            if (p7Bound) ++p7BoundCount;
            static bool dvLogged = false;
            if (p7Bound && !dvLogged) {
                dvLogged = true;
                const float* p7 = constants + 12 + kColorGradeConstantCount;
                veyra::log::info("dovi-el-gpu", std::format("bound first frame dv6.w={:.1f} dv0.x={:.0f}",
                    p7[27], p7[0]));
            }
            // Only once the layer has actually been bound: an ordinary source never
            // binds it, and logging "bound=0" every frame then wrote 5400+ identical
            // lines per play, burying the rest of the log.
            if (p7Bound && (p7BoundCount <= 3 || (before != p7BoundCount && p7BoundCount % 100 == 0)))
                veyra::log::info("dovi-el-gpu", std::format("bound={} frames={} ready={} el={}",
                    p7Bound ? 1 : 0, p7BoundCount, p7Ready_ ? 1 : 0, doviElFrame_ ? 1 : 0));
        }
        list->Dispatch((srcW_ + 15) / 16, (srcH_ + 15) / 16, 1);
    }
    tracker_.uavBarrier(list, target);
    };
    // Grading is fused into input conversion. Retain a genuinely ungraded
    // reference only when comparison requests it, then run the normal input.
    // A beauty node restoring faces needs the same ungraded picture this frame.
    const bool beautyRestore=beautyNodesActive_&&beautyRestoreRequested();
    const bool beautyCopy=beautyOriginal_&&beautyRestore;
    bool ungradedReadyInSrc=false;
    if (retainReferences) {
        if (!ensureComparisonReferences()) retainReferences = false;
    }
    if((colorGradeActive()||desc_.writesProtectedOutput()||subtitleHold_)&&(retainReferences||beautyCopy)){
        convertInput(false,srcRgba_.Get(),0);
        ungradedReadyInSrc=true;
        tracker_.transition(list,srcRgba_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        if(retainReferences){
            tracker_.transition(list,sourceReferences_[parity].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(sourceReferences_[parity].Get(),srcRgba_.Get());
            tracker_.transition(list,sourceReferences_[parity].Get(),D3D12_RESOURCE_STATE_COMMON);
        }
        if(beautyCopy){
            tracker_.transition(list,beautyOriginal_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(beautyOriginal_.Get(),srcRgba_.Get());
            tracker_.transition(list,beautyOriginal_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
    }
    if(preGradeRgba_&&!colorActive_)convertInput(false,preGradeRgba_.Get(),1);
    else if(!ungradedReadyInSrc||colorActive_)convertInput(colorActive_,srcRgba_.Get(),0);
    // A failure only drops the effects (logged once); the graded picture continues.
    if(colorActive_)(void)colorDetail_.run(list,tracker_,srcRgba_.Get(),desc_.color,desc_.hdrWorking());
    if(additionalColorActiveCount_){
        for(size_t i=0;i<additionalColorInstances_.size();++i)if(auto& instance=additionalColorInstances_[i]){
            // additionalColorInstances_[i] is Color parameter i+1.
            gpuTimer_.mark(list,diagnostics::colorNodeStage(unsigned(i+1)));
            if(!instance->dispatch(list,tracker_,slot,srcW_,srcH_,desc_.hdrWorking()))return false;
            gpuTimer_.mark(list,diagnostics::colorNodeStage(unsigned(i+1)),true);
        }
    }
    if(additionalColorActiveCount_==1){
        tracker_.transition(list,colorScratch_[0].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker_.transition(list,srcRgba_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(srcRgba_.Get(),colorScratch_[0].Get());
    }
    tracker_.transition(list, srcRgba_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if(gpuRgb)tracker_.transition(list,hardwareSurface->texture,D3D12_RESOURCE_STATE_COMMON);
    if (nv12Texture != nullptr) {
        tracker_.transition(list, nv12Texture, D3D12_RESOURCE_STATE_COMMON);
    }
    gpuTimer_.mark(list,GpuStage::Color,true);
    if (desc_.stageMark) desc_.stageMark("yuv");
    cpuTrace.mark("color");
    if(previewCheckpoint&&!reset)previewCheckpoint();
    // Beauty: this frame's original, then faces for every beauty node, before any
    // effect node runs. Detection reads the original when it holds this frame.
    beautyOriginalValid_=false;
    if(beautyNodesActive_){
        beautyOriginalValid_=beautyOriginal_?beautyCopy:beautyOriginalSource_!=nullptr;
        if(faceTracker_&&faceTracker_->ready()){
            ID3D12Resource* faces=beautyOriginal_&&!beautyCopy?srcRgba_.Get():beautyOriginalSource_;
            tracker_.transition(list,faces,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            gpuTimer_.mark(list,GpuStage::BeautyDetect);
            beauty::FaceTracker::Frame frameFaces;
            frameFaces.source=faces;frameFaces.width=srcW_;frameFaces.height=srcH_;frameFaces.hdr=desc_.hdrWorking();
            frameFaces.slot=slot;frameFaces.frameId=sourceFrameId;frameFaces.ptsMs=ptsMs;frameFaces.reset=reset;
            frameFaces.still=desc_.stillImage;
            if(!faceTracker_->record(list,tracker_,frameFaces)){
                if(!beautyDetectFailureLogged_)veyra::log::error("beauty-detect","face tracking could not be recorded; beauty nodes keep the last faces");
                beautyDetectFailureLogged_=true;
            }
            if(swapArray_&&swapAnyActive())updateSwapGate(list,faces,srcW_,srcH_,ptsMs,frameFaces.slot);
            gpuTimer_.mark(list,GpuStage::BeautyDetect,true);
            if (desc_.stageMark) desc_.stageMark("beauty-faces");
        }
    }
    if(!sourcePostPasses_.empty()&&!sourcePostAfterFlow()){
        if(!dispatchSlotPasses(list,sourcePostPasses_,slot,"source-size",!sourcePostExecutionLogged_,reset))return false;
        tracker_.transition(list,sourcePostOutput_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        sourcePostExecutionLogged_=true;
        if (desc_.stageMark) desc_.stageMark("source-size-pass");
        cpuTrace.mark("sourcePass");
    }

    // Video Effects hand-off: copy in, submit, queue signal -> CUDA run -> queue
    // wait, then copy out on the next list of this slot. No CPU wait.
    auto runVfx=[&](VfxSrBackend& vfx,ID3D12Resource* input,ID3D12Resource* output)->bool{
        tracker_.transition(list,input,D3D12_RESOURCE_STATE_COPY_SOURCE);
        if(!vfx.copyIn(list,input)){failedBackend_=engine::FailedBackend::Sr;return false;}
        tracker_.transition(list,input,D3D12_RESOURCE_STATE_COMMON);
        if(!submitGraph(slot))return false;
        if(!vfx.run(ring_->queue())){failedBackend_=engine::FailedBackend::Sr;return false;}
        list=ring_->acquireNext(slot,st);if(!list)return false;
        tracker_.transition(list,output,D3D12_RESOURCE_STATE_COPY_DEST);
        if(!vfx.copyOut(list,output)){failedBackend_=engine::FailedBackend::Sr;return false;}
        tracker_.transition(list,output,D3D12_RESOURCE_STATE_COMMON);
        return true;
    };
    // First double SR pass on RTX Video SR: encode the stage input, evaluate,
    // then leave the linear first result (HDR restored against the source).
    auto firstVideoSr=[&]()->bool{
        {
            tracker_.queueTransition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(list,firstSrInput_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            tracker_.flushBarriers(list);
            const float encFirst[8]={uintBits(srcW_),uintBits(srcH_),uintBits(srcW_),uintBits(srcH_),hdrVideoSrPq10_?2.f:(desc_.hdrWorking()?3.f:1.f),0,0,0};
            blitPass_.bind(list,encFirst,gpuHandleOf(blitPass_,22).ptr,gpuHandleOf(blitPass_,23).ptr);
            list->Dispatch((srcW_+15)/16,(srcH_+15)/16,1);
            tracker_.queueTransition(list,firstSrInput_.Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(list,firstSrOutput_.Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.flushBarriers(list);
            if(firstVfxSrBackend_){if(!runVfx(*firstVfxSrBackend_,firstSrInput_.Get(),firstSrOutput_.Get()))return false;}
            else if(engine::vfxVideoSr(desc_.videoSrQuality)&&!desc_.firstSrEnlarges()){
                // HighBitrate/Streaming families only enlarge; at the source size the first result is the source.
                tracker_.queueTransition(list,firstSrInput_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
                tracker_.queueTransition(list,firstSrOutput_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
                tracker_.flushBarriers(list);
                list->CopyResource(firstSrOutput_.Get(),firstSrInput_.Get());
                tracker_.queueTransition(list,firstSrInput_.Get(),D3D12_RESOURCE_STATE_COMMON);
                tracker_.queueTransition(list,firstSrOutput_.Get(),D3D12_RESOURCE_STATE_COMMON);
                tracker_.flushBarriers(list);
            }else{
                auto* first=firstVideoSrBackend_?firstVideoSrBackend_.get():videoSrBackend_.get();
                if(!first||!first->evaluate(list,firstSrInput_.Get(),firstSrOutput_.Get(),desc_.videoSrQuality,0,0,desc_.vsrStrength)){failedBackend_=engine::FailedBackend::Sr;return false;}
            }
            tracker_.queueTransition(list,firstSrOutput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(list,firstSrLinear_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if(desc_.hdrWorking()&&!hdrVideoSrPq10_)tracker_.queueTransition(list,firstSrInput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.flushBarriers(list);
            const float decFirst[8]={uintBits(desc_.firstSrWidth),uintBits(desc_.firstSrHeight),uintBits(desc_.firstSrWidth),uintBits(desc_.firstSrHeight),hdrVideoSrPq10_?-2.f:-1.f,0,0,0};
            if(desc_.hdrWorking()&&!hdrVideoSrPq10_){
                firstSrRestorePass_.bind(list,decFirst,gpuHandleOf(firstSrRestorePass_,0).ptr,gpuHandleOf(firstSrRestorePass_,3).ptr);
            }else blitPass_.bind(list,decFirst,gpuHandleOf(blitPass_,24).ptr,gpuHandleOf(blitPass_,25).ptr);
            list->Dispatch((desc_.firstSrWidth+15)/16,(desc_.firstSrHeight+15)/16,1);
            tracker_.transition(list,firstSrLinear_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);++metrics_.srEvaluateCount;
        }
        return true;
    };
    // Smart SR coding of this frame (SmartSr.h): sRGB for SDR, PQ for HDR10; HLG and
    // linear float sources keep the ordinary path.
    const auto smartCoding=smartSrAuto_?smartSrCoding(desc_.hdrInput,desc_.hdrWorking(),
        lastSourceColor_.transfer==TransferFunction::PQ,lastSourceColor_.scRgb):SmartSrCoding::None;
    const bool smartRuns=smartCoding!=SmartSrCoding::None;
    const uint32_t smartDomain=smartCoding==SmartSrCoding::Pq?1u:0u;
    // Double SR reduces the first AI result in linear light before the second pass.
    auto reduceFirstSr=[&]{
        if(!srPrescaled_)return;
        if(smartRuns&&!smartSrProbePending_){
            if(reset)smartSrProbeCursor_=0;
            const bool startNew=smartSrProbeCursor_==0&&(smartSrProbeFrames_++%kSmartSrProbeInterval==0);
            if(startNew||smartSrProbeCursor_>0){
                // Time-sliced render detection on the linear source: run 3 candidates per
                // frame to eliminate periodic 23-candidate GPU spikes. Each candidate records
                // its own luma energy so collectSmartSrProbe normalises per-candidate.
                constexpr size_t kSmartSrProbeBatch=3;
                tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                const uint32_t rowBase=smartSrProbeRow(0,srcH_),rowSpan=srcH_*8/10;
                const size_t batchEnd=std::min(smartSrProbeAxes_.size(),smartSrProbeCursor_+kSmartSrProbeBatch);
                for(size_t c=smartSrProbeCursor_;c<batchEnd;++c){
                    const auto& axis=smartSrProbeAxes_[c];
                    if(axis.taps.empty())continue;
                    tracker_.transition(list,smartSrProbeReduced_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    for(uint32_t phase=0;phase<axis.q;++phase){
                        std::array<uint32_t,kSmartSrConstants> k{};
                        k[0]=srcW_;k[1]=kSmartSrProbeRows;k[2]=axis.lowLength;k[3]=rowBase;k[4]=phase;k[5]=axis.q;k[6]=axis.p;k[7]=rowSpan;k[8]=smartDomain;
                        std::memcpy(&k[12],axis.taps[phase].data(),sizeof(float)*kSmartSrTaps);
                        smartSrProbeReducePass_.bind(list,reinterpret_cast<const float*>(k.data()),gpuHandleOf(smartSrProbeReducePass_,0).ptr,gpuHandleOf(smartSrProbeReducePass_,1).ptr);
                        const uint32_t count=(axis.lowLength-phase+axis.q-1)/axis.q;
                        list->Dispatch((count+63)/64,(kSmartSrProbeRows+3)/4,1);
                    }
                    tracker_.uavBarrier(list,smartSrProbeReduced_.Get());
                    tracker_.transition(list,smartSrProbeReduced_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.transition(list,smartSrProbeStats_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    std::array<uint32_t,16> r{srcW_,kSmartSrProbeRows,axis.lowLength,rowBase,rowSpan,uint32_t(c),smartDomain,uint32_t(axis.scaler)};
                    for(size_t t=0;t<4;++t){r[8+t]=std::bit_cast<uint32_t>(float(kSmartSrAlignedEven[t]));r[12+t]=std::bit_cast<uint32_t>(float(kSmartSrAlignedOdd[t]));}
                    smartSrProbeResidualPass_.bind(list,reinterpret_cast<const float*>(r.data()),gpuHandleOf(smartSrProbeResidualPass_,0).ptr,gpuHandleOf(smartSrProbeResidualPass_,2).ptr);
                    list->Dispatch(kSmartSrProbeRows,1,1);
                }
                smartSrProbeCursor_=batchEnd;
                if(smartSrProbeCursor_>=smartSrProbeAxes_.size()){
                    smartSrProbeCursor_=0;
                    tracker_.uavBarrier(list,smartSrProbeStats_.Get());
                    tracker_.transition(list,smartSrProbeStats_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
                    list->CopyBufferRegion(smartSrProbeReadback_.Get(),0,smartSrProbeStats_.Get(),0,kSmartSrProbes*kSmartSrProbeRows*16);
                    smartSrProbePending_=true;smartSrProbeFence_=0;
                }
            }
        }
        if(smartSrAuto_&&(!smartSrW_||!smartRuns))return;  // no render extent: finalVideoSr reads the whole source
        if(smartSrAuto_){
            // Smart SR descale: rows code and invert into smartSrMid_, columns invert and
            // decode into srPrescaled_. One dispatch per tap phase (SmartSrReduce.hlsl).
            auto descale=[&](const SmartSrAxis& axis,bool vertical,uint32_t across,UINT srv,UINT uav){
                static const uint32_t legacySmartSrReduce = GetEnvironmentVariableW(L"VEYRA_TEST_SMART_SR_LEGACY", nullptr, 0) > 0 ? 1u : 0u;
                for(uint32_t phase=0;phase<axis.q;++phase){
                    std::array<uint32_t,kSmartSrConstants> c{};
                    c[0]=axis.highLength;c[1]=across;c[2]=axis.lowLength;c[3]=vertical;c[4]=phase;c[5]=axis.q;c[6]=axis.p;c[7]=(vertical?2u:1u)|(smartDomain?4u:0u);c[8]=legacySmartSrReduce;
                    std::memcpy(&c[12],axis.taps[phase].data(),sizeof(float)*kSmartSrTaps);
                    smartSrPass_.bind(list,reinterpret_cast<const float*>(c.data()),gpuHandleOf(smartSrPass_,srv).ptr,gpuHandleOf(smartSrPass_,uav).ptr);
                    const uint32_t count=(axis.lowLength-phase+axis.q-1)/axis.q;
                    if(vertical)list->Dispatch((across+15)/16,(count+15)/16,1);else list->Dispatch((count+15)/16,(across+15)/16,1);
                }
            };
            tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.transition(list,smartSrMid_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            descale(smartSrX_,false,srcH_,0,1);tracker_.uavBarrier(list,smartSrMid_.Get());
            tracker_.transition(list,smartSrMid_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.transition(list,srPrescaled_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            descale(smartSrY_,true,smartSrW_,2,3);tracker_.uavBarrier(list,srPrescaled_.Get());
            tracker_.transition(list,srPrescaled_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            return;
        }
        tracker_.transition(list,srPrescaleInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,srPrescaled_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const uint32_t fromW = desc_.dualSr ? desc_.firstSrWidth : srcW_;
        const uint32_t fromH = desc_.dualSr ? desc_.firstSrHeight : srcH_;
        recordLanczos2Reduce(list,srPrescalePass_,fromW,fromH,srInW_,srInH_,desc_.hdrWorking(),0,1);
        tracker_.uavBarrier(list,srPrescaled_.Get());
        tracker_.transition(list,srPrescaled_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    };
    // RTX Video SR into the work texture: the single pass, or the second of a double SR.
    auto finalVideoSr=[&]()->bool{
        if(desc_.smartSr&&desc_.smartSrNativeCopy&&!(smartSrAuto_&&smartRuns&&smartSrW_)){
            // Smart SR found no render extent (native, reconstructed or not settled), or cannot
            // run on this source, in a raw frame at the work size: copy it, as such a source
            // skips SR without smart SR.
            tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            const float copy[8]={uintBits(srcW_),uintBits(srcH_),uintBits(workW_),uintBits(workH_),0,0,0,0};
            blitPass_.bind(list,copy,gpuHandleOf(blitPass_,desc_.nrBeforeSr||sourcePostOutput_?18:0).ptr,gpuHandleOf(blitPass_,1).ptr);
            list->Dispatch((workW_+15)/16,(workH_+15)/16,1);tracker_.uavBarrier(list,workRgba_.Get());
            tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            return true;
        }
        // Smart SR reads only the detected render extent (top-left of the source-sized
        // inputs); without one it encodes the whole source as the ordinary pass does.
        const bool smartExtent=smartSrAuto_&&smartRuns&&smartSrW_;
        const bool prescaled=srPrescaled_!=nullptr&&(!smartSrAuto_||smartExtent);
        const uint32_t inW=smartExtent?smartSrW_:srInW_,inH=smartExtent?smartSrH_:srInH_;
        tracker_.transition(list,videoSrInput_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float enc[8]={uintBits(inW),uintBits(inH),uintBits(inW),uintBits(inH),hdrVideoSrPq10_?2.0f:(desc_.hdrWorking()?3.0f:1.0f),0,0,0};
        blitPass_.bind(list,enc,gpuHandleOf(blitPass_,prescaled?21:desc_.nrBeforeSr||sourcePostOutput_?18:0).ptr,gpuHandleOf(blitPass_,16).ptr);
        list->Dispatch((inW+15)/16,(inH+15)/16,1);
        tracker_.queueTransition(list,videoSrInput_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(list,videoSrOutput_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.flushBarriers(list);
        if(vfxSrBackend_){if(!runVfx(*vfxSrBackend_,videoSrInput_.Get(),videoSrOutput_.Get()))return false;}
        else if(!videoSrBackend_->evaluate(list,videoSrInput_.Get(),videoSrOutput_.Get(),desc_.dualSr?desc_.dualSrQuality:desc_.videoSrQuality,
                                           smartSrAuto_?inW:0,smartSrAuto_?inH:0,desc_.vsrStrength)){failedBackend_=engine::FailedBackend::Sr;return false;}
        tracker_.queueTransition(list,videoSrOutput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if((srResolveActive()||desc_.hdrWorking())&&!hdrVideoSrPq10_)tracker_.queueTransition(list,videoSrInput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.flushBarriers(list);
        // HDR restore and the resolve take the base that was encoded.
        const UINT restoreSet=prescaled?7:desc_.nrBeforeSr||sourcePostOutput_?4:0;
        if(srResolveActive()){
            recordLanczos2Reduce(list,srResolvePass_,srOutW_,srOutH_,workW_,workH_,
                                 desc_.hdrWorking(),restoreSet,3,hdrVideoSrPq10_?2u:(srResolveSrgb_?1u:0u));
        }else{
            const float dec[8]={uintBits(workW_),uintBits(workH_),uintBits(workW_),uintBits(workH_),hdrVideoSrPq10_?-2.0f:-1.0f,0,0,0};
            if(desc_.hdrWorking()&&!hdrVideoSrPq10_){
                // Smart SR: the HDR base and the proxy input hold the render extent only.
                const float hdrDec[8]={dec[0],dec[1],dec[2],dec[3],dec[4],smartExtent?uintBits(inW):0.0f,smartExtent?uintBits(inH):0.0f,0};
                hdrVideoSrPass_.bind(list,hdrDec,gpuHandleOf(hdrVideoSrPass_,restoreSet).ptr,gpuHandleOf(hdrVideoSrPass_,3).ptr);
            }else blitPass_.bind(list,dec,gpuHandleOf(blitPass_,17).ptr,gpuHandleOf(blitPass_,1).ptr);
            list->Dispatch((workW_+15)/16,(workH_+15)/16,1);
        }
        tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ++metrics_.srEvaluateCount;
        return true;
    };
    auto runVideoSr=[&]()->bool{
        gpuTimer_.mark(list,GpuStage::Sr);
        if(desc_.dualSr&&!firstVideoSr())return false;
        reduceFirstSr();
        if(!finalVideoSr())return false;
        gpuTimer_.mark(list,GpuStage::Sr,true);
        return true;
    };
    // runSr()'s RTX Video SR branch with its tail, for G1 below: these passes take no
    // motion input, so they can run while the optical flow is still computing.
    auto runEarlySr=[&]()->bool{
        if(!runVideoSr())return false;
        if (desc_.stageMark) desc_.stageMark("sr");
        cpuTrace.mark("sr");
        if(previewCheckpoint&&!reset)previewCheckpoint();
        return true;
    };
    // Guidance from original source-space color before SR/NR. Queue waits are GPU-side.
    bool haveFlow = false;
    bool pendingBorderGuardNvof = false;
    uint64_t pendingBorderGuardNvofValue = 0;
    const bool flowSwap = nvofSwap_;
    const bool borderGuardFlow = borderGuard_ != nullptr && !borderGuard_->usesOwnFastFlow();
    const bool borderGuardFlowOnly = borderGuard_ != nullptr && borderGuardFlow && nvof_ && nvof_->initialized() &&
        !gpuDis_ && !amdOf_ && !nvofStandalone_ && !desc_.fgUsesFlow() &&
        !(nrEnabled_ && (desc_.nrUsesFlow() || nrReusePass_ != nullptr)) &&
        !(srEnabled_ && desc_.srUsesFlow() && temporalSrPass(desc_)) && !dlaaRequested();
    const bool runMotion = nvofStandalone_ || (presentSinkFg()&&effectiveFgUsesFlow()) || (fgEnabled_&&effectiveFgUsesFlow()) || borderGuardFlow || (srEnabled_&&desc_.srUsesFlow()&&temporalSrPass(desc_)) || dlaaRequested();
    // The pair straddling a cut is not dispatched. Drop CPU history as soon
    // as it is skipped so the first pair in the new scene never reads it.
    if(amdPyr_&&(reset||!prevValid_||!runMotion)){
        amdPyr_->resetHistory();
        amdPyrFrames_=0;
    }
    const bool needNrFlowForMotion = nrEnabled_ && (desc_.nrUsesFlow() || nrReusePass_ != nullptr);
    const bool needBaseFlowForMotion = (!flowRefine_ && !amdPlaneMotionActive() && effectiveFgUsesFlow() && (presentSinkFg() || fgEnabled_ || hudProtect_ != nullptr)) ||
        (srEnabled_ && desc_.srUsesFlow() && desc_.finalSrQuality() == 0);
    const bool needDenseFlow = (!flowRefine_ && !amdPlaneMotionActive()) || nvofStandalone_ || borderGuard_ != nullptr ||
        needNrFlowForMotion || needBaseFlowForMotion || (srEnabled_ && desc_.srUsesFlow() && temporalSrPass(desc_)) ||
        firstSrFlow_ != nullptr || secondSrFlow_ != nullptr || dlaaRequested();
    auto finishBorderGuardNvof=[&](ID3D12GraphicsCommandList* targetList){
        gpuTimer_.mark(targetList,GpuStage::Flow);
        tracker_.queueTransition(targetList,nvofRawTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(targetList,nvofCostTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(targetList,flowTex_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker_.queueTransition(targetList,confTex_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker_.queueTransition(targetList,nvofInA_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(targetList,nvofInB_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.flushBarriers(targetList);
        const UINT dBase = flowSwap ? 7u : 0u;
        const float dc[8]={uintBits(rawW_),uintBits(rawH_),uintBits(nvofW_),uintBits(nvofH_),
            uintBits(selectedGrid_),uintBits(0),uintBits(32),uintBits(desc_.validateMotion?3u:0u)};
        densifyPass_.bind(targetList,dc,gpuHandleOf(densifyPass_,dBase).ptr,gpuHandleOf(densifyPass_,dBase+5).ptr);
        targetList->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
        tracker_.queueTransition(targetList,nvofInA_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(targetList,nvofInB_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(targetList,nvofRawTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(targetList,nvofCostTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(targetList,flowTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(targetList,confTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.flushBarriers(targetList);
        borderGuard_->recordFlow(targetList,tracker_,parity,true,reset);
        tracker_.transition(targetList,confTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
        gpuTimer_.mark(targetList,GpuStage::Flow,true);
    };
    // 4a. One NR layer's linear input and, for NGX, its proxy: one fused dispatch when
    // the encode pass exists (Wave 9D-F1), else two. Used by the NR loop below and,
    // for layer 0, by G1 during the NVOF wait.
    auto recordNrPrep=[&](size_t layerIndex,bool timePrep){
        auto* layer=nrInstances_[layerIndex].get();
        const uint32_t sourceW=layer->fullWidth(),sourceH=layer->fullHeight();
        const uint32_t nrW=layer->width(),nrH=layer->height();
        if(timePrep)gpuTimer_.mark(list,GpuStage::NrPrep);
        const UINT layers = UINT(std::max<size_t>(1, nrInstances_.size()));
        const UINT k = UINT(layerIndex);
        if (downsampleEncodePass_.pso && !layer->inputIsBorrowed() && layer->proxy()) {
            tracker_.queueTransition(list, layer->input(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            tracker_.queueTransition(list, layer->proxy(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            tracker_.flushBarriers(list);
            const bool exact2x = (sourceW == 2u * nrW && sourceH == 2u * nrH && downsampleEncode2xPass_.pso != nullptr);
            const bool exact3To2=2u*sourceW==3u*nrW&&2u*sourceH==3u*nrH&&downsampleEncode3To2Pass_.pso;
            const auto& reduction=exact2x?downsampleEncode2xPass_:
                                  exact3To2?downsampleEncode3To2Pass_:downsampleEncodePass_;
            recordLanczos2Reduce(list, reduction,
                                 sourceW, sourceH, nrW, nrH,
                                 desc_.hdrWorking(), k, layers + 2 * k);
            tracker_.queueTransition(list, layer->input(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(list, layer->proxy(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.flushBarriers(list);
            if(desc_.stageMark)desc_.stageMark("nr-prep-fused");
        } else {
            if (layer->inputIsBorrowed()) {
                tracker_.queueTransition(list, layer->input(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            } else {
                tracker_.transition(list, layer->input(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                const UINT layerSlot = 2 * k;
                recordLanczos2Reduce(list, downsamplePass_, sourceW, sourceH, nrW, nrH,
                                     desc_.hdrWorking(), layerSlot, 2 * layers + layerSlot);
                tracker_.queueTransition(list, layer->input(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            }
            if (!lmxxfNr_) {
                tracker_.queueTransition(list, layer->proxy(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                tracker_.flushBarriers(list);
                const float constants[8] = {1.0f, 1.0f, 1.0f, desc_.hdrWorking() ? 1.0f : 0.0f,
                                            uintBits(nrW), uintBits(nrH), 0.0f, 0.0f};
                encPass_.bind(list, constants, gpuHandleOf(encPass_, k).ptr,
                              gpuHandleOf(encPass_, layers + k).ptr);
                list->Dispatch((nrW + 15) / 16, (nrH + 15) / 16, 1);
                tracker_.transition(list, layer->proxy(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                if(desc_.stageMark&&!layer->inputIsBorrowed())desc_.stageMark("nr-prep-split");
            } else {
                tracker_.flushBarriers(list);
            }
        }
        if (layerIndex == 0 && desc_.stageMark) desc_.stageMark("encode");
        cpuTrace.mark("nrPrepare");
        if(timePrep)gpuTimer_.mark(list,GpuStage::NrPrep,true);
    };
    // G1 (deep-perf 2026-11-30). After NVOF execute the direct queue waited on the
    // NVOF fence before anything else: about 0.6-1 ms idle per frame. Work that never
    // reads this frame's flow is now recorded and submitted before that wait:
    // RTX Video SR when it precedes NR (no motion input), and the first NR layer's
    // preparation when its input is ready by then. Same passes, same inputs; only
    // list boundaries move. The Flow stage then starts after that work, so it shows
    // the part of the flow wait that is not hidden. VEYRA_TEST_NVOF_SERIAL=1 keeps the
    // old order. Not with comparison references, NR reuse (its decision needs flow),
    // source-size or pre-NR colour passes, split NR, AMD or GPU-DIS flow (same list),
    // the border-guard-only deferral, or a reset.
    static const bool nvofSerial=GetEnvironmentVariableW(L"VEYRA_TEST_NVOF_SERIAL",nullptr,0)!=0;
    const bool earlySrEligible=srEnabled_&&!desc_.nrBeforeSr&&!desc_.splitNrAcrossSr()&&!mixedDualSr(desc_)&&
        !(nisSr_[1]||amfSr_[1])&&!fsrSrEnabled()&&!xessSrBackend_&&!fsr4SrEnabled()&&(videoSrBackend_||vfxSrBackend_);
    const auto* nrLayer0=nrInstances_.empty()?nullptr:nrInstances_.front().get();
    const bool nrPrepEligible=nrEnabled_&&nrCreated()&&!reusePausedNr&&!nrReusePass_&&nrLayer0&&
        nrLayer0->enabled&&nrLayer0->created()&&nrLayer0->handle()!=nullptr&&!nrLayer0->amd&&!lmxxfNr_&&
        nrLayer0->proxy()&&preNrPasses_.empty()&&!desc_.splitNrAcrossSr()&&(interNrPasses_.empty()||interNrPasses_[0].empty())&&
        (desc_.nrBeforeSr?sourcePostOutput_==nullptr:(earlySrEligible||(!srEnabled_&&workRgba_.Get()==srcRgba_.Get())));
    const bool nvofOverlap=!nvofSerial&&!amdOf_&&!gpuDis_&&nvof_&&nvof_->initialized()&&prevValid_&&!reset&&
        !borderGuardFlowOnly&&sourcePostPasses_.empty()&&!retainReferences&&(earlySrEligible||nrPrepEligible);
    bool srDoneEarly=false,nrPrepDoneEarly=false;
    if (runMotion && (gpuDis_ || amdOf_ || (nvof_ && nvof_->initialized()))) {
        // Ping-pong nvofInA_/nvofInB_ to avoid a full-resolution previous-frame copy every frame.
        auto* prevIn = flowSwap ? nvofInB_.Get() : nvofInA_.Get();
        auto* curIn = flowSwap ? nvofInA_.Get() : nvofInB_.Get();
        const UINT curBlitUav = flowSwap ? 6u : 9u;
        tracker_.transition(list,curIn,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float encodedDims[8] = {uintBits(srcW_),uintBits(srcH_),uintBits(nvofW_),uintBits(nvofH_),desc_.hdrWorking()?3.0f:1.0f,0,0,0};
        blitPass_.bind(list,encodedDims,gpuHandleOf(blitPass_,15).ptr,gpuHandleOf(blitPass_,curBlitUav).ptr);
        list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
        tracker_.transition(list,curIn,D3D12_RESOURCE_STATE_COMMON);
        nvofSwap_ = !flowSwap;
        if(amdOf_){
            gpuTimer_.mark(list,GpuStage::Flow);
            if(!amdOf_->dispatch(list,curIn,!prevValid_))return false;
            ++metrics_.amdOfExecuteCount;haveFlow=prevValid_;
            if(!haveFlow)gpuTimer_.mark(list,GpuStage::Flow,true);
        }
        if(gpuDis_ && prevValid_){
            gpuTimer_.mark(list,GpuStage::Flow);
            tracker_.queueTransition(list,flowTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(list,confTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.flushBarriers(list);
            // The next ring submission signals this value; the parity upload
            // fence above retires all uses before these descriptors are reused.
            if(!gpuDis_->dispatch(list,ring_->queue(),context_.fence(),ring_->lastSignaledValue()+1,parity,
                prevIn,curIn,flowTex_.Get(),confTex_.Get(),previousSource_,sourceFrameId))return false;
            tracker_.transition(list,flowTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            ++metrics_.gpuDisExecuteCount;haveFlow=true;
        }
        if (prevValid_ && !gpuDis_) {
            if(!amdOf_){
            if(!borderGuardFlowOnly&&!nvofOverlap)gpuTimer_.mark(list,GpuStage::Flow);
            if(!submitGraph(slot))return false;
            cpuTrace.mark("flowPrepare");
            haveFlow=nvof_->execute(ring_->lastSignaledValue(),st,flowSwap);
            cpuTrace.mark("nvofExecute");
            if(!haveFlow) { ++metrics_.nvofFrameFailures; mvecSource_="zero-motion-fallback (NVOF execute failed)"; }
            else {
                ++metrics_.nvofExecuteCount;
                if(borderGuardFlowOnly){
                    // Defer NVOF completion wait + Densify + BorderGuard::recordFlow so OFA runs
                    // 100% asynchronously underneath SR/NR/Color/VFG capture and CUDA sub=1!
                    pendingBorderGuardNvof=true;
                    pendingBorderGuardNvofValue=nvof_->nextOutValue()-1;
                }else{
                    const auto value=nvof_->nextOutValue()-1;
                    if(nvofOverlap){
                        // G1: flow-independent work goes ahead of the fence wait.
                        list=ring_->acquireNext(slot,st);if(!list)return false;
                        if(earlySrEligible){if(!runEarlySr())return false;srDoneEarly=true;}
                        if(nrPrepEligible){recordNrPrep(0,true);nrPrepDoneEarly=true;}
                        gpuTimer_.mark(list,GpuStage::Flow);
                        if(!submitGraph(slot))return false;
                        if(++metrics_.nvofOverlapFrames==1)
                            veyra::log::info("nvof-overlap",std::format("active: during the NVOF wait sr={} nrPrep={} (VEYRA_TEST_NVOF_SERIAL=1 restores the serial order)",
                                srDoneEarly?"early":"after-flow",nrPrepDoneEarly?"early":"after-flow"));
                    }
                    const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),value);
                    if(FAILED(hr)){veyra::log::error("graph",std::format("NVOF output queue wait value={} hr=0x{:X}",value,unsigned(hr)));return false;}
                }
            }
            list=ring_->acquireNext(slot,st);if(!list)return false;
            if(!haveFlow&&!borderGuardFlowOnly){
                if(nvofOverlap)gpuTimer_.mark(list,GpuStage::Flow);
                gpuTimer_.mark(list,GpuStage::Flow,true);
            }
            }
            if(haveFlow && !pendingBorderGuardNvof) {
                if(amdPyr_){
                    tracker_.queueTransition(list,amdRawVectors_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,nvofInA_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,nvofInB_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,amdPyr_->output(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    tracker_.flushBarriers(list);
                    const bool temporal=prevValid_&&amdPyrFrames_>0&&!reset;
                    amdPyr_->dispatch(list,temporal,flowSwap);
                    amdPyrFrames_=prevValid_&&!reset?amdPyrFrames_+1:1;
                    tracker_.queueTransition(list,amdPyr_->output(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,amdRawVectors_,D3D12_RESOURCE_STATE_COMMON);
                    tracker_.flushBarriers(list);
                }
                if(amdOf_&&(needDenseFlow||flowRefine_))tracker_.queueTransition(list,amdOf_->sceneChanges(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                tracker_.queueTransition(list,nvofRawTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                tracker_.queueTransition(list,nvofInA_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                tracker_.queueTransition(list,nvofInB_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                if(needDenseFlow){
                    tracker_.queueTransition(list,nvofCostTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,flowTex_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    tracker_.queueTransition(list,confTex_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                }
                if(flowRefine_){
                    tracker_.queueTransition(list,fgFlowRefined_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    if(flowConsistency_)tracker_.queueTransition(list,nvofReverseTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                }
                tracker_.flushBarriers(list);
                if(needDenseFlow){
                    const UINT dBase = flowSwap ? 7u : 0u;
                    const float dc[8]={uintBits(rawW_),uintBits(rawH_),uintBits(nvofW_),uintBits(nvofH_),
                        uintBits(selectedGrid_),uintBits(0),uintBits(32),uintBits((desc_.validateMotion?3u:0u)|(amdOf_?4u:0u)|(amdOf_&&!amdOf_->warmedUp()?8u:0u))};
                    densifyPass_.bind(list,dc,gpuHandleOf(densifyPass_,dBase).ptr,gpuHandleOf(densifyPass_,dBase+5).ptr);
                    list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
                }
                if(flowRefine_){
                    // FG motion (XeSS present sink, graph DLSS/FSR/ANR): per-pixel candidate
                    // choice, then disocclusion fill.
                    const UINT rBase = flowSwap ? 6u : 0u;
                    // Flags: 1 NVOF backward output, 2 FidelityFX vectors, 4 FidelityFX warming up.
                    // H1 (2.2.3 plan): VEYRA_TEST_FLOWREFINE_LEGACY=1 drops the zero/median candidates (A/B).
                    static const bool legacyFlowRefine=GetEnvironmentVariableW(L"VEYRA_TEST_FLOWREFINE_LEGACY",nullptr,0)>0;
                    const uint32_t refineFlags=(flowConsistency_?1u:0u)|(amdOf_?2u:0u)|(amdOf_&&!amdOf_->warmedUp()?4u:0u)|(legacyFlowRefine?8u:0u);
                    const float rc[8]={uintBits(rawW_),uintBits(rawH_),uintBits(nvofW_),uintBits(nvofH_),uintBits(selectedGrid_),.004f,uintBits(refineFlags),0};
                    flowRefinePass_.bind(list,rc,gpuHandleOf(flowRefinePass_,rBase).ptr,gpuHandleOf(flowRefinePass_,rBase+5).ptr);
                    list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
                    tracker_.queueTransition(list,fgFlowRefined_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    if(flowClaims_){
                        // FidelityFX: clear, claim and resolve the previous-frame claims.
                        tracker_.queueTransition(list,fgFlowClaims_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        tracker_.queueTransition(list,fgFlowAgreement_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        tracker_.flushBarriers(list);
                        uint32_t xBits=1;while((uint64_t(1)<<xBits)<uint64_t(nvofW_))++xBits;
                        uint32_t yBits=1;while((uint64_t(1)<<yBits)<uint64_t(nvofH_))++yBits;
                        uint32_t indexBits=xBits+yBits;
                        uint32_t claimXBits=xBits;
                        if(indexBits>24){
                            indexBits=1;while((uint64_t(1)<<indexBits)<uint64_t(nvofW_)*nvofH_)++indexBits;
                            claimXBits=0;
                        }
                        for(uint32_t mode=0;mode<3;++mode){
                            const float cc[8]={uintBits(nvofW_),uintBits(nvofH_),uintBits(mode),uintBits(indexBits),uintBits(claimXBits),0,0,0};
                            flowClaimPass_.bind(list,cc,gpuHandleOf(flowClaimPass_,0).ptr,gpuHandleOf(flowClaimPass_,1).ptr);
                            list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
                            if(mode<2)tracker_.uavBarrier(list,fgFlowClaims_.Get());
                        }
                        tracker_.queueTransition(list,fgFlowAgreement_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    }
                    tracker_.queueTransition(list,fgFlowFilled_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    tracker_.flushBarriers(list);
                    // A chosen vector off by more than 2 flow pixels (forward-backward or from the
                    // claim winner) is filled, from pixels within 0.5 (consistent background/body:
                    // ~0.2 at P90).
                    const UINT fBase = flowSwap ? 4u : 0u;
                    const bool occlusion=flowConsistency_||flowClaims_;
                    const float fc[8]={uintBits(nvofW_),uintBits(nvofH_),.06f,.002f,occlusion?2.f:0.f,occlusion?.5f:0.f,uintBits(flowClaims_?1u:0u),0};
                    flowFillPass_.bind(list,fc,gpuHandleOf(flowFillPass_,fBase).ptr,gpuHandleOf(flowFillPass_,fBase+3).ptr);
                    list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
                    tracker_.queueTransition(list,fgFlowFilled_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    if(fgFlowSubpixel_){
                        // sub-pixel refinement; 2 iterations, +-1 px, min eigenvalue 2e-4.
                        tracker_.queueTransition(list,fgFlowSubpixel_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        tracker_.flushBarriers(list);
                        const UINT sBase = flowSwap ? 4u : 0u;
                        const float sc[8]={uintBits(nvofW_),uintBits(nvofH_),uintBits(2u),1.f,2e-4f,uintBits(0u),0,0};
                        flowSubpixelPass_.bind(list,sc,gpuHandleOf(flowSubpixelPass_,sBase).ptr,gpuHandleOf(flowSubpixelPass_,sBase+3).ptr);
                        list->Dispatch((nvofW_+15)/16,(nvofH_+15)/16,1);
                        tracker_.queueTransition(list,fgFlowSubpixel_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    }
                    if(flowConsistency_)tracker_.queueTransition(list,nvofReverseTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
                }
                tracker_.queueTransition(list,nvofInA_.Get(),D3D12_RESOURCE_STATE_COMMON);
                tracker_.queueTransition(list,nvofInB_.Get(),D3D12_RESOURCE_STATE_COMMON);
                tracker_.queueTransition(list,nvofRawTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
                if(amdOf_&&(needDenseFlow||flowRefine_))tracker_.queueTransition(list,amdOf_->sceneChanges(),D3D12_RESOURCE_STATE_COMMON);
                if(needDenseFlow){
                    tracker_.queueTransition(list,nvofCostTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
                    tracker_.queueTransition(list,flowTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.queueTransition(list,confTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
                }
                tracker_.flushBarriers(list);
            }
        }
    }

    // 3. SR into workRgba (or 1:1 blit bypass).
    cpuTrace.mark("flowFinish");
    if(previewCheckpoint&&!reset)previewCheckpoint();
    if(haveFlow && !pendingBorderGuardNvof){
        auto adapt=[&](ID3D12Resource* output,uint32_t w,uint32_t h,uint32_t descriptor){
            tracker_.transition(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            const float c[8]={uintBits(nvofW_),uintBits(nvofH_),uintBits(w),uintBits(h),0,0,0,0};
            flowAdaptPass_.bind(list,c,gpuHandleOf(flowAdaptPass_,0).ptr,gpuHandleOf(flowAdaptPass_,descriptor).ptr);
            list->Dispatch((w+15)/16,(h+15)/16,1);tracker_.transition(list,output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        };
        const bool needNrFlow=nrEnabled_&&(desc_.nrUsesFlow()||nrReusePass_!=nullptr);
        if(needNrFlow)adapt(nrFlow_.Get(),nrW_,nrH_,1);
        if(hasBaseFlow_)adapt(baseFlow_.Get(),workW_,workH_,2);
        // First DLSS uses first-result pixels. Each FSR pass uses its input pixels.
        if(firstSrFlow_){
            const auto extent=firstSrMotionExtent();
            adapt(firstSrFlow_.Get(),extent.width,extent.height,firstSrFlowSet());
        }
        if(secondSrFlow_)adapt(secondSrFlow_.Get(),srInW_,srInH_,secondSrFlowSet());
        for(UINT i=0;i<dlaa_.size();++i){
            const auto& d=dlaa_[i];
            if(d.adaptedMotion&&!d.copy)adapt(d.adaptedMotion.Get(),d.width,d.height,dlaaFlowSet(i));
        }
        if(flowRefine_){
            tracker_.transition(list,fgBaseFlow_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            const float c[8]={uintBits(nvofW_),uintBits(nvofH_),uintBits(workW_),uintBits(workH_),0,0,0,0};
            fgFlowAdaptPass_.bind(list,c,gpuHandleOf(fgFlowAdaptPass_,0).ptr,gpuHandleOf(fgFlowAdaptPass_,1).ptr);
            list->Dispatch((workW_+15)/16,(workH_+15)/16,1);
            tracker_.transition(list,fgBaseFlow_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        if(needNrFlow){
            for(size_t i=0;i<nrInstances_.size();++i){const auto* layer=nrInstances_[i].get();
                if(layer->motion()&&layer->motion()!=nrFlow_.Get())adapt(layer->motion(),layer->width(),layer->height(),3+UINT(i));
            }
        }
        // Include densify/refinement/adaptation in optical-flow timing across all backends.
        gpuTimer_.mark(list,GpuStage::Flow,true);
    }
    if(borderGuard_ && !borderGuard_->usesOwnFastFlow() && !pendingBorderGuardNvof)borderGuard_->recordFlow(list,tracker_,parity,haveFlow,reset);
    frameFlowValid_=haveFlow;
    // A source-size slot with DLAA runs here, with this frame's motion. Nothing
    // above reads its output: the optical flow encodes the converted input.
    if(!sourcePostPasses_.empty()&&sourcePostAfterFlow()){
        if(!dispatchSlotPasses(list,sourcePostPasses_,slot,"source-size",!sourcePostExecutionLogged_,reset))return false;
        tracker_.transition(list,sourcePostOutput_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        sourcePostExecutionLogged_=true;
        if (desc_.stageMark) desc_.stageMark("source-size-pass");
        cpuTrace.mark("sourcePass");
    }
    // NR inference reuse (NrReuse.h), decided after this frame's flow and before
    // any NR layer records work: a reused frame skips the whole NR chain. Only a
    // preview graph that asked for it has the pass; every other graph is unchanged.
    bool nrReuseFrame=false,nrAfterReuse=false;
    if(nrReusePass_&&nrEnabled_&&nrCreated()){
        if(reset){nrReuseScheduler_.reset();nrReuseKeyValid_=false;}
        nrAfterReuse=nrReuseScheduler_.lastReused();
        if(haveFlow){
            nrReusePass_->compose(list,tracker_,nrAfterReuse);
            nrReuseFrame=nrReuseScheduler_.next(nrReuseKeyValid_&&!reset&&!pausedResidualRefresh&&!reusePausedNr&&!nrReuseLimited());
            // The inferred frame after a reused one: NR's own history is the
            // frame before the reused one, so its motion input is the chained
            // motion back to that frame, not this frame's one-step flow.
            if(!nrReuseFrame&&nrAfterReuse&&desc_.nrUsesFlow()){
                nrReusePass_->writeMotionTargets(list,tracker_);++metrics_.nrReuseChainedMotion;
            }
        }else nrReuseScheduler_.next(false);
    }
    if(reset){++metrics_.resetCount;++epoch_;}
    out.historyReset=reset;
    out.batch.batchId=realFrameIndex_+1;out.batch.identity={epoch_,desc_.settingsRevision,sourceFrameId};
    out.batch.a100ns=static_cast<int64_t>(std::llround(prevPtsMs_*10000));
    out.batch.b100ns=static_cast<int64_t>(std::llround(ptsMs*10000));gpuTimer_.identity(out.batch.identity);
    // Double SR with a DLSS SR or FSR pass (user 2026-11-08). The first pass leaves
    // the linear first result, its exact-area reduction feeds the second pass, and
    // each temporal pass takes motion at its own extents with the constant far
    // depth; zero motion where the user chose it or this frame has no flow.
    auto runSpatialSr = [&](unsigned index, ID3D12Resource* input, ID3D12Resource* output) {
        if (auto& nis = nisSr_[index]) {
            nis->dispatch(list, slot, tracker_, input, output);
            return true;
        }
        auto& amf = amfSr_[index];
        const auto failureBeforeSr = failedBackend_;
        failedBackend_ = engine::FailedBackend::Sr;
        auto* codedInput=amfSrCodedInput_[index].Get();
        auto* codedOutput=amfSrCodedOutput_[index].Get();
        if(codedInput){
            transferAmfSdr(list,slot,input,codedInput,true);
            input=codedInput;
        }
        tracker_.transition(list, input, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (!amf->copyIn(list, input)) return false;
        tracker_.transition(list, input, D3D12_RESOURCE_STATE_COMMON);
        if (!submitGraph(slot) || !amf->evaluate()) return false;
        list = ring_->acquireNext(slot, st);
        if (!list) return false;
        auto* scaled=codedOutput?codedOutput:output;
        tracker_.transition(list,scaled,D3D12_RESOURCE_STATE_COPY_DEST);
        if (!amf->copyOut(list,scaled)) return false;
        if(codedOutput)transferAmfSdr(list,slot,codedOutput,output,false);
        else tracker_.transition(list,output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        failedBackend_ = failureBeforeSr;
        return true;
    };
    ID3D12Resource* renderSrMotion=nullptr;
    if(srEnabled_&&desc_.srUsesFlow()&&haveFlow){
        // At full flow resolution SR read the densified 8x8 block vectors even when the
        // refined (+sub-pixel) flow existed; the adapted path below already used it.
        // VEYRA_SR_FLOW_SOURCE=densified restores the block flow for A/B.
        if(nvofW_==srcW_&&nvofH_==srcH_)renderSrMotion=refinedSharedFlow_&&fgFlowFilled_&&!srDensifiedFlow_?
            (fgFlowSubpixel_?fgFlowSubpixel_.Get():fgFlowFilled_.Get()):flowTex_.Get();
        else renderSrMotion=firstSrFlow_.Get();
    }
    auto runXessSr=[&](gfx::XessSrBackend& backend,ID3D12Resource* input,ID3D12Resource* motion,ID3D12Resource* output){
        auto& restore=output==firstSrLinear_.Get()?firstSrHdrRestore_:srHdrRestore_;
        auto* target=restore.raw?restore.raw.Get():output;
        auto* depth=fsrSrDepth_.Get();
        auto* vectors=motion?motion:fsrSrZeroMotion_.Get();
        for(auto* resource:{input,vectors,depth})tracker_.transition(list,resource,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if(!backend.evaluate(list,input,vectors,depth,target,reset||(desc_.srUsesFlow()&&!motion))){
            failedBackend_=engine::FailedBackend::Sr;
            return false;
        }
        finishTemporalOutput(list,restore,output);
        return true;
    };
    auto runMixedDualSr=[&]()->bool{
        gpuTimer_.mark(list,GpuStage::Sr);
        const bool validMotion=desc_.srUsesFlow()&&haveFlow;
        const double deltaMs=(prevPtsMs_>=0.0&&ptsMs>prevPtsMs_)?(ptsMs-prevPtsMs_):16.6;
        auto readable=[&](std::initializer_list<ID3D12Resource*> resources){for(auto* r:resources)tracker_.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);};
        auto dlss=[&](ngx::DlssSrBackend& backend,ID3D12Resource* color,ID3D12Resource* motion,ID3D12Resource* output)->bool{
            auto& restore=output==firstSrLinear_.Get()?firstSrHdrRestore_:srHdrRestore_;
            auto* target=restore.raw?restore.raw.Get():output;
            readable({color,motion,fsrSrDepth_.Get()});tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            ngx::DlssSrBackend::EvalDesc ed{};
            ed.color=color;ed.output=target;ed.depth=fsrSrDepth_.Get();ed.motionVectors=motion;ed.reset=reset;
            if(!backend.evaluate(list,ngxParams_,ed,st)){failedBackend_=engine::FailedBackend::Sr;veyra::log::error("dual-sr","DLSS SR evaluate failed");return false;}
            finishTemporalOutput(list,restore,output);return true;
        };
        auto fsr=[&](gfx::FsrSrBackend& backend,ID3D12Resource* color,ID3D12Resource* motion,ID3D12Resource* output,uint32_t inW,uint32_t inH,uint32_t outW,uint32_t outH)->bool{
            const bool first=output==firstSrLinear_.Get();
            auto& restore=first?firstSrHdrRestore_:srHdrRestore_;
            auto* target=restore.raw?restore.raw.Get():output;
            const bool fsrReset=reset||(desc_.srUsesFlow()&&motion==fsrSrZeroMotion_.Get());
            readable({color,motion,fsrSrDepth_.Get()});tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            // Sharpening an intermediate SR result changes the next pass's input.
            const float sharpness=first?0.0f:desc_.fsrSrSharpness;
            if(!backend.evaluate(list,color,motion,fsrSrDepth_.Get(),target,inW,inH,outW,outH,fsrReset,float(deltaMs),sharpness)){
                failedBackend_=engine::FailedBackend::Sr;veyra::log::error("dual-sr","FSR evaluate failed");return false;
            }
            finishTemporalOutput(list,restore,output);
            return true;
        };
        auto fsr4=[&](gfx::Fsr4SrBackend& backend,ID3D12Resource* color,ID3D12Resource* motion,ID3D12Resource* output,uint32_t inW,uint32_t inH,uint32_t outW,uint32_t outH)->bool{
            const bool first=output==firstSrLinear_.Get();
            auto& restore=first?firstSrHdrRestore_:srHdrRestore_;
            auto* target=restore.raw?restore.raw.Get():output;
            const bool fsrReset=reset||(desc_.srUsesFlow()&&motion==fsrSrZeroMotion_.Get());
            readable({color,motion,fsrSrDepth_.Get()});tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if(!backend.evaluate(list,color,motion,fsrSrDepth_.Get(),target,inW,inH,outW,outH,fsrReset,float(deltaMs))){
                failedBackend_=engine::FailedBackend::Sr;veyra::log::error("dual-sr","FSR4 evaluate failed");return false;
            }
            finishTemporalOutput(list,restore,output);
            return true;
        };
        auto* zero=fsrSrZeroMotion_.Get();
        // 1. Source -> linear first result.
        if(engine::rtxVideoSr(desc_.videoSrQuality)){if(!firstVideoSr())return false;}
        else if(desc_.firstSrEnlarges()){
            auto* input=srStageInput();
            if(firstDlssSrBackend_){
                if(!dlss(*firstDlssSrBackend_,input,validMotion?firstSrFlow_.Get():zero,firstSrLinear_.Get()))return false;
            }else if(firstFsrSrBackend_&&firstFsrSrBackend_->created()){
                if(!fsr(*firstFsrSrBackend_,input,renderSrMotion?renderSrMotion:zero,firstSrLinear_.Get(),srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight))return false;
            }else if(firstXessSrBackend_){
                if(!runXessSr(*firstXessSrBackend_,input,renderSrMotion,firstSrLinear_.Get()))return false;
            }else if(firstFsr4SrBackend_&&firstFsr4SrBackend_->created()){
                if(!fsr4(*firstFsr4SrBackend_,input,renderSrMotion?renderSrMotion:zero,firstSrLinear_.Get(),srcW_,srcH_,desc_.firstSrWidth,desc_.firstSrHeight))return false;
            }else if(nisSr_[0]||amfSr_[0]){
                if(!runSpatialSr(0,input,firstSrLinear_.Get()))return false;
            }else{failedBackend_=engine::FailedBackend::Sr;veyra::log::error("dual-sr","first SR pass has no backend");return false;}
            ++metrics_.srEvaluateCount;
        }
        // 2. Exact-area reduction of the first result.
        reduceFirstSr();
        // 3. Reduction -> work texture.
        if(engine::rtxVideoSr(desc_.dualSrQuality)){if(!finalVideoSr())return false;}
        else{
            if(desc_.dualSrQuality==0&&srBackend_&&srBackend_->created()){
                if(!dlss(*srBackend_,srPrescaled_.Get(),validMotion&&hasBaseFlow_?baseFlow_.Get():zero,workRgba_.Get()))return false;
            }else if(desc_.dualSrQuality==engine::kVideoSrFsr&&fsrSrBackend_&&fsrSrBackend_->created()){
                if(!fsr(*fsrSrBackend_,srPrescaled_.Get(),validMotion?secondSrFlow_.Get():zero,workRgba_.Get(),srInW_,srInH_,workW_,workH_))return false;
            }else if(xessSrBackend_){
                if(!runXessSr(*xessSrBackend_,srPrescaled_.Get(),validMotion?secondSrFlow_.Get():nullptr,workRgba_.Get()))return false;
            }else if(desc_.dualSrQuality==engine::kVideoSrFsr4&&fsr4SrBackend_&&fsr4SrBackend_->created()){
                if(!fsr4(*fsr4SrBackend_,srPrescaled_.Get(),validMotion?secondSrFlow_.Get():zero,workRgba_.Get(),srInW_,srInH_,workW_,workH_))return false;
            }else if(nisSr_[1]||amfSr_[1]){
                if(!runSpatialSr(1,srPrescaled_.Get(),workRgba_.Get()))return false;
            }else{failedBackend_=engine::FailedBackend::Sr;veyra::log::error("dual-sr","second SR pass has no backend");return false;}
            ++metrics_.srEvaluateCount;
        }
        gpuTimer_.mark(list,GpuStage::Sr,true);
        return true;
    };
    // Each pass of a mixed double SR has its backend (none under the VEYRA_NO_*
    // diagnostics); a bypassed first pass does not need a backend.
    auto dualPassReady=[&](uint32_t quality,bool first)->bool{
        if(first&&!desc_.firstSrEnlarges()&&!engine::ngxVideoSr(quality)&&!engine::deblurVideoSr(quality))return true;
        if(engine::spatialVideoSr(quality))return first?(nisSr_[0]||amfSr_[0]):(nisSr_[1]||amfSr_[1]);
        if(quality==0)return first?(firstDlssSrBackend_&&firstDlssSrBackend_->created()):(srBackend_&&srBackend_->created());
        if(quality==engine::kVideoSrFsr)return first?(firstFsrSrBackend_&&firstFsrSrBackend_->created()):(fsrSrBackend_&&fsrSrBackend_->created());
        if(quality==engine::kVideoSrXess)return first?bool(firstXessSrBackend_):bool(xessSrBackend_);
        if(quality==engine::kVideoSrFsr4)return first?(firstFsr4SrBackend_&&firstFsr4SrBackend_->created()):(fsr4SrBackend_&&fsr4SrBackend_->created());
        if(engine::vfxVideoSr(quality)&&!vsr183Native_)return first?firstVfxSrBackend_!=nullptr:vfxSrBackend_!=nullptr;
        return first?(firstVideoSrBackend_||videoSrBackend_):videoSrBackend_!=nullptr;
    };
    auto runSr=[&]()->bool{
    if(desc_.splitNrAcrossSr())tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    // Without its backends a mixed double SR takes the ordinary resize below,
    // never the single-backend branches written for the other passes.
    const bool mixed=srEnabled_&&mixedDualSr(desc_);
    if(mixed&&dualPassReady(desc_.videoSrQuality,true)&&dualPassReady(desc_.dualSrQuality,false)){
        if(!runMixedDualSr())return false;
    } else if(!mixed&&srEnabled_&&(nisSr_[1]||amfSr_[1])){
        gpuTimer_.mark(list,GpuStage::Sr);
        if(!runSpatialSr(1,srStageInput(),workRgba_.Get()))return false;
        ++metrics_.srEvaluateCount;
        gpuTimer_.mark(list,GpuStage::Sr,true);
    } else if(!mixed&&srEnabled_&&fsrSrEnabled()){
        // AMD FSR upscaling: FidelityFX effect, render-extent color + guidance
        // motion (previous = current + motion, same convention as the frame
        // generator) straight into the working texture. With no valid motion,
        // reset temporal accumulation and reconstruct this frame using zero
        // guidance; never silently replace the effect with an ordinary resize.
        gpuTimer_.mark(list,GpuStage::Sr);
        const double deltaMs = (prevPtsMs_>=0.0&&ptsMs>prevPtsMs_)?(ptsMs-prevPtsMs_):16.6;
        // The shared boundary includes ordinary NR-first output as well as
        // split-node/color output. Reading srcRgba_ here discards completed NR.
        auto* srInput=srStageInput();
        tracker_.transition(list,srInput,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        auto* srMotion=renderSrMotion?renderSrMotion:fsrSrZeroMotion_.Get();
        tracker_.transition(list,srMotion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,fsrSrDepth_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        auto* fsrTarget=srHdrRestore_.raw?srHdrRestore_.raw.Get():workRgba_.Get();
        tracker_.transition(list,fsrTarget,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if(!fsrSrBackend_->evaluate(list,srInput,srMotion,fsrSrDepth_.Get(),fsrTarget,
                                    srcW_,srcH_,workW_,workH_,reset||(desc_.srUsesFlow()&&!renderSrMotion),float(deltaMs),desc_.fsrSrSharpness)){
            failedBackend_=engine::FailedBackend::Sr;
            return false;
        }
        ++metrics_.srEvaluateCount;
        finishTemporalOutput(list,srHdrRestore_,workRgba_.Get());
        gpuTimer_.mark(list,GpuStage::Sr,true);
    } else if(!mixed&&srEnabled_&&xessSrBackend_){
        gpuTimer_.mark(list,GpuStage::Sr);
        if(!runXessSr(*xessSrBackend_,srStageInput(),renderSrMotion,workRgba_.Get()))return false;
        ++metrics_.srEvaluateCount;
        gpuTimer_.mark(list,GpuStage::Sr,true);
    } else if(!mixed&&srEnabled_&&fsr4SrEnabled()){
        // AMD FSR4 ML upscaling (Intel Arc, driver DLL): same temporal harness
        // as FSR/XeSS — render-extent linear color, estimated motion, far depth.
        gpuTimer_.mark(list,GpuStage::Sr);
        const double deltaMs = (prevPtsMs_>=0.0&&ptsMs>prevPtsMs_)?(ptsMs-prevPtsMs_):16.6;
        auto* srInput=srStageInput();
        tracker_.transition(list,srInput,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        auto* srMotion=renderSrMotion?renderSrMotion:fsrSrZeroMotion_.Get();
        tracker_.transition(list,srMotion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,fsrSrDepth_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        auto* fTarget=srHdrRestore_.raw?srHdrRestore_.raw.Get():workRgba_.Get();
        tracker_.transition(list,fTarget,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if(!fsr4SrBackend_->evaluate(list,srInput,srMotion,fsrSrDepth_.Get(),fTarget,
                                    srcW_,srcH_,workW_,workH_,reset||(desc_.srUsesFlow()&&!renderSrMotion),float(deltaMs))){
            failedBackend_=engine::FailedBackend::Sr;
            return false;
        }
        ++metrics_.srEvaluateCount;
        finishTemporalOutput(list,srHdrRestore_,workRgba_.Get());
        gpuTimer_.mark(list,GpuStage::Sr,true);
    } else if(!mixed&&srEnabled_&&(videoSrBackend_||vfxSrBackend_)){
        if(!runVideoSr())return false;
    } else if (!mixed && srEnabled_ && srBackend_ && srBackend_->created()) {
        gpuTimer_.mark(list,GpuStage::Sr);
        auto* target=srHdrRestore_.raw?srHdrRestore_.raw.Get():workRgba_.Get();
        tracker_.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ngx::DlssSrBackend::EvalDesc ed{};
        ed.color = srStageInput();
        tracker_.transition(list,ed.color,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ed.output = target;
        ed.depth = nrZeroDepth_.Get();
        ed.motionVectors = haveFlow&&desc_.srUsesFlow()&&hasBaseFlow_?baseFlow_.Get():nrZeroMotion_.Get();
        if(desc_.srMotionProbe)ed.motionVectors=desc_.srMotionProbe;
        ed.reset = reset;
        if (!srBackend_->evaluate(list, ngxParams_, ed, st)) {
            failedBackend_=engine::FailedBackend::Sr;
            veyra::log::error("graph", "sr evaluate failed");
            return false;
        }
        ++metrics_.srEvaluateCount;gpuTimer_.mark(list,GpuStage::Sr,true);
        finishTemporalOutput(list,srHdrRestore_,workRgba_.Get());
    } else if(workReducePass_.pso) {
        // G2b: linear-light Lanczos-2 area reduction, as SR prescale and NR inputs use.
        tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        recordLanczos2Reduce(list,workReducePass_,srcW_,srcH_,workW_,workH_,desc_.hdrWorking(),0,1);
        tracker_.uavBarrier(list,workRgba_.Get());
        tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    } else if(workRgba_.Get()!=srcRgba_.Get()) {
        tracker_.transition(list,srStageInput(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.transition(list, workRgba_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float constants[8] = {
            uintBits(srcW_), uintBits(srcH_),
            uintBits(workW_), uintBits(workH_), 0, 0, 0, 0 };
        blitPass_.bind(list, constants, gpuHandleOf(blitPass_,18).ptr, gpuHandleOf(blitPass_, 1).ptr);
        list->Dispatch((workW_ + 15) / 16, (workH_ + 15) / 16, 1);
        tracker_.uavBarrier(list, workRgba_.Get());
        tracker_.transition(list, workRgba_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    if (desc_.stageMark) desc_.stageMark("sr");
    cpuTrace.mark("sr");
    if(previewCheckpoint&&!reset)previewCheckpoint();
    return true;};
    auto runBoundaryColor=[&](bool beforeSr)->bool{
    const auto& passes=beforeSr?preSrPasses_:preNrPasses_;
    if(!passes.empty()){
        auto& logged=beforeSr?preSrColorExecutionLogged_:preNrColorExecutionLogged_;
        if(!dispatchSlotPasses(list,passes,slot,beforeSr?"pre-SR":"pre-NR",!logged,reset))return false;
        if(desc_.stageMark)desc_.stageMark(beforeSr?"pre-sr-color":"pre-nr-color");
        logged=true;
    }
    return true;};
    if(!desc_.nrBeforeSr&&!srDoneEarly&&!runSr())return false;
    if(!desc_.splitNrAcrossSr()&&!runBoundaryColor(false))return false;
    if(desc_.nrBeforeSr&&retainReferences){
        tracker_.transition(list,workRgba_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float c[8]={uintBits(srcW_),uintBits(srcH_),uintBits(workW_),uintBits(workH_),0,0,0,0};
        blitPass_.bind(list,c,gpuHandleOf(blitPass_,0).ptr,gpuHandleOf(blitPass_,1).ptr);list->Dispatch((workW_+15)/16,(workH_+15)/16,1);tracker_.uavBarrier(list,workRgba_.Get());
    }
    if(retainReferences){
        // Comparison references belong to this real-frame lease. Avoid the two
        // full-frame copies when comparison is disabled.
        auto retain=[&](ID3D12Resource* src,ID3D12Resource* dst){tracker_.transition(list,src,D3D12_RESOURCE_STATE_COPY_SOURCE);tracker_.transition(list,dst,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(dst,src);tracker_.transition(list,dst,D3D12_RESOURCE_STATE_COMMON);tracker_.transition(list,src,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);};
        if(!colorGradeActive()&&!desc_.writesProtectedOutput()&&!subtitleHold_)retain(srcRgba_.Get(),sourceReferences_[parity].Get());
        if(baseReferences_[parity].Get()!=sourceReferences_[parity].Get())retain(workRgba_.Get(),baseReferences_[parity].Get());
    }


    // A downstream NR layer consumes the CURRENT upstream residual/temporal
    // result. Record that result before submitting the next layer's encode,
    // not in a second loop after all layers have already evaluated.
    auto compositeNrLayer = [&](size_t layerIndex, bool directVideoOut = false) {
        auto* layer=nrInstances_[layerIndex].get();
        const auto* stack=desc_.nrResidualStack(layerIndex);
        // AMD owns a ready lmxxf context rather than an NGX feature handle.
        // Skipping this pass leaves the downstream fullTarget unwritten.
        if((!stack&&layer->handle()==nullptr&&(!layer->amd||!layer->amd->ready()))||!layer->enabled)return;
        const bool temporallyStabilised=!directVideoOut&&layer->stabilised;
        ID3D12Resource* destination=directVideoOut?videoFrame_[parity].Get():
            (temporallyStabilised?layer->temporal().raw():layer->fullTarget());
        const auto& r=layer->residualSettings;
        // One exclusion stage protects against ALL NR layers, not only the
        // last layer's delta. Keep unmasked per-layer histories in a stack.
        const auto protection=nrInstances_.size()>1?engine::ProtectionSettings{}:layer->protection;
        tracker_.transition(list,destination,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        float c[engine::kNrResidualConstantCount]={r.total,r.darken,r.brighten,r.color,r.luminance,protection.enabled?1.0f:0.0f,protection.featherPixels,desc_.hdrWorking()?1.0f:0.0f};
        for(size_t i=0;i<4;++i){const auto q=engine::protectionConstants(protection.regions[i]);c[8+i*4]=q[0];c[9+i*4]=q[1];c[10+i*4]=q[2];c[11+i*4]=q[3];}
        const auto controls=r.correction.constants(desc_.hdrWorking(),layer->model.style);
        std::copy(controls.begin(),controls.end(),c+24);
        const auto look=r.fineTune.constants();
        std::copy(look.begin(),look.end(),c+engine::kNrFineTuneConstantOffset);
        if(directVideoOut){
            c[40]=hdr10Output()?2.0f:(desc_.hdrOutput?0.0f:1.0f);
            c[41]=outputDitherStep();
        }
        if(stack){
            const size_t base=desc_.nrResidualStackBase(layerIndex);
            tracker_.queueTransition(list,nrLayerBase(layerIndex),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(list,nrLayerBase(base),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.flushBarriers(list);
            c[36]=stack->limit;
            c[37]=stack->detail;
            c[38]=base==layerIndex?0.f:stack->strength;
            c[39]=1.f;
            gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(layerIndex)));
        }
        const UINT residualLayers=UINT(std::max<size_t>(1,nrInstances_.size()));
        const UINT uavSlot=directVideoOut?(4u*residualLayers+parity):(3u*residualLayers+UINT(layerIndex));
        residualPass_.bind(list,c,gpuHandleOf(residualPass_,3u*UINT(layerIndex)).ptr,
                           gpuHandleOf(residualPass_,uavSlot).ptr);
        list->Dispatch((layer->fullWidth()+15)/16,(layer->fullHeight()+15)/16,1);
        tracker_.transition(list,destination,directVideoOut?D3D12_RESOURCE_STATE_COMMON:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if(stack){
            gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(layerIndex)),true);
            if(desc_.stageMark)desc_.stageMark("nr-residual-stack");
        }
        // After a reused frame the stabiliser's history is two source frames old.
        const double sinceHistoryMs=nrAfterReuse?ptsMs-nrReuseInferredPts_:ptsMs-prevPtsMs_;
        if(temporallyStabilised)layer->temporal().run(list,tracker_,reset,haveFlow,sinceHistoryMs,r.total,protection,r.correction,desc_.hdrWorking(),r.fineTune);
    };

    // 4. NR layers, in order. Each layer encodes its input to the 8-bit parity
    // proxy, evaluates its own Feature-18 handle, and decodes back to linear
    // FP16. Layer k reads layer k-1's decoded output, so the stack is a chain,
    // not several parallel filters. Per layer: its own handle, parameter block,
    // textures and history (src/pipeline/NrInstance.h).
    //
    // The snippet requires encode and evaluate on separate submissions, so each
    // layer costs two lists: one for encode+decode prep, one for the evaluate
    // (the original single-layer code did exactly the same, hence the identical
    // output). The ring is drained by submission, never by a CPU wait.
    if(reusePausedNr){
        nrInstances_[0]->inputRevision=1;
        ++metrics_.pausedNrResidualReuses;
        log::info("paused-nr-cache",std::format("event=reuse source={} revision={} count={}",sourceFrameId,desc_.settingsRevision,metrics_.pausedNrResidualReuses));
    }
    if (nrEnabled_ && nrCreated()&&!reusePausedNr&&!nrReuseFrame) {
        bool nrPrepTimed=false;
        for (size_t layerIndex = 0; layerIndex < nrInstances_.size(); ++layerIndex) {
            const bool preSrProtection=preSrProtectionRgba_&&layerIndex==desc_.nrBeforeSrLayerCount();
            const bool interNrProtection=interNrProtectionRgba_&&layerIndex==desc_.interNrProtectionTarget();
                if(preSrProtection||interNrProtection){
                    auto* original=nrBaseInput();
                    auto* prefix=nrInstances_[layerIndex-1]->fullTarget();
                    auto* output=interNrProtection?interNrProtectionRgba_.Get():preSrProtectionRgba_.Get();
                    const auto extent=desc_.nrFullExtent(layerIndex-1);
                    tracker_.transition(list,original,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.transition(list,prefix,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.transition(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    // The original and upstream stack share this boundary's
                    // extent. Later NR layers consume the masked result.
                    float c[engine::kNrResidualConstantCount]={1,1,1,1,1,1,desc_.protection.featherPixels,1.f};
                    for(size_t i=0;i<4;++i){const auto q=engine::protectionConstants(desc_.protection.regions[i]);c[8+i*4]=q[0];c[9+i*4]=q[1];c[10+i*4]=q[2];c[11+i*4]=q[3];}
                    stackProtectionPass_.bind(list,c,gpuHandleOf(stackProtectionPass_,0).ptr,gpuHandleOf(stackProtectionPass_,3).ptr);
                    list->Dispatch((extent.width+15)/16,(extent.height+15)/16,1);
                    tracker_.uavBarrier(list,output);
                    tracker_.transition(list,output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    if(desc_.stageMark)desc_.stageMark(interNrProtection?"inter-nr-protection":"pre-sr-protection");
                }
            if(desc_.splitNrAcrossSr()&&layerIndex==desc_.nrBeforeSrLayerCount()){
                if(!runBoundaryColor(true)||!runSr()||!runBoundaryColor(false))return false;
            }
            auto* layer = nrInstances_[layerIndex].get();
            const uint32_t sourceW=layer->fullWidth(),sourceH=layer->fullHeight();
            if (!layer->enabled || (layer->created()&&layer->handle()==nullptr&&!layer->amd)) continue;
            if(size_t(layerIndex)<interNrPasses_.size()&&!interNrPasses_[layerIndex].empty()){
                if(!dispatchSlotPasses(list,interNrPasses_[layerIndex],slot,"inter-NR",!interNrColorExecutionLogged_,reset))return false;
                if(desc_.stageMark)desc_.stageMark("inter-nr-color");
            }
            if(!layer->created()){
                if(layerIndex+1<nrInstances_.size())compositeNrLayer(layerIndex);
                if(desc_.splitNrAcrossSr()&&desc_.stageMark)desc_.stageMark("nr-layer");
                continue;
            }
            const uint32_t nrW=layer->width(),nrH=layer->height();

            // 4a. Prepare the layer's input (recordNrPrep). G1 already did layer 0
            // during the NVOF wait when it could.
            if(layerIndex==0&&nrPrepDoneEarly)nrPrepTimed=true;
            else{
                const bool timePrep=!nrPrepTimed;
                recordNrPrep(layerIndex,timePrep);
                if(timePrep)nrPrepTimed=true;
            }

            if(layer->amd){
                failedBackend_=engine::FailedBackend::Nr;
                gpuTimer_.mark(list,GpuStage::Nr);
                gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(layerIndex)));
                const bool hdr=layer->amdHdrProxy()!=nullptr;
                const float dimensions[8]={uintBits(nrW),uintBits(nrH),0,0,0,0,0,0};
                if(hdr){
                    tracker_.transition(list,layer->amdHdrProxy(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    amdHdrEncodePass_.bind(list,dimensions,gpuHandleOf(amdHdrEncodePass_,2*UINT(layerIndex)).ptr,gpuHandleOf(amdHdrEncodePass_,2*UINT(layerIndex)+1).ptr);
                    list->Dispatch((nrW+15)/16,(nrH+15)/16,1);
                    tracker_.uavBarrier(list,layer->amdHdrProxy());
                    tracker_.transition(list,layer->amdHdrProxy(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                }
                // this frame's optical flow at the layer extent (current ->
                // previous, texel units) for providers with temporal history.
                // Only when the NR motion source is optical flow (the setting "NR motion: zero"
                // keeps static history), matching the NGX path's haveFlow&&nrUsesFlow() gate.
                if(frameFlowValid_&&layer->motion()&&desc_.nrUsesFlow()){
                    tracker_.transition(list,layer->motion(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    ID3D12Resource* motion=layer->motion();
                    if(layerIndex==0&&amdNrMotion_){
                        // drop isolated outlier vectors before the runtime's
                        // motion-discontinuity test sees them (NrMotionMedian.hlsl).
                        tracker_.transition(list,amdNrMotion_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                        const float mc[8]={uintBits(layer->width()),uintBits(layer->height()),0,0,0,0,0,0};
                        amdMotionMedianPass_.bind(list,mc,gpuHandleOf(amdMotionMedianPass_,0).ptr,gpuHandleOf(amdMotionMedianPass_,1).ptr);
                        list->Dispatch((layer->width()+15)/16,(layer->height()+15)/16,1);
                        tracker_.uavBarrier(list,amdNrMotion_.Get());
                        tracker_.transition(list,amdNrMotion_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                        motion=amdNrMotion_.Get();
                    }
                    layer->amd->setMotion(motion,layer->width(),layer->height());
                }else layer->amd->setMotion(nullptr,0,0);
                if(!layer->amd->recordInputs(list,hdr?layer->amdHdrProxy():layer->input(),realFrameIndex_+1,reset||!layer->historyValid||layer->inputRevision!=1,layer->model.intensity))return false;
                // Same direct queue, producer -> HIP handoff -> consumer. No
                // CPU wait on this frame; only the normal allocator reuse bound.
                if(!submitGraph(slot)||!layer->amd->enqueue())return false;
                list=ring_->acquireNext(slot,st);if(!list)return false;
                auto* neuralOutput=hdr?layer->amdHdrNeural():layer->finalRgba();
                tracker_.transition(list,neuralOutput,D3D12_RESOURCE_STATE_COPY_DEST);
                if(!layer->amd->recordOutputs(list,neuralOutput))return false;
                if(hdr){
                    tracker_.transition(list,neuralOutput,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                    tracker_.transition(list,layer->finalRgba(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    amdHdrRestorePass_.bind(list,dimensions,gpuHandleOf(amdHdrRestorePass_,4*UINT(layerIndex)).ptr,gpuHandleOf(amdHdrRestorePass_,4*UINT(layerIndex)+3).ptr);
                    list->Dispatch((nrW+15)/16,(nrH+15)/16,1);
                    tracker_.uavBarrier(list,layer->finalRgba());
                }
                tracker_.transition(list,layer->finalRgba(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                if(reset||!layer->historyValid)
                    veyra::log::info("amd-nr",std::format("layer={} linear output recorded; shared residual/temporal composite enabled input={}x{} target={}x{}",layerIndex+1,nrW,nrH,sourceW,sourceH));
                if(hdr&&(reset||!layer->historyValid))
                    veyra::log::info("amd-nr-hdr",std::format("layer={} route=native-HDR->SDR-linear-proxy->AMD-NR->HDR-delta-restore referenceWhiteNits=203 input={}x{}; model inference is SDR, HDR base retained",layerIndex+1,nrW,nrH));
                gpuTimer_.mark(list,GpuStage::Nr,true);
                gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(layerIndex)),true);
                ++metrics_.nrEvaluateCount;layer->historyValid=true;layer->inputRevision=1;
                if(layerIndex+1<nrInstances_.size())compositeNrLayer(layerIndex);
                if(desc_.splitNrAcrossSr()&&desc_.stageMark)desc_.stageMark("nr-layer");
                failedBackend_=engine::FailedBackend::None;
                continue;
            }

            // 4b. Evaluate on a FRESH list: a snippet constraint that the
            // single-layer path also honoured.
            if (!submitGraph(slot)) { veyra::log::error("graph", "submit before nr"); return false; }
            ID3D12GraphicsCommandList* nlist = ring_->acquireNext(slot, st);
            if (nlist == nullptr) { veyra::log::error("graph", "acquire nr list"); return false; }
            cpuTrace.mark("nrAcquire");
            list = nlist;
            {
                const auto& model = layer->model;
                namespace p = ngx::dlssnr;
                ngx::ParameterBlock pb(layer->parameters());
                pb.setD3D12Resource(p::kColor, layer->proxy());
                pb.setD3D12Resource(p::kOutput, layer->neural());
                pb.setD3D12Resource(p::kMVec, haveFlow&&desc_.nrUsesFlow() ? layer->motion() : layer->zeroMotion());
                pb.setD3D12Resource(p::kDepth, layer->zeroDepth());
                pb.setU32(p::kColorSubrectWidth, nrW); pb.setU32(p::kColorSubrectHeight, nrH);
                pb.setU32(p::kOutputSubrectWidth, nrW); pb.setU32(p::kOutputSubrectHeight, nrH);
                pb.setU32(p::kMVecSubrectWidth, nrW); pb.setU32(p::kMVecSubrectHeight, nrH);
                pb.setU32(p::kDepthSubrectWidth, nrW); pb.setU32(p::kDepthSubrectHeight, nrH);
                pb.setF32(p::kMVecScaleX, 1.0f); pb.setF32(p::kMVecScaleY, 1.0f);
                pb.setI32(p::kDepthInverted, 1);
                pb.setI32(p::kIndicatorInvertX, 0);
                pb.setI32(p::kIndicatorInvertY, 0);
                pb.setI32(p::kEnabled, 1);
                // A layer resets on a frame reset, and also when an upstream
                // layer changed: Magpie's inputRevision contract.
                const bool layerReset = reset || layer->inputRevision != 1;
                pb.setI32(p::kReset, layerReset ? 1 : 0);
                pb.setI32(p::kStyle, model.style);
                pb.setF32(p::kIntensity, model.intensity);
                pb.setF32(p::kLocalToneStrength, model.tone);
                pb.setF32(p::kLocalStructureStrength, model.structure);
                pb.setF32(p::kSkinStructureStrength, model.skin);
                // nvngx_dlssnr.dll ignores SkinStructureStrength (and skin/mask weight
                // axes) unless DLSSNR.UseAutoMask is enabled. Engage auto-mask
                // automatically whenever skin control is active or skin/mask axes are tuned.
                bool labNeedsMask = false;
                if (nrModelLabInstalled_) {
                    const auto labM = engine::nrLabModel(desc_.nrRuntime, layer->model);
                    if (labM) {
                        for (const auto& entry : desc_.nrModelLab.active(*labM)) {
                            if (entry.id == 156 || entry.id == 157 || entry.id == 448 || entry.id == 449) {
                                labNeedsMask = true;
                                break;
                            }
                        }
                    }
                }
                const int32_t effectiveAutoMask = (model.autoMask != 0 || model.skin >= 0.0f || labNeedsMask) ? 1 : 0;
                pb.setI32(p::kUseAutoMask, effectiveAutoMask);
                pb.setI32(p::kUICorrection, model.uiCorrection);
                if (desc_.nrParameterProbe) desc_.nrParameterProbe(layer->parameters(), layer->proxy(), layer->neural(), nrW, nrH);
                static bool injectedFailureConsumed = false;
                static const bool testRejectStyle2 = GetEnvironmentVariableW(L"VEYRA_TEST_REJECT_NR_STYLE2", nullptr, 0) != 0;
                static const bool testNrRuntimeFailure = GetEnvironmentVariableW(L"VEYRA_TEST_NR_RUNTIME_FAILURE", nullptr, 0) != 0;
                if (!injectedFailureConsumed && model.style == 2 && testRejectStyle2) {
                    injectedFailureConsumed = true;
                    veyra::log::error("settings-test", "injected NR execution rejection before NGX; rollback exercise, not a hardware failure");
                    return false;
                }
                if (testNrRuntimeFailure) {
                    failedBackend_ = engine::FailedBackend::Nr;
                    veyra::log::error("backend-recovery-test", "test-only NR runtime rejection before Evaluate; exercises partially recorded command cleanup, not a hardware failure");
                    return false;
                }
                gpuTimer_.mark(nlist, GpuStage::Nr);
                // Node span: this layer's evaluate + parity decode on its own
                // list. The small encode/composite passes stay in stage spans.
                gpuTimer_.mark(nlist, diagnostics::nrLayerStage(unsigned(layerIndex)));
                uint64_t er = 0; uint32_t es = 0;
                cpuTrace.mark("nrParameters");
                if(previewCheckpoint&&!reset)previewCheckpoint();
                if (!nrAdapter_->snippetEvaluateFeature(nlist, layer->handle(), layer->parameters(), er, es) ||
                    er != static_cast<uint64_t>(NVSDK_NGX_Result_Success)) {
                    diagnostic.stage = "NR Evaluate"; diagnostic.ngx = er; diagnostic.seh = es;
                    Logger::diagnosticContext(diagnostic);
                    veyra::log::error("graph", std::format("NR layer {} evaluate failed 0x{:X} seh={}", layerIndex + 1, er, es));
                    failedBackend_ = engine::FailedBackend::Nr;
                    nrModelLabFailed_ = nrModelLabInstalled_ != 0;
                    return false;
                }
                if (nrModelLabModels_ != nrModelLabInstalled_) {
                    const auto labModel = engine::nrLabModel(desc_.nrRuntime, layer->model);
                    const uint8_t modelBit = labModel ? engine::NrModelLabSettings::modelBit(*labModel) : 0;
                    if ((nrModelLabInstalled_ & modelBit) && !(nrModelLabModels_ & modelBit)) {
                        const auto reads = nrAdapter_->weightOverrideReads(static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(*labModel));
                        if (reads == 0) {
                            nrModelLabFailed_ = true;
                            failedBackend_ = engine::FailedBackend::Nr;
                            veyra::log::error("nr-model-lab", "NR evaluated without reading the requested model weights");
                            return false;
                        }
                        nrModelLabModels_ |= modelBit;
                        veyra::log::info("nr-model-lab", std::format("model={} revision={} axes={} resourceReads={}",
                            int(*labModel), desc_.settingsRevision, desc_.nrModelLab.active(*labModel).size(), reads));
                    }
                }
                cpuTrace.mark("nrEvaluate");
                if(previewCheckpoint&&!reset)previewCheckpoint();
                gpuTimer_.mark(nlist, GpuStage::Nr, true);
                ++metrics_.nrEvaluateCount;
                if (haveFlow) ++metrics_.nrMotionFrames;
                tracker_.queueTransition(nlist, layer->neural(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

                // 4c. Parity decode to the layer's own linear output.
                tracker_.queueTransition(nlist, layer->finalRgba(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                tracker_.flushBarriers(nlist);
                const float constants[8] = {1.0f, 1.0f, 1.0f, desc_.hdrWorking() ? 1.0f : 0.0f,
                    uintBits(nrW), uintBits(nrH), 0.0f, uintBits(layer->model.hdrHighlightProtection ? 0u : 1u)};
                {
                    const UINT layers = UINT(std::max<size_t>(1, nrInstances_.size()));
                    decPass_.bind(nlist, constants, gpuHandleOf(decPass_, 3u * UINT(layerIndex)).ptr,
                                  gpuHandleOf(decPass_, 3u * layers + UINT(layerIndex)).ptr);
                }
                nlist->Dispatch((nrW + 15) / 16, (nrH + 15) / 16, 1);
                tracker_.transition(nlist, layer->finalRgba(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                gpuTimer_.mark(nlist, diagnostics::nrLayerStage(unsigned(layerIndex)), true);
                layer->historyValid = true;
                layer->inputRevision = 1;
            }
            if (layerIndex + 1 < nrInstances_.size()) compositeNrLayer(layerIndex);
            if(desc_.splitNrAcrossSr()&&desc_.stageMark)desc_.stageMark("nr-layer");
        }
        if(std::any_of(interNrPasses_.begin(),interNrPasses_.end(),[](const auto& passes){return !passes.empty();}))interNrColorExecutionLogged_=true;
    }
    if (desc_.stageMark) desc_.stageMark("nr");
    cpuTrace.mark("nr");
    if(previewCheckpoint&&!reset)previewCheckpoint();

    // 5. Final residual composite. Intermediate layers were composed before
    // their consumers above. When no post-NR linear consumers exist, fuse the
    // final residual composite directly with sRGB/PQ encode + dither into
    // videoFrame_[parity] (Wave 9D-F2, saves ~132 MB/frame 4K FP16 traffic + 1 dispatch).
    const bool fuseFinalNrOutput =
        nrEnabled_ && nrCreated() && !nrReuseFrame && !nrInstances_.empty() &&
        nrInstances_.back()->enabled &&
        (desc_.nrResidualStack(nrInstances_.size() - 1) != nullptr ||
         nrInstances_.back()->handle() != nullptr ||
         (nrInstances_.back()->amd && nrInstances_.back()->amd->ready())) &&
        desc_.finalNrAfterSr() && !nrInstances_.back()->stabilised &&
        tailPasses_.empty() && !videoHdrBackend_ && !nrHoldPass_ && !nrReusePass_ &&
        !(nrInstances_.size() > 1 && desc_.protection.enabled && !preSrProtectionRgba_ && !interNrProtectionRgba_) &&
        nrInstances_.back()->fullWidth() == workW_ && nrInstances_.back()->fullHeight() == workH_;
    if(nrEnabled_&&nrCreated()){
        gpuTimer_.mark(list,GpuStage::Residual);
        // A reused frame writes the chain output itself: its own source plus
        // the previous frame's NR change carried along the flow.
        if(nrReuseFrame){
            // A zero-length NR sample per layer: the stage means then show the
            // NR time per source frame (what reuse saves), while the P95 keeps
            // the cost of one inference.
            for(size_t i=0;i<nrInstances_.size();++i){
                gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(i)));
                gpuTimer_.mark(list,diagnostics::nrLayerStage(unsigned(i)),true);
            }
            gpuTimer_.mark(list,GpuStage::Nr);gpuTimer_.mark(list,GpuStage::Nr,true);
            nrReusePass_->reuse(list,tracker_,desc_.protection);++metrics_.nrReuseFrames;
        }
        if(!nrReuseFrame&&!nrInstances_.empty())compositeNrLayer(nrInstances_.size()-1,fuseFinalNrOutput);
        if(!nrReuseFrame&&!fuseFinalNrOutput&&nrInstances_.size()>1){
            auto* final=nrInstances_.back()->fullTarget();
            if(desc_.protection.enabled&&!preSrProtectionRgba_&&!interNrProtectionRgba_){
                auto* original=nrBaseInput();
                tracker_.transition(list,original,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                tracker_.transition(list,final,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                tracker_.transition(list,residualRgba_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                // Each layer already applies its own SDR/HDR residual policy.
                // This final exclusion mask must preserve the stack's signed
                // temporal output, including pixels outside protected regions.
                float c[engine::kNrResidualConstantCount]={1,1,1,1,1,1,desc_.protection.featherPixels,1.f};
                for(size_t i=0;i<4;++i){const auto q=engine::protectionConstants(desc_.protection.regions[i]);c[8+i*4]=q[0];c[9+i*4]=q[1];c[10+i*4]=q[2];c[11+i*4]=q[3];}
                stackProtectionPass_.bind(list,c,gpuHandleOf(stackProtectionPass_,0).ptr,gpuHandleOf(stackProtectionPass_,3).ptr);
                list->Dispatch(((desc_.nrBeforeSr?srcW_:workW_)+15)/16,((desc_.nrBeforeSr?srcH_:workH_)+15)/16,1);
                tracker_.uavBarrier(list,residualRgba_.Get());
            }else if(final!=residualRgba_.Get()){
                // Byte-exact unprotected output, avoiding residual subtraction
                // roundoff and keeping the additional cost explicit.
                tracker_.transition(list,final,D3D12_RESOURCE_STATE_COPY_SOURCE);
                tracker_.transition(list,residualRgba_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyResource(residualRgba_.Get(),final);
                tracker_.transition(list,final,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            }
            tracker_.transition(list,residualRgba_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        // Keep an inferred frame's chain output and input, before the
        // stabiliser changes the output, while a following frame may reuse it.
        if(nrReusePass_){
            const bool keep=!nrReuseFrame&&nrReuseActive()&&nrReuseScheduler_.reuseMayFollow();
            if(keep)nrReusePass_->store(list,tracker_);
            nrReuseKeyValid_=keep;
            if(!nrReuseFrame)nrReuseInferredPts_=ptsMs;
        }
        // The stabiliser below closes this span: a second Residual pair would
        // overwrite the composite's timestamps and drop its time from the load.
        if(!nrHoldPass_)gpuTimer_.mark(list,GpuStage::Residual,true);
    }

    // 5b. Output stabiliser (anti-flicker, default off). Runs after the last NR
    // layer and the residual composite, before SR/FG, so it can only smooth what
    // NR emitted -- never a generated frame. The pass writes its own target and
    // the result is copied back into residualRgba_, which deliberately leaves
    // every downstream binding (SR, FG, tail colour, diagnostics) untouched.
    if(nrHoldPass_){
        if(!(nrEnabled_&&nrCreated()))gpuTimer_.mark(list,GpuStage::Residual);
        nrHoldPass_->run(list,tracker_,reset,desc_.nrHoldStrength,desc_.nrHoldTolerance);
        if(nrHoldPass_->active()&&nrHoldPass_->result()!=residualRgba_.Get()){
            auto* stabilised=nrHoldPass_->result();
            tracker_.transition(list,stabilised,D3D12_RESOURCE_STATE_COPY_SOURCE);
            tracker_.transition(list,residualRgba_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(residualRgba_.Get(),stabilised);
            tracker_.transition(list,residualRgba_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        gpuTimer_.mark(list,GpuStage::Residual,true);
    }

    if(!desc_.splitNrAcrossSr()&&!runBoundaryColor(true))return false;
    if(desc_.nrBeforeSr&&!desc_.splitNrAcrossSr()&&!runSr())return false;
    if(!tailPasses_.empty()){
        if(!dispatchSlotPasses(list,tailPasses_,slot,"tail",!tailColorExecutionLogged_,reset))return false;
        if(desc_.stageMark)desc_.stageMark("tail-color");
        tailColorExecutionLogged_=true;
        cpuTrace.mark("tailColor");
    }
    if(videoHdrBackend_){
        gpuTimer_.mark(list,GpuStage::VideoHdr);
        tracker_.transition(list,videoHdrInput_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float encode[8]={uintBits(workW_),uintBits(workH_),uintBits(workW_),uintBits(workH_),1,0,0,0};
        blitPass_.bind(list,encode,gpuHandleOf(blitPass_,2).ptr,gpuHandleOf(blitPass_,19).ptr);
        list->Dispatch((workW_+15)/16,(workH_+15)/16,1);
        tracker_.queueTransition(list,videoHdrInput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(list,videoHdrOutput_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker_.flushBarriers(list);
        if(!videoHdrBackend_->evaluate(list,videoHdrInput_.Get(),videoHdrOutput_.Get(),desc_.videoHdr)){
            failedBackend_=engine::FailedBackend::VideoHdr;return false;
        }
        tracker_.transition(list,videoHdrOutput_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        gpuTimer_.mark(list,GpuStage::VideoHdr,true);
    }
    // 5. Working frame -> SDR RGBA8 / HDR10 videoFrame[parity] (skipped when fused into final NR composite).
    if(!fuseFinalNrOutput){
        const UINT srcSlot = videoHdrBackend_?20:2;
        const UINT uavSlot = 3 + parity;
        tracker_.queueTransition(list, tailColorOutput_?tailColorOutput_:(nrEnabled_ && nrCreated() && desc_.finalNrAfterSr()) ? residualRgba_.Get() : (preNrColorOutput_?preNrColorOutput_:workRgba_.Get()),
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(list, videoFrame_[parity].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker_.flushBarriers(list);
        const float constants[8] = {
            uintBits(workW_), uintBits(workH_),
            uintBits(workW_), uintBits(workH_), hdr10Output()?2.0f:desc_.hdrOutput?0.0f:1.0f, outputDitherStep(), 0, 0 };
        blitPass_.bind(list, constants, gpuHandleOf(blitPass_, srcSlot).ptr, gpuHandleOf(blitPass_, uavSlot).ptr);
        list->Dispatch((workW_ + 15) / 16, (workH_ + 15) / 16, 1);
        tracker_.transition(list, videoFrame_[parity].Get(), D3D12_RESOURCE_STATE_COMMON);

    }
    // Detect on the original picture. Neural rendering can change a stationary glyph from one frame to the next.
    if(hudDetectionSource_[parity]){
        tracker_.queueTransition(list,sourceReferences_[parity].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker_.queueTransition(list,hudDetectionSource_[parity].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker_.flushBarriers(list);
        const bool roiOnly=!hudLock_&&!subtitleHold_&&hudProtect_!=nullptr;
        const uint32_t ox=roiOnly?hudProtect_->bounds().left:0u;
        const uint32_t oy=roiOnly?hudProtect_->bounds().top:0u;
        const uint32_t rw=roiOnly?(hudProtect_->bounds().right-hudProtect_->bounds().left):workW_;
        const uint32_t rh=roiOnly?(hudProtect_->bounds().bottom-hudProtect_->bounds().top):workH_;
        const float constants[8]={uintBits(srcW_),uintBits(srcH_),uintBits(workW_),uintBits(workH_),
            hdr10Output()?2.f:desc_.hdrOutput?0.f:1.f,0,uintBits(ox),uintBits(oy)};
        blitPass_.bind(list,constants,gpuHandleOf(blitPass_,27+parity).ptr,gpuHandleOf(blitPass_,29+parity).ptr);
        list->Dispatch((rw+15)/16,(rh+15)/16,1);
        tracker_.queueTransition(list,hudDetectionSource_[parity].Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.queueTransition(list,sourceReferences_[parity].Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker_.flushBarriers(list);
    }
    auto* fgMotion=desc_.fgMotionProbe?desc_.fgMotionProbe:
        haveFlow&&effectiveFgUsesFlow()?(amdPlaneMotionActive()?amdPyr_->motion():flowRefine_?fgBaseFlow_.Get():hasBaseFlow_?baseFlow_.Get():nrZeroMotion_.Get()):nrZeroMotion_.Get();
    if(hudProtect_){
        const bool useFgFlow=haveFlow&&effectiveFgUsesFlow()&&!desc_.fgMotionProbe;
        hudProtect_->prepare(list,tracker_,gpuTimer_,parity,reset||!prevValid_,useFgFlow,ring_->fence());
        if(!reset&&prevValid_&&useFgFlow)
            fgMotion=hudProtect_->fixMotion(list,tracker_,gpuTimer_,parity,fgMotion);
    }
    if(hudLock_&&!hudLock_->update(list,tracker_,parity,reset||!prevValid_))veyra::log::warn("hud-lock","update skipped");
    if(subtitleHold_)subtitleHold_->update(list,tracker_,parity,reset||!prevValid_);
    if(borderGuard_ && borderGuard_->usesOwnFastFlow()){
        gpuTimer_.mark(list,GpuStage::Flow);
        borderGuard_->recordFastFlow(list,tracker_,parity,reset||!prevValid_);
        gpuTimer_.mark(list,GpuStage::Flow,true);
    }
    auto* fgFrame=fgInput(parity);
    if(presentSinkFg()){
        // Both the graph and present providers consume current->previous pixels.
        auto* input=reset?nrZeroMotion_.Get():fgMotion;
        tracker_.transition(list,input,D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker_.transition(list,presentMotion_[parity].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(presentMotion_[parity].Get(),input);
        tracker_.transition(list,input,D3D12_RESOURCE_STATE_COMMON);
        tracker_.transition(list,presentMotion_[parity].Get(),D3D12_RESOURCE_STATE_COMMON);
        if(haveFlow&&!reset&&amdObjectMask_[parity]){
            // The graph can prepare another frame before XeSS tags this slot.
            // Publish each frame's own mask/confidence with its motion lease.
            auto copyObjectInput=[&](ID3D12Resource* source,ID3D12Resource* destination){
                tracker_.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
                tracker_.transition(list,destination,D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyResource(destination,source);
                tracker_.transition(list,source,D3D12_RESOURCE_STATE_COMMON);
                tracker_.transition(list,destination,D3D12_RESOURCE_STATE_COMMON);
            };
            copyObjectInput(amdPyr_->objectMask(),amdObjectMask_[parity].Get());
            copyObjectInput(amdPyr_->objectConfidence(),amdObjectConfidence_[parity].Get());
        }
        // Zero guidance still has valid source history. Marking it invalid
        // would reset XeSS on every frame and suppress interpolation.
        presentMotionValid_[parity]=(effectiveFgUsesFlow()&&!desc_.fgMotionProbe?haveFlow:prevValid_)&&!reset;
        motionPreviousSource_[parity]=previousSource_;
    }
    previousSource_=sourceFrameId;
    const bool fgBackendAvailable=fgEnabled_&&fgCreated();
    const unsigned fgMultiplier=previewMultiplier&&fgBackendAvailable?std::clamp(previewMultiplier,2u,desc_.fgMultiplier):desc_.fgMultiplier;
    out.fgCandidates=fgBackendAvailable?fgMultiplier-1:0;
    bool resetFg=reset||!prevValid_||fgHistorySkipped_;
    const bool historyValid=!resetFg;
    // VEYRA_TEST_VFG_SKIP_RESETS_HISTORY=1 restores the pre-2026-10-10 rule
    // (a VFG pair skipped for budget resets history) for same-EXE A/B runs.
    static const bool vfgSkipResetsHistory=GetEnvironmentVariableW(L"VEYRA_TEST_VFG_SKIP_RESETS_HISTORY",nullptr,0)>0;
    auto decision=fgBackendAvailable?(admitFg?admitFg(out.batch,resetFg):FgDecision::Evaluate):FgDecision::Skip;
    // For VFG a budget seed is a hidden reset Run whose only purpose is to keep
    // history; recording B below keeps it without any Run.
    if((vfgBackend_||amdVfgBackend_)&&decision==FgDecision::Seed&&historyValid&&!vfgSkipResetsHistory)decision=FgDecision::Skip;
    const bool runFg=decision!=FgDecision::Skip;
    // An overloaded preview pair may afford one reset evaluation now. Seed
    // on this real input so the following pair does not lose another group.
    const bool reseedRejected=decision==FgDecision::Seed;
    out.fgBudgetSeed=reseedRejected;
    if(reseedRejected)resetFg=true;
    // Reduced groups only make sense with valid history; on a reset the
    // seed path already runs a single evaluation.
    const bool reduced=(decision==FgDecision::Reduced||decision==FgDecision::ReducedFast)&&!resetFg;
    out.fgReduced=reduced;
    out.fgFast=vfgBackend_&&!resetFg&&(decision==FgDecision::Fast||decision==FgDecision::FastForBudget||decision==FgDecision::ReducedFast);
    out.fgMixedFallback=vfgBackend_&&!resetFg&&(decision==FgDecision::MixedForBudget);
    out.fgFastForBudget=(out.fgFast&&(decision==FgDecision::FastForBudget||decision==FgDecision::ReducedFast))||out.fgMixedFallback;
    // A reset has no usable A/B pair. Seed one complete 2X evaluation group;
    // all later subframes would repeat reset work and cannot be presented.
    const uint32_t fgCalls=(resetFg||reduced)?1:fgMultiplier-1;
    const unsigned outputMultiplier=reduced?2u:fgMultiplier;
    if(runFg&&resetFg){
        if(reseedRejected)out.fgSkippedBeforeEval=out.fgCandidates-fgCalls;
        else out.fgSkippedForReset=out.fgCandidates-fgCalls;
    }
    if(reduced)out.fgSkippedBeforeEval=out.fgCandidates-fgCalls;
    out.fgRecovery=runFg&&(fgHistorySkipped_||reseedRejected);
    // VFG history is our explicit A/B input pair, not provider state. A skipped
    // pair — including a skipped SceneCut / reset pair (!historyValid) — still
    // records B (CaptureMode::ResetPair when resetFg, HistoryOnly otherwise) so
    // the next pair interpolates from a valid A without latching fgHistorySkipped_ (#481).
    const bool vfgRecordOnly=vfgBackend_&&fgBackendAvailable&&!runFg&&!vfgSkipResetsHistory;
    // AMD VFG DirectML keeps its own explicit A/B input textures too.
    const bool amdVfgRecordOnly=amdVfgBackend_&&fgBackendAvailable&&!runFg&&!vfgSkipResetsHistory;
    // RIFE keeps its own A/B planes too: every real frame is converted, so a
    // pair skipped for budget never leaves an older frame as A.
    const bool rifeRecordOnly=rife_&&fgBackendAvailable&&!runFg;
    if(fgBackendAvailable&&!runFg){out.fgSkippedBeforeEval=out.fgCandidates;fgHistorySkipped_=!vfgRecordOnly&&!amdVfgRecordOnly&&!rifeRecordOnly;}
    // Whether the FG lists below close this frame's GPU timing; otherwise the
    // main list resolves it and reports its fence.
    bool fgClosesTiming=runFg;
    if((runFg||vfgRecordOnly)&&vfgBackend_){
        // First timestamp precedes the producer signal/CUDA dependency wait;
        // the matching end follows the consumer copy. The direct-queue span
        // therefore includes actual cross-queue work, not CPU wall time.
        if(runFg){gpuTimer_.mark(list,GpuStage::FgBatch);gpuTimer_.mark(list,GpuStage::Fg1);}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COPY_SOURCE);
        using CaptureMode=VfgBackend::CaptureMode;
        const auto mode=resetFg?CaptureMode::ResetPair:
            vfgRecordOnly?CaptureMode::HistoryOnly:CaptureMode::ComparePair;
        if(!vfgBackend_->capture(list,fgFrame,parity,mode)){failedBackend_=engine::FailedBackend::Fg;return false;}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COMMON);
    }
    if((runFg||amdVfgRecordOnly)&&amdVfgBackend_){
        // AMD-only DirectML + HLSL VFG on this same D3D12 queue: zero CPU wait.
        if(runFg){gpuTimer_.mark(list,GpuStage::FgBatch);gpuTimer_.mark(list,GpuStage::Fg1);}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COPY_SOURCE);
        using CaptureMode=VfgAmdDmlBackend::CaptureMode;
        const auto mode=resetFg?CaptureMode::ResetPair:
            amdVfgRecordOnly?CaptureMode::HistoryOnly:CaptureMode::ComparePair;
        if(!amdVfgBackend_->capture(list,fgFrame,parity,mode)){failedBackend_=engine::FailedBackend::Fg;return false;}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COMMON);
        if(runFg&&!amdVfgBackend_->hasPair()){gpuTimer_.mark(list,GpuStage::Fg1,true);gpuTimer_.mark(list,GpuStage::FgBatch,true);fgClosesTiming=false;}
    }
    if(runFg&&amfFrc_){
        // As for VFG, the span from here to the copy back brackets AMF's own queue work.
        gpuTimer_.mark(list,GpuStage::FgBatch);gpuTimer_.mark(list,GpuStage::Fg1);
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COPY_SOURCE);
        if(!amfFrc_->capture(list,fgFrame)){failedBackend_=engine::FailedBackend::Fg;return false;}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COMMON);
    }
    if((runFg||rifeRecordOnly)&&rife_){
        // Both spans include capture and the fixed preparation. DirectML
        // runs between the producer and unpack lists on this same queue.
        if(runFg){gpuTimer_.mark(list,GpuStage::FgBatch);gpuTimer_.mark(list,GpuStage::Fg1);}
        if(resetFg)rife_->reset();
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COPY_SOURCE);
        if(!rife_->capture(list,fgFrame)){failedBackend_=engine::FailedBackend::Fg;return false;}
        tracker_.transition(list,fgFrame,D3D12_RESOURCE_STATE_COMMON);
        if(runFg&&!rife_->hasPair()){gpuTimer_.mark(list,GpuStage::Fg1,true);gpuTimer_.mark(list,GpuStage::FgBatch,true);fgClosesTiming=false;}
    }
    // VFG async CUDA overlap + copy-before-next-subframe pipelining (L3-M2):
    //  1) Enqueue sub=1 right after capture() submits so deferred BorderGuard /
    //     HudLock / real-frame Exclusion overlap CUDA sub=1 on D3D12;
    //  2) Inside the subframe loop, waitCompletion(sub) -> record & submit
    //     copyOutput(sub) + overlays BEFORE enqueueGenerate(sub+1) so sub's
    //     ready fence signals and scans out without contending with sub+1's
    //     CUDA kernels or overlapping D3D12/CUDA transitions on shared inputs.
    std::array<uint64_t, FrameBatch::Capacity> vfgSubTokens{};
    bool vfgPreEnqueued=false;
    // G6 (deep-perf 2026-11-30): when the border-guard-only flow finish is the only
    // reason for a list after the Run is enqueued, that list ran inside the Run's
    // time slices (D3D12 and CUDA share the 3D engine) and made FgBatch longer. Its
    // result is only read by composeBorderGuard in the first consumer list, so the
    // queue wait + finish now head that list. VEYRA_TEST_BORDER_NVOF_IN_RUN=1 keeps
    // the old placement.
    static const bool borderNvofInRun=GetEnvironmentVariableW(L"VEYRA_TEST_BORDER_NVOF_IN_RUN",nullptr,0)!=0;
    const bool otherPostOverlap=fgAntiFlicker_||desc_.writesProtectedOutput()||exclusionUi_[parity]!=nullptr;
    const bool borderFlowAfterRun=deferVfgBorderFlow&&!borderNvofInRun&&pendingBorderGuardNvof&&!otherPostOverlap&&runFg&&vfgBackend_&&fgCalls>=1;
    const bool amdVfgBorderFlowAfterRun=deferVfgBorderFlow&&!borderNvofInRun&&pendingBorderGuardNvof&&runFg&&amdVfgBackend_&&amdVfgBackend_->hasPair()&&!resetFg&&fgCalls>=1;
    const bool vfgPostOverlap=(pendingBorderGuardNvof&&!borderFlowAfterRun)||otherPostOverlap;
    const bool vfgOverlap=runFg&&vfgBackend_&&fgCalls>=1&&(vfgPostOverlap||borderFlowAfterRun||fgCalls>=2);
    if(vfgOverlap){
        if(!submitGraph(slot))return false;
        if(hudProtect_)hudProtect_->submitted(ring_->lastSignaledValue());
        if(!vfgBackend_->enqueueGenerate(parity,1u,resetFg?2u:outputMultiplier,resetFg,out.fgFast,vfgSubTokens[0],out.fgMixedFallback)){
            failedBackend_=engine::FailedBackend::Fg;return false;
        }
        if(vfgPostOverlap){
            if(pendingBorderGuardNvof){
                const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),pendingBorderGuardNvofValue);
                if(FAILED(hr)){veyra::log::error("graph",std::format("deferred NVOF output queue wait value={} hr=0x{:X}",pendingBorderGuardNvofValue,unsigned(hr)));return false;}
            }
            list=ring_->acquireNext(slot,st);if(!list)return false;
            if(pendingBorderGuardNvof){finishBorderGuardNvof(list);pendingBorderGuardNvof=false;}
            if(fgAntiFlicker_)fgAntiFlicker_->recordReal(list,tracker_,parity,!prevValid_||reset);
            composeExclusion(list,parity,parity,exclusionUi_[parity]!=nullptr,!reset&&prevValid_);
            if(!submitGraph(slot))return false;
        }
        out.videoFenceValue=ring_->lastSignaledValue();
        out.videoFenceObject=ring_->fence();
        vfgPreEnqueued=true;
    }else{
        if(pendingBorderGuardNvof&&!amdVfgBorderFlowAfterRun){
            // Non-VFG or skipped-FG pair: drain deferred NVOF so borderFlow history stays fresh.
            if(!submitGraph(slot))return false;
            const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),pendingBorderGuardNvofValue);
            if(FAILED(hr)){veyra::log::error("graph",std::format("deferred NVOF output queue wait value={} hr=0x{:X}",pendingBorderGuardNvofValue,unsigned(hr)));return false;}
            list=ring_->acquireNext(slot,st);if(!list)return false;
            finishBorderGuardNvof(list);
            pendingBorderGuardNvof=false;
        }
        if(fgAntiFlicker_)fgAntiFlicker_->recordReal(list,tracker_,parity,!prevValid_||reset);
        composeExclusion(list,parity,parity,exclusionUi_[parity]!=nullptr,!reset&&prevValid_);
        if(!fgClosesTiming)gpuTimer_.resolve(list);
        if (!submitGraph(slot)) return false;
        if(hudProtect_)hudProtect_->submitted(ring_->lastSignaledValue());
        if(!fgClosesTiming)gpuTimer_.submitted(ring_->lastSignaledValue());
        out.videoFenceValue = ring_->lastSignaledValue();
        out.videoFenceObject = ring_->fence();
    }

    // FG reads enhanced SDR color, not the pre-NR guidance input.
    if (runFg && fgCreated()) {
      for(uint32_t sub=1;sub<=fgCalls;++sub){
        const uint32_t generatedSlot=parity+(sub-1)*2;
        const bool useNewerHud=!resetFg&&sub*2>outputMultiplier;
        if(amfFrc_){
            // GPU producer -> AMF FRC on its own queue -> GPU consumer, ordered by
            // AMF's texture fences (queue waits, no CPU wait). One frame per pair.
            if(!amfFrc_->generate(int64_t(std::llround(ptsMs*10000.0)),resetFg)){failedBackend_=engine::FailedBackend::Fg;return false;}
            auto* flist=ring_->acquireNext(slot,st);if(!flist)return false;
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            const bool copied=amfFrc_->copyOutput(flist,genFrame_[generatedSlot].Get());
            if(!copied&&!resetFg){veyra::log::error("amf-frc","AMF returned no interpolated frame for this pair");failedBackend_=engine::FailedBackend::Fg;return false;}
            if(!resetFg&&copied){
                composeBorderGuard(flist,generatedSlot,parity,sub,outputMultiplier);
                composeFgAntiFlicker(flist,generatedSlot,parity,sub,outputMultiplier);
            }
            composeHudLock(flist,generatedSlot,resetFg?parity:1-parity,useNewerHud,float(sub)/float(outputMultiplier));
            if(!resetFg)composeHudProtect(flist,generatedSlot,parity,sub,outputMultiplier);
            composeExclusion(flist,generatedSlot+2,resetFg?parity:1-parity,false,true,useNewerHud);
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
            gpuTimer_.mark(flist,GpuStage::Fg1,true);gpuTimer_.mark(flist,GpuStage::FgBatch,true);gpuTimer_.resolve(flist);
            if(!submitGraph(slot))return false;
            if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
            amfFrc_->submitted();
            gpuTimer_.submitted(ring_->lastSignaledValue());
            if(previewCheckpoint&&!reset)previewCheckpoint();
            ++out.fgEvaluated;out.hasGenerated=!resetFg&&copied&&!amfFrc_->warmingUp();out.genSlot=parity;
            out.genFenceValue=ring_->lastSignaledValue();out.genFenceObject=ring_->fence();out.generatedPtsMs=(prevPtsMs_+ptsMs)*0.5;
            if(out.hasGenerated){
                ++metrics_.fgSubmittedCandidates;
                BatchFrame f;f.identity=out.batch.identity;f.kind=FrameKind::Generated;f.validity=GenerationValidity::Pending;f.subframe=sub;
                f.pts100ns=FrameBatch::interpolate(out.batch.a100ns,out.batch.b100ns,sub,outputMultiplier);
                f.lease=std::make_shared<FrameLease>();f.lease->texture=genFrame_[generatedSlot];f.lease->slot=generatedSlot;
                f.lease->readyFence=out.genFenceValue;f.lease->readyFenceObject=out.genFenceObject;generatedLeases_[generatedSlot]=f.lease;out.batch.append(std::move(f));
            }
            continue;
        }
        if(rife_){
            // GPU producer -> DirectML network -> GPU consumer, all on this queue
            // in submission order: no CPU wait, no cross-queue fence.
            if(!rife_->hasPair())break;   // first frame after a reset: nothing to interpolate yet
            if(!rife_->generate(sub,outputMultiplier)){failedBackend_=engine::FailedBackend::Fg;return false;}
            auto* flist=ring_->acquireNext(slot,st);if(!flist)return false;
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if(!rife_->copyOutput(flist,genFrame_[generatedSlot].Get(),sub,outputMultiplier)){failedBackend_=engine::FailedBackend::Fg;return false;}
            if(!resetFg){
                composeBorderGuard(flist,generatedSlot,parity,sub,outputMultiplier);
                composeFgAntiFlicker(flist,generatedSlot,parity,sub,outputMultiplier);
            }
            composeHudLock(flist,generatedSlot,1-parity,useNewerHud,float(sub)/float(outputMultiplier));
            if(!resetFg)composeHudProtect(flist,generatedSlot,parity,sub,outputMultiplier);
            composeExclusion(flist,generatedSlot+2,1-parity,false,true,useNewerHud);
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
            const bool last=sub==fgCalls;
            if(sub==1)gpuTimer_.mark(flist,GpuStage::Fg1,true);
            if(last){gpuTimer_.mark(flist,GpuStage::FgBatch,true);gpuTimer_.resolve(flist);}
            if(!submitGraph(slot))return false;
            if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
            if(last)gpuTimer_.submitted(ring_->lastSignaledValue());
            if(previewCheckpoint&&!reset)previewCheckpoint();
            ++out.fgEvaluated;out.hasGenerated=true;out.genSlot=parity;
            out.genFenceValue=ring_->lastSignaledValue();out.genFenceObject=ring_->fence();
            out.generatedPtsMs=prevPtsMs_+(ptsMs-prevPtsMs_)*double(sub)/double(outputMultiplier);
            ++metrics_.fgSubmittedCandidates;
            BatchFrame f;f.identity=out.batch.identity;f.kind=FrameKind::Generated;f.validity=GenerationValidity::Pending;f.subframe=sub;
            f.pts100ns=FrameBatch::interpolate(out.batch.a100ns,out.batch.b100ns,sub,outputMultiplier);
            f.lease=std::make_shared<FrameLease>();f.lease->texture=genFrame_[generatedSlot];f.lease->slot=generatedSlot;
            f.lease->readyFence=out.genFenceValue;f.lease->readyFenceObject=out.genFenceObject;generatedLeases_[generatedSlot]=f.lease;out.batch.append(std::move(f));
            continue;
        }
        if(amdVfgBackend_){
            // DirectML + HLSL VFG on this same D3D12 queue:
            // backbone runs once on sub==1 and is reused for sub==2..fgCalls; zero CPU wait.
            if(!amdVfgBackend_->hasPair()||resetFg)break;
            if(!amdVfgBackend_->generate(parity,sub,outputMultiplier,false,(!reset&&previewCheckpoint)?previewCheckpoint:std::function<void()>{})){failedBackend_=engine::FailedBackend::Fg;return false;}
            if(pendingBorderGuardNvof&&amdVfgBorderFlowAfterRun){
                // After DML VFG Run, ahead of the first consumer's composeBorderGuard (no pre-Run stall).
                const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),pendingBorderGuardNvofValue);
                if(FAILED(hr)){veyra::log::error("graph",std::format("deferred NVOF output queue wait value={} hr=0x{:X}",pendingBorderGuardNvofValue,unsigned(hr)));return false;}
            }
            auto* flist=ring_->acquireNext(slot,st);if(!flist)return false;
            if(pendingBorderGuardNvof&&amdVfgBorderFlowAfterRun){
                finishBorderGuardNvof(flist);pendingBorderGuardNvof=false;
                if(++metrics_.borderFlowAfterRunFrames==1)
                    veyra::log::info("border-flow","border-guard flow finish after the DML VFG Run (VEYRA_TEST_BORDER_NVOF_IN_RUN=1 restores the pre-Run wait)");
            }
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if(!amdVfgBackend_->copyOutput(flist,genFrame_[generatedSlot].Get(),parity,false)){failedBackend_=engine::FailedBackend::Fg;return false;}
            {
                auto* cutResults=amdVfgBackend_->shotChangeResults();
                composeBorderGuard(flist,generatedSlot,parity,sub,outputMultiplier,cutResults,UINT64(generatedSlot%2)*8u,nullptr);
                composeFgAntiFlicker(flist,generatedSlot,parity,sub,outputMultiplier,cutResults,UINT64(generatedSlot%2)*8u,nullptr);
            }
            composeHudLock(flist,generatedSlot,1-parity,useNewerHud,float(sub)/float(outputMultiplier));
            composeHudProtect(flist,generatedSlot,parity,sub,outputMultiplier);
            composeExclusion(flist,generatedSlot+2,1-parity,false,true,useNewerHud);
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
            const auto timingStage=GpuStage(unsigned(GpuStage::Fg1)+sub-1);gpuTimer_.mark(flist,timingStage,true);
            if(sub<fgCalls)gpuTimer_.mark(flist,GpuStage(unsigned(GpuStage::Fg1)+sub));
            else{gpuTimer_.mark(flist,GpuStage::FgBatch,true);gpuTimer_.resolve(flist);}
            if(!submitGraph(slot))return false;
            if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
            if(sub==fgCalls)gpuTimer_.submitted(ring_->lastSignaledValue());
            if(previewCheckpoint&&!reset)previewCheckpoint();
            ++out.fgEvaluated;out.hasGenerated=true;out.genSlot=parity;
            out.genFenceValue=ring_->lastSignaledValue();out.genFenceObject=ring_->fence();
            out.generatedPtsMs=prevPtsMs_+(ptsMs-prevPtsMs_)*double(sub)/double(outputMultiplier);
            ++metrics_.fgSubmittedCandidates;
            BatchFrame f;f.identity=out.batch.identity;f.kind=FrameKind::Generated;f.validity=GenerationValidity::Pending;f.subframe=sub;
            f.pts100ns=FrameBatch::interpolate(out.batch.a100ns,out.batch.b100ns,sub,outputMultiplier);
            f.lease=std::make_shared<FrameLease>();f.lease->texture=genFrame_[generatedSlot];f.lease->slot=generatedSlot;
            f.lease->readyFence=out.genFenceValue;f.lease->readyFenceObject=out.genFenceObject;generatedLeases_[generatedSlot]=f.lease;out.batch.append(std::move(f));
            continue;
        }
        if(vfgBackend_){
            // GPU producer -> CUDA interpolation -> GPU consumer. No per-frame
            // CPU fence waits/readback; the bounded command ring owns reuse.
            if(vfgPreEnqueued){
                if(!vfgBackend_->waitCompletion(vfgSubTokens[sub-1])){failedBackend_=engine::FailedBackend::Fg;return false;}
            }else if(!vfgBackend_->generate(parity,sub,resetFg?2u:outputMultiplier,resetFg,out.fgFast,out.fgMixedFallback)){
                failedBackend_=engine::FailedBackend::Fg;return false;
            }
            if(pendingBorderGuardNvof&&borderFlowAfterRun){
                // G6: after the Run, ahead of the first consumer's composeBorderGuard.
                const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),pendingBorderGuardNvofValue);
                if(FAILED(hr)){veyra::log::error("graph",std::format("deferred NVOF output queue wait value={} hr=0x{:X}",pendingBorderGuardNvofValue,unsigned(hr)));return false;}
            }
            auto* flist=ring_->acquireNext(slot,st);if(!flist)return false;
            if(pendingBorderGuardNvof&&borderFlowAfterRun){
                finishBorderGuardNvof(flist);pendingBorderGuardNvof=false;
                if(++metrics_.borderFlowAfterRunFrames==1)
                    veyra::log::info("border-flow",std::format("border-guard flow finish after the VFG Run (VEYRA_TEST_BORDER_NVOF_IN_RUN=1 restores the in-Run list)"));
            }
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            if(!vfgBackend_->copyOutput(flist,genFrame_[generatedSlot].Get(),generatedSlot)){failedBackend_=engine::FailedBackend::Fg;return false;}
            if(!resetFg){
                auto* cutResults=vfgBackend_->shotChangeResults();
                composeBorderGuard(flist,generatedSlot,parity,sub,outputMultiplier,cutResults,UINT64(generatedSlot%2)*8u,nullptr);
                composeFgAntiFlicker(flist,generatedSlot,parity,sub,outputMultiplier,cutResults,UINT64(generatedSlot%2)*8u,nullptr);
            }
            composeHudLock(flist,generatedSlot,resetFg?parity:1-parity,useNewerHud,float(sub)/float(outputMultiplier));
            if(!resetFg)composeHudProtect(flist,generatedSlot,parity,sub,outputMultiplier);
            composeExclusion(flist,generatedSlot+2,resetFg?parity:1-parity,false,true,useNewerHud);
            tracker_.transition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
            const auto timingStage=GpuStage(unsigned(GpuStage::Fg1)+sub-1);gpuTimer_.mark(flist,timingStage,true);
            if(sub<fgCalls)gpuTimer_.mark(flist,GpuStage(unsigned(GpuStage::Fg1)+sub));
            else{gpuTimer_.mark(flist,GpuStage::FgBatch,true);gpuTimer_.resolve(flist);}
            if(!submitGraph(slot))return false;
            if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
            if(sub==fgCalls)gpuTimer_.submitted(ring_->lastSignaledValue());
            // Enqueue sub+1 AFTER sub's copyOutput + overlays submit so sub's
            // ready fence signals and scans out without contending with sub+1's
            // CUDA kernels or overlapping D3D12/CUDA transitions on shared inputs (L3-M2).
            if(vfgPreEnqueued&&sub<fgCalls){
                if(!vfgBackend_->enqueueGenerate(parity,sub+1u,resetFg?2u:outputMultiplier,resetFg,out.fgFast,vfgSubTokens[sub],out.fgMixedFallback)){
                    failedBackend_=engine::FailedBackend::Fg;return false;
                }
            }
            // VFG work is already submitted here; an older frame due now goes out.
            if(previewCheckpoint&&!reset)previewCheckpoint();
            ++out.fgEvaluated;out.hasGenerated=!resetFg;out.genSlot=parity;
            out.genFenceValue=ring_->lastSignaledValue();out.genFenceObject=ring_->fence();out.generatedPtsMs=(prevPtsMs_+ptsMs)*0.5;
            if(out.hasGenerated){
                ++metrics_.fgSubmittedCandidates;
                BatchFrame f;f.identity=out.batch.identity;f.kind=FrameKind::Generated;f.validity=GenerationValidity::Pending;f.subframe=sub;
                f.pts100ns=FrameBatch::interpolate(out.batch.a100ns,out.batch.b100ns,sub,outputMultiplier);
                f.lease=std::make_shared<FrameLease>();f.lease->texture=genFrame_[generatedSlot];f.lease->slot=generatedSlot;
                f.lease->readyFence=out.genFenceValue;f.lease->readyFenceObject=out.genFenceObject;generatedLeases_[generatedSlot]=f.lease;out.batch.append(std::move(f));
            }
            continue;
        }
        auto* flist=ring_->acquireNext(slot,st); if(!flist)return false;
        // 边缘神盾: the refined vectors, same current->previous work-pixel units as baseFlow_.
        auto* motion=fgMotion;
        if(!fsrFgBackend_){
            tracker_.queueTransition(flist,fgFrame,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            if(!desc_.fgMotionProbe)tracker_.queueTransition(flist,motion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(flist,depthTex_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            tracker_.queueTransition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            // One status resource for the whole input-frame pair, just like the
            // unchanged input parameters. Later MFG calls may retain its value.
            if(sub==1){
                tracker_.queueTransition(flist,fgDisable_[parity].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
                tracker_.flushBarriers(flist);
                flist->CopyBufferRegion(fgDisable_[parity].Get(),0,fgDisableInit_.Get(),0,4);
            }
            tracker_.queueTransition(flist,fgDisable_[parity].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            tracker_.flushBarriers(flist);
        }
        ngx::DlssFgBackend::EvalDesc fe{};
        fe.hdr=hdr10Output();fe.backbuffer=fgFrame; fe.depth=depthTex_.Get(); fe.mvecs=motion;
        fe.outputInterpolated=genFrame_[generatedSlot].Get(); fe.reset=resetFg;
        fe.outputDisableInterpolation=fgDisable_[parity].Get();
        fe.multiFrameCount=fgCalls;fe.multiFrameIndex=sub;
        fe.frameId=realFrameIndex_+1;
        // ANR consumes current->previous pixel motion directly. NVIDIA DLSSG
        // consumes normalized reverse motion. Verified against exact translated
        // image truth; keep this conversion at the consumer, not in shared flow.
        fe.mvecScaleX=(haveFlow||desc_.fgMotionProbe)&&desc_.frameGenerationBackend!=engine::FrameGenerationBackend::Anr?-1.0f/static_cast<float>(workW_):1.0f;
        fe.mvecScaleY=(haveFlow||desc_.fgMotionProbe)&&desc_.frameGenerationBackend!=engine::FrameGenerationBackend::Anr?-1.0f/static_cast<float>(workH_):1.0f;
        if(sub==1)gpuTimer_.mark(flist,GpuStage::FgBatch);
        const auto timingStage=static_cast<GpuStage>(unsigned(GpuStage::Fg1)+sub-1);gpuTimer_.mark(flist,timingStage);
        cpuTrace.mark("fgPrepare");
        if(previewCheckpoint&&!reset)previewCheckpoint();
        if(fsrFgBackend_){
            // The SDK restores all externally registered textures to COMMON.
            tracker_.queueTransition(flist,fgFrame,D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(flist,motion,D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(flist,depthTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
            tracker_.flushBarriers(flist);
            const float interval=prevValid_&&ptsMs>prevPtsMs_?float(ptsMs-prevPtsMs_):16.6667f;
            if(!fsrFgBackend_->generate(flist,fgFrame,motion,depthTex_.Get(),
                    genFrame_[generatedSlot].Get(),resetFg,interval)){
                failedBackend_=engine::FailedBackend::Fg;return false;
            }
        }else if(!fgBackend_->evaluate(flist,ngxParams_,fe,st)){failedBackend_=engine::FailedBackend::Fg;return false;}
        if((desc_.writesProtectedOutput()||hudProtect_||hudLock_||subtitleHold_||borderGuard_||fgAntiFlicker_)&&desc_.frameGenerationBackend==engine::FrameGenerationBackend::Anr){
            // ANR's Vulkan bridge fulfills the recorded evaluation when this
            // list is submitted. Post-generation composition in the same list
            // runs before that output exists and is then overwritten. Submit
            // the producer before recording its consumer; queue ordering owns
            // the dependency, with no CPU wait or additional source frame.
            if(!submitGraph(slot))return false;
            flist=ring_->acquireNext(slot,st);if(!flist)return false;
        }
        cpuTrace.mark("fgEvaluate");
        if(previewCheckpoint&&!reset)previewCheckpoint();
        ++out.fgEvaluated;
        gpuTimer_.mark(flist,timingStage,true);
        if(!fsrFgBackend_){
            tracker_.queueUavBarrier(flist,genFrame_[generatedSlot].Get());
            tracker_.queueTransition(flist,fgDisable_[parity].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            tracker_.flushBarriers(flist);
            flist->CopyBufferRegion(fgDisableReadback_[generatedSlot].Get(),0,fgDisable_[parity].Get(),0,4);
        }
        if(!resetFg){
            composeBorderGuard(flist,generatedSlot,parity,sub,outputMultiplier,nullptr,0,!fsrFgBackend_?fgDisable_[parity].Get():nullptr);
            composeFgAntiFlicker(flist,generatedSlot,parity,sub,outputMultiplier,nullptr,0,!fsrFgBackend_?fgDisable_[parity].Get():nullptr);
        }
        if(sub==fgCalls)gpuTimer_.mark(flist,GpuStage::FgBatch,true);
        composeHudLock(flist,generatedSlot,resetFg?parity:1-parity,useNewerHud,float(sub)/float(outputMultiplier));
        if(!resetFg)composeHudProtect(flist,generatedSlot,parity,sub,outputMultiplier);
        composeExclusion(flist,generatedSlot+2,resetFg?parity:1-parity,false,true,useNewerHud);
        tracker_.queueTransition(flist,genFrame_[generatedSlot].Get(),D3D12_RESOURCE_STATE_COMMON);
        if(sub==fgCalls){
            tracker_.queueTransition(flist,fgFrame,D3D12_RESOURCE_STATE_COMMON);
            tracker_.queueTransition(flist,depthTex_.Get(),D3D12_RESOURCE_STATE_COMMON);
            if(amdPyr_&&motion==amdPyr_->motion())
                tracker_.queueTransition(flist,motion,D3D12_RESOURCE_STATE_COMMON);
        }
        tracker_.flushBarriers(flist);
        if(sub==fgCalls)gpuTimer_.resolve(flist);
        if(!submitGraph(slot))return false;
        if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
        if(sub==fgCalls)gpuTimer_.submitted(ring_->lastSignaledValue());
        out.hasGenerated=!resetFg;
        out.genSlot=parity; out.genFenceValue=ring_->lastSignaledValue();
        out.genFenceObject=ring_->fence();
        out.generatedPtsMs=(prevPtsMs_+ptsMs)*0.5;
        if(out.hasGenerated){
            ++metrics_.fgSubmittedCandidates;
            BatchFrame f;f.identity=out.batch.identity;f.kind=FrameKind::Generated;f.validity=GenerationValidity::Pending;f.subframe=sub;
            f.pts100ns=FrameBatch::interpolate(out.batch.a100ns,out.batch.b100ns,sub,outputMultiplier);
            f.lease=std::make_shared<FrameLease>();f.lease->texture=genFrame_[generatedSlot];f.lease->slot=generatedSlot;f.lease->readyFence=out.genFenceValue;f.lease->readyFenceObject=out.genFenceObject;generatedLeases_[generatedSlot]=f.lease;out.batch.append(std::move(f));
        }
      }
    }
    if(pendingBorderGuardNvof){
        // G6 safety net: no consumer list took the deferred finish. Keep the border
        // flow history fresh, as the non-VFG path does.
        const HRESULT hr=ring_->queue()->Wait(nvofOutFence_.Get(),pendingBorderGuardNvofValue);
        if(FAILED(hr)){veyra::log::error("graph",std::format("deferred NVOF output queue wait value={} hr=0x{:X}",pendingBorderGuardNvofValue,unsigned(hr)));return false;}
        list=ring_->acquireNext(slot,st);if(!list)return false;
        finishBorderGuardNvof(list);pendingBorderGuardNvof=false;
        if(!submitGraph(slot))return false;
        if(borderGuard_)borderGuard_->submitted(ring_->lastSignaledValue());
    }
    failedBackend_=engine::FailedBackend::None;
    if(runFg)fgHistorySkipped_=false;
    // uploadFences_ covers the entire frame (including FG lists) for slot reuse
    // and for FG backends/overlays that transition videoFrame_[parity] inside
    // the FG loop (sweep A2, 2026-09-22). Pre-copied FG backends whose real
    // output texture is untouched after out.videoFenceValue publish that earlier
    // fence via realLeases_[parity] so real frames never stall behind generated
    // subframes on the independent presentation queue (L3-M2).
    uploadFences_[parity]=ring_->lastSignaledValue();
    // Fallback if no earlier submitGraph() ran (single-submit frame).
    if(activeGpuDirectFrame_){
        activeGpuDirectFrame_->gpuRead(context_.fence(),uploadFences_[parity]);
        activeGpuDirectFrame_=nullptr;
    }

    prevPtsMs_ = ptsMs;
    prevValid_ = true;
    ++realFrameIndex_;
    out.realFrameIndex = realFrameIndex_;
    out.videoSlot = parity;
    const bool preCopiedFgBackend=vfgBackend_||amdVfgBackend_||rife_||amfFrc_;
    const bool realOverlayTouchesVideo=desc_.writesProtectedOutput()||
        (borderGuard_&&!resetFg&&!hudProtect_&&!subtitleHold_&&!(hudLock_&&hudLock_->input(0)))||
        (!desc_.hudAllEffects&&hudLock_)||
        (hudProtect_&&!resetFg)||
        subtitleHold_;
    const uint64_t realReadyFence=(runFg&&fgCreated()&&(!preCopiedFgBackend||realOverlayTouchesVideo))
        ?uploadFences_[parity]:out.videoFenceValue;
    BatchFrame real;real.identity=out.batch.identity;real.pts100ns=out.batch.b100ns;real.lease=std::make_shared<FrameLease>();real.lease->texture=exclusionVideo_[parity]?exclusionVideo_[parity]:videoFrame_[parity];real.lease->sourceReference=sourceReferences_[parity];real.lease->baseReference=baseReferences_[parity];real.lease->slot=parity;real.lease->readyFence=realReadyFence;real.lease->readyFenceObject=out.videoFenceObject;real.lease->referencesValid=retainReferences&&sourceReferences_[parity]&&baseReferences_[parity];realLeases_[parity]=real.lease;out.batch.append(std::move(real));
    if(veyra::log::verboseFrameLogs())veyra::log::info("frame-batch",std::format("batch={} epoch={} revision={} source={} a={} b={} count={} realSlot={} realFence={} genSlot={} genFence={}",out.batch.batchId,epoch_,out.batch.identity.settingsRevision,out.batch.identity.sourceFrameId,out.batch.a100ns,out.batch.b100ns,out.batch.count,parity,out.videoFenceValue,out.genSlot,out.genFenceValue));
    if(pausedEligible&&lastAppliedSettings_){
        pausedNrCacheValid_=true;pausedNrFrame_=frame;pausedNrSourceId_=sourceFrameId;pausedNrPts_=ptsMs;
        pausedNrSettings_=lastAppliedSettings_;
    }
    return true;
}

ID3D12Fence* EnhanceGraph::presentationReadyFenceObject(unsigned slot,bool generated)const
{
    if(generated&&slot<kGeneratedPoolSlots){if(auto lease=generatedLeases_[slot].lock())return lease->readyFenceObject.Get();}
    if(!generated){if(auto lease=realLeases_[slot%2].lock())if(lease->readyFence&&lease->readyFenceObject)return lease->readyFenceObject.Get();}
    return context_.fence();
}

bool EnhanceGraph::resolveFrame(FrameOutputs& out,uint32_t index)
{
    if(index>=out.batch.count)return false;
    auto& frame=out.batch.frames[index];
    if(!frame.lease||!frame.lease->ready())return false;
    if(frame.kind!=FrameKind::Generated||frame.validity!=GenerationValidity::Pending)return true;
    if(vfgBackend_){
        const auto state=vfgBackend_->submissionState(frame.lease->slot);
        if(state==VfgBackend::SubmissionState::Pending)return false;
        if(state==VfgBackend::SubmissionState::Failed){
            frame.validity=GenerationValidity::Failed;failedBackend_=engine::FailedBackend::Fg;
            return true;
        }
    }
    if(amdVfgBackend_&&amdVfgBackend_->failed()){
        frame.validity=GenerationValidity::Failed;failedBackend_=engine::FailedBackend::Fg;
        return true;
    }
    if(fsrActive()||vfgBackend_||amdVfgBackend_||amfFrc_||rife_){
        frame.validity=GenerationValidity::Valid;++metrics_.fgGeneratedFrames;
        return true;
    }
    // Readback heaps may stay mapped; the 4-byte status is read directly.
    auto& mapped=fgDisableMapped_[frame.lease->slot];
    if(!mapped){D3D12_RANGE range{0,4};void* data=nullptr;const HRESULT hr=fgDisableReadback_[frame.lease->slot]->Map(0,&range,&data);
        if(FAILED(hr)){frame.validity=GenerationValidity::Failed;veyra::log::error("fg-status",std::format("Map hr=0x{:X}",unsigned(hr)));return true;}mapped=static_cast<const volatile uint8_t*>(data);}
    const bool disabled=*mapped!=0;
    metrics_.fgProviderDisabled+=disabled;
    frame.validity=disabled?GenerationValidity::Disabled:GenerationValidity::Valid;
    if(disabled)++metrics_.fgDisabledFrames;else ++metrics_.fgGeneratedFrames;
    if(veyra::log::verboseFrameLogs())veyra::log::info("fg-status",std::format("batch={} frame={} epoch={} revision={} subframe={} fence={} providerDisabled={} valid={}",out.batch.batchId,out.realFrameIndex,out.batch.identity.epoch,out.batch.identity.settingsRevision,frame.subframe,frame.lease->readyFence,disabled,!disabled));
    return true;
}

bool EnhanceGraph::resolveGeneration(FrameOutputs& out)
{
    bool complete=true,anyValid=false;
    for(uint32_t i=0;i<out.batch.count;++i){
        if(!resolveFrame(out,i))complete=false;
        const auto& frame=out.batch.frames[i];
        anyValid|=frame.kind==FrameKind::Generated&&frame.validity==GenerationValidity::Valid;
    }
    // Warmup evaluates may have no exposed generated leases, but their status
    // and resources must finish before full-batch completion is reported.
    if(!out.gpuComplete())complete=false;
    if(complete)out.hasGenerated=anyValid;
    return complete;
}
bool EnhanceGraph::vfgAdaMediumMemoryFault() const {
    return vfgBackend_&&vfgBackend_->adaMediumMemoryFault();
}
uint64_t EnhanceGraph::failedNgxResult() const {
    switch(failedBackend_) {
    case engine::FailedBackend::Nr:return nrResult_;
    case engine::FailedBackend::Sr:return srBackend_?srBackend_->createResult():0;
    case engine::FailedBackend::Fg:return fgBackend_&&fgBackend_->createResult()?fgBackend_->createResult():fgInitResult_;
    default:return 0;
    }
}

bool EnhanceGraph::applySettings(const engine::EnhancementSettings& s,const EnhanceGraphDesc* planned){
    if(!s.validate().empty()||s.videoDenoiseEnabled!=desc_.videoDenoiseEnabled)return false;
    const bool amdAdapter=context_.adapter().vendorId==0x1002;
    const bool nextAmdObject=desc_.enableFg&&desc_.fgMultiplier>1&&s.usesAmdObjectFlow(amdAdapter);
    const bool nextAmdPlane=desc_.enableFg&&desc_.fgMultiplier>1&&s.usesAmdPlaneFlow(amdAdapter);
    const uint32_t nextAmdFlowDiv=s.amdFlowHalfResolution?2u:1u;
    const uint32_t nextAmdFlowW=nextAmdFlowDiv>1u?std::max(2u,(srcW_/2u)&~1u):srcW_;
    const uint32_t nextAmdFlowH=nextAmdFlowDiv>1u?std::max(2u,(srcH_/2u)&~1u):srcH_;
    const bool nextAmdPyrSupported=AmdFlowPyramid::supportsPyramidExtent(nextAmdFlowW,nextAmdFlowH);
    const auto nextFgMotion=(nextAmdPlane&&(nextAmdPyrSupported||!desc_.fgMotionFallback))
        ?s.effectiveFgMotion(amdAdapter):s.fgMotion;
    if(nextAmdObject!=desc_.amdFlowObject||s.hdrOutputMode!=desc_.hdrOutputMode||
       (desc_.enableFg&&nextFgMotion!=desc_.fgMotion)||
       (desc_.enableSr&&s.srMotion!=desc_.srMotion)||
       (desc_.enableNr&&s.nrMotion!=desc_.nrMotion))return false;
    // These change the admitted split topology/reference contract. Refuse
    // before mutating any live parameter; the controller must rebuild.
    if((desc_.splitNrAcrossSr()||interNrProtectionRgba_)&&(!s.nr||s.protection.enabled!=desc_.protection.enabled||
       (s.protection.enabled&&!desc_.protectionBeforeSr()&&!interNrProtectionRgba_)))return false;
    // Unprotected multi-layer NR aliases residualRgba_ directly on the last layer;
    // enabling stack protection requires rebuilding to allocate its separate outputFull_.
    if(nrInstances_.size()>1&&!preSrProtectionRgba_&&!interNrProtectionRgba_&&s.protection.enabled!=desc_.protection.enabled)return false;
    auto nextNr=desc_;engine::describeNrLayers(s,nextNr);
    if(desc_.enableNr&&nextNr.nrModelLab!=desc_.nrModelLab)return false;
    if(desc_.enableNr&&!desc_.nrLayersSizePolicy.empty()&&nextNr.nrLayersSizePolicy!=desc_.nrLayersSizePolicy){
        if(!planned||nextNr.nrLayersSizePolicy!=planned->nrLayersSizePolicy||
           !engine::sameFixedNrAllocation(desc_,*planned))return false;
    }
    if(desc_.enableNr&&(nextNr.nrTemporal!=desc_.nrTemporal||
       (nextNr.nrTemporal&&nextNr.nrAntiFlicker!=desc_.nrAntiFlicker)))return false;
    if(s.nr&&desc_.enableNr){
        if(std::max<size_t>(1,nextNr.nrLayersModel.size())!=nrInstances_.size())return false;
        for(size_t i=0;i<nrInstances_.size();++i){
            if(bool(nextNr.nrResidualStack(i))!=bool(desc_.nrResidualStack(i)))return false;
            if(nextNr.nrResidualStack(i))continue;
            const auto& model=i<nextNr.nrLayersModel.size()?nextNr.nrLayersModel[i]:nextNr.model;
            if(engine::nrModelSelection(s.nrRuntime,model)!=
                engine::nrModelSelection(desc_.nrRuntime,nrInstances_[i]->model))return false;
            const bool temporal=i<nextNr.nrLayersTemporal.size()?nextNr.nrLayersTemporal[i]:nextNr.nrTemporal;
            if(temporal!=nrInstances_[i]->temporalEnabled)return false;
            const auto tier=i<nextNr.nrLayersAntiFlicker.size()?nextNr.nrLayersAntiFlicker[i]:nextNr.nrAntiFlicker;
            const auto previousTier=i<desc_.nrLayersAntiFlicker.size()?desc_.nrLayersAntiFlicker[i]:desc_.nrAntiFlicker;
            if(temporal&&tier!=previousTier)return false;
        }
    }
    // A non-NVIDIA adapter keeps the user's requested NR setting in the UI
    // but has this NGX-only stage explicitly disabled in the graph. Do not
    // reject unrelated live settings in that degraded, playable state.
    if(s.nr&&desc_.enableNr&&!nrPreparing_&&!nrCreated())return false;
    const auto requestedFlow=(context_.adapter().vendorId==0x1002||context_.adapter().vendorId==0x8086)&&s.opticalFlowBackend==engine::OpticalFlowBackend::Nvidia
        ?engine::OpticalFlowBackend::AmdFidelityFx:s.opticalFlowBackend;
    const bool usesSharedFlow=dlaaRequested()||nvofStandalone_||(desc_.enableFg&&desc_.fgUsesFlow())||
        (srEnabled_&&desc_.srUsesFlow()&&temporalSrPass(desc_))||borderGuard_!=nullptr;
    if(usesSharedFlow&&(requestedFlow!=desc_.opticalFlowBackend||
        (requestedFlow==engine::OpticalFlowBackend::AmdFidelityFx&&(s.amdFlowHalfResolution!=desc_.amdFlowHalfResolution||s.amdFlowPyramid!=desc_.amdFlowPyramid))))return false;
    if(usesSharedFlow&&nvof_&&context_.adapter().isNvidia&&s.nvidiaFlowGrid!=desc_.nvidiaFlowGrid)return false;
    // The FG motion refinement (XeSS present sink, graph DLSS/FSR/ANR) owns textures,
    // passes and NVOF's direction.
    if((presentSinkFg()||desc_.enableFg)&&desc_.fgUsesFlow()&&s.fgMotionRefine!=desc_.fgMotionRefine)return false;
    // the same switch drives the refined/median motion of AMD NR on RDNA4,
    // which exists without FG too; accepting it live left the passes as initialised.
    if(amdRdna4Flow_&&nrEnabled_&&nvofStandalone_&&s.fgMotionRefine!=desc_.fgMotionRefine)return false;
    if(desc_.enableFg&&!presentSinkFg()&&s.fgBorderGuard!=desc_.fgBorderGuard)return false;
    if(desc_.enableFg&&!presentSinkFg()&&s.fgAntiFlicker!=desc_.fgAntiFlicker)return false;
    // The DLSS-G performance mode selects the runtime and a create-time parameter.
    if(desc_.enableFg&&desc_.frameGenerationBackend==engine::FrameGenerationBackend::Dlss&&s.dlssgLite!=desc_.dlssgLite)return false;
    // The FSR SR provider generation is fixed when the context is created, so a
    // change that involves an FSR SR pass on either side must rebuild.
    const bool srUsesFsr=desc_.enableSr&&(desc_.videoSrQuality==engine::kVideoSrFsr||(desc_.dualSr&&desc_.dualSrQuality==engine::kVideoSrFsr));
    const bool nextUsesFsr=s.usesFsrSr();
    // DLSS allocates multiplier-specific feature/output resources.
    // XeSS has a fixed 2X proxy swapchain contract. Settings callers must
    // rebuild instead of accepting a change that cannot take effect in place.
    const bool nextFgSmooth=s.multiplier==2u&&s.frameGenerationBackend==engine::FrameGenerationBackend::Vfg&&s.fgSmooth&&s.content==engine::ContentRate::Capture60To30;
    const unsigned nextFgMultiplier=std::max(2u,engine::effectiveFgGraphMultiplier(s,desc_.stillImage,desc_.liveSource));
    if((s.fsrSrVersion!=desc_.fsrSrVersion&&(srUsesFsr||nextUsesFsr))||
       (desc_.enableNr&&s.nrRuntime!=desc_.nrRuntime)||
       (desc_.enableFg&&(nextFgMultiplier!=desc_.fgMultiplier||s.frameGenerationBackend!=desc_.frameGenerationBackend||
        (desc_.frameGenerationBackend==engine::FrameGenerationBackend::Vfg&&(s.vfgQuality!=desc_.vfgQuality||s.vfgAutoRegulate!=desc_.vfgAutoRegulate||nextFgSmooth!=desc_.fgSmooth||s.vfgPerfOptimized!=desc_.vfgPerfOptimized||s.vfgFlowResolution!=desc_.vfgFlowResolution||s.vfgHighFlowResolution!=desc_.vfgHighFlowResolution))||
        (desc_.frameGenerationBackend==engine::FrameGenerationBackend::AmdVfg&&s.amdVfgFlowResolution!=desc_.vfgHighFlowResolution)))||
       (desc_.enableSr&&(engine::currentVideoSrQuality(s.videoSrQuality)!=desc_.videoSrQuality||
         ((desc_.videoSrQuality==0||(desc_.dualSr&&desc_.dualSrQuality==0))&&s.dlssSrModel!=desc_.dlssSrModel)))||
       (dlaaRequested()&&s.dlssSrModel!=desc_.dlssSrModel)||
       (s.multiplier>1&&s.frameGenerationBackend==engine::FrameGenerationBackend::Dlss&&(!fgCapsAvailable_||s.multiplier-1>uint32_t(fgMultiFrameMax_))))return false;
    // The colour master switch changes the graph shape (tables + shader branch)
    // and must rebuild; every other colour field is a live uniform update.
    if(s.color.enabled!=desc_.color.enabled)return false;
    if(s.additionalColorCount!=desc_.additionalColorCount)return false;
    for(unsigned i=0;i<s.additionalColorCount;++i){
        const auto& a=s.additionalColors[i];const auto& b=desc_.additionalColors[i];
        if(a.enabled!=b.enabled||(a.enabled&&(a.afterNr!=b.afterNr||a.lutName!=b.lutName||a.lutInputSpace!=b.lutInputSpace)))return false;
    }
    // Anti-aliasing method, quality tier and temporal mode choose shaders and
    // textures (rebuild); the MLAA threshold / strength and history weights are uniforms.
    engine::describeAntiAlias(s,nextNr);
    for(unsigned i=0;i<engine::kMaxAntiAliasInstances;++i)if(!nextNr.antiAlias[i].sameStructure(desc_.antiAlias[i]))return false;
    // Beauty: a node exists while it is enabled; everything inside it is a uniform.
    engine::describeBeauty(s,nextNr);
    for(unsigned i=0;i<engine::kMaxBeautyInstances;++i)if(!nextNr.beauty[i].sameStructure(desc_.beauty[i]))return false;
    if(s.videoHdr.enabled!=desc_.videoHdr.enabled)return false;
    // Output stabiliser: its pass is allocated at build time, so on/off rebuilds; strength and
    // tolerance are uniforms. Neither used to reach a running graph (field report
    // 2026-10-01: switching it on mid-play did nothing until something else rebuilt).
    if(s.subtitleHold!=desc_.subtitleHold||s.hudAllEffects!=desc_.hudAllEffects||s.exclusion.enabled!=desc_.exclusion.enabled)return false;
    if(desc_.hudAllEffects&&(s.hudLock!=desc_.hudLock||s.dynamicHud!=desc_.dynamicHud))return false;
    if((desc_.hudAllEffects||fgEnabled_||presentSinkFg())&&engine::hudProtectRegions(s.hudProtect,s.exclusion)!=
        engine::hudProtectRegions(desc_.hudProtect,desc_.exclusion))return false;
    if((s.nrHoldStrength>0.0f)!=(desc_.nrHoldStrength>0.0f))return false;
    // NR inference reuse: a preview graph allocates its pass only when built
    // with reuse on, so on/off rebuilds; Auto and the manual ratios are live.
    if(desc_.nrReusePreview&&s.nr&&(s.nrReuse!=engine::NrReuseMode::Off)!=(desc_.nrReuse!=engine::NrReuseMode::Off))return false;
    // Switching the referenced .cube re-stages a descriptor, which needs the
    // queue drained: treat it as a rebuild (parameters stay live).
    if(s.color.enabled&&(s.color.afterNr!=desc_.color.afterNr||s.color.lutNameString()!=desc_.color.lutNameString()||s.color.lutInputSpace!=desc_.color.lutInputSpace))return false;
    if(!setNrEnabled(s.nr))return false;
    pausedNrResidualOnly_=false;
    if(pausedNrSettings_){
        auto residualEdit=*pausedNrSettings_;residualEdit.revision=s.revision;
        residualEdit.residual=s.residual;
        // Single-layer settings may use the flat legacy slot while preserving
        // the array for later activation. Residual-only edits of those stored
        // slots are also residual edits, never a model/topology change.
        for(unsigned i=0;i<engine::kMaxNrInstances;++i)residualEdit.nrLayers[i].residual=s.nrLayers[i].residual;
        pausedNrResidualOnly_=residualEdit==s;
    }
    // Separate true upstream/model changes (which alter nvngx_dlssnr.dll inputs)
    // from pure post-NR composite uniform edits (residual/fineTune/protection),
    // so dragging post-NR sliders never resets DLSSNR temporal history on the active layer.
    const bool upstreamChanged =
        !(s.color == desc_.color) ||
        s.videoDenoise != desc_.videoDenoise ||
        nextNr.antiAlias != desc_.antiAlias ||
        nextNr.beauty != desc_.beauty ||
        nextNr.beautyDetection != desc_.beautyDetection;
    const bool nrModelChanged =
        s.model != desc_.model ||
        nextNr.nrLayersModel != desc_.nrLayersModel;
    const bool nrPostChanged =
        s.residual != desc_.residual ||
        s.protection != desc_.protection ||
        nextNr.nrLayersResidual != desc_.nrLayersResidual ||
        nextNr.nrResidualStacks != desc_.nrResidualStacks ||
        nextNr.nrLayersProtection != desc_.nrLayersProtection;
    const bool nrInputsChanged = upstreamChanged || nrModelChanged || nrPostChanged;
    if(!pausedNrResidualOnly_&&(upstreamChanged||nrModelChanged))pausedNrCacheValid_=false;
    lastAppliedSettings_=s;
    desc_.videoHdr=s.videoHdr;
    // The static HDR output tuning is live - the present blit reads the curve and
    // the presenter sends the metadata - so a change has to reach desc_ here. It is
    // not part of the rebuild decision.
    // Keep the same baseline at initialization and live updates. Resolution
    // happens once in VideoPresenter, which knows the actual output monitor.
    desc_.hdrCurve=s.hdrCurve;desc_.hdrMetadata=s.hdrMetadata;
    // Live as well: the presenter decides per frame, so toggling it never needs a
    // graph rebuild. The change is rare, so it is worth one line: a settings
    // round trip that loses the flag is otherwise invisible.
    if(desc_.doviFollow!=s.doviFollow)
        veyra::log::info("hdr-dovi",std::format("Dolby Vision follow {} -> {}",desc_.doviFollow?"on":"off",s.doviFollow?"on":"off"));
    desc_.doviFollow=s.doviFollow;
    desc_.doviFollowAverage=s.doviFollowAverage;
    if(!(s.color==desc_.color)){
        desc_.color=s.color;
        if(s.color.enabled){
            if(nodeColorInstances_[0])nodeColorInstances_[0]->refresh(s.color);
            else refreshColorTables();
        }
    }
    for(unsigned i=0;i<s.additionalColorCount;++i)if(!(s.additionalColors[i]==desc_.additionalColors[i])){
        desc_.additionalColors[i]=s.additionalColors[i];
        if(s.additionalColors[i].enabled){
            if(additionalColorInstances_[i])additionalColorInstances_[i]->refresh(s.additionalColors[i]);
            if(nodeColorInstances_[i+1])nodeColorInstances_[i+1]->refresh(s.additionalColors[i]);
        }
    }
    desc_.antiAlias=nextNr.antiAlias;
    for(size_t i=0;i<antiAliasPasses_.size();++i)if(antiAliasPasses_[i])antiAliasPasses_[i]->refresh(desc_.antiAlias[i]);
    desc_.videoDenoise=s.videoDenoise;
    desc_.fsrSrSharpness=float(s.fsrSrSharpness)*0.01f;
    desc_.vsrStrength=float(s.vsrStrength)*0.01f;
    desc_.nisSharpness=float(s.nisSharpness)*0.01f;
    for(auto& nis:nisSr_)if(nis)nis->setSharpness(desc_.nisSharpness);
    desc_.beauty=nextNr.beauty;desc_.beautyDetection=nextNr.beautyDetection;
    for(size_t i=0;i<beautyPasses_.size();++i)if(beautyPasses_[i])beautyPasses_[i]->refresh(desc_.beauty[i]);
    if(faceTracker_)faceTracker_->configure(desc_.beautyDetection,beautyMinConfidence());
    desc_.contentRate=s.content;desc_.model=s.model;desc_.residual=s.residual;desc_.protection=s.protection;desc_.exclusion=s.exclusion;desc_.hudProtect=s.hudProtect;desc_.settingsRevision=s.revision;
    if(hudProtect_)hudProtect_->setRegionFeather(s.exclusion.featherPixels);
    desc_.nrHoldStrength=s.nrHoldStrength;desc_.nrHoldTolerance=s.nrHoldTolerance;
    if(desc_.nrReusePreview&&s.nr){
        const auto previousReuse=desc_.nrReuse;desc_.nrReuse=s.nrReuse;
        if(nrReusePass_&&desc_.nrReuse!=previousReuse){
            // A manual ratio pins the level; Auto starts from inferring every
            // frame and lets the engine's controller raise it.
            nrReuseScheduler_.setLevel(NrReuseScheduler::levelFor(desc_.nrReuse));
            veyra::log::info("nr-reuse",std::format("live mode={} level={}",int(desc_.nrReuse),nrReuseScheduler_.level()));
        }
    }
    // Reset NR reuse and per-layer temporal history only when an upstream stage
    // or a layer's own model/upstream residual changed; pure post-NR composite
    // slider drags on the tail layer stay smooth without DLSSNR.Reset=1.
    if(upstreamChanged||nrModelChanged){nrReuseScheduler_.reset();nrReuseKeyValid_=false;}
    const auto oldLayersModel=desc_.nrLayersModel;
    const auto oldLayersResidual=desc_.nrLayersResidual;
    const auto oldLayersProtection=desc_.nrLayersProtection;
    if(s.nr)desc_.nrLayersSizePolicy=std::move(nextNr.nrLayersSizePolicy);
    desc_.nrLayersModel=std::move(nextNr.nrLayersModel);
    desc_.nrLayersResidual=std::move(nextNr.nrLayersResidual);
    if(s.nr)desc_.nrResidualStacks=std::move(nextNr.nrResidualStacks);
    desc_.nrLayersTemporal=std::move(nextNr.nrLayersTemporal);
    desc_.nrLayersAntiFlicker=std::move(nextNr.nrLayersAntiFlicker);
    desc_.nrLayersProtection=std::move(nextNr.nrLayersProtection);
    bool earlierLayerOutputChanged=upstreamChanged;
    for(size_t i=0;i<nrInstances_.size();++i){
        auto& layer=*nrInstances_[i];
        const auto nextModel=i<desc_.nrLayersModel.size()?desc_.nrLayersModel[i]:s.model;
        const auto prevModel=i<oldLayersModel.size()?oldLayersModel[i]:layer.model;
        const auto nextResidual=i<desc_.nrLayersResidual.size()?desc_.nrLayersResidual[i]:s.residual;
        const auto prevResidual=i<oldLayersResidual.size()?oldLayersResidual[i]:layer.residualSettings;
        const auto nextProtection=i<desc_.nrLayersProtection.size()?desc_.nrLayersProtection[i]:s.protection;
        const auto prevProtection=i<oldLayersProtection.size()?oldLayersProtection[i]:layer.protection;
        const bool styleOrMaskChanged=nextModel.style!=prevModel.style||nextModel.autoMask!=prevModel.autoMask||nextModel.uiCorrection!=prevModel.uiCorrection;
        const bool thisModelChanged=!(nextModel==prevModel);
        const bool thisPostChanged=!(nextResidual==prevResidual)||!(nextProtection==prevProtection);
        if(s.nr){
            layer.model=nextModel;
            layer.residualSettings=nextResidual;
            if(thisModelChanged||thisPostChanged){
                const auto& correction=layer.residualSettings.correction;
                veyra::log::info("nr-correction",std::format("live revision={} layer={} gain={} mode={} temporal={} style={} amount={} manual={}/{}/{}/{}/{}/{}/{}/{}/{}",
                    s.revision,i+1,layer.residualSettings.total,correction.enabled?(correction.automatic?"auto":"manual"):"off",
                    layer.temporalEnabled,layer.model.style,correction.autoAmount,
                    correction.hue,correction.chroma,correction.highlight,correction.compression,correction.stability,
                    correction.neutral,correction.colorKeep,correction.lumaKeep,correction.shadow));
            }
            layer.protection=nextProtection;
        }
        const bool isLmxxf=layer.amd&&dynamic_cast<LmxxfNrBackend*>(layer.amd.get())!=nullptr;
        const bool highlightProtectionChanged = desc_.hdrWorking() && !layer.amd &&
            nextModel.hdrHighlightProtection != prevModel.hdrHighlightProtection;
        if(earlierLayerOutputChanged||styleOrMaskChanged||highlightProtectionChanged){
            layer.temporal().reset();
            // lmxxf keeps its own Fast History of the network output; the
            // live sliders (intensity is applied in the runtime's decode, residual and
            // protection after it) do not change that output, so resetting it on every
            // slider move only made the image pop while tuning. Reset on a model change.
            if(!isLmxxf||prevModel.performance!=layer.model.performance)
                ++layer.inputRevision;
        }else if(isLmxxf&&prevModel.performance!=layer.model.performance){
            ++layer.inputRevision;
        }
        if(thisModelChanged||thisPostChanged)earlierLayerOutputChanged=true;
    }
    desc_.fgMultiplier=nextFgMultiplier;
    desc_.fgSmooth=nextFgSmooth;
    const bool temporalMotion=s.usesNrTemporal();
    desc_.enableNvofStandalone=s.nr&&!desc_.stillImage&&(desc_.nrUsesFlow()||temporalMotion);nvofStandalone_=desc_.enableNvofStandalone;
    setFgEnabled(s.multiplier>1&&!engine::presentSinkFrameGeneration(s.frameGenerationBackend));
    veyra::log::info("settings",std::format("requested revision={} intensity={} tone={} structure={} skin={} style={} autoMask={} UI={} residual={}/{}/{}/{}/{} multiplier={}",s.revision,s.model.intensity,s.model.tone,s.model.structure,s.model.skin,s.model.style,s.model.autoMask,s.model.uiCorrection,s.residual.total,s.residual.darken,s.residual.brighten,s.residual.color,s.residual.luminance,s.multiplier));
    return true;
}
bool EnhanceGraph::setNrEnabled(bool on)
{
    const bool enabled=on&&!nrPreparing_&&nrCreated();
    // Live colour edits also call this setter with NR unchanged: the views
    // already name the right input, and lists still in flight read them, so
    // nothing is rewritten. A genuine NR bypass toggle retires those lists
    // first, as the NR-preparation handover does.
    if(enabled!=nrEnabled_&&ring_&&!ring_->drainQueue()){
        failedBackend_=engine::FailedBackend::Infrastructure;
        veyra::log::error("nr","queue drain before NR bypass view change failed; keeping the current views");
        return false;
    }
    if(nrPreparing_)pendingNrEnabled_=on;
    if(enabled==nrEnabled_)return true;
    nrEnabled_=enabled;
    auto* input=nrEnabled_&&desc_.finalNrAfterSr()?residualRgba_.Get():(preNrColorOutput_?preNrColorOutput_:workRgba_.Get());
    if(tailColorOutput_){
        // Keep the final blit bound to the tail, rather than silently bypassing
        // every downstream grade. The bypass changes only the first tail pass's input.
        if(!tailPasses_.empty())bindSlotPassInput(tailPasses_.front(),input);
        return true;
    }
    // The section-5 blit SRV, through the staging heap (GpuPassUtils.h driver note).
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
    stager_.stageSrv(input,&srv,blitPass_.heap.Get(),2);
    return true;
}

ID3D12Fence* EnhanceGraph::contextFence()const{return context_.fence();}
uint32_t EnhanceGraph::actualFlowPerf()const{return nvof_?nvof_->caps().actualPerfLevel:0;}
bool EnhanceGraph::vfgFastReady() const { return vfgBackend_&&vfgBackend_->fastReady(); }
bool EnhanceGraph::fgCreated() const
{
    return (vfgBackend_&&vfgBackend_->created()) || amdVfgActive() || fsrActive() || amfFrcActive() || rifeActive() || (fgBackend_ && fgBackend_->created());
}

uint64_t EnhanceGraph::lastNvofSignal() const
{
    return (nvof_ && nvof_->initialized()) ? (nvof_->nextOutValue() - 1) : 0;
}

bool EnhanceGraph::usesComputeQueue() const {return ring_->queue()&&ring_->queue()->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_COMPUTE;}

bool EnhanceGraph::nvofSessionInitialized() const
{
    return nvof_ && nvof_->initialized();
}

uint64_t EnhanceGraph::nvofNextOutValue() const
{
    return (nvof_ && nvof_->initialized()) ? nvof_->nextOutValue() : 0;
}

ID3D12Resource* EnhanceGraph::videoFrameResource(uint32_t slot) const
{
    return slot<2?(exclusionVideo_[slot]?exclusionVideo_[slot].Get():videoFrame_[slot].Get()):nullptr;
}

ID3D12Resource* EnhanceGraph::generatedFrameResource(uint32_t slot) const
{
    return slot < kGeneratedPoolSlots ? genFrame_[slot].Get() : nullptr;
}

// ---------------------------------------------------------------------------
// shutdown: s10 ownership-order teardown of everything the graph owns.
// The NVOF out-fence drain must ALREADY have happened (caller), while the
// ring and fences were alive.
// ---------------------------------------------------------------------------
// The ring handed this slot out after its fence, so a probe it carried is complete.
void EnhanceGraph::collectSmartSrProbe(){
    if(!smartSrProbePending_)return;
    // Called at the start of a frame. The list that holds the probe need not be its frame's
    // first one (optical flow, NR and the Video Effects SR split a frame over several ring
    // slots), so a ring slot coming round does not tell when it ran. Everything signaled by
    // the start of a later frame includes it; until the GPU is past that nothing waits.
    if(!smartSrProbeFence_)smartSrProbeFence_=ring_->lastSignaledValue();
    if(ring_->fence()->GetCompletedValue()<smartSrProbeFence_)return;
    smartSrProbePending_=false;smartSrProbeFence_=0;
    constexpr size_t n=kSmartSrCandidates.size();
    std::vector<float> stats(kSmartSrProbes*kSmartSrProbeRows*4);
    void* mapped=nullptr;const D3D12_RANGE range{0,stats.size()*sizeof(float)};
    if(FAILED(smartSrProbeReadback_->Map(0,&range,&mapped))||!mapped)return;
    std::memcpy(stats.data(),mapped,range.End);
    const D3D12_RANGE none{0,0};smartSrProbeReadback_->Unmap(0,&none);
    // Per-candidate row energy (time-sliced candidates may span slightly different frames).
    const auto energyOf=[&](size_t c){
        double e=0.0;
        for(uint32_t r=0;r<kSmartSrProbeRows;++r){
            const float* s=&stats[(c*kSmartSrProbeRows+r)*4];
            e+=std::max(0.0,double(s[2])-double(s[1])*double(s[1])/double(srcW_));
        }
        return e;
    };
    const auto first=std::find_if(smartSrProbeAxes_.begin(),smartSrProbeAxes_.end(),[](const auto& a){return !a.taps.empty();});
    if(first==smartSrProbeAxes_.end())return;
    const double minEnergy=kSmartSrMinDeviation*kSmartSrMinDeviation*double(kSmartSrProbeRows)*double(srcW_);
    // Field evidence: one line per kSmartSrReportProbes probes, whatever they found.
    const auto report=[&]{
        if(++smartSrProbeCount_%kSmartSrReportProbes)return;
        veyra::log::info("smart-sr",std::format("probes {}: in use={} kept={} none={} other={} flat={}; last fit={}{} knee x{:.1f} notch x{:.1f}",
            smartSrProbeCount_,smartSrH_,smartSrKeptVotes_,smartSrNoneVotes_,smartSrOtherVotes_,smartSrFlatProbes_,
            smartSrVerdict_.fit,smartSrVerdict_.scaler==SmartSrScaler::Aligned2x?" aligned 2x":"",smartSrVerdict_.knee,smartSrVerdict_.notch));
        smartSrKeptVotes_=smartSrNoneVotes_=smartSrOtherVotes_=smartSrFlatProbes_=0;
    };
    // An almost flat frame (black, a fade, a loading screen) is no evidence either way:
    // the extent stays as it is.
    bool anyFlat=false;
    for(size_t c=0;c<smartSrProbeAxes_.size();++c){
        if(!smartSrProbeAxes_[c].taps.empty()&&energyOf(c)<minEnergy){anyFlat=true;break;}
    }
    if(anyFlat){++smartSrFlatProbes_;report();return;}
    const auto errorOf=[&](size_t c){
        if(smartSrProbeAxes_[c].taps.empty())return std::numeric_limits<double>::quiet_NaN();
        const double e=energyOf(c);
        if(e<minEnergy)return std::numeric_limits<double>::quiet_NaN();
        double residual=0.0;
        for(uint32_t r=0;r<kSmartSrProbeRows;++r)residual+=stats[(c*kSmartSrProbeRows+r)*4];
        return residual/e;
    };
    std::array<double,n> errors{};
    for(size_t c=0;c<n;++c)errors[c]=errorOf(c);
    smartSrVerdict_=smartSrDecide(errors,errorOf(kSmartSrAlignedProbe),srcH_/2);
    // Only a spatial upscale is re-rendered; native and reconstructed frames keep the ordinary
    // SR. A weak fit at the height in use (a dark picture) counts for it.
    const SmartSrTarget current{smartSrH_,smartSrScaler_},target=smartSrVote(smartSrVerdict_,current);
    ++(!target.height?smartSrNoneVotes_:target==current?smartSrKeptVotes_:smartSrOtherVotes_);
    report();
    smartSrProbeStreak_=target==smartSrProbeTarget_?smartSrProbeStreak_+1:1;
    smartSrProbeTarget_=target;
    if(smartSrProbeStreak_!=smartSrVotesNeeded(target,current))return;  // act, and log, once per settled verdict
    smartSrSettled_=true;
    if(target!=current){
        smartSrW_=smartSrH_=0;smartSrScaler_=SmartSrScaler::Bilinear;
        if(target.height){
            const auto e=smartSrRenderExtent({srcW_,srcH_},target.height);
            auto x=smartSrInverseAxis(srcW_,e.width,target.scaler),y=smartSrInverseAxis(srcH_,e.height,target.scaler);
            // RTX Video SR enlarges up to 4x: a render extent further below the work size keeps the ordinary path.
            const bool enlargeable=uint64_t(e.width)*4>=workW_&&uint64_t(e.height)*4>=workH_;
            if(x.q&&y.q&&x.q<=kSmartSrMaxPhases&&y.q<=kSmartSrMaxPhases&&enlargeable){
                smartSrX_=std::move(x);smartSrY_=std::move(y);smartSrW_=e.width;smartSrH_=e.height;smartSrScaler_=target.scaler;
            }
        }
    }
    veyra::log::info("smart-sr",std::format("auto: {} (knee x{:.1f} notch x{:.1f}, {} equal probes)",
        smartSrW_?std::format("render {}x{}{}",smartSrW_,smartSrH_,smartSrScaler_==SmartSrScaler::Aligned2x?" aligned 2x":""):std::string(desc_.smartSrNativeCopy?"pass-through":"whole-source SR"),
        smartSrVerdict_.knee,smartSrVerdict_.notch,smartSrProbeStreak_));
}

void EnhanceGraph::shutdown()
{
    pausedNrCacheValid_=pausedNrResidualOnly_=false;pausedNrFrame_=nullptr;
    lastAppliedSettings_.reset();pausedNrSettings_.reset();
    if (!hasGraphState_ && !initialized_ && !coreHost_ && !nrAdapter_ && !nvof_) return;
    bool queueDrained = true;
    bool deviceAlive = false;
    uint32_t removedReason = 0;
    if (ring_ && ring_->initialized()) {
        for(unsigned i=0;i<2;++i)if(presentationFences_[i]){
            const HRESULT hr=ring_->queue()->Wait(presentationFences_[i].Get(),presentationValues_[i]);
            if(FAILED(hr))veyra::log::error("graph",std::format("presentation teardown wait hr=0x{:X}",unsigned(hr)));
        }
        queueDrained = ring_->drainQueue();
        deviceAlive = context_.checkDeviceAlive(removedReason);
        if (!queueDrained && deviceAlive) {
            veyra::log::warn("graph", std::format("shutdown: drainQueue failed on live device (lastFence={}); attempting bounded retry wait",
                ring_->lastSignaledValue()));
            for (int attempt = 0; attempt < 2 && !queueDrained && deviceAlive; ++attempt) {
                (void)context_.waitForFenceValue(ring_->lastSignaledValue(), 2000);
                queueDrained = ring_->drainQueue();
                deviceAlive = context_.checkDeviceAlive(removedReason);
            }
            if (!queueDrained && deviceAlive) {
                veyra::log::error("graph", "shutdown: GPU queue still busy after bounded retry wait; deferring in-flight AMD/FSR GPU context teardown (#169)");
            }
        }
        (void)ring_->discardRecording();
    } else {
        deviceAlive = context_.checkDeviceAlive(removedReason);
    }
    const bool deferBusyGpuTeardown = !queueDrained && deviceAlive;
    presentationFences_={};presentationValues_={};
    for(auto& input:hardwareInputFrames_)input.reset();
    Status st = Status::Ok;
    if (nv12Ctx_ != nullptr) { sws_freeContext(nv12Ctx_); nv12Ctx_ = nullptr; }
    bool featuresReleased=!deferBusyGpuTeardown;

    // Release every layer's handle before the session goes away. The snippet
    // requires release before Shutdown1, and each handle was created on this
    // same session, so the order is simply back-to-front of creation.
    // park the first layer's idle lmxxf session for the next graph (the
    // queue was drained above). Not after a device loss or with an unfinished job.
    if(!deferBusyGpuTeardown&&desc_.nrSessionParking&&lmxxfNr_&&!nrInstances_.empty()&&nrInstances_.front()->amd){
        uint32_t removed=0;
        if(dynamic_cast<LmxxfNrBackend*>(nrInstances_.front()->amd.get())&&context_.checkDeviceAlive(removed)){
            std::unique_ptr<LmxxfNrBackend> lmxxf(static_cast<LmxxfNrBackend*>(nrInstances_.front()->amd.release()));
            (void)LmxxfNrBackend::park(std::move(lmxxf));
        }
    }
    for(auto& layer:nrInstances_){
        layer->amd.reset(); // drain HIP while the borrowed graph input/queue still exist
        if(layer->handle()==nullptr)continue;
        uint64_t layerResult=0;uint32_t layerSeh=0;
        const bool safe=nrAdapter_->snippetReleaseFeature(layer->handle(),layerResult,layerSeh);
        featuresReleased=featuresReleased&&safe&&layerResult==uint64_t(NVSDK_NGX_Result_Success)&&layerSeh==0;
        layer->setHandle(nullptr);
    }
    for(auto& layer:nrAutoPool_)if(layer&&layer->handle()){
        uint64_t result=0;uint32_t seh=0;const bool safe=nrAdapter_->snippetReleaseFeature(layer->handle(),result,seh);
        featuresReleased=featuresReleased&&safe&&result==uint64_t(NVSDK_NGX_Result_Success)&&seh==0;layer->setHandle(nullptr);
    }
    if (deferBusyGpuTeardown) {
        (void)gpuDis_.release();
        (void)amdOf_.release();
    } else {
        gpuDis_.reset();
        amdOf_.reset();
    }
    for(auto& motion:presentMotion_)motion.Reset();
    amdObjectMask_={};
    amdObjectConfidence_={};
    if (deferBusyGpuTeardown) {
        (void)fsrSrBackend_.release();
        (void)firstFsrSrBackend_.release();
        (void)xessSrBackend_.release();
        (void)firstXessSrBackend_.release();
        (void)fsr4SrBackend_.release();
        (void)firstFsr4SrBackend_.release();
    } else {
        if(fsrSrBackend_){fsrSrBackend_->release();fsrSrBackend_.reset();}
        if(firstFsrSrBackend_){firstFsrSrBackend_->release();firstFsrSrBackend_.reset();}
        xessSrBackend_.reset();
        firstXessSrBackend_.reset();
        if(fsr4SrBackend_){fsr4SrBackend_->release();fsr4SrBackend_.reset();}
        if(firstFsr4SrBackend_){firstFsr4SrBackend_->release();firstFsr4SrBackend_.reset();}
    }
    fsrSrDepth_.Reset();
    fsrSrZeroMotion_.Reset();upFsrSrZeroMotion_.Reset();
    upFsrSrDepth_.Reset();
    if (deferBusyGpuTeardown) {
        (void)fsrFgBackend_.release();
        (void)amfFrc_.release();
        for (auto& b : amfSr_) (void)b.release();
    } else {
        fsrFgBackend_.reset();
        amfFrc_.reset();
        amfSr_={};
    }
    vfgBackend_.reset();
    amdVfgBackend_.reset();
    rife_.reset();
    amfSrCodedInput_={};amfSrCodedOutput_={};amfSrTransfer_={};
    nisSr_={};
    if (fgBackend_) featuresReleased=fgBackend_->release()&&featuresReleased;
    if(firstVideoSrBackend_){featuresReleased=firstVideoSrBackend_->release()&&featuresReleased;firstVideoSrBackend_.reset();}
    if(videoSrBackend_){featuresReleased=videoSrBackend_->release()&&featuresReleased;videoSrBackend_.reset();}
    vfxSrBackend_.reset();firstVfxSrBackend_.reset();
    if(videoHdrBackend_)featuresReleased=videoHdrBackend_->release()&&featuresReleased;
    videoHdrBackend_.reset();videoHdrInput_.Reset();videoHdrOutput_.Reset();
    if (srBackend_) featuresReleased=srBackend_->release()&&featuresReleased;
    if(firstDlssSrBackend_){featuresReleased=firstDlssSrBackend_->release()&&featuresReleased;firstDlssSrBackend_.reset();}
    for(auto& d:dlaa_)if(d.backend){featuresReleased=d.backend->release()&&featuresReleased;d.backend.reset();}

    // NVOF teardown in THREE phases (ownership rule proven by t10-L0-r2):
    // a. unregisterAll() while the textures are still alive;
    // b. release the four registered textures (DLL still loaded);
    // c. shutdown() = nvOFDestroy + FreeLibrary.
    if (nvof_ && nvof_->initialized()) {
        veyra::Status us = veyra::Status::Ok;
        if (!nvof_->unregisterAll(us)) {
            veyra::log::error("graph", std::format("nvof unregisterAll failed status={}", static_cast<int>(us)));
        }
    }
    nvofCostTex_.Reset();
    nvofRawTex_.Reset();
    nvofReverseCostTex_.Reset();nvofReverseTex_.Reset();
    if (deferBusyGpuTeardown) (void)amdPyr_.release();
    else amdPyr_.reset();
    amdRawVectors_ = nullptr;
    amdPyrFrames_ = 0;
    fgMotionFallbackToZero_ = false;
    nvofInB_.Reset();
    nvofInA_.Reset();
    nvofSwap_ = false;
    if (nvof_) nvof_->shutdown();

    if (nvofOutEvent_ != nullptr) { CloseHandle(nvofOutEvent_); nvofOutEvent_ = nullptr; }
    // Each NR instance owns a core-allocated parameter block independently of
    // the shared graph parameters. Destroy it after feature release, while the
    // core is still alive, rather than relying on its shutdown leak fallback.
    if (coreHost_ && coreHost_->initialized()) {
        unsigned releasedNrParameters = 0;
        for(auto layer=nrAutoPool_.rbegin();layer!=nrAutoPool_.rend();++layer)if(*layer&&(*layer)->parameters()){
            coreHost_->destroyParameters((*layer)->parameters());(*layer)->setParameters(nullptr);++releasedNrParameters;
        }
        for (auto layer = nrInstances_.rbegin(); layer != nrInstances_.rend(); ++layer) {
            if ((*layer)->parameters() == nullptr) continue;
            coreHost_->destroyParameters((*layer)->parameters());
            (*layer)->setParameters(nullptr);
            ++releasedNrParameters;
        }
        if (releasedNrParameters != 0) {
            veyra::log::info("graph", std::format("NR parameter blocks explicitly destroyed={}", releasedNrParameters));
        }
    }
    if (coreHost_ && coreHost_->initialized() && ngxParams_ != nullptr) {
        coreHost_->destroyParameters(ngxParams_);
        ngxParams_ = nullptr;
    }
    if (nrAdapter_) {
        // Same order as nr_harness: features and parameter blocks are gone, so the
        // snippet shuts down before its IAT shim is restored and the DLL is freed.
        if (nrSnippetInitialized_) {
            uint64_t result = 0;
            uint32_t seh = 0;
            if (!nrAdapter_->snippetShutdown1(context_.device(), result, seh) || result != uint64_t(NVSDK_NGX_Result_Success))
                veyra::log::error("graph", std::format("NR snippet Shutdown1 failed result=0x{:X} seh=0x{:X}", result, seh));
            nrSnippetInitialized_ = false;
        }
        nrAdapter_->restoreCallerCompatibility();
        nrAdapter_->unload();
    }
    log::info("graph", "shutdown: core retention/device health check begin");
    const bool deviceOk = context_.device() != nullptr && SUCCEEDED(context_.device()->GetDeviceRemovedReason());
    const bool retainCore=coreCache_&&coreCache_->owns(coreHost_)&&(initialized_||supersededAbort_)&&featuresReleased&&!deferBusyGpuTeardown&&coreHost_->healthy()&&
        failedBackend_==engine::FailedBackend::None&&deviceOk&&
        coreHost_->liveParameterBlockCount()==0;
    log::info("graph", std::format("shutdown: core retention/device health check complete retain={}", retainCore));
    if(retainCore){
        log::info("ngx-core-cache","event=retain liveParameters=0 featuresReleased=1");
    }else if(coreHost_){
        // Remove the graph's borrow before asking the session to close. On a
        // failed graph it must not survive for a later rebuild.
        if(coreCache_&&coreCache_->owns(coreHost_)){
            coreHost_.reset();(void)coreCache_->close("graph-failure-or-device-removed");
        }else coreHost_->shutdown();
    }else if(coreCache_&&(!initialized_||failedBackend_!=engine::FailedBackend::None)&&
        (!supersededAbort_||!deviceOk)){
        // Preserve the previous healthy core if this graph was superseded
        // before borrowing it. A genuine failure still invalidates the cache.
        (void)coreCache_->close("graph-failed-before-core-borrow");
    }
    // Restore the DLSS-G runtime image only after the NGX core released the
    // feature (the unlock is process memory only; the file on disk is untouched).
    fgCompatibility_.reset();
    ampereSpoofed_=false;

    // Staged explicit release (scope-end destructors then have nothing left).
    decPass_ = ComputePass{};
    amdHdrEncodePass_ = {};amdHdrRestorePass_ = {};
    rgbPass_={};rgbTex_.Reset();
    for(unsigned i=0;i<2;++i){if(upRgb_[i]&&mappedRgb_[i])upRgb_[i]->Unmap(0,nullptr);mappedRgb_[i]=nullptr;upRgb_[i].Reset();}
    downsamplePass_={};downsampleEncodePass_={};downsampleEncode2xPass_={};downsampleEncode3To2Pass_={};
    residualPass_={};stackProtectionPass_={};flowAdaptPass_={};
    for(auto& layer:nrInstances_)layer->close();
    nrPreparing_=false;
    nrInstances_.clear();
    for(auto& layer:nrAutoPool_)layer.reset();nrAutoLevel_=0;nrAutoPoolReady_=nrAutoResetPending_=false;
    residualRgba_.Reset();preSrProtectionRgba_.Reset();interNrProtectionRgba_.Reset();nrFlow_.Reset();baseFlow_.Reset();hasBaseFlow_=false;
    fgFlowRefined_.Reset();fgFlowFilled_.Reset();fgBaseFlow_.Reset();flowRefinePass_={};flowFillPass_={};fgFlowAdaptPass_={};flowRefine_=flowConsistency_=false;
    fgFlowSubpixel_.Reset();flowSubpixelPass_={};subpixelFlow_=refinedSharedFlow_=srDensifiedFlow_=amdRdna4Flow_=amdNrMotionRefine_=false;
    amdNrMotion_.Reset();amdMotionMedianPass_={};
    fgFlowClaims_.Reset();fgFlowAgreement_.Reset();flowClaimPass_={};flowClaims_=false;
    borderGuard_.reset();
    fgAntiFlicker_.reset();
    for(unsigned i=0;i<kGeneratedPoolSlots;++i){if(fgDisableMapped_[i]&&fgDisableReadback_[i]){D3D12_RANGE written{0,0};fgDisableReadback_[i]->Unmap(0,&written);}fgDisableMapped_[i]=nullptr;fgDisable_[i].Reset();fgDisableReadback_[i].Reset();generatedLeases_[i].reset();genFrame_[i].Reset();}for(auto& lease:realLeases_)lease.reset();fgDisableInit_.Reset();
    encPass_ = ComputePass{};
    blitPass_ = ComputePass{};hdrVideoSrPass_={};srPrescalePass_={};workReducePass_={};srResolvePass_={};firstSrRestorePass_={};smartSrPass_={};
    smartSrProbeReducePass_={};smartSrProbeResidualPass_={};
    yuvPass_ = ComputePass{};
    for(auto i=additionalColorInstances_.rbegin();i!=additionalColorInstances_.rend();++i)i->reset();
    for(auto i=nodeColorInstances_.rbegin();i!=nodeColorInstances_.rend();++i)i->reset();
    nodeColorOutputs_={};tailColorActiveCount_=preNrColorActiveCount_=preSrColorActiveCount_=interNrColorActiveCount_=sourcePostColorActiveCount_=0;
    sourcePostPasses_.clear();preSrPasses_.clear();preNrPasses_.clear();tailPasses_.clear();
    for(auto& passes:interNrPasses_)passes.clear();
    videoDenoisePass_={};videoDenoiseOutput_.Reset();videoDenoiseInput_=nullptr;
    for(auto& pass:antiAliasPasses_)pass.reset();
    antiAliasOutputs_={};
    dlaa_={};antiAliasNotice_.clear();frameFlowValid_=false;
    srHdrRestore_={};firstSrHdrRestore_={};
    for(auto& pass:beautyPasses_)pass.reset();
    beautyOutputs_={};
    if(faceTracker_)faceTracker_->shutdown();
    faceTracker_.reset();beautyOriginal_.Reset();beautyFacesFallback_.Reset();beautyShapesFallback_.Reset();beautyOriginalSource_=nullptr;
    swapPack_={};swapScorer_.shutdown();swapper_.shutdown();swapperTried_=false;swapGanTex_.Reset();swapGanActive_=false;swapGanSeqSubmitted_=0;swapGanSeqApplied_=0;swapGanUploadDirty_=-1;swapGanUploadNext_=0;
    for(auto& up:swapGanUploads_)up.Reset();
    for(auto& gr:swapGanRois_){gr.roi.readback.Reset();gr.roi.pending=false;gr.hasEmbedding=false;}
    swapArray_.Reset();swapUpload_.Reset();swapTrisBuf_.Reset();swapPtsBuf_.Reset();swapEntryBases_.clear();swapPackLoaded_.clear();swapNeedsUpload_=false;
    swapLastEvalPtsMs_=-1e9;swapLockedSlot_=-1;swapLockedId_=0;swapLockedEntry_=-1;swapLockedFade_=0;swapLockedIdentity_=-1;
    swapIdentityCache_.clear();
    swapLiveMeanCache_.clear();swapLiveStatsCache_.clear();swapGate_.reset();
    for(auto& roi:swapRois_){roi.readback.Reset();roi.pending=false;}swapRoiNext_=0;
    beautyNodesActive_=beautyOriginalValid_=beautyDetectFailureLogged_=false;beautyNotice_.clear();
    sourcePostOutput_=nullptr;
    preSrColorOutput_=nullptr;preSrColorExecutionLogged_=false;
    interNrColorOutputs_={};interNrColorExecutionLogged_=false;
    tailColorOutput_=preNrColorOutput_=nullptr;tailColorExecutionLogged_=preNrColorExecutionLogged_=false;
    colorScratch_={};additionalColorActiveCount_=0;
    colorTableUploads_.clear();
    colorLutStaging_={};colorLutUpload_.clear();colorLutPending_=colorLutSize_=colorLutStagingSlot_=0;
    colorCurveTex_.Reset();colorHueTex_.Reset();colorLumTex_.Reset();colorLutTex_.Reset();
    colorActive_=false;colorDirty_=true;colorTables_={};colorLutNotice_.clear();
    stager_={};
    toneMapPeakNits_=0;
    densifyPass_ = ComputePass{};
    confTex_.Reset();
    flowTex_.Reset();
    depthTex_.Reset();
    nrZeroMotion_.Reset();
    nrZeroDepth_.Reset();
    genFrame_[0].Reset();
    genFrame_[1].Reset();
    videoFrame_[0].Reset();
    videoFrame_[1].Reset();
    finalRgba_.Reset();
    neuralTex_.Reset();
    proxyTex_.Reset();
    exclusionPass_={};exclusionScratch_.Reset();
    subtitleHold_.reset();
    hudProtect_.reset();
    hudLock_.reset();
    for(auto& r:exclusionVideo_)r.Reset();
    for(auto& r:hudDetectionSource_)r.Reset();
    for(auto& r:exclusionUi_)r.Reset();
    for(auto& r:sourceReferences_)r.Reset();for(auto& r:baseReferences_)r.Reset();workRgba_.Reset();
    preGradeRgba_.Reset();srcRgba_.Reset();videoSrInput_.Reset();videoSrOutput_.Reset();srPrescaled_.Reset();smartSrMid_.Reset();
    smartSrProbeReduced_.Reset();smartSrProbeStats_.Reset();smartSrProbeReadback_.Reset();smartSrProbePending_=false;smartSrProbeCursor_=0;smartSrProbeFence_=0;
    elLumaTexture_.Reset();elLumaUpload_[0].Reset();elLumaUpload_[1].Reset();elLumaW_=elLumaH_=elLumaPitch_=0;
    elChromaTexture_.Reset();elChromaUpload_[0].Reset();elChromaUpload_[1].Reset();elChromaW_=elChromaH_=elChromaPitch_=0;
    elCurveTexture_.Reset();elCurveUpload_[0].Reset();elCurveUpload_[1].Reset();p7Ready_=false;
    firstSrInput_.Reset();firstSrOutput_.Reset();firstSrLinear_.Reset();firstSrFlow_.Reset();secondSrFlow_.Reset();fsrAuxW_=fsrAuxH_=0;
    nrHoldPass_.reset();
    nrReusePass_.reset();
    colorDetail_.close();
    chromaTex_.Reset();
    lumaTex_.Reset();
    upZeroMotion_.Reset();
    upZeroDepth_.Reset();
    upDepth_.Reset();
    upChroma_[0].Reset();
    upChroma_[1].Reset();
    upLuma_[0].Reset();
    upLuma_[1].Reset();
    nvofOutFence_.Reset();
    nvof_.reset();
    fgBackend_.reset();
    srBackend_.reset();
    nrAdapter_.reset();
    coreHost_.reset();
    gpuTimer_.close();initialized_ = false;hasGraphState_ = false;
    veyra::log::info("graph", "shutdown complete (ordered)");
    (void)st;
}

} // namespace veyra::pipeline
