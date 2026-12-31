#pragma once

// MediaFileSource - local video file input (FFmpeg containers/codecs,
// including H.264/HEVC/AV1 and professional MOV codecs when the selected
// FFmpeg prefix provides their decoders)
// composing the product veyra_media libraries. No second decode
// implementation exists here: FFmpegDemuxer + FFmpegVideoDecoder do the
// work; this class owns contract translation (PTS/duration/color/flags/
// epoch) and the seek protocol.
// Forward declaration: the RPU parsed by libdovi from the EL stream (see the
// elDoviMeta_ member). FFmpeg owns the struct layout; only a pointer is stored here.
struct AVDOVIMetadata;
struct AVCodecContext;
struct AVCodecParameters;
struct AVCodecParserContext;
struct AVFrame;
struct AVPacket;
struct IDXGIAdapter3;

#include "veyra/pipeline/DoviCm4.h"   // creative anchors from libdovi

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string_view>

#include "veyra/media/DemuxSession.h"
#include "veyra/media/FFmpegDemuxer.h"
#include "veyra/media/FFmpegVideoDecoder.h"

#include <deque>
#include <map>
#include "veyra/media/FFmpegDeinterlacer.h"
#include "veyra/source/IFrameSource.h"
#include "veyra/source/PictureRhythm.h"

// FFmpeg's bitstream filter context (libavcodec/bsf.h). Forward-declared so this
// header keeps its existing include surface.
struct AVBSFContext;

namespace veyra::source {

class MediaFileSource final : public IFrameSource {
public:
    MediaFileSource() = default;
    ~MediaFileSource() override;

    MediaFileSource(const MediaFileSource&) = delete;
    MediaFileSource& operator=(const MediaFileSource&) = delete;

    bool open(const SourceOpenDesc& desc) override;
    const SourceInfo& info() const override { return info_; }
    SourceReadStatus read(pipeline::FramePacket& out, const AVFrame** decodedFrame) override;
    bool seek(const pipeline::Rational& targetSeconds) override;
    void close() noexcept override;

    // The preview owner disables speculative packets when its GPU schedule is full.
    void setDecodeAheadAllowed(bool allowed) noexcept { decodeAheadAllowed_ = allowed; }

    // Takes effect with the next picture.
    void setEvenRhythm(bool on) noexcept { evenRhythm_ = on; if (!on) rhythmFits_ = -1; }
    // Pictures of the film a second while they are given out evenly; 0: at their own times; -1: not for this file;
    // -2: too little video memory.
    double evenRhythmFps() const;

    uint64_t framesRead() const { return framesRead_; }
    uint64_t seekCount() const { return seekCount_; }
    uint64_t epoch() const { return epoch_; }
    const std::wstring& errorMessage() const { return errorMessage_; }

    // ---- network / server playback (#48) -----------------------------------------
    // The shared demux session the audio pipeline reads from too; null for local files.
    std::shared_ptr<media::DemuxSession> sharedSession() const { return demuxer_.session(); }
    uint64_t videoBits(int64_t second) const {
        return second < firstRateSecond_ ? 0 : demuxer_.videoBits(second);
    }
    // Zeroed (active=false) when the source does not go through a session.
    media::NetworkStats networkStats() const;
    // Playback position on the media timeline, written by the engine each turn so the
    // session knows how much is buffered ahead.
    void setPlaybackPositionMs(double ms);

private:
    pipeline::ColorDescription parseColor(const AVCodecParameters* params) const;
    bool fallbackToSoftware(std::string_view reason);
    bool openD3D11Decoder(const AVCodecParameters* params, bool interlaced);
    // Software or D3D11VA. seekBack: resume after the last delivered frame.
    bool reopenDecoder(bool software, bool seekBack);
    ID3D12Device* d3d12Device_ = nullptr;   // borrowed from SourceOpenDesc
    uint64_t d3d12AdapterLuid_ = 0;
    bool d3d11vaAtKeyframe_ = false;
    void beginDiscontinuity();
    void resetCorruptionState();
    void startKeyframeWait();
    bool tolerateDecoderError();
    bool keepDamagedPicture(const AVFrame* frame);

    media::FFmpegDemuxer demuxer_;
    media::FFmpegVideoDecoder decoder_;
    media::FFmpegDeinterlacer deinterlacer_;
    // Custom (P5): Dolby Vision Profile 7 enhancement layer. The EL rides inside
    // each access unit as private NAL type 63, so a second decoder consumes the
    // same packets. Off unless the caller asks for it, so BL playback is byte
    // identical while this is still being brought up.
    media::FFmpegVideoDecoder elDecoder_;
    AVFrame* elFrame_ = nullptr;      // EL frame matched to the frame in flight (owned)
    // Custom (P5): decoded EL frames keyed by timestamp, waiting for their base frame.
    std::map<int64_t, AVFrame*> elByPts_;
    uint32_t elLastWidth_ = 0, elLastHeight_ = 0;   // last decoded EL extent
    // RPU parsed by libdovi straight from the enhancement layer. Some Dolby test
    // material (FEL_test_for_AVS) keeps the RPU there and ships no dovi_config, so
    // FFmpeg never exposes AV_FRAME_DATA_DOVI_METADATA for it.
    AVDOVIMetadata* elDoviMeta_ = nullptr;
    // Custom (完整 C): CM v2.9 / v4.0 creative anchors. Kept beside the FFmpeg
    // metadata because libdovi is the only path that can see L8 at all -
    // FFmpeg's AVDOVIMetadata stops at L2.
    pipeline::DoviCm4Info elDoviCm4_{};
    bool cm4Reported_ = false;
    // The base layer's own RPU, parsed from the packet because FFmpeg turns it
    // into frame side data and the anchors are not exposed there.
    AVDOVIMetadata* cm4Meta_ = nullptr;
    pipeline::DoviCm4Info baseCm4_{};
    bool baseCm4Valid_ = false;
    void parseCm4FromBasePacket(const AVPacket* packet);
    bool elDoviMetaValid_ = false;
    // Index of the enhancement layer when it travels as its own video stream
    // (Dolby test material); -1 when the layer rides inside the base packets.
    int elStreamIndex_ = -1;
    bool elFromStream_ = false;   // layer packets come from their own stream
    // Custom (P7): FFmpeg's dovi_split bitstream filter produces the enhancement
    // layer bitstream out of the same access units. When the container also
    // carries the EL's own parameter sets (Matroska hvcE, surfaced by libavformat
    // as AV_PKT_DATA_HEVC_CONF) this replaces the hand-written NAL walk and keeps
    // the EL decoder valid across seeks, because nothing has to be re-sniffed
    // from the stream. Without the hvcE record the built-in walk stays in use.
    AVBSFContext* elSplitter_ = nullptr;
    bool elSplitterActive_ = false;
    // Raw timestamp distance (stream time base ticks) still treated as the same
    // picture when pairing a base frame with its enhancement frame.
    int64_t elMatchTolerance_ = 0;
    // Consecutive RPUs that declare "no residual in this layer" (MEL).
    unsigned elMelStrikes_ = 0;
    bool elMelDrop_ = false;   // set in readBase(), consumed at the top of read()
    // Custom (P7): the RPU curve diagnosis is logged once per state change, not
    // once per frame. Reset on open and seek so a new position reports again.
    bool p7CurveReported_ = false;
    bool p7CurveReady_ = false;
    // Custom (P7): how many frames the mapping could / could not be evaluated for,
    // so a stream's mix of usable and refused RPUs is a number and not a guess.
    uint64_t p7CurveSupportedFrames_ = 0;
    uint64_t p7CurveRefusedFrames_ = 0;
    // Custom (P7): where the enhancement layer goes missing. `feedCalls` counts
    // access units offered to the splitter, `packetHits` the ones that carried EL
    // NALs, `forcedDeliveries` the base frames delivered without a layer - either
    // because the layer stream had already moved past them (the usual case on a
    // sparse stream) or because the queue could not wait any longer.
    uint64_t elFeedCalls_ = 0, elPacketHits_ = 0, elForcedDeliveries_ = 0;
    // Custom (DV extension blocks): record which levels the stream declares and,
    // when present, the L5 active-area rectangle. Descriptive only.
    bool doviExtReported_ = false;
    // A base frame held back while waiting for its EL counterpart (bounded wait).
    std::deque<std::pair<pipeline::FramePacket, AVFrame*>> baseWaiting_;
    // Custom (P7 fix): a base frame taken out of baseWaiting_ is a clone, so it
    // keeps one surface of the decoder's fixed d3d11va array checked out. The
    // caller only borrows it until its next read() (EngineController clones it
    // into cachedFrame first), so it is released at the top of that read().
    // Without that release one surface leaked per delivered frame until
    // avcodec_send_packet failed with ENOMEM (-12) and playback stopped.
    AVFrame* deliveredHeld_ = nullptr;
    std::vector<std::vector<uint8_t>> elParamSets_; // VPS/SPS/PPS of the EL, re-sent per AU
    bool elLayerEnabled_ = false;
    bool elLayerOpen_ = false;
    unsigned elLayerFrames_ = 0, elLayerMisses_ = 0;
    // Returns true when this packet actually carried enhancement layer data.
    bool feedEnhancementLayer(const AVPacket* packet);
    // Custom (P7): EL bitstream extraction. Both return an OWNED packet, or null
    // when this access unit carries no enhancement layer.
    bool openEnhancementSplitter(const AVCodecParameters* params);
    void closeEnhancementSplitter();
    AVPacket* splitEnhancementPacket(const AVPacket* packet);
    AVPacket* buildEnhancementPacket(const AVPacket* packet);
    bool openEnhancementDecoder(const AVCodecParameters* elParams, int timeBaseNum, int timeBaseDen);
    // Custom (P7): nearest enhancement frame within elMatchTolerance_, dropping
    // the ones whose base frame has already gone past.
    bool takeElNear(int64_t pts, AVFrame** outFrame);
    void dropStaleEl(int64_t oldestBasePts);
    SourceReadStatus readPicture(pipeline::FramePacket& out, const AVFrame** decodedFrame);   // as the file has them
    SourceReadStatus readBase(pipeline::FramePacket& out, const AVFrame** decodedFrame);
    std::unique_ptr<PictureRhythm> rhythm_;                         // from the first time it is switched on
    bool evenRhythm_ = false, rhythmReserved_ = false;
    int rhythmFits_ = -1;                                           // into the video memory; -1: not looked at yet
    uint32_t rhythmLooks_ = 0;
    std::shared_ptr<IDXGIAdapter3> rhythmAdapter_;
    bool rhythmPossible() const;
    bool rhythmFits();
    void drainElFrames();
    void closeEnhancementLayer();
    bool deinterlaceEnabled_=true,filterDraining_=false;
    // Field-coded H.264 (#362): FFmpeg flags its pictures bottom field first
    // whatever the stream sends. A parser notes which field each pair starts
    // with; a decoded picture keeps the PTS of its first field's packet.
    AVCodecParserContext* fieldParser_=nullptr;
    AVCodecContext* fieldParserContext_=nullptr;
    struct PictureStart{int64_t pts=INT64_MIN;int structure=0;};
    std::array<PictureStart,64> pictureStarts_{};
    size_t pictureStartNext_=0;
    int openField_=0,openFieldOrderCount_=0;   // first field still waiting for its second one
    std::optional<bool> lastPairTopFirst_;
    bool fieldOrderLogged_=false;
    void openFieldParser(const AVCodecParameters* params);
    void resetFieldParser();
    void closeFieldParser();
    PictureStart& lastPictureStart();
    void noteFieldPacket(const AVPacket* packet);
    void noteField(const uint8_t* data, int size, int64_t pts);
    std::optional<bool> sentTopFieldFirst(const AVFrame* frame);
    pipeline::DoviFrameInfo doviFrameInfo{};   // Dolby Vision L1 (RPU), invalid unless present
    // Damaged data tolerance (network sources, MPEG-TS) and buffering reads.
    bool nonBlocking_=false,tolerant_=false,waitKeyframe_=false,pendingDiscontinuity_=false;
    media::CorruptPolicy corruptPolicy_=media::CorruptPolicy::Conceal;
    uint64_t corruptPacketsSeen_=0,corruptFramesSeen_=0,decoderErrorsSeen_=0;
    std::chrono::steady_clock::time_point lastReadCall_{},noOutputSince_{},lastCorruptLog_{},lastForcedReconnect_{},errorWindowStart_{},waitKeyframeSince_{};
    unsigned errorsInWindow_=0;
    SourceInfo info_{};
    // The "HLG auto-detect" switch for this source, kept here so the per-frame
    // colour write-back can re-apply it. parseColor() only reads the stream, so the
    // write-back would otherwise restore the SDR reading every frame and the switch
    // would look applied at open then silently do nothing.
    IptvHlgMode iptvHlg_ = IptvHlgMode::Off;
    uint64_t sequence_ = 0;
    uint64_t epoch_ = 1;
    uint64_t framesRead_ = 0;
    uint64_t ptsFallbacks_ = 0; // frames delivered with best_effort/dts timestamps
    uint64_t seekCount_ = 0;
    bool pendingSeekFlag_ = false;
    int64_t firstRateSecond_ = 0;
    bool draining_ = false;
    // E3 (deep-perf 2026-11-30): after a frame is handed out, the next packet is sent
    // to the hardware decoder at once, so its decode runs while the graph processes
    // this frame instead of in front of the next one. A failure found while reading
    // ahead is acted on at the next read(), never while the handed-out frame is in use.
    bool decodeAheadAllowed_ = true;
    bool decodeAheadSoftwareFallback_ = false;
    std::wstring decodeAheadError_;
    bool decodeAheadLogged_ = false;
    bool decodeAheadEligible(const AVFrame* frame) const;
    void decodeAhead();
    bool eofSignalled_ = false;
    std::wstring errorMessage_;
    int64_t lastPtsUs_ = INT64_MIN;
    // After a mid-stream software fallback seeks back to a keyframe: frames up to
    // this PTS were already delivered by the hardware decoder and are skipped.
    int64_t resumeAfterUs_ = INT64_MIN;
    // Container start time in microseconds: PTS values are absolute, so subtracting
    // it makes frame timestamps media-relative (0..duration) like every other source.
    int64_t startTimeUs_ = 0;
    std::wstring path_;
    bool preferHardwareDecode_ = false;
    bool requireHardwareDecode_ = false; // "强制硬解": never fall back to software
    const std::atomic<bool>* cancelled_ = nullptr;
};

} // namespace veyra::source
