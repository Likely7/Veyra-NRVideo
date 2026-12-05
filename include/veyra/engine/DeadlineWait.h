#pragma once
#include <windows.h>
#include <algorithm>
#include <chrono>
#include "veyra/Log.h"
#include "veyra/engine/PresentLatency.h"
namespace veyra::engine {
class DeadlineWait {
public:
    DeadlineWait(){
        timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer_){const auto code=GetLastError();timer_=CreateWaitableTimerExW(nullptr,nullptr,0,TIMER_ALL_ACCESS);log::warn("scheduler","high resolution wait timer unavailable; error="+std::to_string(code));}
        else log::info("scheduler","high resolution waitable timer active; no global timer resolution changes");
    }
    ~DeadlineWait(){if(timer_)CloseHandle(timer_);}
    DeadlineWait(const DeadlineWait&)=delete;
    DeadlineWait& operator=(const DeadlineWait&)=delete;
    static int64_t now100ns(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()/100;}
    // A bounded tail for an already-ready frame. Return to the owner on a
    // new source/fence/control event, so precision never delays input or stop.
    // Long waits still sleep; this is not used for fence/capacity polling.
    template<class Cancel>
    bool until(int64_t deadline,HANDLE wakeEvent,HANDLE secondEvent,Cancel&& cancelled,HANDLE thirdEvent=nullptr){
        // 2.2.4: the high-resolution timer wakes within about 0.18 ms, so the
        // busy tail is 0.20 ms (kPreciseWakeTail100ns) instead of a 1 ms spin.
        thirdEventWoke_=false;
        constexpr int64_t tail100ns=kPreciseWakeTail100ns;
        auto remaining=deadline-now100ns();
        if(remaining<=0||cancelled())return false;
        if(remaining>tail100ns){
            const bool sourceWoke=slice(std::min(1.0,double(remaining-tail100ns)/10000),wakeEvent,secondEvent,thirdEvent);
            if(sourceWoke||eventWoke_)return sourceWoke;
            remaining=deadline-now100ns();
            if(remaining>tail100ns)return false;
        }
        unsigned polls=0;
        while(now100ns()<deadline){
            if((polls++&31)==0){
                if(cancelled())return false;
                if(wakeEvent&&WaitForSingleObject(wakeEvent,0)==WAIT_OBJECT_0)return true;
                if(secondEvent&&WaitForSingleObject(secondEvent,0)==WAIT_OBJECT_0)return false;
                if(thirdEvent&&WaitForSingleObject(thirdEvent,0)==WAIT_OBJECT_0){thirdEventWoke_=true;return false;}
            }
            YieldProcessor();
        }
        return false;
    }
    // True when the most recent until()/slice() consumed thirdEvent (e.g., DXGI's
    // frame-latency waitable semaphore). Callers MUST forward this to PresentSink
    // so capacityAcquired_ tracks the decremented semaphore count.
    bool thirdEventWoke() const { return thirdEventWoke_; }
    // Waits for the timer or, when supplied, an external event (capture
    // sample arrival). Returns true when the event fired first.
    // A second/third event (GPU fence / DXGI capacity) also ends the wait; only
    // the first event decides the return value.
    bool slice(double milliseconds=1,HANDLE wakeEvent=nullptr,HANDLE secondEvent=nullptr,HANDLE thirdEvent=nullptr){
        return timerWait(std::clamp(milliseconds,0.05,2.0),wakeEvent,secondEvent,thirdEvent);
    }
    // The owner has no pending GPU or presentation work. An arriving source
    // frame wakes immediately, and the timer bounds time spent waiting for control.
    bool waitForIdleSource(HANDLE sourceEvent){
        if(!sourceEvent)return slice();
        if(!timer_){thirdEventWoke_=false;eventWoke_=WaitForSingleObject(sourceEvent,1)==WAIT_OBJECT_0;return eventWoke_;}
        return timerWait(4.0,sourceEvent,nullptr,nullptr);
    }
private:
    bool timerWait(double milliseconds,HANDLE wakeEvent,HANDLE secondEvent,HANDLE thirdEvent){
        eventWoke_=false;
        thirdEventWoke_=false;
        if(!timer_){Sleep(1);return false;}
        LARGE_INTEGER due;due.QuadPart=-std::max<LONGLONG>(1,static_cast<LONGLONG>(milliseconds*10000));
        if(!SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE)){log::error("scheduler","SetWaitableTimer error="+std::to_string(GetLastError()));return false;}
        HANDLE handles[4]{};
        DWORD count=0;
        DWORD wakeIndex=UINT_MAX;
        DWORD thirdIndex=UINT_MAX;
        if(wakeEvent){wakeIndex=count;handles[count++]=wakeEvent;}
        if(secondEvent)handles[count++]=secondEvent;
        if(thirdEvent){thirdIndex=count;handles[count++]=thirdEvent;}
        const DWORD timerIndex=count;
        handles[count++]=timer_;
        const auto result=count==1?WaitForSingleObject(timer_,10):WaitForMultipleObjects(count,handles,FALSE,10);
        if(result>=WAIT_OBJECT_0&&result<WAIT_OBJECT_0+timerIndex){
            eventWoke_=true;
            if(thirdIndex!=UINT_MAX&&result==WAIT_OBJECT_0+thirdIndex)thirdEventWoke_=true;
            return result==WAIT_OBJECT_0+wakeIndex;
        }
        if(result!=WAIT_OBJECT_0+timerIndex)log::warn("scheduler","wait result="+std::to_string(result));
        return false;
    }
    HANDLE timer_=nullptr;bool eventWoke_=false;bool thirdEventWoke_=false;
};
}
