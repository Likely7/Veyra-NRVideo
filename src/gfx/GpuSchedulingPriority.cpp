#include "veyra/gfx/GpuSchedulingPriority.h"
#include "veyra/Log.h"
#include <windows.h>
#include <format>
#include <mutex>

namespace veyra::gfx {
namespace {
using GetPriority=LONG(WINAPI*)(HANDLE,int*);
using SetPriority=LONG(WINAPI*)(HANDLE,int);
struct Api {
    // Documented gdi32 exports, loaded from the Windows system directory.
    HMODULE module=LoadLibraryExW(L"gdi32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    GetPriority get=module?reinterpret_cast<GetPriority>(GetProcAddress(module,"D3DKMTGetProcessSchedulingPriorityClass")):nullptr;
    SetPriority set=module?reinterpret_cast<SetPriority>(GetProcAddress(module,"D3DKMTSetProcessSchedulingPriorityClass")):nullptr;
    ~Api(){if(module)FreeLibrary(module);}
};
std::mutex mutex;
GpuPriorityStatus current;
// Hard compatibility caps: apply even to manual user overrides (AMD HIP crash prevention,
// explicit obsCompat=="on", Douyin live companion).
GpuPriority cap=GpuPriority::Realtime;
GpuPriority computeCap=GpuPriority::Realtime;
GpuPriority areaFgCap=GpuPriority::Realtime;
// Automatic-only caps: only apply when current.automatic == true; manual Normal/High/Realtime
// is a hard user override that autoCap, overloadCap, and autoCompatCap must never demote.
GpuPriority autoCompatCap=GpuPriority::Realtime;
GpuPriority overloadCap=GpuPriority::Realtime;
GpuPriority autoCap=GpuPriority::High;
GpuPriorityHoldReason overloadReason=GpuPriorityHoldReason::None;
GpuPriorityHoldReason autoHoldReason=GpuPriorityHoldReason::AutoPending;
GpuPriority lower(GpuPriority a,GpuPriority b){return int(a)<=int(b)?a:b;}
GpuPriority compatCap(){return lower(lower(cap,computeCap),areaFgCap);}
GpuPriority autoOnlyCap(){return current.automatic?lower(lower(autoCap,overloadCap),autoCompatCap):GpuPriority::Realtime;}
GpuPriority effective(){return lower(current.requested,lower(compatCap(),autoOnlyCap()));}
void publish(GpuPriorityState state,int actual,uint32_t status){
    const bool computeCapped=int(computeCap)<int(current.requested);
    const bool areaFgCapped=int(areaFgCap)<int(current.requested);
    const bool coRunningCapped=int(cap)<int(current.requested)||(current.automatic&&int(autoCompatCap)<int(current.requested));
    const bool overloaded=current.automatic&&int(overloadCap)<int(current.requested);
    const bool autoHeld=current.automatic&&int(autoCap)<int(current.requested);
    // Below the request because of a compatibility or overload cap; automatic Realtime hold
    // is reported separately via autoHeld.
    const bool capped=computeCapped||areaFgCapped||coRunningCapped||overloaded;
    const auto nextOverloadReason=overloaded?overloadReason:GpuPriorityHoldReason::None;
    const auto nextAutoHoldReason=autoHeld?autoHoldReason:GpuPriorityHoldReason::None;
    if(current.state==state&&current.actual==actual&&current.status==status&&
       current.capped==capped&&current.computeCapped==computeCapped&&current.areaFgCapped==areaFgCapped&&
       current.coRunningCapped==coRunningCapped&&current.overloadCapped==overloaded&&
       current.autoHeld==autoHeld&&current.overloadReason==nextOverloadReason&&
       current.autoHoldReason==nextAutoHoldReason)return;
    current.state=state;current.actual=actual;current.status=status;
    current.capped=capped;current.computeCapped=computeCapped;current.areaFgCapped=areaFgCapped;
    current.coRunningCapped=coRunningCapped;current.overloadCapped=overloaded;
    current.autoHeld=autoHeld;current.overloadReason=nextOverloadReason;
    current.autoHoldReason=nextAutoHoldReason;++current.revision;
    log::info("gpu-priority",std::format(
        "requested={} automatic={} actual={} state={} ntstatus=0x{:08X} cap={} computeCap={} areaFgCap={} autoCompatCap={} overloadCap={} autoCap={} overloadReason={} autoHoldReason={}",
        int(current.requested),current.automatic,actual,int(state),status,int(cap),int(computeCap),int(areaFgCap),int(autoCompatCap),
        int(overloadCap),int(autoCap),unsigned(nextOverloadReason),unsigned(nextAutoHoldReason)));
}
void applyLocked(){
    static Api api;
    if(!api.get||!api.set){publish(GpuPriorityState::Unavailable,-1,ERROR_PROC_NOT_FOUND);return;}
    const auto wanted=effective();
    int before=-1,after=-1;
    const auto query=api.get(GetCurrentProcess(),&before);
    if(query<0){
        // WDDM has no process scheduling record before the first GPU context.
        publish(uint32_t(query)==0xC000000Du?GpuPriorityState::Pending:GpuPriorityState::Rejected,-1,uint32_t(query));return;
    }
    // Query first and avoid a redundant scheduler call when the requested
    // class is already in effect, including after a device reopen.
    if(before==int(wanted)){
        publish(GpuPriorityState::Applied,before,0);return;
    }
    auto set=api.set(GetCurrentProcess(),int(wanted));
    auto verify=api.get(GetCurrentProcess(),&after);
    // If Windows refuses an explicitly selected Realtime class, retain the
    // existing High fallback and report Rejected with the actual class.
    if(wanted==GpuPriority::Realtime&&(set<0||verify<0||after!=int(wanted))){
        const auto refused=set<0?set:verify;
        set=api.set(GetCurrentProcess(),int(GpuPriority::High));
        verify=api.get(GetCurrentProcess(),&after);
        publish(GpuPriorityState::Rejected,verify>=0?after:before,uint32_t(refused));
        return;
    }
    publish(set>=0&&verify>=0&&after==int(wanted)?GpuPriorityState::Applied:GpuPriorityState::Rejected,
        verify>=0?after:before,uint32_t(set<0?set:verify));
}
}
void requestGpuPriority(GpuPriority priority,bool automatic){
    if(priority!=GpuPriority::Normal&&priority!=GpuPriority::High&&priority!=GpuPriority::Realtime)return;
    std::lock_guard lock(mutex);
    if(current.requested!=priority||current.automatic!=automatic){current.requested=priority;current.automatic=automatic;++current.revision;}
    applyLocked();
}
void setGpuPriorityAutoRealtime(bool confirmed,GpuPriorityHoldReason reason){
    std::lock_guard lock(mutex);
    const auto value=confirmed?GpuPriority::Realtime:GpuPriority::High;
    const auto nextReason=confirmed?GpuPriorityHoldReason::None:reason;
    if(autoCap==value&&autoHoldReason==nextReason)return;
    autoCap=value;autoHoldReason=nextReason;++current.revision;
    applyLocked();
}
void applyRequestedGpuPriority(){std::lock_guard lock(mutex);applyLocked();}
void setGpuPriorityCap(GpuPriority value){
    if(value!=GpuPriority::Normal&&value!=GpuPriority::High&&value!=GpuPriority::Realtime)return;
    std::lock_guard lock(mutex);
    if(cap==value)return;
    cap=value;++current.revision;
    applyLocked();
}
void setGpuPriorityAutoCap(GpuPriority value){
    if(value!=GpuPriority::Normal&&value!=GpuPriority::High&&value!=GpuPriority::Realtime)return;
    std::lock_guard lock(mutex);
    if(autoCompatCap==value)return;
    autoCompatCap=value;++current.revision;
    applyLocked();
}
void setGpuPriorityComputeCap(GpuPriority value){
    if(value!=GpuPriority::Normal&&value!=GpuPriority::High&&value!=GpuPriority::Realtime)return;
    std::lock_guard lock(mutex);
    if(computeCap==value)return;
    computeCap=value;++current.revision;
    applyLocked();
}
void setGpuPriorityAreaFgCap(bool on){
    std::lock_guard lock(mutex);
    const auto value=on?GpuPriority::High:GpuPriority::Realtime;
    if(areaFgCap==value)return;
    areaFgCap=value;++current.revision;
    applyLocked();
}
void setGpuPriorityOverloadCap(GpuPriority value,GpuPriorityHoldReason reason){
    if(value!=GpuPriority::Normal&&value!=GpuPriority::High&&value!=GpuPriority::Realtime)return;
    std::lock_guard lock(mutex);
    const auto nextReason=value==GpuPriority::Realtime?GpuPriorityHoldReason::None:reason;
    if(overloadCap==value&&overloadReason==nextReason)return;
    overloadCap=value;overloadReason=nextReason;++current.revision;
    applyLocked();
}
GpuPriorityStatus gpuPriorityStatus(){std::lock_guard lock(mutex);return current;}
}
