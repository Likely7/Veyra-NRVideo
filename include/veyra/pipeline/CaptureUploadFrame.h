#pragma once
// Capture frames that live in a D3D12 upload buffer (latency work 2026-09-30).
//
// A native capture frame used to be copied twice before the GPU saw it: driver
// sample -> owned AVFrame in the capture callback, then AVFrame -> upload heap
// in the graph. On the test machine each copy is memory-bandwidth bound (4K
// NV12: 1.3 ms + 0.9 ms of a 3.3 ms capture-to-present path with all effects
// off), and splitting it over threads gained nothing. Here the capture source's
// own frames ARE upload buffers, so the callback's copy is the only one and the
// graph records its CopyTextureRegion straight from the frame.
//
// Layouts: semiplanar NV12/P010/P016 (two planes in one buffer) and the packed
// single-plane formats the graph converts on the GPU (YUY2, UYVY, YVYU, BGR24,
// RGB555, RGB565). Planar I420/YV12 is interleaved into an NV12 frame by the
// callback (interleaveCaptureI420), which replaces the graph's swscale pass.
//
// Rules:
//  - The frame keeps normal AVFrame semantics (data/linesize, ref-counted), so
//    any consumer that does not know this header still works; it just reads
//    write-combined memory, which is slow.
//  - The graph stores the fence of the list that reads a slot. Slot 0 is the
//    original upload buffer. While it is pending, the next write uses slot 1
//    instead of copying the frame into CPU planes and copying it again in the
//    graph. CPU planes remain the path when every slot is still being read.
//  - The 64x36 points the graph analyses are sampled in the callback from the
//    driver sample (raw pixel bytes, same packing as the frame), never read
//    back from the upload buffer.
//  - While content dedup runs (ContentDedup.h) the callback also compares the
//    whole driver sample with the last new picture (PictureCompare.h) and tags
//    the frame with a picture number, for the same reason: the engine decides
//    on repeats without touching the upload buffer.
#include "veyra/pipeline/PictureCompare.h"
#include "veyra/source/UploadSlot.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <emmintrin.h>
#include <mutex>
extern "C" {
#include <libavutil/buffer.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libavutil/pixdesc.h>
}

namespace veyra::pipeline {

struct CaptureUploadFrame {
    static constexpr uint64_t kMagic = 0x5645595255504652ull;
    static constexpr unsigned kProxyWidth = 64, kProxyHeight = 36, kMaxPixelBytes = 4;
    uint64_t magic = kMagic;
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    uint8_t* mapped = nullptr;      // plane 0 at 0, semiplanar chroma at chromaOffset
    uint8_t* cpu = nullptr;         // same layout; allocated on first fallback
    uint64_t chromaOffset = 0, bytes = 0;
    uint32_t pitch = 0, width = 0, height = 0;
    uint32_t planes = 1;            // 2 = semiplanar
    uint32_t pixelBytes = 1;        // bytes per pixel of plane 0 (NV12 1, P010/YUY2/RGB565 2, BGR24 3)
    bool direct = false;            // pixels of the current frame are in the upload buffer
    bool proxyValid = false;
    // kProxyWidth x kProxyHeight pixels of plane 0, pixelBytes each, row pitch
    // proxyPitch(): a tiny frame with the same packing as the real one.
    uint8_t proxy[kProxyWidth * kProxyHeight * kMaxPixelBytes] = {};
    int proxyPitch() const { return int(kProxyWidth * pixelBytes); }
    // Picture number (content dedup only; see the rules above): frames with equal
    // numbers show the same picture within the capture-noise band.
    bool pictureValid = false, pictureRepeat = false;
    uint64_t pictureId = 0, pictureOver = 0;
    unsigned pictureMax8 = 0, pictureMaxDelta = 0;
    // F1 (2.2.3 plan): the picture whose pixels this frame's current target holds
    // (contentDirect: in the upload memory, else in the CPU planes); 0 unknown.
    // Only writeCaptureFrame sets it; every other writer clears it.
    uint64_t contentPictureId = 0;
    bool contentDirect = false, contentFlipped = false;
    uint64_t fallbacks = 0;
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        uint8_t* mapped = nullptr;
        Microsoft::WRL::ComPtr<ID3D12Fence> fence;
        uint64_t fenceValue = 0;
        bool busy() const { return fence && fence->GetCompletedValue() < fenceValue; }
    };
    Slot slots_[2]{};
    int active_ = 0;
    int slotCount_ = 0;
    unsigned uploadSlotCount() const { return unsigned(slotCount_); }

    // Fence of the list that reads the slot this frame last published.
    void gpuRead(ID3D12Fence* object, uint64_t value) {
        std::lock_guard lock(mutex_);
        if (active_ < 0 || active_ >= slotCount_) return;
        slots_[active_].fence = object;
        slots_[active_].fenceValue = value;
    }
    bool gpuBusy() {
        std::lock_guard lock(mutex_);
        if (active_ < 0 || active_ >= slotCount_) return false;
        return slots_[active_].busy();
    }
    // Points `mapped`/`resource` at a slot the GPU is not reading, or at the
    // CPU planes when both slots are still in flight. Returns the base the
    // caller writes.
    uint8_t* chooseWriteBase() {
        std::lock_guard lock(mutex_);
        proxyValid = false;
        pictureValid = false;
        const bool slot0Busy = slotCount_ > 0 && slots_[0].busy();
        const bool slot1Busy = slotCount_ < 2 || slots_[1].busy();
        int pick = pickUploadSlot(slot0Busy, slot1Busy);
        if (pick < 0) {
            if (!cpu) {
                cpu = static_cast<uint8_t*>(av_malloc(size_t(bytes)));
                if (cpu) std::memset(cpu, 0, size_t(bytes));
            }
            if (cpu) { direct = false; ++fallbacks; return cpu; }
            pick = active_ >= 0 && active_ < slotCount_ ? active_ : 0;
        }
        active_ = pick;
        resource = slots_[pick].resource;
        mapped = slots_[pick].mapped;
        direct = true;
        return mapped;
    }
    void forceCpuPlanes() {
        std::lock_guard lock(mutex_);
        if (!cpu) {
            cpu = static_cast<uint8_t*>(av_malloc(size_t(bytes)));
            if (cpu) std::memset(cpu, 0, size_t(bytes));
        }
        if (!cpu) return;
        direct = false;
        proxyValid = false;
        pictureValid = false;
        contentPictureId = 0;
    }

    ~CaptureUploadFrame() {
        for (auto& slot : slots_) if (slot.resource && slot.mapped) slot.resource->Unmap(0, nullptr);
        av_free(cpu);
    }

private:
    std::mutex mutex_;
};

inline CaptureUploadFrame* captureUploadFrame(const AVFrame* frame) {
    if (!frame || !frame->opaque_ref || frame->opaque_ref->size != sizeof(CaptureUploadFrame)) return nullptr;
    auto* info = reinterpret_cast<CaptureUploadFrame*>(frame->opaque_ref->data);
    return info->magic == CaptureUploadFrame::kMagic ? info : nullptr;
}

// Bytes per plane-0 pixel for a format this header can back; 0 = unsupported.
inline uint32_t captureUploadPixelBytes(AVPixelFormat format) {
    switch (format) {
    case AV_PIX_FMT_NV12: return 1;
    case AV_PIX_FMT_P010: case AV_PIX_FMT_P016: case AV_PIX_FMT_P210LE: return 2;
    case AV_PIX_FMT_Y210LE: return 4;
    case AV_PIX_FMT_YUYV422: case AV_PIX_FMT_UYVY422: case AV_PIX_FMT_YVYU422: return 2;
    case AV_PIX_FMT_RGB555LE: case AV_PIX_FMT_RGB565LE: return 2;
    case AV_PIX_FMT_BGR24: return 3;
    case AV_PIX_FMT_BGR0: case AV_PIX_FMT_BGRA: case AV_PIX_FMT_RGB0: case AV_PIX_FMT_RGBA: return 4;
    default: return 0;
    }
}

inline bool captureUploadSemiplanar(AVPixelFormat format) {
    return format==AV_PIX_FMT_NV12||format==AV_PIX_FMT_P010||format==AV_PIX_FMT_P016||format==AV_PIX_FMT_P210LE;
}

// Returns nullptr when the format is not supported or the buffer cannot be
// created; the caller then allocates an ordinary frame.
inline AVFrame* allocCaptureUploadFrame(ID3D12Device* device, AVPixelFormat format, unsigned width, unsigned height, bool packed10Carrier=false) {
    // BGRA is only a four-byte storage carrier for explicitly identified
    // DeckLink packing. It is never interpreted as BGRA pixels by the graph.
    const uint32_t pixelBytes = packed10Carrier&&format==AV_PIX_FMT_BGRA?4:captureUploadPixelBytes(format);
    if (!device || !width || !height || !pixelBytes) return nullptr;
    const bool semiplanar = captureUploadSemiplanar(format);
    const auto layout = captureUploadLayout(width, height, pixelBytes, semiplanar, format==AV_PIX_FMT_P210LE);
    const uint32_t pitch = layout.pitch;
    const uint64_t chromaOffset = layout.chromaOffset;
    const uint64_t bytes = layout.bytes;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC desc{}; desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = bytes; desc.Height = 1; desc.DepthOrArraySize = 1;
    desc.MipLevels = 1; desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    auto* info = new CaptureUploadFrame;
    auto mapSlot = [&](int index) {
        auto& slot = info->slots_[index];
        void* mapped = nullptr; const D3D12_RANGE noRead{0, 0};
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&slot.resource))) ||
            FAILED(slot.resource->Map(0, &noRead, &mapped)) || !mapped) {
            slot.resource.Reset();
            return false;
        }
        slot.mapped = static_cast<uint8_t*>(mapped);
        // The packed texel upload reads up to 3 bytes past a BGR24 row: keep them defined.
        std::memset(slot.mapped, 0, size_t(bytes));
        return true;
    };
    if (!mapSlot(0)) { delete info; return nullptr; }
    info->slotCount_ = mapSlot(1) ? 2 : 1;
    info->active_ = 0;
    info->resource = info->slots_[0].resource;
    info->device = device; info->mapped = info->slots_[0].mapped; info->chromaOffset = chromaOffset; info->bytes = bytes;
    info->pitch = pitch; info->width = width; info->height = height; info->planes = semiplanar ? 2u : 1u; info->pixelBytes = pixelBytes;
    AVBufferRef* infoRef = av_buffer_create(reinterpret_cast<uint8_t*>(info), sizeof(CaptureUploadFrame),
        [](void*, uint8_t* data) { delete reinterpret_cast<CaptureUploadFrame*>(data); }, nullptr, 0);
    if (!infoRef) { delete info; return nullptr; }
    // The pixel buffer keeps the info (and so the mapped resource) alive.
    AVBufferRef* keep = av_buffer_ref(infoRef);
    AVBufferRef* pixels = keep ? av_buffer_create(info->mapped, size_t(bytes),
        [](void* opaque, uint8_t*) { auto* ref = static_cast<AVBufferRef*>(opaque); av_buffer_unref(&ref); }, keep, 0) : nullptr;
    AVFrame* frame = pixels ? av_frame_alloc() : nullptr;
    if (!frame) { if (pixels) av_buffer_unref(&pixels); else if (keep) av_buffer_unref(&keep); av_buffer_unref(&infoRef); return nullptr; }
    frame->format = format; frame->width = int(width); frame->height = int(height);
    frame->buf[0] = pixels; frame->opaque_ref = infoRef;
    frame->data[0] = info->mapped; frame->linesize[0] = int(pitch);
    if (semiplanar) { frame->data[1] = info->mapped + chromaOffset; frame->linesize[1] = int(pitch); }
    return frame;
}

// Capture callback, before it writes a frame: point the planes at an upload
// slot the GPU is not reading, or at the CPU planes when every slot is busy.
inline void selectCaptureUploadTarget(AVFrame& frame) {
    auto* info = captureUploadFrame(&frame);
    if (!info) return;
    uint8_t* base = info->chooseWriteBase();
    frame.data[0] = base;
    if (info->planes == 2) frame.data[1] = base + info->chromaOffset;
}

// A writer that cannot supply the analysis pixels (generic swscale output)
// keeps the frame on its CPU planes; the graph then copies it as before.
inline void useCaptureUploadCpuPlanes(AVFrame& frame) {
    auto* info = captureUploadFrame(&frame);
    if (!info) return;
    info->forceCpuPlanes();
    if (!info->cpu || info->direct) return;
    frame.data[0] = info->cpu;
    if (info->planes == 2) frame.data[1] = info->cpu + info->chromaOffset;
}

// Capture callback, after the copy: the pixels the graph analyses, read from
// plane 0 of the driver sample. flip: destination row r came from source row
// height-1-r.
inline void sampleCaptureUploadProxy(AVFrame& frame, const uint8_t* source, size_t sourcePitch, bool flip) {
    auto* info = captureUploadFrame(&frame);
    if (!info || !source) return;
    const unsigned n = info->pixelBytes;
    uint8_t* out = info->proxy;
    for (unsigned y = 0; y < CaptureUploadFrame::kProxyHeight; ++y) {
        const unsigned row = y * info->height / CaptureUploadFrame::kProxyHeight;
        const uint8_t* line = source + size_t(flip ? info->height - 1 - row : row) * sourcePitch;
        for (unsigned x = 0; x < CaptureUploadFrame::kProxyWidth; ++x) {
            const uint8_t* pixel = line + size_t(x * info->width / CaptureUploadFrame::kProxyWidth) * n;
            for (unsigned k = 0; k < n; ++k) *out++ = pixel[k];
        }
    }
    info->proxyValid = true;
}

// Content dedup (ContentDedup.h): the picture number of a frame. An upload-
// backed frame carries the capture callback's comparison of the driver sample
// and is never read back; any other CPU frame (CPU planes, converted frames,
// test replay) is compared here with `reference`, every component of every
// plane. Hardware frames, packed carriers and upload buffers written without a
// comparison have none: the caller keeps the sample.
inline bool captureFramePicture(const AVFrame* frame, PictureReference& reference, bool packedCarrier, PictureReference::Result& out) {
    if (!frame || !frame->data[0] || frame->width <= 0 || frame->height <= 0) return false;
    if (const auto* info = captureUploadFrame(frame)) {
        if (info->pictureValid) { out = {info->pictureId, info->pictureRepeat, info->pictureOver, info->pictureMax8, false, info->pictureMaxDelta}; return true; }
        if (info->direct) return false;
    }
    const auto format = AVPixelFormat(frame->format);
    const auto* desc = av_pix_fmt_desc_get(format);
    if (packedCarrier || !desc || (desc->flags & (AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_PAL))) return false;
    // 8-bit components compare bytewise and little-endian 16-bit containers as
    // words; anything else (5/6-bit RGB, 10-bit fields packed in 32 bits) exactly.
    const unsigned depth = desc->comp[0].depth;
    bool words = depth > 8 && !(desc->flags & AV_PIX_FMT_FLAG_BE);
    for (int c = 0; c < desc->nb_components; ++c)
        words = words && desc->comp[c].depth + desc->comp[c].shift <= 16 && desc->comp[c].step % 2 == 0 && desc->comp[c].offset % 2 == 0;
    const bool ignore4th = (format == AV_PIX_FMT_BGR0 || format == AV_PIX_FMT_RGB0);
    const auto kind = ignore4th ? PictureComponents::BytesIgnore4th :
        depth == 8 ? PictureComponents::Bytes : words ? PictureComponents::Words : PictureComponents::Exact;
    PicturePlane planes[4]; unsigned count = 0;
    for (int plane = 0, total = av_pix_fmt_count_planes(format); plane < total && plane < 4; ++plane) {
        const int bytes = av_image_get_linesize(format, frame->width, plane);
        const int rows = plane == 1 || plane == 2 ? -((-frame->height) >> desc->log2_chroma_h) : frame->height;
        if (bytes <= 0 || !frame->data[plane] || frame->linesize[plane] < bytes) return false;
        planes[count++] = {frame->data[plane], size_t(frame->linesize[plane]), size_t(bytes), unsigned(rows)};
    }
    out = reference.observe(planes, count, kind, PictureReference::bandFor(depth, desc->comp[0].shift));
    return true;
}

// v210 stores six pixels in four words, not one four-byte word per pixel.
// Copy complete groups from the driver sample; never read width*4 bytes from
// its shorter packed row. Analysis remains a bounded coarse source sample.
inline void sampleCaptureV210Proxy(AVFrame& frame,const uint8_t* source,size_t pitch,bool flip){
    auto* info=captureUploadFrame(&frame);if(!info||!source)return;
    for(unsigned y=0;y<CaptureUploadFrame::kProxyHeight;++y){
        const unsigned row=y*info->height/CaptureUploadFrame::kProxyHeight;
        const auto* line=source+size_t(flip?info->height-1-row:row)*pitch;
        auto* out=info->proxy+size_t(y)*info->proxyPitch();
        for(unsigned x=0;x<CaptureUploadFrame::kProxyWidth;x+=6){
            const unsigned group=(x*info->width/CaptureUploadFrame::kProxyWidth)/6;
            std::memcpy(out+(x/6)*16,line+size_t(group)*16,16);
        }
    }
    info->proxyValid=true;
}

// Planar 4:2:0 (I420 / YV12) driver sample -> NV12 frame. u/v point at the
// first source row of each chroma plane; flip reverses the rows of every plane.
inline void interleaveCaptureI420(AVFrame& dst, const uint8_t* luma, size_t lumaPitch, const uint8_t* u, const uint8_t* v, size_t chromaPitch,
                                  unsigned width, unsigned height, bool flip) {
    for (unsigned row = 0; row < height; ++row)
        std::memcpy(dst.data[0] + ptrdiff_t(flip ? height - 1 - row : row) * dst.linesize[0], luma + size_t(row) * lumaPitch, width);
    const unsigned chromaRows = height / 2, chromaWidth = width / 2;
    for (unsigned row = 0; row < chromaRows; ++row) {
        uint8_t* out = dst.data[1] + ptrdiff_t(flip ? chromaRows - 1 - row : row) * dst.linesize[1];
        const uint8_t* a = u + size_t(row) * chromaPitch; const uint8_t* b = v + size_t(row) * chromaPitch;
        unsigned x = 0;
        for (; x + 16 <= chromaWidth; x += 16) {
            const __m128i uu = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + x)), vv = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + x));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * x), _mm_unpacklo_epi8(uu, vv));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * x + 16), _mm_unpackhi_epi8(uu, vv));
        }
        for (; x < chromaWidth; ++x) { out[2 * x] = a[x]; out[2 * x + 1] = b[x]; }
    }
}

} // namespace veyra::pipeline
