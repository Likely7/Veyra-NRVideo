#pragma once
#include <d3d12.h>
#include <array>
#include <cstdint>
#include <memory>
namespace veyra::media {
// Takes the brightness plane over from D3D12Bwdif: the same BWDIF, but where edges run
// slanted, a small network (NNEDI3) fills the missing lines. The network's weights are
// part of DeinterlaceNnedi.dxil, which is only read when this is opened.
// Only records commands; queue, fences and picture lifetimes stay with the caller.
class D3D12Nnedi {
public:
    // One slice of an NV12/P010 texture that shaders can read.
    struct Picture{ID3D12Resource* texture=nullptr;unsigned slice=0;};
    D3D12Nnedi();
    ~D3D12Nnedi();
    // inFlight: how many fields may be recorded before the GPU has finished the first.
    bool open(ID3D12Device* device,unsigned width,unsigned height,bool tenBit,unsigned inFlight);
    // One field with a picture before and after it. output is writable by shaders; the
    // constants are those of DeinterlaceBwdif.hlsl.
    void record(ID3D12GraphicsCommandList* list,const std::array<Picture,3>& pictures,ID3D12Resource* output,const std::array<uint32_t,8>& constants);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
