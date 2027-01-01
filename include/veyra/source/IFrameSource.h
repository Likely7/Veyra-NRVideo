#pragma once

// IFrameSource - the unified input contract (Playbook R2/R7). Sources
// produce pipeline::FramePacket metadata plus the decoded frame view; the
// graph's ingress stage owns the single color conversion into the canonical
// linear RGBA16F working texture (Product Spec 7).
#include <cstdint>
#include <string>
#include <atomic>

#include "veyra/media/NetworkSettings.h"
#include "veyra/pipeline/FramePacket.h"
#include "veyra/source/FileColorOverride.h"
#include "veyra/source/DolbyVision.h"

struct AVFrame;

namespace veyra::source {

namespace pipeline = veyra::pipeline;

struct SourceOpenDesc {
    std::wstring path;
    bool preferHardwareDecode = true; // hardware first, software fallback explicit
    // User setting "强制硬解": a file whose hardware decoder cannot open fails
    // with a clear error instead of falling back to software decode.
    bool requireHardwareDecode = false;
    void* d3d12Device = nullptr;      // ID3D12Device* when hardware decode is wanted
    void* d3d12Queue = nullptr;       // ID3D12CommandQueue*
    // Adapter the D3D12 device lives on. The D3D11VA path creates its own
    // D3D11 device on the same adapter so decoded surfaces can be shared.
    uint64_t d3d12AdapterLuid = 0;
    bool legacyCaptureRgbForDiagnostic = false; // explicit A/B only; never set by the player
    const std::atomic<bool>* cancelled = nullptr;
    bool deinterlace = false; // playback opt-in; unchanged default for offline consumers
    bool deinterlaceGpuBwdif = false; // hardware decoding: our BWDIF pass instead of the driver's method (#722)
    bool deinterlaceFollowMotion = false; // with deinterlaceGpuBwdif: a second stage that follows the motion
    // Custom (P5): decode the Dolby Vision profile 7 enhancement layer. Off by
    // default; the setting behind it is still opt-in while the path is new.
    bool decodeDolbyEnhancementLayer = false;
    // Network and server playback (#48). Offline consumers (export, tools, tests) keep
    // the defaults: strict about damaged data, reads that wait, direct file reads.
    media::NetworkSettings network;   // the user's buffering / reconnect / damaged-picture choices
    bool nonBlocking = false;         // player: read() may return Waiting while the network buffers
    bool tolerateCorruption = false;  // player: keep going through damaged packets (network sources, MPEG-TS)
    // Extra HTTP request headers for a network source, one "Name: value" per line.
    // Some CDNs (Bilibili's among them) reject a media request without the site's
    // Referer, so a resolved stream URL is not usable on its own.
    std::wstring networkHeaders;
    // Separate audio address for a source whose container carries no audio.
    //
    // DASH serves video and audio as two independent streams, so a Bilibili video
    // arrives as a video URL plus an audio URL. Empty means the container has its
    // own audio track and nothing changes.
    std::wstring audioPath;
    // "HLG auto-detect" (issue #350). Off / on / on-with-8-bit. On means a stream
    // that declares no transfer at all but is BT.2020 NCL above 8 bits is read as
    // HLG. The 8-bit level additionally accepts 8-bit BT.2020 NCL streams, which
    // carrier IPTV transcodes produce; off by default because that combination can
    // also be genuine BT.2020-10 SDR.
    IptvHlgMode iptvHlgMode = IptvHlgMode::Off;
};

// HDR Vivid (CUVA 005.1:2021) dynamic metadata, as the HEVC parser hands it over
// on a decoded frame. Descriptive only: Veyra reports that the stream carries it,
// the colour chain keeps using the static curve exactly like HDR10+ today.
struct HdrVividInfo {
    bool present = false;          // at least one decoded frame carried it
    uint8_t systemStartCode = 0;   // shall be 0x01
    uint8_t numWindows = 0;        // 1..3
    uint64_t framesWithMetadata = 0;
};

// HDR10+ (SMPTE ST 2094-40) dynamic metadata. Same story as HDR Vivid: FFmpeg
// parses the SEI, Veyra only reports that the stream carries it.
struct Hdr10PlusInfo {
    bool present = false;
    uint64_t framesWithMetadata = 0;
};

struct SourceInfo {
    bool opened = false;
    pipeline::SourceKind kind = pipeline::SourceKind::Unknown;
    uint32_t width = 0;
    uint32_t height = 0;
    // Display aspect ratio (width/height) after the container's sample aspect
    // ratio and rotation are applied. 0 = unknown, use width/height. Live
    // sources report their format's ratio; files read it from the stream.
    double displayAspect = 0.0;
    // Rotation from the container display matrix, in degrees (0/90/180/270).
    // Informational: the decoder does not rotate, the UI reports it.
    int rotationDegrees = 0;
    pipeline::Rational duration;
    double averageFps = 0.0;         // informational only; the pipeline is PTS-driven
    int nominalRateNum = 0, nominalRateDen = 0; // candidate, not proof of CFR
    double timestampQuantum = 0.0;
    bool hardwareDecodeActive = false;
    bool deinterlaced = false;
    std::string deinterlacePath;
    // Which decode path actually produced the frames: "d3d12va", "d3d11va" or
    // "software". Descriptive only; the UI/telemetry must not claim a path the
    // session is not using.
    std::string videoDecodePath;
    // File diagnostics. These are descriptive capability results, not a
    // promise that every profile of the codec is supported.
    std::string containerName;
    std::string videoCodecName;
    std::string videoPixelFormatName;
    DolbyVisionInfo dolbyVision;
    HdrVividInfo hdrVivid;
    Hdr10PlusInfo hdr10Plus;
    pipeline::ColorDescription color;
    // True when the opened source looks like an undeclared IPTV HLG feed and the
    // auto-detect switch is off. Descriptive only - the colour chain keeps the SDR
    // reading until the viewer turns the switch on.
    bool looksLikeUndeclaredHlg = false;
};

enum class SourceReadStatus : uint8_t {
    Frame = 0,  // packet metadata + decoded frame valid
    Eos,        // source fully drained
    Error,
    Waiting,   // live capture has no new sample yet; poll cancellation then retry
};

class IFrameSource {
public:
    virtual ~IFrameSource() = default;

    virtual bool open(const SourceOpenDesc& desc) = 0;
    virtual const SourceInfo& info() const = 0;

    // Reads the next frame. On Frame, `out` carries the full packet metadata
    // and `decodedFrame` points at the FFmpeg frame (owned by the source,
    // valid until the next read). The ingress stage converts it.
    virtual SourceReadStatus read(pipeline::FramePacket& out, const AVFrame** decodedFrame) = 0;

    // Unsupported for capture/image sources. Atomic: demuxer seek + decoder
    // flush; the next read carries the Seek flag and a fresh epoch.
    virtual bool seek(const pipeline::Rational& targetSeconds) = 0;

    virtual void close() noexcept = 0;
};

} // namespace veyra::source
