#pragma once
#include <d3d12.h>
#include <cstdint>
#include <memory>
namespace veyra::media {
// Second stage of D3D12Bwdif: replaces the lines BWDIF had to guess wherever the
// neighbouring fields show what belongs there; where something rises or sinks and
// they do not, a small network guesses instead (shaders/DeinterlaceMotion.hlsl).
// Only records commands; queue, fences and picture lifetimes stay with the caller.
class D3D12MotionDeinterlace {
public:
    // One NV12/P010 picture: luma and chroma may be planes of the same texture.
    struct Picture {
        ID3D12Resource* luma=nullptr;
        ID3D12Resource* chroma=nullptr;
        unsigned slice=0,chromaPlane=0;
        uint64_t id=0;   // counts up by one from picture to picture
    };
    struct Field {
        Picture previous,current,next;
        unsigned keptLines=0;   // 0: the even lines are this field, 1: the odd ones
        bool second=false;      // the field shown second
    };
    D3D12MotionDeinterlace();
    ~D3D12MotionDeinterlace();
    // inFlight: how many fields may be recorded before the GPU has finished the first.
    bool open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight);
    // BWDIF writes its result here (both in the UNORDERED_ACCESS state after beginBase).
    void beginBase(ID3D12GraphicsCommandList* list);
    ID3D12Resource* baseLuma()const;
    ID3D12Resource* baseChroma()const;
    // Reads the pictures (readable by shaders) and the base, writes output (writable by shaders).
    // A gap in the ids or fields starts afresh; after a seek the whole object is a new one.
    // chromaRows: the verdict of D3D12ChromaRows, readable by shaders. The colour is left at its own rows.
    void record(ID3D12GraphicsCommandList* list,const Field& field,const Picture& output,ID3D12Resource* chromaRows);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
