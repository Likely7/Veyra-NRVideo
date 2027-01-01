#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include "veyra/pipeline/ResolutionPlan.h"

namespace veyra::pipeline {
// The resolution a video file was enlarged from, as the user states it
// (EnhancementSettings::srSourceHeight): 360 lines sold as 1080, 1080 as 2160. The frame goes back to
// it by the inverse of a bilinear upscale (SmartSr.h, smartSrInverseAxis) and RTX Video SR enlarges
// that instead of the enlargement, in two passes where one does not reach the output. A smooth filter
// in place of the inverse softens the edges a second time: measured, the result was then worse than
// the untouched file. Nothing is detected here: 0 leaves every file as it is.
inline constexpr std::array<uint32_t,8> kSrSourceHeights{240,360,480,540,720,900,1080,1440};
constexpr bool validSrSourceHeight(uint32_t height){
    return !height||std::find(kSrSourceHeights.begin(),kSrSourceHeights.end(),height)!=kSrSourceHeights.end();
}
// The height people name a picture size by: 2160 for a 3840x1608 film, a 2880x2160 series and
// a 2160x3840 phone video.
inline uint32_t srSourceClass(Extent s){
    const uint32_t shortSide=std::min(s.width,s.height),longSide=std::max(s.width,s.height);
    // A film cut to 1920x720 or 3840x1440 is still a 1080 or 2160 one. Wider than 2.8:1 is a wide screen.
    for(const uint32_t w:{1280u,1920u,3840u,7680u})if(longSide==w&&longSide*5<=shortSide*14)return std::max(shortSide,w*9/16);
    for(const uint32_t h:{480u,576u,720u,900u,1080u,1200u,1440u,1800u,2160u,2880u,4320u})if(shortSide==h)return h;
    return std::max(shortSide,uint32_t((uint64_t(longSide)*9+8)/16));
}
// The even length nearest to the wanted one, within 1 %, that the inverse reaches in few phases (one
// dispatch each); where there is none, the one within 1.5 % that needs the fewest, if that at least
// halves them: 1920x800 at 720 lines 35 instead of 135, 4096x2160 at 1440 lines 45 instead of 1367.
// None below `atLeast` is taken.
inline constexpr uint32_t kSrSourcePhases=16;
inline uint32_t srSourceSide(uint32_t from,uint32_t wanted,uint32_t atLeast=0){
    const uint32_t v=std::max(2u,wanted&~1u);uint32_t best=v,least=v<from&&v>=atLeast?v/std::gcd(from,v)/2+1:~0u;
    for(uint32_t d=0;d*200<=v*3;d+=2)for(const uint32_t l:{v+d,v-d}){
        if(!l||l>=from||l<atLeast)continue;
        const uint32_t phases=l/std::gcd(from,l);
        if(phases<=kSrSourcePhases&&d*100<=v)return l;
        if(phases<least){least=phases;best=l;}
    }
    return best;
}
// Whether a height is far enough below the source's own to take it back there. Closer than 5/6 the
// inverse has little to give back and mostly raises the noise.
inline bool srSourceBelow(Extent s,uint32_t height){
    return s.valid()&&height&&uint64_t(height)*6<=uint64_t(srSourceClass(s))*5;
}
// The source at that named height with neither side below `atLeast`, where such a size is near enough.
inline Extent srSourceSized(Extent s,uint32_t height,Extent atLeast){
    if(!srSourceBelow(s,height))return {};
    const uint32_t from=srSourceClass(s);
    const auto side=[&](uint32_t v,uint32_t least){return srSourceSide(v,uint32_t((uint64_t(v)*height+from/2)/from),least);};
    return {side(s.width,atLeast.width),side(s.height,atLeast.height)};
}
// The source at that named height, same aspect and even sizes; empty when that is no reduction.
inline Extent srSourceExtent(Extent s,uint32_t height){
    return srSourceSized(s,height,{});
}
inline bool srSourceReaches(Extent from,Extent to){  // RTX Video SR enlarges up to 4x in a pass
    return from.valid()&&uint64_t(from.width)*4>=to.width&&uint64_t(from.height)*4>=to.height;
}
// Where one pass falls short of the SR result (360 lines shown in 4K) a first one goes to 1080 lines:
// half of 4K, a quarter of 8K. For 5K the half looked the same and took twice the time.
inline Extent srSourceFirst(Extent result){
    const uint64_t of=std::clamp(srSourceClass(result),2160u,4320u);
    return {uint32_t((uint64_t(result.width)*1080+of-1)/of),uint32_t((uint64_t(result.height)*1080+of-1)/of)};
}
inline bool srSourceTwice(Extent input,Extent result){return input.valid()&&!srSourceReaches(input,result);}
// What SR reads for this result: the extent at the stated height or, where two passes fall short as
// well (240 lines shown in 4K), the lowest one that reaches it. Empty when that is no reduction.
inline Extent srSourceExtent(Extent s,uint32_t height,Extent result){
    Extent e=srSourceExtent(s,height);
    if(!e.valid()||!result.valid())return {};
    // The even size nearby may fall just short of a quarter of the result: 1920x800 at 360 lines goes to
    // 1440p in one pass from 268 lines, not from 264.
    if(!srSourceReaches(e,result))
        if(const Extent one=srSourceSized(s,height,{(result.width+3)/4,(result.height+3)/4});srSourceReaches(one,result))return one;
    const Extent first=srSourceFirst(result);
    if(srSourceReaches(e,first))return e;
    const uint64_t from=srSourceClass(s);
    const auto least=[&](uint64_t to,uint64_t side){return uint32_t((from*to+4*side-1)/(4*side));};
    for(uint32_t h=std::max({height,least(first.width,s.width),least(first.height,s.height)});srSourceBelow(s,h);++h)
        if(srSourceReaches(e=srSourceExtent(s,h),first))return e;
    return {};
}
}
