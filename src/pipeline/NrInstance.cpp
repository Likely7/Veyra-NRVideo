#include "veyra/pipeline/NrInstance.h"

namespace veyra::pipeline {
bool NrInstance::createStack(ID3D12Device* device, uint32_t width, uint32_t height) {
    if (device == nullptr || width == 0 || height == 0) return false;
    close();
    fullWidth_ = width; fullHeight_ = height;
    outputFull_ = makeTexture(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    return bool(outputFull_);
}

bool NrInstance::create(ID3D12Device* device, uint32_t width, uint32_t height,
                        uint32_t fullWidth, uint32_t fullHeight,
                        ID3D12Resource* zeroMotion, ID3D12Resource* zeroDepth,
                        ID3D12Resource* borrowedInput, ID3D12Resource* borrowedMotion,
                        bool allocateOutputFull) {
    if (device == nullptr || width == 0 || height == 0 || zeroMotion == nullptr || zeroDepth == nullptr) return false;
    if (fullWidth == 0 || fullHeight == 0) return false;
    close();
    zeroMotion_ = zeroMotion;
    zeroDepth_ = zeroDepth;
    width_ = width;
    height_ = height;
    fullWidth_ = fullWidth;
    fullHeight_ = fullHeight;
    // Encode proxy and neural output are the 8-bit pair Feature 18 consumes;
    // the decoded output stays linear FP16. Every layer gets its own set.
    // A borrowed input keeps the graph's original aliasing behaviour (no copy,
    // no downsample); otherwise the layer owns an NR-extent input.
    inputIsBorrowed_ = borrowedInput != nullptr;
    if (borrowedInput != nullptr) input_ = borrowedInput;
    else input_ = makeTexture(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    proxy_ = makeTexture(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, true);
    neural_ = makeTexture(device, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, true);
    finalRgba_ = makeTexture(device, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    // Only allocate a private full-extent output when this layer does not write
    // directly into the graph's shared residualRgba_ target (saves 64 MiB at 4K).
    if (allocateOutputFull)
        outputFull_ = makeTexture(device, fullWidth, fullHeight, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    if(borrowedMotion)motion_=borrowedMotion;
    else motion_=makeTexture(device,width,height,DXGI_FORMAT_R16G16_FLOAT,true);
    if (!input_ || !proxy_ || !neural_ || !finalRgba_ || (allocateOutputFull && !outputFull_) || !motion_) { close(); return false; }
    historyValid = false;
    return true;
}

bool NrInstance::createAmdHdrProxy(ID3D12Device* device) {
    if(!device || !created())return false;
    amdHdrProxy_=makeTexture(device,width_,height_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    amdHdrNeural_=makeTexture(device,width_,height_,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    return amdHdrProxy_ && amdHdrNeural_;
}

void NrInstance::close() {
    amd.reset(); // runtime releases its references before the layer textures
    temporal_.close();
    // Both owned and borrowed inputs are ComPtrs. Release this reference in
    // either case; the graph retains its own reference to a borrowed input.
    input_.Reset();
    inputIsBorrowed_ = false;
    proxy_.Reset();
    neural_.Reset();
    finalRgba_.Reset();
    amdHdrProxy_.Reset();
    amdHdrNeural_.Reset();
    outputFull_.Reset();
    motion_.Reset();
    baseFull_ = nullptr;
    fullTarget_ = nullptr;
    zeroMotion_ = zeroDepth_ = nullptr;
    handle_ = nullptr;
    parameters_ = nullptr;
    width_ = height_ = fullWidth_ = fullHeight_ = 0;
    inputIsBorrowed_ = false;
    historyValid = false;
}
}
