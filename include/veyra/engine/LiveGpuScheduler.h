#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <new>
#include <thread>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace veyra::engine {
// Callable stored in the scheduler slot. The live presentation step captures
// the whole playback frame (about a kilobyte of references and by-value
// state). std::function heap-allocates that every submitted frame; these
// slots are allocated once with the scheduler.
template<class Signature, std::size_t Capacity>
class InplaceFunction;

template<class R, class... Args, std::size_t Capacity>
class InplaceFunction<R(Args...), Capacity> {
public:
    InplaceFunction() = default;
    InplaceFunction(const InplaceFunction&) = delete;
    InplaceFunction& operator=(const InplaceFunction&) = delete;
    InplaceFunction(InplaceFunction&& other) noexcept { moveFrom(other); }
    InplaceFunction& operator=(InplaceFunction&& other) noexcept {
        if (this != &other) { reset(); moveFrom(other); }
        return *this;
    }
    ~InplaceFunction() { reset(); }

    template<class F>
    void emplace(F&& fn) {
        using T = std::decay_t<F>;
        static_assert(sizeof(T) <= Capacity, "callable exceeds the scheduler slot");
        static_assert(alignof(T) <= alignof(std::max_align_t), "callable alignment exceeds the scheduler slot");
        reset();
        ::new (static_cast<void*>(storage_)) T(std::forward<F>(fn));
        invoke_ = [](void* p, Args... args) -> R { return (*static_cast<T*>(p))(std::forward<Args>(args)...); };
        destroy_ = [](void* p) noexcept { static_cast<T*>(p)->~T(); };
        move_ = [](void* dst, void* src) noexcept {
            ::new (dst) T(std::move(*static_cast<T*>(src)));
            static_cast<T*>(src)->~T();
        };
    }

    explicit operator bool() const { return invoke_ != nullptr; }
    R operator()(Args... args) { return invoke_(storage_, std::forward<Args>(args)...); }

    void reset() noexcept {
        if (!destroy_) return;
        destroy_(storage_);
        destroy_ = nullptr;
        invoke_ = nullptr;
        move_ = nullptr;
    }

private:
    void moveFrom(InplaceFunction& other) noexcept {
        if (!other.move_) return;
        other.move_(storage_, other.storage_);
        invoke_ = other.invoke_;
        destroy_ = other.destroy_;
        move_ = other.move_;
        other.invoke_ = nullptr;
        other.destroy_ = nullptr;
        other.move_ = nullptr;
    }

    alignas(std::max_align_t) unsigned char storage_[Capacity]{};
    R (*invoke_)(void*, Args...) = nullptr;
    void (*destroy_)(void*) noexcept = nullptr;
    void (*move_)(void*, void*) noexcept = nullptr;
};

// All steps execute on the graph owner. Waiting is represented as a deadline,
// never a sleeping callback; each queued entry retains one batch lease.
class LiveGpuScheduler {
public:
    enum class State { Pending, Complete, Failed, DiscardQueued };
    // Only a ready frame's presentation deadline warrants a precise wake.
    // Fence/capacity retries must remain event/timer waits, never busy polling.
    struct Step {State state=State::Pending;int64_t wakeAt=0;bool precise=false;};
    // The presentation lambda in EngineController is the size this has to hold.
    static constexpr std::size_t kJobBytes = 4096;
    static constexpr std::size_t kFinishBytes = 1024;
    using Job = InplaceFunction<Step(int64_t), kJobBytes>;
    using Finish = InplaceFunction<void(), kFinishBytes>;
    explicit LiveGpuScheduler():owner_(std::this_thread::get_id()){}
    LiveGpuScheduler(const LiveGpuScheduler&)=delete;
    LiveGpuScheduler& operator=(const LiveGpuScheduler&)=delete;
    ~LiveGpuScheduler(){cancel();}
    template<class F, class G>
    bool push(F&& job, G&& finish){
        requireOwner();if(failed_||count_>=slots_.size())return false;
        auto& slot=slots_[(begin_+count_)%slots_.size()];
        slot.job.emplace(std::forward<F>(job));
        slot.finish.emplace(std::forward<G>(finish));
        ++count_;return true;
    }
    void advance(int64_t now){
        requireOwner();wakeAt_=0;precise_=false;
        while(count_&&!failed_){
            auto& slot=slots_[begin_];
            Step result;
            try{result=slot.job(now);}catch(...){result.state=State::Failed;}
            if(result.state==State::Pending){wakeAt_=result.wakeAt;precise_=result.precise;break;}
            if(result.state==State::DiscardQueued){cancel();break;}
            // Move the slot out before finish(). finish() may push the next
            // batch, and that push reuses this slot once it has left the queue.
            Job job=std::move(slot.job);Finish finish=std::move(slot.finish);
            begin_=(begin_+1)%uint32_t(slots_.size());--count_;
            finish();
            job.reset();
            if(result.state==State::Failed){failed_=true;cancel();}
        }
    }
    void cancel(){requireOwner();while(count_){auto& slot=slots_[begin_];Job job=std::move(slot.job);Finish finish=std::move(slot.finish);begin_=(begin_+1)%uint32_t(slots_.size());--count_;finish();job.reset();}wakeAt_=0;precise_=false;}
    void fail(){requireOwner();failed_=true;cancel();}
    uint32_t occupancy()const{return count_;}
    bool failed()const{return failed_;}
    int64_t wakeAt()const{return wakeAt_;}
    bool preciseWake()const{return precise_;}
private:
    struct Entry {Job job; Finish finish;};
    void requireOwner()const{if(std::this_thread::get_id()!=owner_)throw std::logic_error("GPU scheduler called outside owner thread");}
    std::thread::id owner_;
    std::array<Entry,2> slots_{};
    uint32_t begin_=0,count_=0;
    bool failed_=false,precise_=false;int64_t wakeAt_=0;
};
}
