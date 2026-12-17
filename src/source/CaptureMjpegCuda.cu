// SPDX-License-Identifier: GPL-3.0-only
// Narrow, opt-in decoder for baseline 4:2:2 with DRI=1.
// Input packets are CPU-owned. The output is a shared D3D12 default-heap
// buffer. Only picture counters, status and the 64x36 proxy reach the host.
#include <cuda_runtime.h>
#include "veyra/pipeline/CaptureUploadFrame.h"
#include "CaptureMjpegCuda.h"
#include "veyra/source/MjpegExtent.h"
#include <algorithm>
#include <bit>
#include <memory>
#include <vector>
namespace veyra::source {
namespace {
using pipeline::CaptureUploadFrame;
using pipeline::PictureReference;
using byte_t = unsigned char;
constexpr unsigned maxGroups = (mjpegMaxWidth / 16) * (mjpegMaxHeight / 8);
struct Geometry {
    unsigned width, height, columns, groups, pitchPairs;
    __device__ unsigned offset(unsigned i) const {
        const unsigned row = width / 2;
        return pitchPairs == row ? i : i + (i / row) * (pitchPairs - row);
    }
};
constexpr unsigned maximum = 12 * 1024 * 1024;
#define C(x)                                                                                                      \
    do {                                                                                                          \
        if ((x) != cudaSuccess)                                                                                   \
            return false;                                                                                         \
    } while (0)
struct Input {
    unsigned offsets[maxGroups + 1];
    unsigned char quant[128];
    int invalid;
    unsigned char data[maximum];
};
struct Tables {
    unsigned short lut[4][65536];
};
__constant__ float basis[64] = {
    0.3535533906f,  0.4903926402f,  0.4619397663f,  0.4157348062f,  0.3535533906f,  0.2777851165f,  0.1913417162f,
    0.0975451610f,  0.3535533906f,  0.4157348062f,  0.1913417162f,  -0.0975451610f, -0.3535533906f, -0.4903926402f,
    -0.4619397663f, -0.2777851165f, 0.3535533906f,  0.2777851165f,  -0.1913417162f, -0.4903926402f, -0.3535533906f,
    0.0975451610f,  0.4619397663f,  0.4157348062f,  0.3535533906f,  0.0975451610f,  -0.4619397663f, -0.2777851165f,
    0.3535533906f,  0.4157348062f,  -0.1913417162f, -0.4903926402f, 0.3535533906f,  -0.0975451610f, -0.4619397663f,
    0.2777851165f,  0.3535533906f,  -0.4157348062f, -0.1913417162f, 0.4903926402f,  0.3535533906f,  -0.2777851165f,
    -0.1913417162f, 0.4903926402f,  -0.3535533906f, -0.0975451610f, 0.4619397663f,  -0.4157348062f, 0.3535533906f,
    -0.4157348062f, 0.1913417162f,  0.0975451610f,  -0.3535533906f, 0.4903926402f,  -0.4619397663f, 0.2777851165f,
    0.3535533906f,  -0.4903926402f, 0.4619397663f,  -0.4157348062f, 0.3535533906f,  -0.2777851165f, 0.1913417162f,
    -0.0975451610f};
__constant__ unsigned char natural[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                                          12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                          35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                          58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
struct Bits {
    const unsigned char* p;
    const unsigned char* limit;
    unsigned bits = 0;
    int n = 0;
    __device__ __forceinline__ unsigned peek() {
        while (n < 16 && p < limit) {
            unsigned v = *p++;
            if (v == 255) {
                if (p == limit || *p != 0)
                    return 0;
                ++p;
            }
            bits |= v << (24 - n);
            n += 8;
        }
        return bits >> 16;
    }
    __device__ __forceinline__ bool symbol(const unsigned short* table, int& run, int& val) {
        unsigned code = table[peek()];
        int used = code >> 8;
        if (!used || used > n)
            return false;
        bits <<= used;
        n -= used;
        run = (code >> 4) & 15;
        int k = code & 15;
        val = 0;
        if (!k)
            return true;
        if (k > 11)
            return false;
        if (n < k) {
            peek();
            if (n < k)
                return false;
        }
        val = int(bits >> (32 - k));
        if (val < (1 << (k - 1)))
            val -= (1 << k) - 1;
        bits <<= k;
        n -= k;
        return true;
    }
};
__global__ void entropy(Input* in, const Tables* __restrict__ tables, short* coeff, unsigned groups) {
    int group = blockIdx.x * blockDim.x + threadIdx.x;
    if (group >= groups)
        return;
    auto start = in->offsets[group], end = in->offsets[group + 1] - 2;
    Bits bits{in->data + start, in->data + end};
    int ydc = 0;
    for (int block = 0; block < 4; ++block) {
        short* dst = coeff + (group * 4 + block) * 64;
        int table = (block >= 2) ? 2 : 0;
        const auto* q = in->quant + (table ? 64 : 0);
        int r, v;
        if (!bits.symbol(tables->lut[table], r, v) || r != 0) {
            atomicExch(&in->invalid, 1);
            return;
        }
        // The second luma block predicts its DC from the first one within this MCU.
        if (block == 0)
            ydc = v;
        if (block == 1)
            v += ydc;
        // An orthonormal 8x8 transform of centered 8-bit samples has
        // norm <= 1024. Allow another half quantization step (<= 127.5).
        // Extreme coefficients can overflow the software IDCT and produce
        // opposite clipping, so route those packets through software.
        constexpr int maxCoefficient = 1152;
        if (abs(v * q[0]) > maxCoefficient) {
            atomicExch(&in->invalid, 1);
            return;
        }
        dst[0] = short(v * q[0]);
        int k = 1;
        while (k < 64) {
            if (!bits.symbol(tables->lut[table + 1], r, v)) {
                atomicExch(&in->invalid, 1);
                return;
            }
            if (!v && !r)
                break;
            k += r;
            if (k >= 64 || (!v && r != 15) || abs(v * q[k]) > maxCoefficient) {
                atomicExch(&in->invalid, 1);
                return;
            }
            dst[natural[k]] = short(v * q[k]);
            ++k;
        }
    }
    if (bits.p != bits.limit || bits.n >= 8)
        atomicExch(&in->invalid, 1);
}
// Each CUDA block processes eight independent groups, 32 component blocks.
// Separable IDCT, then pack Y0 Cb Y1 Cr directly into an output surface.
__global__ void inverse(const short* __restrict__ coeff, uchar4* out, Geometry shape) {
    __shared__ float tmp[32][8][9];
    __shared__ unsigned char samples[32][8][8];
    int t = threadIdx.x, b = t >> 3, j = t & 7;
    int off = (blockIdx.x * 32 + b) * 64;
    float values[8];
#pragma unroll
    for (int i = 0; i < 8; i++)
        values[i] = float(coeff[off + j + i * 8]);
#pragma unroll
    for (int y = 0; y < 8; y++) {
        float a = 0;
#pragma unroll
        for (int i = 0; i < 8; i++)
            a += values[i] * basis[y * 8 + i];
        tmp[b][y][j] = a;
    }
    __syncthreads();
#pragma unroll
    for (int i = 0; i < 8; i++)
        values[i] = tmp[b][j][i];
#pragma unroll
    for (int x = 0; x < 8; x++) {
        float a = 128.f;
#pragma unroll
        for (int i = 0; i < 8; i++)
            a += values[i] * basis[x * 8 + i];
        samples[b][j][x] = static_cast<byte_t>(min(255, max(0, __float2int_rn(a))));
    }
    __syncthreads();
    int g = t >> 5, y = (t >> 3) & 3, l = 4 * g + (j >> 2);
    __shared__ uchar4 lines[8][64];
#pragma unroll
    for (int i = 0; i < 2; ++i, y += 4)
        lines[y][g * 8 + j] = make_uchar4(samples[l][y][(2 * j) & 7], samples[4 * g + 2][y][j],
                                          samples[l][y][(2 * j + 1) & 7], samples[4 * g + 3][y][j]);
    __syncthreads();
    const unsigned col = t % 64, group = blockIdx.x * 8 + col / 8;
    if (group >= shape.groups)
        return;
    const unsigned x = (group % shape.columns) * 8 + col % 8;
    const unsigned row = (group / shape.columns) * 8 + t / 64;
    if (x >= shape.width / 2)
        return;
    if (row < shape.height)
        out[row * shape.pitchPairs + x] = lines[t / 64][col];
    if (row + 4 < shape.height)
        out[(row + 4) * shape.pitchPairs + x] = lines[t / 64 + 4][col];
}
// Check the exact SOF/SOS/DQT/DHT layout and validate all restart markers.
bool inspect(const byte_t* a, size_t bytes, Input& input, std::vector<byte_t>& saved,
             std::unique_ptr<Tables>& tables, Geometry shape) {
    const unsigned groups = shape.groups;
    if (bytes < 186 || bytes > maximum || a[0] != 255 || a[1] != 216 || a[bytes - 2] != 255 || a[bytes - 1] != 217)
        return false;
    int p = 2;
    for (int i = 0; i < 2; i++) {
        if (a[p] != 255 || a[p + 1] != 219 || a[p + 2] != 0 || a[p + 3] != 67 || a[p + 4] != i)
            return false;
        for (int k = 0; k < 64; k++) {
            if (!a[p + 5 + k])
                return false;
            input.quant[i * 64 + k] = a[p + 5 + k];
        }
        p += 69;
    }
    const byte_t sof[] = {255, 192, 0, 17, 8, byte_t(shape.height >> 8), byte_t(shape.height),
                          byte_t(shape.width >> 8), byte_t(shape.width), 3, 1, 33, 0, 2, 17, 1, 3, 17, 1};
    if (memcmp(a + p, sof, sizeof sof))
        return false;
    p += sizeof sof;
    // A reconnect can change the Huffman tables. Publish a new cache key
    // only after the complete packet passes validation.
    const int start = p;
    if (saved.empty() || saved.size() + p + 20 >= bytes || memcmp(saved.data(), a + p, saved.size())) {
        if (a[p] != 255 || a[p + 1] != 196)
            return false;
        tables = std::make_unique<Tables>();
        for (int i = 0; i < 4; i++) {
            if (size_t(p + 21) >= bytes)
                return false;
            int len = a[p + 3];
            if (len < 20 || len > (i % 2 ? 181 : 31) || size_t(p + 2 + len) >= bytes)
                return false;
            if (a[p] != 255 || a[p + 1] != 196 || a[p + 2] || a[p + 3] != len ||
                a[p + 4] != (i / 2 + 16 * (i % 2)))
                return false;
            unsigned code = 0;
            int pos = p + 21;
            for (int b = 1; b <= 16; b++) {
                code *= 2;
                for (int j = 0; j < a[p + 4 + b]; j++) {
                    if (pos >= p + len + 2 || code >= (1u << b))
                        return false;
                    int sym = a[pos++];
                    if ((i % 2 == 0 && sym > 11) || (i % 2 != 0 && (sym & 15) > 10))
                        return false;
                    std::fill(tables->lut[i] + (code << (16 - b)), tables->lut[i] + ((code + 1) << (16 - b)),
                              static_cast<unsigned short>((b << 8) | sym));
                    ++code;
                }
            }
            if (pos != p + len + 2)
                return false;
            p += len + 2;
        }
    } else
        p += int(saved.size());
    const int tableEnd = p;
    const byte_t endheader[] = {255, 221, 0, 4, 0, 1, 255, 218, 0, 12, 3, 1, 0, 2, 17, 3, 17, 0, 63, 0};
    if (p + sizeof endheader >= bytes - 2 || memcmp(a + p, endheader, sizeof endheader))
        return false;
    p += sizeof endheader;
    int count = 0;
    input.offsets[0] = p;
    auto inspectMarker = [&](int pos) {
        if (size_t(pos + 1) >= bytes - 2)
            return false;
        if (a[pos + 1] == 0)
            return true;
        if (a[pos + 1] != 208 + (count & 7) || count >= groups - 1 || unsigned(pos) <= input.offsets[count])
            return false;
        input.offsets[++count] = pos + 2;
        return true;
    };
    auto ff = _mm_set1_epi8(-1);
    for (; size_t(p + 16) <= bytes - 2; p += 16) {
        auto chunk = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + p));
        unsigned mask = unsigned(_mm_movemask_epi8(_mm_cmpeq_epi8(chunk, ff)));
        for (; mask; mask &= mask - 1)
            if (!inspectMarker(p + std::countr_zero(mask)))
                return false;
    }
    for (; size_t(p) < bytes - 2; p++)
        if (a[p] == 255 && !inspectMarker(p))
            return false;
    if (count != groups - 1 || input.offsets[count] >= bytes - 2)
        return false;
    if (tables)
        saved.assign(a + start, a + tableEnd);
    input.offsets[groups] = unsigned(bytes);
    input.invalid = 0;
    memcpy(input.data, a, bytes);
    return true;
}

struct Stats {
    unsigned over, peak;
    unsigned char proxy[64 * 36 * 2];
};
static_assert(PictureReference::kBand8 == 3);
// Compare the whole frame to the last accepted NEW picture, not to the previous sample.
__global__ void comparePicture(const uchar4* image, const uchar4* ref, Stats* stats, bool haveRef, Geometry shape) {
    unsigned idx = blockIdx.x * blockDim.x + threadIdx.x;
    if (idx < 64 * 36) {
        unsigned col = idx % 64 * shape.width / 64;
        uchar4 v = image[(idx / 64 * shape.height / 36) * shape.pitchPairs + col / 2];
        stats->proxy[2 * idx] = (col & 1) ? v.z : v.x;
        stats->proxy[2 * idx + 1] = (col & 1) ? v.w : v.y;
    }
    unsigned count = 0, peak = 0;
    if (haveRef) {
        for (unsigned i = idx; i < shape.width * shape.height / 2; i += gridDim.x * blockDim.x) {
            auto a = image[shape.offset(i)], b = ref[i];
            unsigned dx = abs(int(a.x) - b.x), dy = abs(int(a.y) - b.y), dz = abs(int(a.z) - b.z),
                     dw = abs(int(a.w) - b.w);
            count += (dx > 3) + (dy > 3) + (dz > 3) + (dw > 3);
            peak = max(peak, max(max(dx, dy), max(dz, dw)));
        }
    }
    for (int delta = 16; delta; delta /= 2) {
        count += __shfl_down_sync(0xffffffff, count, delta);
        peak = max(peak, __shfl_down_sync(0xffffffff, peak, delta));
    }
    if (!(idx & 31)) {
        if (count)
            atomicAdd(&stats->over, count);
        if (peak)
            atomicMax(&stats->peak, peak);
    }
}
__global__ void remember(const uchar4* image, uchar4* ref, const Stats* stats, bool first,
                         Geometry shape, unsigned tolerance) {
    if (!first && stats->over <= tolerance)
        return;
    for (unsigned i = blockIdx.x * blockDim.x + threadIdx.x; i < shape.width * shape.height / 2; i += gridDim.x * blockDim.x)
        ref[i] = image[shape.offset(i)];
}
struct Surface {
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    cudaExternalMemory_t memory = nullptr;
    uchar4* ptr = nullptr;
    ~Surface() {
        if (ptr)
            cudaFree(ptr);
        if (memory)
            cudaDestroyExternalMemory(memory);
    }
    bool create(ID3D12Device* device, size_t length) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = length;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
                                                   D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource))))
            return false;
        HANDLE handle = nullptr;
        if (FAILED(device->CreateSharedHandle(resource.Get(), nullptr, GENERIC_ALL, nullptr, &handle)))
            return false;
        cudaExternalMemoryHandleDesc importDesc{};
        importDesc.type = cudaExternalMemoryHandleTypeD3D12Resource;
        importDesc.handle.win32.handle = handle;
        importDesc.size = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
        importDesc.flags = cudaExternalMemoryDedicated;
        const auto status = cudaImportExternalMemory(&memory, &importDesc);
        CloseHandle(handle);
        if (status != cudaSuccess)
            return false;
        cudaExternalMemoryBufferDesc map{};
        map.size = length;
        C(cudaExternalMemoryGetMappedBuffer(reinterpret_cast<void**>(&ptr), memory, &map));
        return true;
    }
};
struct DeviceScope {
    int old = -1;
    DeviceScope() {
        if (cudaGetDevice(&old) != cudaSuccess)
            old = -1;
    }
    ~DeviceScope() {
        if (old >= 0)
            cudaSetDevice(old);
    }
};
struct State {
    Geometry shape{};
    size_t length = 0, coeffBytes = 0;
    unsigned tolerance = 0;
    int gpu = -1;
    Input *device = nullptr, *host = nullptr;
    Tables* lut = nullptr;
    short* coeff = nullptr;
    cudaStream_t s = nullptr;
    Stats *stats = nullptr, *summary = nullptr;
    uchar4* reference = nullptr;
    std::vector<byte_t> saved;
    std::vector<std::unique_ptr<Surface>> pool;
    Microsoft::WRL::ComPtr<ID3D12Device> owner;
    uint64_t picture = 0;
    ~State() {
        if (gpu < 0)
            return;
        DeviceScope scope;
        cudaSetDevice(gpu);
        if (s)
            cudaStreamSynchronize(s);
        pool.clear();
        if (device)
            cudaFree(device);
        if (lut)
            cudaFree(lut);
        if (coeff)
            cudaFree(coeff);
        if (host)
            cudaFreeHost(host);
        if (stats)
            cudaFree(stats);
        if (summary)
            cudaFreeHost(summary);
        if (reference)
            cudaFree(reference);
        if (s)
            cudaStreamDestroy(s);
    }
    bool setup(const CaptureUploadFrame& frame) {
        auto* d = frame.device.Get();
        if (!d || !mjpegExtent(frame.width, frame.height) || frame.pitch != ((frame.width * 2 + 255) & ~255u) ||
            frame.bytes != frame.pitch * frame.height)
            return false;
        const unsigned columns = (frame.width + 15) / 16;
        shape = {frame.width, frame.height, columns, columns * ((frame.height + 7) / 8), frame.pitch / 4};
        length = frame.bytes;
        // The inverse transform reads eight MCUs per block, including a partial last block.
        coeffBytes = ((shape.groups + 7) & ~7u) * 256 * sizeof(short);
        tolerance = unsigned(PictureReference::toleranceFor(frame.width * frame.height * 2));
        auto id = d->GetAdapterLuid();
        int n = 0;
        C(cudaGetDeviceCount(&n));
        for (int i = 0; i < n; i++) {
            cudaDeviceProp prop{};
            if (cudaGetDeviceProperties(&prop, i) == cudaSuccess && prop.major >= 8 &&
                !memcmp(&id, prop.luid, sizeof(id))) {
                gpu = i;
                break;
            }
        }
        if (gpu < 0)
            return false;
        owner = d;
        C(cudaSetDevice(gpu));
        C(cudaStreamCreateWithFlags(&s, cudaStreamNonBlocking));
        C(cudaMallocHost(&host, sizeof(Input)));
        C(cudaMalloc(&device, sizeof(Input)));
        C(cudaMalloc(&lut, sizeof(Tables)));
        C(cudaMalloc(&coeff, coeffBytes));
        C(cudaMalloc(&stats, sizeof(Stats)));
        C(cudaMallocHost(&summary, sizeof(Stats)));
        C(cudaMalloc(&reference, length));
        return true;
    }
    Surface* surfaceFor(CaptureUploadFrame& frame) {
        for (auto& item : pool)
            if (item->resource.Get() == frame.resident.Get())
                return item.get();
        if (pool.size() >= 4)
            return nullptr;
        auto item = std::make_unique<Surface>();
        if (!item->create(owner.Get(), length))
            return nullptr;
        frame.resident = item->resource;
        pool.push_back(std::move(item));
        return pool.back().get();
    }
    bool decode(CaptureUploadFrame& frame, const byte_t* data, size_t size, bool consecutive, bool& packetRejected) {
        if (owner.Get() != frame.device.Get() || !frame.direct || frame.gpuBusy() || frame.width != shape.width ||
            frame.height != shape.height || frame.pitch != 4 * shape.pitchPairs || frame.bytes != length)
            return false;
        C(cudaSetDevice(gpu));
        std::unique_ptr<Tables> tables;
        if (!inspect(data, size, *host, saved, tables, shape)) {
            packetRejected = true;
            return false;
        }
        if (tables)
            C(cudaMemcpy(lut, tables.get(), sizeof(Tables), cudaMemcpyHostToDevice));
        auto* surface = surfaceFor(frame);
        if (!surface)
            return false;
        C(cudaMemcpyAsync(device, host, offsetof(Input, data) + size, cudaMemcpyHostToDevice, s));
        C(cudaMemsetAsync(coeff, 0, coeffBytes, s));
        C(cudaMemsetAsync(stats, 0, sizeof(Stats), s));
        const unsigned groups = shape.groups;
        entropy<<<(groups + 127) / 128, 128, 0, s>>>(device, lut, coeff, groups);
        inverse<<<(groups + 7) / 8, 256, 0, s>>>(coeff, surface->ptr, shape);
        // A CPU frame breaks the GPU comparison chain. Keep IDs monotonic.
        const bool haveReference = picture != 0 && consecutive;
        comparePicture<<<256, 256, 0, s>>>(surface->ptr, reference, stats, haveReference, shape);
        remember<<<256, 256, 0, s>>>(surface->ptr, reference, stats, !haveReference, shape, tolerance);
        C(cudaGetLastError());
        C(cudaMemcpyAsync(summary, stats, sizeof(Stats), cudaMemcpyDeviceToHost, s));
        C(cudaMemcpyAsync(&host->invalid, &device->invalid, sizeof(int), cudaMemcpyDeviceToHost, s));
        // One completion point on the decode worker before publication. The
        // reverse handoff uses the existing per-frame D3D12 read fence above.
        C(cudaStreamSynchronize(s));
        if (host->invalid) {
            packetRejected = true;
            return false;
        }
        memcpy(frame.proxy, summary->proxy, sizeof(summary->proxy));
        frame.proxyValid = true;
        frame.pictureRepeat = haveReference && summary->over <= tolerance;
        if (!frame.pictureRepeat)
            ++picture;
        frame.pictureId = (uint64_t(0xCD) << 56) | picture;
        frame.pictureMaxDelta = frame.pictureMax8 = summary->peak;
        frame.pictureOver = std::min<unsigned>(summary->over, unsigned(PictureReference::kDecidedOver));
        frame.pictureValid = true;
        frame.residentReady = true;
        return true;
    }
};
} // namespace
void releaseMjpegCuda(void* state) noexcept { delete static_cast<State*>(state); }
bool decodeMjpegCuda(void*& opaque, pipeline::CaptureUploadFrame& frame, const uint8_t* data,
                     size_t size, bool consecutive, bool& packetRejected) noexcept {
    packetRejected = false;
    DeviceScope scope;
    if (scope.old < 0 || !frame.device || !data)
        return false;
    try {
        auto* state = static_cast<State*>(opaque);
        if (!state) {
            state = new State;
            opaque = state;
            if (!state->setup(frame))
                return false;
        }
        return state->decode(frame, data, size, consecutive, packetRejected);
    } catch (...) {
        return false;
    }
}
} // namespace veyra::source
