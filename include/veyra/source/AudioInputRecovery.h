#pragma once
#include <algorithm>
#include <cstdint>
namespace veyra::source {
// Observe PCM packet progress, including silence packets. Never treat quiet
// audio as a lost input. Times are monotonic milliseconds on the owner thread.
// Stop interrupting healthy video after consecutive attempts make no progress.
class AudioInputRecovery {
    static constexpr unsigned kMaxAttempts=3;
    uint64_t blocks_=0,progressAt_=0,retryAt_=0;unsigned attempts_=0;bool disabled_=false;
public:
    void reset(uint64_t now){blocks_=0;progressAt_=now;retryAt_=0;attempts_=0;disabled_=false;}
    void disable(){disabled_=true;}
    bool disabled()const{return disabled_;}
    bool exhausted()const{return attempts_>=kMaxAttempts;}
    bool due(uint64_t blocks,uint64_t now){
        if(disabled_)return false;
        if(blocks!=blocks_){blocks_=blocks;progressAt_=now;attempts_=0;retryAt_=0;return false;}
        if(attempts_>=kMaxAttempts)return false;
        if(now<progressAt_||now-progressAt_<3000||now<retryAt_)return false;
        ++attempts_;retryAt_=now+std::min(attempts_,5u)*1000;return true;
    }
};
}
