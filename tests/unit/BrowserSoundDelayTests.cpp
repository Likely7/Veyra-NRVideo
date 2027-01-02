// How much later the browser extension plays the sound of a captured tab.
#include "veyra/engine/BrowserSoundDelay.h"
#include <cstdio>
#include <limits>
#include <string>

using namespace veyra::engine;
static int failures=0;
static void check(bool ok,const std::string& label){
    std::printf("%s %s\n",ok?"PASS":"FAIL",label.c_str());
    if(!ok)++failures;
}
static constexpr int64_t ms=10000,second=1000*ms;

int main(){
    {
        PictureDelay delay;
        check(!delay.ms(),"no value before the first picture");
        for(int i=0;i<8;++i)delay.observe(second+i*42*ms,second+i*42*ms+400*ms);
        check(!delay.ms(),"no value before nine pictures");
        delay.observe(2*second,2*second+400*ms);
        check(delay.ms()==400.0,"steady delay");
        for(int i=0;i<4;++i)delay.observe(3*second,3*second+900*ms);
        check(delay.ms()==400.0,"four late pictures do not move the sound");
        delay.observe(3*second,3*second+900*ms);
        check(delay.ms()==900.0,"a lasting change does");
        delay.observe(0,4*second);
        delay.observe(5*second,4*second);
        delay.observe(second,second+60*second);
        check(delay.ms()==900.0,"unknown, reversed and stalled times are ignored");
    }
    {
        // Measured at 75 Hz without effects: presented 5 ms before the picture's own stamp.
        PictureDelay delay;
        for(int i=0;i<9;++i)delay.observe(second+i*42*ms,second+i*42*ms+12*ms);
        for(int i=0;i<4;++i)delay.observe(2*second+i*42*ms,2*second+i*42*ms-5*ms);
        check(delay.ms()==12.0,"frame generation has just ended");
        delay.observe(3*second,3*second-5*ms);
        check(delay.ms()==0.0,"a picture ahead of its stamp counts as not late");
    }
    {
        const auto sound=browserSound(412,0);
        check(sound.needed&&sound.delayMs==322&&sound.soundMs==412,"the capture's own time is taken off");
        check(browserSound(412,100).delayMs==422,"a positive offset delays the sound");
        check(browserSound(412,-150).delayMs==172&&browserSound(412,-150).soundMs==262,"a negative one brings it forward");
    }
    {
        // Late headphones: the usual case, not an error.
        const auto late=browserSound(412,-500);
        check(!late.needed&&late.delayMs==0&&late.soundMs==0,"late headphones need nothing");
        check(!browserSound(44.9,0).needed,"nobody notices sound 45 ms early");
        const auto least=browserSound(60,0);
        check(least.needed&&least.delayMs==0&&least.soundMs==90,"the capture alone is enough");
    }
    {
        check(browserSound(4000,0).delayMs==kLongestBrowserSoundMs,"upper bound");
        check(browserSound(412,-9999).delayMs==browserSound(412,-kBrowserSoundOffsetLimitMs).delayMs&&
              browserSound(412,9999).delayMs==browserSound(412,kBrowserSoundOffsetLimitMs).delayMs,"offset is bounded");
        check(!browserSound(std::numeric_limits<double>::quiet_NaN(),0).needed&&
              !browserSound(std::numeric_limits<double>::infinity(),0).needed,"no number, no delay");
    }
    std::printf("browser sound delay tests: %d failures\n",failures);
    return failures?1:0;
}
