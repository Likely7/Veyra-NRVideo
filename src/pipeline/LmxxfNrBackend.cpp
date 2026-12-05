// SPDX-License-Identifier: GPL-3.0-only
#include "veyra/pipeline/LmxxfNrBackend.h"
#include "veyra/RuntimePaths.h"
#include "veyra/Log.h"
#include "veyra/gfx/GpuSchedulingPriority.h"
#include "veyra/pipeline/AmdHipPreflight.h"
#include <atomic>
#include <format>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>

namespace veyra::pipeline {
namespace {
// the runtime's own "Fast History" (DLSS5_TEMPORAL_MODE=1) feeds the
// previous model output back into the network and blends it with the network's
// learned history gate. The runtime DLL's VeyraLmxxfControlsCompatible() refuses
// any non-zero temporal key, so the host reads the staged flags file itself and
// admits exactly mode 1 while every other history/codec key stays 0. Returns the
// admitted mode (0 or 1), or -1 when the file asks for anything else.
int stagedTemporalMode(const std::filesystem::path& assets) {
    std::ifstream file(assets / L"native-game-flags.txt");
    if (!file) return 0;
    int mode = 0;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        const bool zero = value.empty() || value == "0";
        if (key == "DLSS5_TEMPORAL_MODE") {
            if (value == "1") mode = 1; else if (!zero) return -1;
        } else if (key == "DLSS5_CODEC_SRGB" || key == "DLSS5_VIT_ADAPTIVE" || key == "DLSS5_FAST_HISTORY" ||
                   key == "DLSS5_TEMPORAL_HISTORY_EXPERIMENT") {
            if (!zero) return -1;
        }
    }
    return mode;
}
} // namespace
bool LmxxfNrBackend::result(int32_t code, const char* operation) {
    if (code == LMXXF_NR_OK) return true;
    char detail[2048]{};
    if (api_.GetLastError) api_.GetLastError(detail, sizeof(detail));
    error_ = std::format("{} code={} {}", operation, code, detail);
    log::error("amd-nr", error_);
    if (code == LMXXF_NR_FAILED || code == LMXXF_NR_UNAVAILABLE) faulted_ = true;
    return false;
}
bool LmxxfNrBackend::open(const std::filesystem::path& directory, ID3D12Device* device, ID3D12CommandQueue* queue, uint32_t vendor, bool performance) {
    close(); error_.clear();
    if (vendor != 0x1002 || !device || !queue || !directory.is_absolute()) {
        error_ = "lmxxf NR requires an AMD adapter, a D3D12 queue and an absolute runtime directory";
        log::error("amd-nr", error_); return false;
    }
    const auto path = directory / (performance ? L"LmxxfNrRuntime.dll" : L"LmxxfNrRuntime-Original.dll");
    module_ = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module_) { error_ = std::format("{} load failed win32={}", veyra::runtime::pathUtf8(path.filename()), GetLastError()); log::error("amd-nr", error_); return false; }
    const auto modelMode = reinterpret_cast<uint32_t (*)()>(GetProcAddress(module_, "VeyraLmxxfModelMode"));
    const auto assetsReady = reinterpret_cast<uint32_t (*)(const wchar_t*)>(GetProcAddress(module_, "VeyraLmxxfModelAssetsReady"));
    const auto controlsCompatible = reinterpret_cast<uint32_t (*)()>(GetProcAddress(module_, "VeyraLmxxfControlsCompatible"));
    if (!modelMode || !assetsReady || !controlsCompatible || modelMode() != (performance ? 0u : 1u)) {
        error_ = "AMD NR model module mismatch: install the complete Veyra lmxxf 0.44 runtime";
        log::error("amd-nr", error_); close(); return false;
    }
    const auto assets = directory / L"assets";
    if (!assetsReady(assets.c_str())) {
        error_ = performance
            ? "AMD NR Small model assets are incomplete; refusing silent fallback to the original model"
            : "AMD NR Original model assets are incomplete";
        log::error("amd-nr", error_); close(); return false;
    }
    const auto getApi = reinterpret_cast<decltype(&LmxxfNrGetApi)>(GetProcAddress(module_, "LmxxfNrGetApi"));
    if (!getApi) { error_ = "LmxxfNrGetApi export is missing"; log::error("amd-nr",error_); close(); return false; }
    api_.struct_size = sizeof(api_);
    int32_t status = getApi(LMXXF_NR_ABI_VERSION, &api_);
    if (status == LMXXF_NR_INVALID_ARGUMENT) { api_ = {}; api_.struct_size = LMXXF_NR_API_V1_SIZE; status = getApi(LMXXF_NR_ABI_VERSION, &api_); }
    if (status != LMXXF_NR_OK || api_.struct_size < LMXXF_NR_API_V1_SIZE || api_.abi_version != LMXXF_NR_ABI_VERSION ||
        !api_.QueryCapabilities || !api_.Create || !api_.Destroy || !api_.PrepareSession ||
        !api_.PrepareFrame || !api_.RecordInputs || !api_.EnqueueHip || !api_.RecordOutputs ||
        !api_.CancelUnsubmitted || !api_.Retire || !api_.ResetHistory || !api_.Drain || !api_.GetLastError) {
        error_ = std::format("invalid lmxxf ABI/function table code={}", status); log::error("amd-nr", error_); close(); return false;
    }
    caps_.struct_size = sizeof(caps_);
    if (!result(api_.QueryCapabilities(&caps_), "QueryCapabilities") || caps_.abi_version != LMXXF_NR_ABI_VERSION || !caps_.max_input_width || !caps_.max_input_height) { close(); return false; }
    // The add-on's sRGB input mode is incompatible with Veyra's linear FP16
    // contract. Runtime flags ignore that file key, but a process environment
    // override still reaches the upstream codec. Do not silently change it.
    const auto compatibleEnvironment=[this] {
        const auto* srgb=std::getenv("DLSS5_CODEC_SRGB");
        const auto* adaptive=std::getenv("DLSS5_VIT_ADAPTIVE");
        if((srgb&&std::string_view(srgb)=="1")||(!caps_.history_supported&&adaptive&&*adaptive&&std::string_view(adaptive)!="0"))return false;
        for(const auto* key:{"DLSS5_TEMPORAL_MODE","DLSS5_FAST_HISTORY","DLSS5_TEMPORAL_HISTORY_EXPERIMENT"}){
            const auto* value=std::getenv(key);
            if(value&&*value&&std::string_view(value)!="0")return false;
        }
        return true;
    };
    const auto rejectEnvironment=[&] {
        error_="Veyra AMD NR requires linear input and Veyra-owned history: set DLSS5_CODEC_SRGB, DLSS5_VIT_ADAPTIVE, DLSS5_TEMPORAL_MODE, DLSS5_FAST_HISTORY and DLSS5_TEMPORAL_HISTORY_EXPERIMENT to 0";
        log::error("amd-nr",error_);close();return false;
    };
    const int temporalMode=stagedTemporalMode(assets);
    if(temporalMode<0){
        error_="AMD NR flags file asks for an unsupported history/codec mode; only DLSS5_TEMPORAL_MODE=1 (Fast History) is admitted";
        log::error("amd-nr",error_);close();return false;
    }
    // Mode 1 makes the DLL's own check report incompatible by design; the
    // flags file was verified above and the host environment still is.
    const auto controlsAdmitted=[&]{return temporalMode==1||controlsCompatible()!=0;};
    if(!compatibleEnvironment()||!controlsAdmitted())return rejectEnvironment();
    // HIP reaches this process only after a child made its first calls on this
    // adapter (AmdHipPreflight.h, issue 88). The class that passed caps this
    // process from here on; when none passed AMD NR stays off instead of crashing.
    if (!amdhip::preflightExecutable().empty()) {
        const LUID adapter = device->GetAdapterLuid();
        const uint64_t luid = (uint64_t(uint32_t(adapter.HighPart)) << 32) | adapter.LowPart;
        const int current = gfx::gpuPriorityStatus().actual;
        // Probe at Realtime (highest class the process may later raise to, e.g. on fullscreen,
        // issue #88) so a later elevation cannot trigger an unhandled HIP crash in-process.
        // Preserve current < 0 (D3DKMT scheduling query unavailable) so ladder(-1) -> {0} stays reachable.
        const int probePriority = current < 0 ? current : std::max(current, int(gfx::GpuPriority::Realtime));
        const auto outcome = amdhip::preflightOnce(luid, probePriority);
        if (!outcome.ok) {
            error_ = "AMD HIP self-test failed, AMD NR stays off so playback continues (" + outcome.summary +
                     "). Update the AMD driver and send this log";
            log::error("amd-nr", error_); close(); return false;
        }
        if (outcome.priority > 0 && outcome.priority < int(gfx::GpuPriority::Realtime)) {
            gfx::setGpuPriorityComputeCap(gfx::GpuPriority(outcome.priority));
            log::warn("amd-nr", std::format("HIP failed at GPU scheduling class {} and passed at {}; capping process GPU priority to {} ({})",
                probePriority, outcome.priority, gfx::gpuPriorityStatus().actual, outcome.summary));
        } else {
            log::info("amd-nr", std::format("HIP self-test passed at GPU scheduling class {} ({})", outcome.priority, outcome.summary));
        }
    }
    LmxxfNrCreateInfo info{}; info.struct_size = sizeof(info); info.device = device; info.queue = queue;
    info.assets_directory = assets.c_str(); // flags=0: a failed network is never passed off as NR
    if (!result(api_.Create(&info, &context_), "Create") || !context_) { close(); return false; }
    // Create reads the runtime's local config. Recheck after it, not only the
    // inherited environment, before unsupported internal history can run.
    if(!compatibleEnvironment()||!controlsAdmitted())return rejectEnvironment();
    if (!result(api_.PrepareSession(context_), "PrepareSession")) { close(); return false; }
    queue_ = queue;
    static std::atomic<uint64_t> next{1}; session_ = next++;
    temporalMode_ = temporalMode; motionAbi_ = true; motionLogState_ = -1; motionLogCount_ = 0; motion_ = nullptr;
    device_ = device; queueRef_ = queue; directory_ = directory; performance_ = performance;
    log::info("amd-nr", std::format("lmxxf 0.44 model={} history={} ABI={} session={} maxInput={}x{}; module metadata admitted, HIP inference initializes on first frame", performance ? "Small" : "Original", temporalMode==1 ? "fast-history" : "off", api_.abi_version, session_, caps_.max_input_width, caps_.max_input_height));
    return true;
}
bool LmxxfNrBackend::admits(uint32_t w, uint32_t h) const {
    return ready() && w && h && w <= 2560 && h <= caps_.max_input_height && uint64_t(w)*h <= uint64_t(caps_.max_input_width)*caps_.max_input_height;
}
void LmxxfNrBackend::setMotion(ID3D12Resource* motion, uint32_t width, uint32_t height) {
    motion_ = nullptr;
    if (!motion || !width || !height) return;
    // Diagnostics: VEYRA_AMD_NR_MOTION=0 keeps static history, =-1 flips the
    // vector sign (to verify the current -> previous convention on hardware).
    const char* override = std::getenv("VEYRA_AMD_NR_MOTION");
    const std::string_view mode = override ? override : "";
    if (mode == "0") return;
    const float sign = mode == "-1" ? -1.f : 1.f;
    motion_ = motion; motionScaleX_ = sign / float(width); motionScaleY_ = sign / float(height);
}
bool LmxxfNrBackend::recordInputs(ID3D12GraphicsCommandList* list, ID3D12Resource* color, uint64_t frame, bool reset, float intensity) {
    if (!ready() || !list || !color) { error_ = "invalid lmxxf input job"; return false; }
    // A frame that failed between PrepareFrame and Retire (here, in the graph's submit,
    // in EnqueueHip or RecordOutputs) left its job behind; without this every later
    // frame was refused until the graph was rebuilt.
    if (job_.handle && !abandonJob("previous frame did not retire its job")) return false;
    const auto desc = color->GetDesc();
    if (!admits(uint32_t(desc.Width), desc.Height) || desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT) { error_ = "lmxxf NR needs linear RGBA16F, height <=1080 and <=1920x1080 pixels (width <=2560)"; log::error("amd-nr", error_); return false; }
    reset = reset || historyDirty_;
    if (reset && !result(api_.ResetHistory(context_), "ResetHistory")) return false;
    historyDirty_ = false;
    LmxxfNrFrameInfo info{}; info.struct_size = sizeof(info); info.session_id = session_;
    info.frame_id = frame; info.list_generation = frame; info.command_list = list;
    info.color = color; info.color_width = uint32_t(desc.Width); info.color_height = desc.Height;
    info.color_state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    // Veyra applies residual/protection/temporal controls after the full network output.
    if(!std::isfinite(intensity)) { error_ = "invalid model intensity"; return false; }
    info.flags = LMXXF_NR_FRAME_FLAG_STRENGTH; info.transfer_strength = std::clamp(intensity,0.f,1.f); info.color_strength = info.model_scale = 1;
    info.pre_exposure = info.exposure_scale = 1;
    // hand the frame's motion to Fast History. Without motion the
    // pre-motion struct size is sent, which every 0.44 runtime accepts.
    const bool withMotion = temporalMode_ == 1 && motion_ && motionAbi_;
    if (withMotion) {
        info.flags |= LMXXF_NR_FRAME_FLAG_MOTION; info.motion = motion_;
        info.motion_state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        info.motion_scale_x = motionScaleX_; info.motion_scale_y = motionScaleY_;
    } else {
        info.struct_size = LMXXF_NR_FRAME_INFO_V2_SIZE;
    }
    ID3D12Resource* const frameMotion = withMotion ? motion_ : nullptr;
    motion_ = nullptr; // per frame: the graph sets it again before the next input
    job_ = {}; job_.struct_size = sizeof(job_);
    int32_t prepared=api_.PrepareFrame(context_,&info,&job_);
    if (prepared == LMXXF_NR_INVALID_ARGUMENT && withMotion) {
        // A runtime without the motion fields (official package) rejects the
        // size or the flag: keep static Fast History rather than failing NR.
        char detail[512]{};
        if (api_.GetLastError) api_.GetLastError(detail, sizeof(detail));
        const std::string_view why = detail;
        if (why.find("struct_size") != std::string_view::npos || why.find("unknown flags") != std::string_view::npos) {
            motionAbi_ = false;
            log::warn("amd-nr", std::format("runtime has no motion ABI ({}); Fast History stays static", why));
            info.flags &= ~LMXXF_NR_FRAME_FLAG_MOTION; info.motion = nullptr;
            info.struct_size = LMXXF_NR_FRAME_INFO_V2_SIZE;
            prepared = api_.PrepareFrame(context_, &info, &job_);
        }
    }
    // Pre-exposure runtimes reject the V2 size; retry V1 only for that, so any other
    // invalid argument (color, state) keeps its own error instead of a second one.
    if (prepared == LMXXF_NR_INVALID_ARGUMENT && info.struct_size != LMXXF_NR_FRAME_INFO_V1_SIZE) {
        char detail[512]{};
        if (api_.GetLastError) api_.GetLastError(detail, sizeof(detail));
        if (std::string_view(detail).find("struct_size") != std::string_view::npos) {
            info.struct_size = LMXXF_NR_FRAME_INFO_V1_SIZE;
            prepared = api_.PrepareFrame(context_, &info, &job_);
        }
    }
    const int motionState = withMotion && motionAbi_ ? 1 : 0;
    if (prepared == LMXXF_NR_OK && temporalMode_ == 1 && motionState != motionLogState_ && motionLogCount_ < 8) {
        motionLogState_ = motionState; ++motionLogCount_;
        log::info("amd-nr", std::format("session={} frame={} fast-history motion={} scale={:.6f},{:.6f}", session_, frame,
            motionState ? "host-flow" : "static", motionScaleX_, motionScaleY_));
    }
    if (!result(prepared, "PrepareFrame")) return false;
    if (!job_.handle || !job_.private_output) {
        error_ = "PrepareFrame returned no job or output";
        if (job_.handle) (void)abandonJob(error_.c_str());
        return false;
    }
    auto* output = static_cast<ID3D12Resource*>(job_.private_output);
    const auto out = output->GetDesc();
    if (out.Format != desc.Format || out.Width != desc.Width || out.Height != desc.Height) {
        error_ = "lmxxf output format/extent differs from the linear input";
        (void)abandonJob(error_.c_str()); return false;
    }
    // The runtime now remembers these by pointer (see lastColor_ in the header).
    lastColor_ = color;
    if (frameMotion) lastMotion_ = frameMotion;
    if (!result(api_.RecordInputs(context_, job_.handle, list), "RecordInputs")) { (void)abandonJob("RecordInputs failed"); return false; }
    return true;
}
bool LmxxfNrBackend::abandonJob(const char* why) noexcept {
    if (!context_ || !job_.handle) { job_ = {}; enqueued_ = outputsRecorded_ = false; return true; }
    log::warn("amd-nr", std::format("session={} abandoning unretired job (enqueued={} outputs={}): {}",
        session_, enqueued_, outputsRecorded_, why ? why : ""));
    // Producer list or HIP work may already be on the session queue: wait for it
    // before the runtime forgets the job and reuses its resources.
    const bool drained = result(api_.Drain(context_), "Drain");
    const bool cancelled = result(api_.CancelUnsubmitted(context_, job_.handle), "CancelUnsubmitted");
    job_ = {}; enqueued_ = outputsRecorded_ = false;
    historyDirty_ = true; // the partial frame may have advanced Fast History
    if (!drained || !cancelled) faulted_ = true;
    return drained && cancelled;
}
bool LmxxfNrBackend::enqueue() {
    if (!job_.handle || enqueued_) { error_ = "EnqueueHip without a recorded job"; return false; }
    if (!result(api_.EnqueueHip(context_, job_.handle, queue_), "EnqueueHip")) { (void)abandonJob("EnqueueHip failed"); return false; }
    enqueued_ = true;
    if(!diagnosticsLogged_&&api_.GetStatus){
        char status[4096]{};
        if(api_.GetStatus(context_,status,sizeof(status))==LMXXF_NR_OK)
            log::info("amd-nr",std::format("first enqueue session={} runtime={}",session_,status));
        diagnosticsLogged_=true;
    }
    return true;
}
bool LmxxfNrBackend::recordOutputs(ID3D12GraphicsCommandList* list, ID3D12Resource* destination) {
    if (!job_.handle || !enqueued_ || !list || !destination) { error_ = "RecordOutputs without an enqueued job"; return false; }
    if (!result(api_.RecordOutputs(context_, job_.handle, list), "RecordOutputs")) { (void)abandonJob("RecordOutputs failed"); return false; }
    // The ABI leaves private_output shader-readable. Copy into Veyra's stable
    // linear layer output; the graph already transitioned destination to COPY_DEST.
    auto* source = static_cast<ID3D12Resource*>(job_.private_output);
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {source, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &b); list->CopyResource(destination, source);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter); list->ResourceBarrier(1, &b);
    outputsRecorded_ = true; return true;
}
bool LmxxfNrBackend::retireSubmitted() {
    if (!outputsRecorded_) return true;
    if (!result(api_.Retire(context_, job_.handle), "Retire")) { (void)abandonJob("Retire failed"); return false; }
    job_ = {}; enqueued_ = outputsRecorded_ = false; return true;
}
void LmxxfNrBackend::close() noexcept {
    if (context_) {
        // An enqueued job used to be left to Destroy; drain and cancel every state.
        if (job_.handle) (void)abandonJob("session closed");
        (void)result(api_.Drain(context_),"Drain"); (void)result(api_.Destroy(context_),"Destroy");
    }
    context_ = nullptr; queue_ = nullptr; job_ = {}; api_ = {}; caps_ = {};
    enqueued_ = outputsRecorded_ = diagnosticsLogged_ = historyDirty_ = faulted_ = false;
    if (module_) FreeLibrary(module_); module_ = nullptr;
    lastColor_.Reset(); lastMotion_.Reset(); queueRef_.Reset(); device_.Reset();
}

namespace {
std::mutex& parkMutex() { static std::mutex m; return m; }
std::unique_ptr<LmxxfNrBackend>& parkSlot() { static std::unique_ptr<LmxxfNrBackend> slot; return slot; }
}
bool LmxxfNrBackend::park(std::unique_ptr<LmxxfNrBackend> backend) {
    if (!backend) return false;
    // A graph torn down after a failed frame still holds that frame's job: drop it
    // rather than paying a full reopen for the next graph.
    if (backend->ready() && backend->job_.handle && !backend->abandonJob("graph rebuilt after a failed frame")) {
        log::info("amd-nr", "session not parked: leftover job could not be cancelled"); backend.reset(); return false;
    }
    if (!backend->idle()) { log::info("amd-nr", backend->faulted_ ? "session not parked: runtime reported a failure" : "session not parked: not idle"); backend.reset(); return false; }
    std::unique_ptr<LmxxfNrBackend> previous;
    {
        std::lock_guard lock(parkMutex());
        previous = std::move(parkSlot());
        log::info("amd-nr", std::format("session={} parked for the next graph (model={})", backend->session_,
            backend->performance_ ? "Small" : "Original"));
        parkSlot() = std::move(backend);
    }
    return true; // `previous` (if any) closes here, outside the lock
}
std::unique_ptr<LmxxfNrBackend> LmxxfNrBackend::takeParked(const ParkKey& key) {
    std::unique_ptr<LmxxfNrBackend> parked;
    {
        std::lock_guard lock(parkMutex());
        parked = std::move(parkSlot());
    }
    if (!parked) return nullptr;
    if (!(parked->parkKey() == key) || !parked->idle()) {
        log::info("amd-nr", std::format("parked session={} not reused: different device, queue, runtime or model", parked->session_));
        return nullptr; // closes the mismatching session
    }
    log::info("amd-nr", std::format("session={} reused across the graph rebuild (no reopen, no warm-up)", parked->session_));
    return parked;
}
void LmxxfNrBackend::releaseParked(const char* reason) {
    std::unique_ptr<LmxxfNrBackend> parked;
    {
        std::lock_guard lock(parkMutex());
        parked = std::move(parkSlot());
    }
    if (parked) log::info("amd-nr", std::format("parked session={} released ({})", parked->session_, reason ? reason : ""));
}
}
