#include "veyra/gfx/CommandSlotRing.h"
#include "FenceEventWait.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <thread>
#include <utility>

#include "veyra/Log.h"
#include "veyra/NgxResult.h"
#include "veyra/diagnostics/CpuStallTrace.h"
#include "veyra/diagnostics/DiagnosticTrace.h"
#include "veyra/diagnostics/FrameTrace.h"

namespace veyra::gfx {
namespace {
// The slot-ring timestamps are only read for VEYRA_PROFILE_SLOTS or verbose
// frame logs. The on-screen GPU stage times use diagnostics::GpuTimer, a
// different query heap. Recording and resolving this pair on every list still
// costs a timestamp query at both ends and a ResolveQueryData.
bool slotRingTimestamps() {
    static const bool profile = GetEnvironmentVariableW(L"VEYRA_PROFILE_SLOTS", nullptr, 0) > 0;
    return profile || veyra::log::verboseFrameLogs();
}

// Test injection (2.2.3 stabilisation P0-3/A3): VEYRA_TEST_SLOT_FENCE_STALL_MS=<ms> makes
// one acquire() behave as if its slot fence stayed incomplete for that long, after
// VEYRA_TEST_SLOT_FENCE_STALL_AFTER acquires (default 240). The owner thread stays
// blocked inside the wait exactly like a hung GPU slot, so the 8 s engine watchdog must
// report and write its dump. Fires once per process.
std::atomic<uint64_t> testAcquires{0};
std::atomic<bool> testStallDone{false};
uint32_t testFenceStallMs(){
    static const uint32_t ms=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_SLOT_FENCE_STALL_MS",v,16)?uint32_t(std::clamp(_wtoi(v),0,60000)):0u;}();
    return ms;
}
uint64_t testFenceStallAfter(){
    static const uint64_t n=[]{wchar_t v[16]{};return GetEnvironmentVariableW(L"VEYRA_TEST_SLOT_FENCE_STALL_AFTER",v,16)?uint64_t(std::max(0,_wtoi(v))):240ull;}();
    return n;
}
}

CommandSlotRing::~CommandSlotRing()
{
    shutdown();
}

bool CommandSlotRing::initialize(ID3D12Device* device,
                                 ID3D12CommandQueue* queue,
                                 ID3D12Fence* fence,
                                 HANDLE fenceEvent,
                                 uint32_t slotCount,
                                 Status& status)
{
    if (initialized_) {
        shutdown();
    }
    device_ = device;
    queue_ = queue;
    fence_ = fence;
    fenceEvent_ = fenceEvent;
    slotCount_ = slotCount;
    nextSlot_ = 0;
    cpuWaitCount_=0;cpuWaitMilliseconds_=0;submitCount_=0;

    if (device_ == nullptr || queue_ == nullptr || fence_ == nullptr || fenceEvent_ == nullptr || slotCount_ == 0) {
        status = Status::InvalidArgument;
        veyra::log::error("gfx", "slot-ring: invalid initialize arguments");
        return false;
    }

    D3D12_QUERY_HEAP_DESC timestampHeapDesc{};
    timestampHeapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    timestampHeapDesc.Count = slotCount_ * 2; // begin+end pair per slot
    timestampHeapDesc.NodeMask = 0;
    const HRESULT heapResult = device_->CreateQueryHeap(&timestampHeapDesc, IID_PPV_ARGS(&timestampHeap_));
    if (FAILED(heapResult)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("slot-ring: CreateQueryHeap failed hr={}", veyra::hresultString(heapResult)));
        return false;
    }
    UINT64 frequency = 0;
    const HRESULT freqResult = queue_->GetTimestampFrequency(&frequency);
    if(FAILED(freqResult)||frequency==0)return false;
    timestampFrequency_=frequency;
    D3D12_HEAP_PROPERTIES rh{};rh.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rb{};rb.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;rb.Width=slotCount_*2*sizeof(uint64_t);rb.Height=1;rb.DepthOrArraySize=1;rb.MipLevels=1;rb.SampleDesc.Count=1;rb.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if(FAILED(device_->CreateCommittedResource(&rh,D3D12_HEAP_FLAG_NONE,&rb,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&timingReadback_))))return false;
    veyra::log::info("gfx", std::format("slot-ring: timestamp heap created slots={} pairs={} frequencyHz={} freqQuery={}",
        slotCount_, timestampHeapDesc.Count, frequency, veyra::hresultString(freqResult)));

    slots_.resize(slotCount_);
    const auto commandType=queue_->GetDesc().Type;
    if(commandType!=D3D12_COMMAND_LIST_TYPE_DIRECT&&commandType!=D3D12_COMMAND_LIST_TYPE_COMPUTE){
        status=Status::InvalidArgument;veyra::log::error("gfx","slot-ring: unsupported queue type");return false;
    }
    for (uint32_t i = 0; i < slotCount_; ++i) {
        HRESULT result = device_->CreateCommandAllocator(commandType, IID_PPV_ARGS(&slots_[i].allocator));
        if (FAILED(result)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("slot-ring: CreateCommandAllocator slot={} failed hr={}", i, veyra::hresultString(result)));
            return false;
        }
        result = device_->CreateCommandList(0, commandType, slots_[i].allocator.Get(), nullptr, IID_PPV_ARGS(&slots_[i].list));
        if (SUCCEEDED(result)) slots_[i].list->SetName(std::format(L"Veyra slot {}", i).c_str());
        if (FAILED(result)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("slot-ring: CreateCommandList slot={} failed hr={}", i, veyra::hresultString(result)));
            return false;
        }
        // Command lists are created in the recording state; close them so
        // acquire() can reset them deterministically.
        result = slots_[i].list->Close();
        if (FAILED(result)) {
            status = Status::DeviceFailure;
            veyra::log::error("gfx", std::format("slot-ring: initial Close slot={} failed hr={}", i, veyra::hresultString(result)));
            return false;
        }
        slots_[i].fenceValue = 0;
    }

    initialized_ = true;
    veyra::log::info("gfx", std::format("slot-ring: initialized slots={}", slotCount_));
    return true;
}

void CommandSlotRing::shutdown()
{
    if (!initialized_) {
        return;
    }
    (void)waitIdle();
    slots_.clear();
    timestampHeap_.Reset();
    timingReadback_.Reset();
    cpuWaitCount_=0;cpuWaitMilliseconds_=0;submitCount_=0;
    initialized_ = false;
    veyra::log::info("gfx", "slot-ring: shutdown complete");
}

bool CommandSlotRing::rebindQueue(ID3D12CommandQueue* queue,Status& status){
    if(!initialized_||!queue){status=Status::InvalidArgument;return false;}
    if(queue==queue_)return true;
    const auto type=queue->GetDesc().Type;
    if(type!=D3D12_COMMAND_LIST_TYPE_DIRECT&&type!=D3D12_COMMAND_LIST_TYPE_COMPUTE){status=Status::InvalidArgument;return false;}
    for(const auto& slot:slots_)if(slot.recording){status=Status::InvalidArgument;log::error("gfx","queue-rebind rejected: command list still recording");return false;}
    // Local replacements leave the currently working ring intact on failure.
    std::vector<Slot> replacement(slotCount_);
    for(uint32_t i=0;i<slotCount_;++i){
        HRESULT hr=device_->CreateCommandAllocator(type,IID_PPV_ARGS(&replacement[i].allocator));
        if(SUCCEEDED(hr))hr=device_->CreateCommandList(0,type,replacement[i].allocator.Get(),nullptr,IID_PPV_ARGS(&replacement[i].list));
        if(SUCCEEDED(hr))hr=replacement[i].list->Close();
        if(FAILED(hr)){status=Status::DeviceFailure;log::error("gfx",std::format("queue-rebind lists slot={} hr=0x{:X}",i,unsigned(hr)));return false;}
        replacement[i].list->SetName(std::format(L"Veyra rebound slot {}",i).c_str());
    }
    ComPtr<ID3D12QueryHeap> heap;ComPtr<ID3D12Resource> readback;
    D3D12_QUERY_HEAP_DESC query{};query.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP;query.Count=slotCount_*2;
    UINT64 frequency=0;HRESULT hr=queue->GetTimestampFrequency(&frequency);
    if(SUCCEEDED(hr)&&frequency)hr=device_->CreateQueryHeap(&query,IID_PPV_ARGS(&heap));
    else if(SUCCEEDED(hr))hr=E_FAIL;
    D3D12_HEAP_PROPERTIES props{};props.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=slotCount_*2*sizeof(uint64_t);
    desc.Height=1;desc.DepthOrArraySize=1;desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if(SUCCEEDED(hr))hr=device_->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback));
    if(FAILED(hr)){status=Status::DeviceFailure;log::error("gfx",std::format("queue-rebind timestamps hr=0x{:X}",unsigned(hr)));return false;}
    if(!drainQueue()){status=Status::DeviceFailure;return false;}
    queue_=queue;slots_.swap(replacement);timestampHeap_=std::move(heap);timingReadback_=std::move(readback);
    timestampFrequency_=frequency;nextSlot_=0;gpuCommandTimesMs_.clear();gpuCommandTimesCursor_=0;
    status=Status::Ok;log::info("gfx",std::format("queue-rebind type={} frequencyHz={} nextFence={} slots={}",unsigned(type),frequency,nextFenceValue_,slotCount_));
    return true;
}

ID3D12GraphicsCommandList* CommandSlotRing::acquire(uint32_t slot, Status& status)
{
    if (!initialized_ || slot >= slotCount_) {
        status = Status::InvalidArgument;
        veyra::log::error("gfx", std::format("slot-ring: acquire slot={} out of range", slot));
        return nullptr;
    }
    diagnostics::CpuStallTrace trace("slot-acquire-stall", slot, 30.0);
    Slot& target = slots_[slot];
    if(const uint32_t stallMs=testFenceStallMs();stallMs&&!testStallDone.load()&&
       testAcquires.fetch_add(1)+1>=testFenceStallAfter()&&!testStallDone.exchange(true)){
        veyra::log::warn("gfx",std::format("slot-ring: test injection holds slot={} as if its fence were incomplete for {} ms (VEYRA_TEST_SLOT_FENCE_STALL_MS)",slot,stallMs));
        const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(stallMs);
        // Same 25 ms slices as the real wait below, and like it nothing else runs here.
        while(std::chrono::steady_clock::now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(25));
        veyra::log::warn("gfx",std::format("slot-ring: test injection released slot={}",slot));
        trace.mark("injectedHold");
    }
    const uint64_t completed = fence_->GetCompletedValue();
    trace.mark("fenceQuery");
    if(completed==UINT64_MAX){status=Status::DeviceFailure;veyra::log::error("gfx",std::format("slot-ring: removed-device fence sentinel slot={} removedReason=0x{:X}",slot,unsigned(device_->GetDeviceRemovedReason())));return nullptr;}
    if (target.fenceValue != 0) {
        if (completed < target.fenceValue) {
            const HRESULT waitResult = fence_->SetEventOnCompletion(target.fenceValue, fenceEvent_);
            trace.mark("setFenceEvent");
            if (FAILED(waitResult)) {
                status = Status::DeviceFailure;
                veyra::log::error("gfx", std::format("slot-ring: SetEventOnCompletion slot={} failed hr={}", slot, veyra::hresultString(waitResult)));
                return nullptr;
            }
            ++cpuWaitCount_;
            const auto waitStart=std::chrono::steady_clock::now();
            // 25 ms slices instead of one 10 s sleep notice a removed device at once.
            // Nothing else runs inside the wait: the engine watchdog keeps seeing a
            // stuck slot (8 s dump) and no presentation slips into a half-recorded
            // graph (2.2.3 stabilisation P0-3/A3).
            const auto wait = detail::waitForFenceEvent(device_, fence_, fenceEvent_, target.fenceValue, 10000);
            cpuWaitMilliseconds_+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-waitStart).count();
            trace.mark("fenceWait");
            if (wait != WAIT_OBJECT_0) {
                status = Status::DeviceFailure;
                veyra::log::error("gfx", std::format("slot-ring: fence wait slot={} waitResult={} fenceValue={} removedReason=0x{:X}", slot, wait, target.fenceValue, unsigned(device_->GetDeviceRemovedReason())));
                return nullptr;
            }
        }
    }

    if(target.timed && timingReadback_ && slotRingTimestamps()) {
        uint64_t* data=nullptr;D3D12_RANGE range{slot*2*sizeof(uint64_t),(slot*2+2)*sizeof(uint64_t)};
        if(SUCCEEDED(timingReadback_->Map(0,&range,reinterpret_cast<void**>(&data)))) {
            const uint64_t begin=data[slot*2],end=data[slot*2+1];
            if(end>=begin){const double ms=double(end-begin)*1000.0/timestampFrequency_;if(gpuCommandTimesMs_.size()<16384)gpuCommandTimesMs_.push_back(ms);else gpuCommandTimesMs_[gpuCommandTimesCursor_++%16384]=ms;if(!target.label.empty()&&veyra::log::verboseFrameLogs())veyra::log::info("gpu-profile",std::format("{} {:.4f} ms",target.label,ms));}
            D3D12_RANGE empty{0,0};timingReadback_->Unmap(0,&empty);
        }target.timed=false;target.label.clear();
    }
    target.timed=false;
    trace.mark("timingReadback");
    HRESULT result = target.allocator->Reset();
    trace.mark("allocatorReset");
    if (FAILED(result)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("slot-ring: allocator reset slot={} failed hr={}", slot, veyra::hresultString(result)));
        return nullptr;
    }
    result = target.list->Reset(target.allocator.Get(), nullptr);
    trace.mark("listReset");
    if (FAILED(result)) {
        status = Status::DeviceFailure;
        veyra::log::error("gfx", std::format("slot-ring: list reset slot={} failed hr={}", slot, veyra::hresultString(result)));
        return nullptr;
    }
    target.recording=true;
    target.submissionTrace={};
    if(slotRingTimestamps()) target.list->EndQuery(timestampHeap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot*2);
    return target.list.Get();
}

void CommandSlotRing::traceNextSubmission(uint32_t slot,pipeline::FrameIdentity identity,const char* stage,const char* frameKind) {
    if(diagnostics::detailedTimingTraceActive())slots_[slot].submissionTrace={identity,stage,frameKind};
}

bool CommandSlotRing::submitAndSignal(uint32_t slot)
{
    if (!initialized_ || slot >= slotCount_) {
        veyra::log::error("gfx", std::format("slot-ring: submit slot={} out of range", slot));
        return false;
    }
    Slot& target = slots_[slot];

    if(slotRingTimestamps()){
        target.list->EndQuery(timestampHeap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot*2+1);
        target.list->ResolveQueryData(timestampHeap_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,slot*2,2,timingReadback_.Get(),slot*2*sizeof(uint64_t));
        target.timed=true;
    }else target.timed=false;
    const auto trace=std::exchange(target.submissionTrace,SubmissionTrace{});
    const auto closeBegin=trace.stage?diagnostics::traceHostNow():0;
    const HRESULT closeResult = target.list->Close();target.recording=false;
    if (FAILED(closeResult)) {
        veyra::log::error("gfx", std::format("slot-ring: close slot={} failed hr={}", slot, veyra::hresultString(closeResult)));
        return false;
    }
    ID3D12CommandList* lists[] = { target.list.Get() };
    const auto submitBegin=trace.stage?diagnostics::traceHostNow():0;
    queue_->ExecuteCommandLists(1, lists);
    const auto submitEnd=trace.stage?diagnostics::traceHostNow():0;

    const uint64_t value = nextFenceValue_++;
    const HRESULT signalResult = queue_->Signal(fence_, value);
    if (FAILED(signalResult)) {
        veyra::log::error("gfx", std::format("slot-ring: signal slot={} failed hr={}", slot, veyra::hresultString(signalResult)));
        return false;
    }
    target.fenceValue = value;
    ++submitCount_;
    if(trace.stage){
        diagnostics::FrameTraceEvent event{};
        event.kind=diagnostics::TraceKind::GpuSubmit;
        event.identity=trace.identity;
        event.stage=trace.stage;
        event.frameKind=trace.frameKind;
        event.fence=value;
        event.arrivalHost=closeBegin;
        event.host100ns=submitBegin;
        event.processHost=submitEnd;
        diagnostics::recordPrivateFrame(event);
    }
    return true;
}

uint32_t CommandSlotRing::inFlightCount() const
{
    if (!initialized_ || fence_ == nullptr) {
        return 0;
    }
    const uint64_t completed = fence_->GetCompletedValue();
    uint32_t count = 0;
    for (const Slot& slot : slots_) {
        if (slot.fenceValue != 0 && slot.fenceValue > completed) {
            ++count;
        }
    }
    return count;
}

bool CommandSlotRing::discardRecording(){
    bool ok=true;for(uint32_t i=0;i<slots_.size();++i){auto& s=slots_[i];if(s.recording){const HRESULT hr=s.list->Close();s.recording=false;s.timed=false;s.label.clear();veyra::log::info("gfx",std::format("discard unsubmitted command list slot={} hr=0x{:X}",i,unsigned(hr)));if(FAILED(hr)){s.list.Reset();const HRESULT created=device_->CreateCommandList(0,queue_->GetDesc().Type,s.allocator.Get(),nullptr,IID_PPV_ARGS(&s.list));if(FAILED(created)||FAILED(s.list->Close()))ok=false;}}}return ok;
}
bool CommandSlotRing::drainQueue()
{
    // s10: waitIdle() only waits for ALREADY-signaled values. The last
    // Present is submitted after the final signal, so its queue operation is
    // not covered by waitIdle. This enqueues a FRESH signal (queue-ordered
    // after everything previously submitted, including the last Present) and
    // waits for it. Without this, the D3D12 debug layer reports
    // ID3D12Resource final-release with GPU operations in-flight at
    // swapchain release (message id=921, RaiseException 0x87D via
    // KERNELBASE; observed t10-L1 2026-09-04).
    if (!initialized_) {
        return true;
    }
    const uint64_t value = nextFenceValue_++;
    const HRESULT signalResult = queue_->Signal(fence_, value);
    if (FAILED(signalResult)) {
        veyra::log::error("gfx", std::format("slot-ring: drainQueue signal failed hr={}", veyra::hresultString(signalResult)));
        return false;
    }
    const HRESULT setResult = fence_->SetEventOnCompletion(value, fenceEvent_);
    if (FAILED(setResult)) {
        veyra::log::error("gfx", std::format("slot-ring: drainQueue SetEventOnCompletion failed hr={}", veyra::hresultString(setResult)));
        return false;
    }
    const auto wait = detail::waitForFenceEvent(device_, fence_, fenceEvent_, value, 30000);
    if (wait != WAIT_OBJECT_0) {
        veyra::log::error("gfx", std::format("slot-ring: drainQueue wait={} fenceValue={} completed={}", wait, value, fence_->GetCompletedValue()));
        return false;
    }
    veyra::log::info("gfx", std::format("slot-ring: drainQueue completed fenceValue={} (covers post-Present queue ops)", value));
    return true;
}

bool CommandSlotRing::waitIdle()
{
    if (!initialized_) {
        return true;
    }
    uint64_t highest = 0;
    for (const Slot& slot : slots_) {
        if (slot.fenceValue > highest) {
            highest = slot.fenceValue;
        }
    }
    if (highest == 0) {
        return true;
    }
    const auto completed=fence_->GetCompletedValue();
    if(completed==UINT64_MAX){veyra::log::error("gfx",std::format("slot-ring: drain refused removed-device fence sentinel removedReason=0x{:X}",unsigned(device_->GetDeviceRemovedReason())));return false;}
    if (completed >= highest) {
        return true;
    }
    const HRESULT setResult = fence_->SetEventOnCompletion(highest, fenceEvent_);
    if (FAILED(setResult)) {
        veyra::log::error("gfx", std::format("slot-ring: waitIdle SetEventOnCompletion failed hr={}", veyra::hresultString(setResult)));
        return false;
    }
    const auto wait = detail::waitForFenceEvent(device_, fence_, fenceEvent_, highest, 30000);
    if (wait != WAIT_OBJECT_0) {
        veyra::log::error("gfx", std::format("slot-ring: waitIdle wait={} fenceValue={} completed={}", wait, highest, fence_->GetCompletedValue()));
        return false;
    }
    return fence_->GetCompletedValue()!=UINT64_MAX&&SUCCEEDED(device_->GetDeviceRemovedReason());
}

uint32_t CommandSlotRing::timestampQueryIndex(uint32_t slot, bool end) const
{
    return slot * 2 + (end ? 1u : 0u);
}

bool CommandSlotRing::exerciseAll()
{
    if (!initialized_) {
        veyra::log::error("gfx", "slot-ring: exerciseAll before initialize");
        return false;
    }
    for (uint32_t slot = 0; slot < slotCount_; ++slot) {
        Status status = Status::Ok;
        ID3D12GraphicsCommandList* list = acquire(slot, status);
        if (list == nullptr) {
            return false;
        }
        list->EndQuery(timestampHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestampQueryIndex(slot, false));
        list->EndQuery(timestampHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, timestampQueryIndex(slot, true));
        if (!submitAndSignal(slot)) {
            return false;
        }
        veyra::log::info("gfx", std::format("slot-ring: slot={} recorded timestamp pair [{}..{}] and signaled fenceValue={}",
            slot, timestampQueryIndex(slot, false), timestampQueryIndex(slot, true), slots_[slot].fenceValue));
    }
    if (!waitIdle()) {
        return false;
    }
    veyra::log::info("gfx", std::format("slot-ring: exercised {} slots acquire->timestamps->submit->signal->waitIdle ok", slotCount_));
    return true;
}

} // namespace veyra::gfx
