#pragma once
// Live recording (LiveRecorder) reads the presented frame inside the
// presentation command list, after the presenter's own reads. The consumer
// fence the graph waits on before reusing the texture then covers the
// recording too, and no second queue ever touches the graph's textures.
// Engine thread only. Kept free of the presenter's headers: EngineController.h
// is included after Qt, whose `slots` macro breaks diagnostics/GpuTimer.h.
#include <d3d12.h>
#include <cstdint>

namespace veyra::engine {

class PresentCapture {
public:
    struct Frame {
        ID3D12Resource* texture=nullptr; // graph output; COMMON on entry, must be left in COMMON
        DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
        uint32_t width=0,height=0;
        uint32_t hdrMode=0;              // 0 SDR, 1 scRGB (linear BT.709), 2 HDR10 (PQ BT.2020)
        float ditherStep=0;              // graph output dither step (RgbToNv12 reserved.y)
        bool generated=false;
        uint32_t preferredWidth=0,preferredHeight=0; // Canvas hint for the virtual camera.
        bool highQuality=false;
        // Early-release advance (DisplayLockedPacing, 100 ns) between Present()
        // and the frame's scheduled scanout/deadline. Consumers that stamp on a
        // presentation grid add this offset so early flips do not distort cadence.
        int64_t pacingOffset100ns=0;
    };
    virtual ~PresentCapture()=default;
    // true: must present even on a static/paused frame (e.g. screenshot or
    // VirtualCamera's first frame before width > 0).
    virtual bool needsFrame() const {return false;}
    // true: records/timestamps at actual flip time, so VideoPresenter::prepareAhead()
    // must not pre-record commands ahead of the flip.
    virtual bool blocksPrepareAhead() const {return needsFrame();}
    // true: commands were recorded into `list`; submitted() or discarded() follows.
    virtual bool record(ID3D12GraphicsCommandList* list,const Frame& frame)=0;
    // The list was submitted; this fence point covers the recorded commands.
    virtual void submitted(ID3D12Fence* fence,uint64_t value)=0;
    // The list was not submitted (failed present); nothing will execute.
    virtual void discarded()=0;
    // Timestamp of a successful Present call, or zero on failure.
    virtual void presented(int64_t) {}
};

// The presenter has one capture; a recording and the instant replay buffer
// both take the presented frame through this.
class PresentCaptureFanout final : public PresentCapture {
public:
    PresentCaptureFanout(PresentCapture& first,PresentCapture& second):first_(first),second_(second){}
    bool needsFrame()const override{return first_.needsFrame()||second_.needsFrame();}
    bool blocksPrepareAhead()const override{return first_.blocksPrepareAhead()||second_.blocksPrepareAhead();}
    bool record(ID3D12GraphicsCommandList* list,const Frame& frame) override {
        const bool a=first_.record(list,frame);
        const bool b=second_.record(list,frame);
        return a||b;
    }
    // Each one acts only on what it recorded itself.
    void submitted(ID3D12Fence* fence,uint64_t value) override {first_.submitted(fence,value);second_.submitted(fence,value);}
    void discarded() override {first_.discarded();second_.discarded();}
    void presented(int64_t timestamp) override {first_.presented(timestamp);second_.presented(timestamp);}
private:
    PresentCapture& first_;
    PresentCapture& second_;
};

} // namespace veyra::engine
