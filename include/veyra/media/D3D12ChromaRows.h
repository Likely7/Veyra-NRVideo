#pragma once
#include <d3d12.h>
#include <memory>
namespace veyra::media {
// Some broadcasters make interlaced 4:2:0 by dropping every second colour line, so the
// colour lines sit higher than they should, and not equally so in both fields. Finds
// that out from the pictures and brings deinterlaced colour to the usual rows
// (shaders/DeinterlaceChromaRows.hlsl). Nothing is read back. Pictures of such a source that
// are flagged progressive do not come here and keep their colour as it is.
// Only records commands; queue, fences and picture lifetimes stay with the caller.
class D3D12ChromaRows {
public:
    struct Plane {
        ID3D12Resource* texture=nullptr;
        unsigned slice=0,plane=0;
    };
    D3D12ChromaRows();
    ~D3D12ChromaRows();
    // inFlight: how many fields may be recorded before the GPU has finished the first.
    bool open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight);
    // Whether it was opened with these. Then it can go on in another queue, and keeps what
    // it has learned, once the GPU has finished everything recorded before.
    bool opened(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight)const;
    // Learns from one field of a picture (readable by shaders).
    // keptLines: 0: the even lines are this field, 1: the odd ones.
    void measure(ID3D12GraphicsCommandList* list,const Plane& luma,const Plane& chroma,unsigned keptLines);
    // What it found, R32_FLOAT, readable by shaders after measure(): the first sample is 1
    // if every second colour line was dropped.
    ID3D12Resource* verdict()const;
    // The deinterlacer writes its colour here (UNORDERED_ACCESS after beginLaid) ...
    void beginLaid(ID3D12GraphicsCommandList* list);
    ID3D12Resource* laid()const;
    // ... and this writes it, at the usual rows, to the output (writable by shaders).
    void place(ID3D12GraphicsCommandList* list,const Plane& output);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
