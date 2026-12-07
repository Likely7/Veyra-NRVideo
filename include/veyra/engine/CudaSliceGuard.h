#pragma once
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <windows.h>

namespace veyra::engine {
// HAGS CUDA time-slice guard for native VFG (2026-12-06, claude/vfg-smooth-20261206).
//
// Measured on RTX 5070 with hardware-accelerated GPU scheduling (54-minute DxgKrnl
// ETW, reports/claude-vfg-stutter-locate-20261206): once VFG's CUDA work starts a run
// segment, a graphics packet that arrives within the first ~2.06 ms waits until that
// slice ends (~2.16 ms) and runs at once after it. A packet that arrives ~1.97 ms in
// (8 of 9 cases at 1.969-1.975 ms, one at 2.10 ms) can be missed by the scheduler and
// then waits for the whole VFG batch: the frame was presented on time but reached the
// screen ~13.5 ms late, the only Veyra-side >=30 ms gap left on G-SYNC (0-3 per 10 min).
//
// The presenter therefore holds a Present (and a prepared blit) that would go out
// inside a window around that point until just after it. Packets sent earlier in the
// slice would wait for its end anyway, so holding to the window's end costs at most a
// few tenths of a millisecond of GPU start time, on the few percent of frames that fall
// in the window. The CUDA run start is the VFG worker's host-clock observation of its
// producer fence (VfgBackend::cudaRunStartHost100ns), so the window is in host time.
//
// VEYRA_TEST_CUDA_SLICE_GUARD=0 turns the guard off; "lo,hi" (ms) sets the window.
// VEYRA_TEST_CUDA_SLICE_PROBE_MS=x (test only) instead holds every packet that would
// go out less than x ms into a CUDA run until exactly x ms, to sweep for the race.
struct CudaSliceGuard {
    bool enabled=true;
    int64_t lo100ns=11000,hi100ns=23000;
    int64_t probe100ns=0;

    // Time to hold the packet until, or 0 to send it now.
    int64_t holdUntil(int64_t runStart,int64_t now)const{
        if(runStart<=0||now<runStart)return 0;
        const int64_t into=now-runStart;
        if(probe100ns>0)return into<probe100ns?runStart+probe100ns:0;
        if(!enabled)return 0;
        return into>=lo100ns&&into<hi100ns?runStart+hi100ns:0;
    }

    static CudaSliceGuard fromEnvironment(){
        CudaSliceGuard g;
        wchar_t value[64]{};
        if(GetEnvironmentVariableW(L"VEYRA_TEST_CUDA_SLICE_GUARD",value,64)>0){
            if(value[0]==L'0'&&value[1]==0)g.enabled=false;
            else{
                wchar_t* end=nullptr;
                const double lo=std::wcstod(value,&end);
                if(end&&*end==L','){
                    const double hi=std::wcstod(end+1,nullptr);
                    if(lo>=0&&hi>lo&&hi<=8.0){g.lo100ns=int64_t(lo*10000.0);g.hi100ns=int64_t(hi*10000.0);}
                }
            }
        }
        if(GetEnvironmentVariableW(L"VEYRA_TEST_CUDA_SLICE_PROBE_MS",value,64)>0){
            const double probe=std::wcstod(value,nullptr);
            if(probe>0&&probe<=8.0)g.probe100ns=int64_t(probe*10000.0);
        }
        return g;
    }
};
}
