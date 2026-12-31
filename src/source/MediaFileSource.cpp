#include "veyra/source/MediaFileSource.h"
#include "veyra/pipeline/ColorMetadata.h"
#include "veyra/source/DolbyVisionRpu.h"
#include "veyra/source/DolbyVisionRpuDecode.h"   // RpuBitReader
#include "veyra/pipeline/DolbyVisionP7.h"
#include "veyra/pipeline/PqTransfer.h"

#include <climits>
#include <cstddef>
#include <cmath>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <format>
#include <fstream>
#include <string_view>
#include <vector>

#include <dxgi1_4.h>
#include <wrl/client.h>

#include "veyra/Log.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <libavutil/hdr_dynamic_vivid_metadata.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/hwcontext_d3d12va.h>
#include <libavutil/hwcontext.h>
}
#if VEYRA_HAVE_LIBDOVI
// After the extern "C" block so <libavutil/dovi_meta.h> has C linkage here.
#include "veyra/source/LibDoviBridge.h"
#endif

#include <thread>
#include <algorithm>
namespace veyra::source {
namespace {
// Custom (P5): dump the RPU compositing parameters of the first frames so the
// BL+EL reconstruction can be prototyped and validated outside the renderer.
// Gated by VEYRA_DOVI_MAPPING_DUMP=<path>; never on in production.
void dumpDoviMapping(const AVDOVIMetadata& meta, unsigned frameIndex) {
    static const char* path = std::getenv("VEYRA_DOVI_MAPPING_DUMP");
    static std::ofstream out;
    static bool opened = false;
    static unsigned written = 0;
    if (path == nullptr || path[0] == '\0') return;
    if (!opened) { out.open(path, std::ios::trunc); opened = true; }
    if (!out || written >= 12) return;
    ++written;
    const auto& h = *av_dovi_get_header(&meta);
    const auto& m = *av_dovi_get_mapping(&meta);
    out << "{\"frame\":" << frameIndex
        << ",\"coefLog2Denom\":" << int(h.coef_log2_denom)
        << ",\"blBitDepth\":" << int(h.bl_bit_depth)
        << ",\"elBitDepth\":" << int(h.el_bit_depth)
        << ",\"vdrBitDepth\":" << int(h.vdr_bit_depth)
        << ",\"disableResidual\":" << int(h.disable_residual_flag)
        << ",\"extMappingIdc\":" << int(h.ext_mapping_idc_0_4)
        << ",\"blFullRange\":" << int(h.bl_video_full_range_flag)
        << ",\"nlqMethod\":" << int(m.nlq_method_idc)
        << ",\"curves\":[";
    for (int c = 0; c < 3; ++c) {
        const auto& cv = m.curves[c];
        const int pieces = cv.num_pivots > 0 ? cv.num_pivots - 1 : 0;
        if (c) out << ',';
        out << "{\"numPivots\":" << int(cv.num_pivots) << ",\"pivots\":[";
        for (int i = 0; i < int(cv.num_pivots); ++i) { if (i) out << ','; out << cv.pivots[i]; }
        out << "],\"mappingIdc\":[";
        for (int i = 0; i < pieces; ++i) { if (i) out << ','; out << int(cv.mapping_idc[i]); }
        out << "],\"polyOrder\":[";
        for (int i = 0; i < pieces; ++i) { if (i) out << ','; out << int(cv.poly_order[i]); }
        out << "],\"polyCoef\":[";
        for (int i = 0; i < pieces; ++i)
            for (int k = 0; k < 3; ++k) { out << (i || k ? "," : "") << cv.poly_coef[i][k]; }
        out << "],\"mmrOrder\":[";
        for (int i = 0; i < pieces; ++i) { if (i) out << ','; out << int(cv.mmr_order[i]); }
        out << "],\"mmrConstant\":[";
        for (int i = 0; i < pieces; ++i) { if (i) out << ','; out << cv.mmr_constant[i]; }
        out << "],\"mmrCoef\":[";
        for (int i = 0; i < pieces; ++i)
            for (int o = 0; o < 3; ++o)
                for (int j = 0; j < 7; ++j) out << (i || o || j ? "," : "") << cv.mmr_coef[i][o][j];
        out << "]}";
    }
    out << "],\"nlq\":[";
    for (int c = 0; c < 3; ++c) {
        const auto& n = m.nlq[c];
        if (c) out << ',';
        out << "{\"offset\":" << n.nlq_offset << ",\"inMax\":" << n.vdr_in_max
            << ",\"slope\":" << n.linear_deadzone_slope
            << ",\"threshold\":" << n.linear_deadzone_threshold << "}";
    }
    out << "]}\n";
}

// File playback software decode: frame threading up to four workers regardless
// of resolution (1080p60 H.264/HEVC on one thread fell below real time when
// hardware decode was unavailable, sweep 2026-09-22 C2). Live capture keeps
// its own low-latency single-thread policy in CaptureCompressedDecoder.
unsigned softwareDecodeThreads(int, int) {
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    return std::clamp(cores / 2u, 2u, 4u);
}
}


namespace {

int64_t rationalToUs(const pipeline::Rational& r)
{
    if (!r.known || r.den == 0) { return 0; }
    return static_cast<int64_t>(static_cast<long double>(r.num) * 1000000.0L
        / static_cast<long double>(r.den) + (r.num >= 0 ? 0.5L : -0.5L));
}

// Prefer the container PTS; fall back to FFmpeg's best-effort estimate and
// finally the packet DTS. Raw elementary streams and some TS/AVI muxes
// leave pts unset on individual frames, which used to stop playback
// outright (sweep 2026-09-22 B4). Still never invent a value.
// PTS is absolute in the container timeline (m2ts starts at e.g. 4200 s), while
// duration and seeking are relative: subtract the container start time so the
// position readout and the scrubber agree with the media's own 0..duration.
pipeline::Rational framePts(const AVFrame* frame, int tbNum, int tbDen, int64_t startTimeUs)
{
    const int64_t stamp = frame->pts != AV_NOPTS_VALUE ? frame->pts
        : frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp
        : frame->pkt_dts;
    if (stamp == AV_NOPTS_VALUE || tbDen <= 0) { return pipeline::Rational::unknown(); }
    const int64_t startStamp = startTimeUs > 0
        ? av_rescale_q(startTimeUs, AVRational{1, 1000000}, AVRational{tbNum, tbDen}) : 0;
    return pipeline::Rational{(stamp - startStamp) * static_cast<int64_t>(tbNum), tbDen};
}

// Custom (P5): the Dolby Vision enhancement layer travels inside each access unit
// as private NAL type 63, framed as 0x7E 0x01 followed by a complete standard NAL.
// Strip the framing and hand the decoder only the inner NALs.
std::vector<std::vector<uint8_t>> extractEnhancementNals(const uint8_t* data, int size, unsigned lengthSize) {
    std::vector<std::vector<uint8_t>> out;
    if (data == nullptr || size < 8 || lengthSize < 1 || lengthSize > 4) return out;
    int pos = 0;
    while (pos + int(lengthSize) + 3 <= size) {
        uint32_t length = 0;
        for (unsigned b = 0; b < lengthSize; ++b) length = (length << 8) | data[pos + b];
        pos += int(lengthSize);
        // Unsigned: int(length) of a hostile length >= 2^31 is negative and passed the bound.
        if (length == 0 || length > uint32_t(size - pos)) break;
        const uint8_t* nal = data + pos;
        if (((nal[0] >> 1) & 0x3F) == 63 && length >= 4 && nal[0] == 0x7E && nal[1] == 0x01) {
            const int inner = int(length) - 2;
            if (pos + 2 + inner <= size) out.emplace_back(data + pos + 2, data + pos + 2 + inner);
        }
        pos += int(length);
    }
    return out;
}

// Where the second picture of an H.264 packet starts, or the packet's size.
// MP4, MKV and MXF can put both fields of a pair into one packet. lengthSize 0
// means start codes.
int secondPictureStart(const uint8_t* data, int size, int lengthSize)
{
    int pictures = 0, pictureEnd = 0;
    const auto startsSecond = [&](int nal, int end) {
        const int type = nal < end ? data[nal] & 0x1F : 0;
        if (type != 1 && type != 2 && type != 5) return false;   // not a slice
        // first_mb_in_slice 0 (one set bit) opens a picture.
        if (nal + 1 < end && (data[nal + 1] & 0x80) && ++pictures == 2) return true;
        pictureEnd = end;
        return false;
    };
    if (lengthSize) {
        for (int pos = 0; size - pos > lengthSize;) {
            uint32_t length = 0;
            for (int b = 0; b < lengthSize; ++b) length = (length << 8) | data[pos + b];
            pos += lengthSize;
            if (length == 0 || length > uint32_t(size - pos)) break;
            if (startsSecond(pos, pos + int(length))) return pictureEnd;
            pos += int(length);
        }
        return size;
    }
    for (int nal = 0, pos = 2;;) {
        const auto* one = pos < size ? static_cast<const uint8_t*>(std::memchr(data + pos, 1, size_t(size - pos))) : nullptr;
        if (one && (one[-1] || one[-2])) { pos = int(one - data) + 1; continue; }
        if (nal && startsSecond(nal, one ? int(one - data) - 2 : size)) return pictureEnd;
        if (!one) return size;
        nal = int(one - data) + 1;
        pos = nal + 2;
    }
}

// Whether the sequence header allows interlaced pictures. The probed field
// order only describes the first picture, and a TV stream can start with a
// progressive one.
bool allowsInterlacedPictures(const AVCodecParameters& params)
{
    const uint8_t* data = params.extradata;
    const int size = params.extradata_size;
    if (!data || size < 8) return false;
    if (params.codec_id == AV_CODEC_ID_MPEG2VIDEO) {
        for (int i = 0; i + 5 < size; ++i) {   // sequence extension: progressive_sequence
            if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1 && data[i + 3] == 0xB5 && data[i + 4] >> 4 == 1)
                return (data[i + 5] & 8) == 0;
        }
        return false;
    }
    if (params.codec_id != AV_CODEC_ID_H264) return false;
    // H.264 SPS: frame_mbs_only_flag.
    int pos = data[0] == 1 ? 8 : 0;   // avcC: the first SPS follows its count and 16-bit size
    while (data[0] != 1 && pos + 3 < size &&
           !(data[pos] == 0 && data[pos + 1] == 0 && data[pos + 2] == 1 && (data[pos + 3] & 0x1F) == 7)) ++pos;
    if (data[0] != 1) pos += 3;
    if (pos >= size || (data[pos] & 0x1F) != 7) return false;
    std::vector<uint8_t> rbsp;
    for (int i = pos + 1; i < size; ++i) {
        if (data[i] == 3 && data[i - 1] == 0 && data[i - 2] == 0) continue;   // emulation prevention
        rbsp.push_back(data[i]);
    }
    RpuBitReader bits(rbsp.data(), rbsp.size());
    const uint32_t profile = bits.bits(8);
    bits.skip(16);   // constraint flags, level
    bits.ueGolomb();
    switch (profile) {
    case 100: case 110: case 122: case 244: case 44: case 83: case 86: case 118: case 128: case 138: case 139: case 134: case 135: {
        const uint64_t chroma = bits.ueGolomb();
        if (chroma == 3) bits.skip(1);
        bits.ueGolomb(); bits.ueGolomb(); bits.skip(1);   // bit depths, transform bypass
        if (bits.bits(1)) {
            for (int list = 0; list < (chroma == 3 ? 12 : 8) && bits.ok(); ++list) {
                if (!bits.bits(1)) continue;
                int64_t last = 8, next = 8;
                for (int i = 0; i < (list < 6 ? 16 : 64) && bits.ok(); ++i) {
                    if (next) next = (last + bits.seGolomb() + 256) % 256;
                    if (next) last = next;
                }
            }
        }
        break;
    }
    default: break;
    }
    bits.ueGolomb();   // log2_max_frame_num
    const uint64_t orderType = bits.ueGolomb();
    if (orderType == 0) {
        bits.ueGolomb();
    } else if (orderType == 1) {
        bits.skip(1); bits.seGolomb(); bits.seGolomb();
        for (uint64_t left = bits.ueGolomb(); left && bits.ok(); --left) bits.seGolomb();
    }
    bits.ueGolomb(); bits.skip(1);          // reference frames, gaps in frame_num
    bits.ueGolomb(); bits.ueGolomb();       // size in macroblocks
    const bool frameOnly = bits.bits(1) != 0;
    return bits.ok() && !frameOnly;
}

} // namespace

MediaFileSource::~MediaFileSource()
{
    close();
}

bool MediaFileSource::fallbackToSoftware(std::string_view reason)
{
    d3d11vaAtKeyframe_ = false;
    if (!decoder_.hardwareActive() || path_.empty()) {
        return false;
    }
    if (requireHardwareDecode_) {
        veyra::log::error("source-file", std::format(
            "hardware decode required by the user setting; refusing the software fallback (reason={})", reason));
        return false;
    }
    veyra::log::warn("source-file", std::format(
        "D3D12VA {} fallback to software reason={} path=redacted resumeUs={}", framesRead_ != 0 ? "mid-stream" : "first-frame", reason, lastPtsUs_));
    return reopenDecoder(true, true);
}

bool MediaFileSource::openD3D11Decoder(const AVCodecParameters* params, bool interlaced)
{
    if (!decoder_.openD3D11VA(params, demuxer_.videoTimeBaseNum(), demuxer_.videoTimeBaseDen(),
            d3d12AdapterLuid_, d3d12Device_)) {
        veyra::log::warn("source-file", "D3D11VA open failed; falling back to software decode (explicit)");
        return false;
    }
    // FFmpeg sizes the D3D11VA pool for the decoder alone: six surfaces for MPEG-2,
    // twenty for H.264, which 16 reference frames use up. Our asynchronous D3D12
    // deinterlacer retains its inputs across eight field jobs, so reserve references
    // before the first packet creates the pool.
    if (deinterlaceEnabled_ && interlaced) decoder_.setExtraHardwareFrames(8);
    veyra::log::info("source-file", "D3D11VA decode active (HEVC/interlaced compatibility; NT-handle surfaces shared to D3D12)");
    return true;
}

bool MediaFileSource::reopenDecoder(bool software, bool seekBack)
{
    // Mid-stream changes (driver/pool errors after frames were delivered, or the
    // first interlaced picture) reopen the decoder and seek back to the last
    // delivered PTS; the caller sees a Discontinuity flag so temporal history
    // resets (sweep B5).
    const bool midStream = framesRead_ != 0;
    const int64_t resumeUs = lastPtsUs_;
    d3d11vaAtKeyframe_ = false;
    rhythmReserved_ = false;
    rhythmFits_ = -1;
    deinterlacer_.close();filterDraining_=false;
    resetFieldParser();
    // Custom (P7 fix): the frames held for pairing belong to the hardware decoder
    // that is about to be destroyed, and each one pins one of its d3d11va
    // surfaces. Drop them before the device goes away.
    for (auto& held : baseWaiting_) av_frame_free(&held.second);
    baseWaiting_.clear();
    if (deliveredHeld_ != nullptr) av_frame_free(&deliveredHeld_);
    decoder_.close();
    if (seekBack && !demuxer_.shared()) {
        demuxer_.close();
        if (!demuxer_.open(path_,cancelled_)) {
            veyra::log::error("source-file", "could not reopen the demuxer for the new decoder");
            return false;
        }
    }
    const auto* params = demuxer_.videoCodecParameters();
    if (params == nullptr || !((!software && openD3D11Decoder(params, true)) ||
            (!requireHardwareDecode_ && decoder_.openSoftware(params, demuxer_.videoTimeBaseNum(),
                demuxer_.videoTimeBaseDen(), softwareDecodeThreads(params->width, params->height))))) {
        veyra::log::error("source-file", "decoder reopen failed");
        return false;
    }
    if (params->codec_id == AV_CODEC_ID_H264 && deinterlaceEnabled_) openFieldParser(params);
    info_.hardwareDecodeActive = decoder_.hardwareActive();
    if (midStream && resumeUs != INT64_MIN) {
        // A live session cannot go back: the new decoder continues at the current position.
        if (!seekBack || (demuxer_.shared() && !demuxer_.seekable())) veyra::log::warn("source-file", "the reopened decoder continues at the current position");
        else if (!demuxer_.seekToUs(std::max<int64_t>(0, resumeUs))) veyra::log::warn("source-file", "the reopened decoder could not seek back; continuing from stream start");
        else resumeAfterUs_ = resumeUs;
        decoder_.flushBuffers();
        // The engine treats Seek as a hard history reset; frames the hardware
        // decoder already delivered are skipped in readBase.
        pendingSeekFlag_ = true;
        lastPtsUs_ = INT64_MIN;
        ++epoch_;
    }
    info_.videoDecodePath = decoder_.decodePathName();
    info_.containerName = demuxer_.formatName();
    startTimeUs_ = demuxer_.startTimeUs();
    veyra::log::info("source-file", std::format("container start_us={} (PTS are absolute; frame timestamps subtract this)", startTimeUs_));
    info_.videoPixelFormatName = params->format >= 0 && av_get_pix_fmt_name(static_cast<AVPixelFormat>(params->format))
        ? av_get_pix_fmt_name(static_cast<AVPixelFormat>(params->format)) : "unknown";
    draining_ = false;
    eofSignalled_ = false;
    lastPtsUs_ = INT64_MIN;
    return true;
}

// Custom (P7): FFmpeg's own Dolby Vision splitter. It emits exactly the
// enhancement layer bitstream (private NAL type 63 with its two-byte wrapper
// stripped), takes the EL's parameter sets from the container's hvcE record and
// halves the extent for a 4K base layer. Nothing has to be re-derived from the
// stream, so the EL decoder also survives a seek without losing its parameter
// sets. Requires libavformat to have surfaced AV_PKT_DATA_HEVC_CONF.
bool MediaFileSource::openEnhancementSplitter(const AVCodecParameters* params) {
    closeEnhancementSplitter();
    if (params == nullptr) return false;
    const AVBitStreamFilter* filter = av_bsf_get_by_name("dovi_split");
    if (filter == nullptr) {
        veyra::log::info("source-dovi-el", "dovi_split bitstream filter unavailable; using the built-in NAL walk");
        return false;
    }
    AVBSFContext* context = nullptr;
    if (av_bsf_alloc(filter, &context) < 0) return false;
    const auto fail = [&context]() {
        av_bsf_free(&context);
        return false;
    };
    if (avcodec_parameters_copy(context->par_in, params) < 0) return fail();
    // Without the enhancement layer's own configuration record the filter would
    // hand the EL decoder the base layer's hvcC: the wrong extent and the wrong
    // parameter sets. The walk sniffs them from the stream instead.
    if (av_packet_side_data_get(context->par_in->coded_side_data,
            context->par_in->nb_coded_side_data, AV_PKT_DATA_HEVC_CONF) == nullptr) {
        veyra::log::info("source-dovi-el", "container carries no hvcE record; using the built-in NAL walk");
        return fail();
    }
    context->time_base_in = AVRational{demuxer_.videoTimeBaseNum(), demuxer_.videoTimeBaseDen()};
    if (av_opt_set(context, "mode", "el", AV_OPT_SEARCH_CHILDREN) < 0) return fail();
    if (av_bsf_init(context) < 0) return fail();
    elSplitter_ = context;
    elSplitterActive_ = true;
    veyra::log::info("source-dovi-el", std::format("dovi_split filter ready mode=el EL {}x{} extradata={} bytes",
        context->par_out->width, context->par_out->height, context->par_out->extradata_size));
    return true;
}

void MediaFileSource::closeEnhancementSplitter() {
    av_bsf_free(&elSplitter_);
    elSplitterActive_ = false;
}

// Owned packet with this access unit's enhancement layer, or null when the unit
// carries none (the filter reports EAGAIN, which is the normal sparse case).
AVPacket* MediaFileSource::splitEnhancementPacket(const AVPacket* packet) {
    if (elSplitter_ == nullptr || packet == nullptr) return nullptr;
    AVPacket* input = av_packet_clone(packet);
    if (input == nullptr) return nullptr;
    const int sent = av_bsf_send_packet(elSplitter_, input);
    av_packet_free(&input);   // the filter holds the reference either way
    if (sent < 0) {
        av_bsf_flush(elSplitter_);
        return nullptr;
    }
    AVPacket* el = av_packet_alloc();
    if (el == nullptr) return nullptr;
    const int received = av_bsf_receive_packet(elSplitter_, el);
    if (received < 0) {
        if (received != AVERROR(EAGAIN) && received != AVERROR_EOF) av_bsf_flush(elSplitter_);
        av_packet_free(&el);
        return nullptr;
    }
    return el;
}

// Fallback splitter: the enhancement layer travels as private NAL type 63 framed
// as 0x7E 0x01 followed by a complete standard NAL, and its VPS/SPS/PPS appear in
// the first access unit that carries one.
AVPacket* MediaFileSource::buildEnhancementPacket(const AVPacket* packet) {
    if (packet == nullptr || packet->data == nullptr) return nullptr;
    const auto nals = extractEnhancementNals(packet->data, packet->size, 4);
    if (nals.empty()) return nullptr;
    if (!elLayerOpen_) {
        std::vector<const std::vector<uint8_t>*> sets;
        for (const auto& nal : nals) {
            if (nal.size() < 2) continue;
            const unsigned type = (nal[0] >> 1) & 0x3F;
            if (type == 32 || type == 33 || type == 34) sets.push_back(&nal);
        }
        if (sets.size() < 3) return nullptr;  // parameter sets not complete yet
        std::vector<uint8_t> extradata;
        for (const auto* set : sets) {
            elParamSets_.push_back(*set);
            const uint8_t startCode[4] = {0, 0, 0, 1};
            extradata.insert(extradata.end(), startCode, startCode + 4);
            extradata.insert(extradata.end(), set->begin(), set->end());
        }
        AVCodecParameters* par = avcodec_parameters_alloc();
        if (par == nullptr) return nullptr;
        par->codec_type = AVMEDIA_TYPE_VIDEO;
        par->codec_id = AV_CODEC_ID_HEVC;
        par->format = AV_PIX_FMT_YUV420P10LE;
        par->extradata = static_cast<uint8_t*>(av_mallocz(extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        if (par->extradata == nullptr) { avcodec_parameters_free(&par); return nullptr; }
        std::memcpy(par->extradata, extradata.data(), extradata.size());
        par->extradata_size = int(extradata.size());
        const bool opened = openEnhancementDecoder(par, 0, 0);
        avcodec_parameters_free(&par);
        if (!opened) {
            elLayerEnabled_ = false;
            return nullptr;
        }
    }
#if VEYRA_HAVE_LIBDOVI
    // Dolby's own test material keeps the RPU in the enhancement layer (type 62
    // NAL) and ships no dovi_config, so FFmpeg never exposes
    // AV_FRAME_DATA_DOVI_METADATA for it. Parse that NAL with libdovi here: the
    // packet built below deliberately carries only VCL NALs, so this is the last
    // point where the RPU is still visible.
    {
        static unsigned rpuReported = 0;
        for (const auto& nal : nals) {
            if (nal.size() < 2) continue;
            if (((nal[0] >> 1) & 0x3F) != 62) continue;
            if (elDoviMeta_ == nullptr) {
                elDoviMeta_ = source::allocDoviMetadata();
            }
            const bool ok = elDoviMeta_ != nullptr &&
                source::decodeRpuWithLibDovi(nal.data(), nal.size(), elDoviMeta_, &elDoviCm4_);
            if (ok) elDoviMetaValid_ = true;
            if (rpuReported < 3) {
                ++rpuReported;
                log::info("source-dovi-el", std::format(
                    "libdovi: RPU from EL type-62 NAL ({} bytes) parse={} head={:02x}{:02x}",
                    nal.size(), ok ? 1 : 0, int(nal[0]), nal.size() > 1 ? int(nal[1]) : 0));
            }
            break;
        }
    }
#endif
    std::vector<uint8_t> accessUnit;
    // Only VCL NALs (types 0-31) belong in the packet stream. The type 63 payloads
    // also carry SEI and other private data; handing those to the decoder made it
    // discard whole access units.
    for (const auto& nal : nals) {
        if (nal.size() < 2) continue;
        const unsigned type = (nal[0] >> 1) & 0x3F;
        if (type > 31) continue;
        const uint8_t startCode[4] = {0, 0, 0, 1};
        accessUnit.insert(accessUnit.end(), startCode, startCode + 4);
        accessUnit.insert(accessUnit.end(), nal.begin(), nal.end());
    }
    if (accessUnit.empty()) return nullptr;
    AVPacket* elPacket = av_packet_alloc();
    if (elPacket == nullptr) return nullptr;
    if (av_new_packet(elPacket, int(accessUnit.size())) < 0) { av_packet_free(&elPacket); return nullptr; }
    std::memcpy(elPacket->data, accessUnit.data(), accessUnit.size());
    elPacket->pts = packet->pts;
    elPacket->dts = packet->dts;
    return elPacket;
}

bool MediaFileSource::openEnhancementDecoder(const AVCodecParameters* elParams, int timeBaseNum, int timeBaseDen) {
    if (elParams == nullptr) return false;
    // lowLatency: frame-level threading buffers frames before emitting them, which
    // made the decoded enhancement layer lag the base frame by one or two and
    // painted stale residuals onto the picture. tolerateErrors: the residual stream
    // is sparse by design, so its reference chain is incomplete on purpose.
    elLayerOpen_ = elDecoder_.openSoftware(elParams, timeBaseNum, timeBaseDen, 2,
        /*lowLatency=*/true, /*tolerateErrors=*/true);
    if (!elLayerOpen_) {
        veyra::log::error("source-dovi-el", "enhancement layer decoder refused the parameter sets");
        return false;
    }
    veyra::log::info("source-dovi-el", std::format("enhancement layer decoder opened extradata={} bytes {}x{}",
        elParams->extradata_size, elDecoder_.width(), elDecoder_.height()));
    return true;
}

// Custom (P7): pairing tolerance instead of exact equality. The EL decoder runs
// one frame behind the base decoder by construction, so the oldest waiting base
// frame is the one that gets its layer first; see read().
bool MediaFileSource::takeElNear(int64_t pts, AVFrame** outFrame) {
    if (outFrame == nullptr || pts == AV_NOPTS_VALUE) return false;
    const auto it = elByPts_.lower_bound(pts - elMatchTolerance_);
    if (it == elByPts_.end() || it->first - elMatchTolerance_ > pts) return false;
    av_frame_free(outFrame);
    *outFrame = it->second;
    elByPts_.erase(it);
    return true;
}

// Custom (P7): an enhancement frame older than the OLDEST waiting base frame can
// never be used again: its own base picture has already been delivered. The bound
// has to be the oldest waiting frame, not whichever frame is being probed, or the
// layer of an older frame still in the queue would be thrown away.
void MediaFileSource::dropStaleEl(int64_t oldestBasePts) {
    if (oldestBasePts == AV_NOPTS_VALUE) return;
    while (!elByPts_.empty() && elByPts_.begin()->first + elMatchTolerance_ < oldestBasePts) {
        av_frame_free(&elByPts_.begin()->second);
        elByPts_.erase(elByPts_.begin());
    }
}

// Custom (P5): decode the Dolby Vision enhancement layer that rides inside the
// same access units as the base layer. Any failure disables the path instead of
// disturbing playback.
void MediaFileSource::parseCm4FromBasePacket(const AVPacket* packet) {
#if !VEYRA_HAVE_LIBDOVI
    // Every symbol this function needs comes from the libdovi bridge, which is
    // compiled out in a reduced build (VEYRA_ENABLE_LIBDOVI=OFF).
    (void)packet;
    baseCm4Valid_ = false;
#else
    baseCm4Valid_ = false;
    if (packet == nullptr || packet->data == nullptr || packet->size <= 0) return;
    const uint8_t* p = packet->data;
    const size_t n = size_t(packet->size);
    size_t off = 0;
    while (off + 5 <= n) {
        const uint32_t len = (uint32_t(p[off]) << 24) | (uint32_t(p[off + 1]) << 16) |
                             (uint32_t(p[off + 2]) << 8) | uint32_t(p[off + 3]);
        if (len < 3 || off + 4 + len > n) return;
        if (((p[off + 4] >> 1) & 0x3F) == 62) {
            if (cm4Meta_ == nullptr) cm4Meta_ = source::allocDoviMetadata();
            if (cm4Meta_ != nullptr) {
                const size_t payloadOff = off + 6;          // skip the 2-byte NAL header
                const size_t payloadBytes = size_t(len) - 2;
                if (payloadOff + payloadBytes <= n) {
                    uint8_t* copy = static_cast<uint8_t*>(av_mallocz(payloadBytes + AV_INPUT_BUFFER_PADDING_SIZE));
                    if (copy != nullptr) {
                        ::memcpy(copy, p + payloadOff, payloadBytes);
                        pipeline::DoviCm4Info parsed;
                        if (source::decodeRpuWithLibDovi(copy, payloadBytes, cm4Meta_, &parsed)) {
                            // A well-formed RPU with no vdr_dm_data parses fine but
                            // yields no anchors; marking that valid would shadow the
                            // L2 trims FFmpeg already extracted.
                            baseCm4_ = parsed;
                            baseCm4Valid_ = parsed.valid();
                        }
                        av_free(copy);
                    }
                }
            }
            return;
        }
        off += 4 + len;
    }
#endif
}

bool MediaFileSource::feedEnhancementLayer(const AVPacket* packet) {
    const auto elStart = std::chrono::steady_clock::now();
    // Custom (完整 C): the creative anchors ride on the BASE packet, whatever the
    // enhancement layer does, so parse them before the early return below.
    // Throttled: a full libdovi parse per frame is measurable next to the P7
    // reconstruction, and the anchors only move when the scene does.
    if (elLayerEnabled_ && (sequence_ % 15) == 0) parseCm4FromBasePacket(packet);

    if (!elLayerEnabled_ || packet == nullptr || packet->data == nullptr || packet->size <= 0) return true;
    // The enhancement layer is sparse by design here: only about half the base
    // frames carry one, in a repeating pattern. An empty packet is normal, and it
    // must report "no EL for this frame" so the caller does not reuse the texture
    // uploaded for the previous one.
    ++elFeedCalls_;
    {
        static unsigned feDbg = 0;
        if (feDbg < 3) {
            ++feDbg;
            log::info("source-dovi-el", std::format("feed call={} fromStream={} streamIndex={} enabled={}",
                elFeedCalls_, elFromStream_ ? 1 : 0, elStreamIndex_, elLayerEnabled_ ? 1 : 0));
        }
    }
    AVPacket* elPacket = nullptr;
    if (elFromStream_) {
        // The layer is a real stream: its packets are already demuxed and carry
        // the RPU (type 62) as well as the residual pictures.
        // Validity is per frame: a packet without a type-62 NAL (parameter sets,
        // recovery points) must not leave the previous frame's curve in place.
        elDoviMetaValid_ = false;
        if (!demuxer_.takeElPacket(&elPacket)) return false;
#if VEYRA_HAVE_LIBDOVI
        {
            const uint8_t* p = elPacket->data;
            const size_t n = size_t(elPacket->size);
            // The stream's packets are Annex B (00 00 01 / 00 00 00 01): walk the
            // NAL units and hand the type-62 one to libdovi.
            static unsigned rpuReported = 0;
            size_t pos = 0;
            bool sawRpu = false;
            while (pos + 3 < n) {
                if (!(p[pos] == 0 && p[pos + 1] == 0 && p[pos + 2] == 1)) { ++pos; continue; }
                const size_t hdr = pos + 3;
                if (hdr >= n) break;
                size_t end = n;
                for (size_t j = hdr + 1; j + 3 < n; ++j) {
                    if (p[j] == 0 && p[j + 1] == 0 && p[j + 2] == 1) { end = j; break; }
                }
                const int nalType = (p[hdr] >> 1) & 0x3F;
                if (nalType == 62) {
                    if (elDoviMeta_ == nullptr) {
                        elDoviMeta_ = source::allocDoviMetadata();
                    }
                    // Skip the 2-byte NAL header: libdovi wants the RBSP payload,
                    // which starts with the 0x19 unspec62 prefix.
                    const size_t payloadOff = hdr + 2;
                    bool ok = false;
                    if (elDoviMeta_ != nullptr && payloadOff < end) {
                        // Copy into a fresh buffer: libdovi must not read inside the
                        // FFmpeg packet allocation, whose tail padding is not ours.
                        const size_t payloadBytes = end - payloadOff;
                        uint8_t* copy = static_cast<uint8_t*>(av_mallocz(payloadBytes + AV_INPUT_BUFFER_PADDING_SIZE));
                        if (copy != nullptr) {
                            memcpy(copy, p + payloadOff, payloadBytes);
                            ok = source::decodeRpuWithLibDovi(copy, payloadBytes, elDoviMeta_);
                            av_free(copy);
                        }
                    }
                    if (ok) elDoviMetaValid_ = true;
                    sawRpu = true;
                    ++rpuReported;
                    log::info("source-dovi-el", std::format(
                        "libdovi: RPU from EL stream NAL ({} bytes) parse={} total={}",
                        end - hdr, ok ? 1 : 0, rpuReported));
                    break;
                }
                pos = end;
            }
        }
#endif
    } else {
        elPacket = elSplitterActive_ ? splitEnhancementPacket(packet) : buildEnhancementPacket(packet);
    }
    if (elPacket == nullptr) return false;
    ++elPacketHits_;
    // Report the layer's coverage and the pairing loss every 300 access units: a
    // FEL disc is expected to carry EL on (nearly) every frame, so a low hit rate
    // means the splitter is not extracting it and a low pairing rate means the
    // queue gives up too early. Both look like flicker on screen.
    if (elFeedCalls_ % 300 == 0) {
        veyra::log::info("source-dovi-el", std::format(
            "EL coverage feed={} carried={} ({:.1f}%) delivered_without_layer={}",
            elFeedCalls_, elPacketHits_,
            elFeedCalls_ ? 100.0 * double(elPacketHits_) / double(elFeedCalls_) : 0.0,
            elForcedDeliveries_));
    }
    const bool sent = elDecoder_.sendPacket(elPacket);
    av_packet_free(&elPacket);
    if (!sent) {
        if (++elLayerMisses_ == 30) {
            veyra::log::warn("source-dovi-el", "enhancement layer decoder rejects packets; disabling");
            elLayerEnabled_ = false;
            closeEnhancementLayer();
        }
        return true;
    }
    // Frames are drained in one place only (drainElFrames): a second receiveFrame
    // loop here competed for the decoder's single output slot, which left the
    // pairing map empty on most frames.
    drainElFrames();
    // Custom (P5): once, report what the enhancement layer actually contains. A
    // frame of pure 512 would mean "zero residual" and the composite would have to
    // be identical to the base layer, so this distinguishes "no EL on this frame"
    // from "EL present but ignored".
    {
        static bool residualLogged = false;
        if (!residualLogged && elFrame_ != nullptr && elFrame_->data[0] != nullptr &&
            elFrame_->format == AV_PIX_FMT_YUV420P10LE) {
            const auto* row = reinterpret_cast<const uint16_t*>(elFrame_->data[0]);
            const int stridePx = elFrame_->linesize[0] / 2;
            int minV = 1 << 20, maxV = -(1 << 20);
            int64_t sum = 0, count = 0;
            for (int y = 0; y < elFrame_->height; y += 8) {
                for (int x = 0; x < elFrame_->width; x += 8) {
                    const int v = int(row[size_t(y) * stridePx + x]) & 0x3FF;
                    minV = std::min(minV, v);
                    maxV = std::max(maxV, v);
                    sum += v;
                    ++count;
                }
            }
            // Frames without an EL decode to a flat 512 (zero residual), so keep
            // looking until one actually carries a signal.
            if (count > 0 && maxV > minV) {
                residualLogged = true;
                log::info("source-dovi-el", std::format(
                    "EL luma samples: min={} max={} mean={:.1f} (offset {} => residual {}..{})",
                    minV, maxV, double(sum) / double(count), 512, minV - 512, maxV - 512));
            }
        }
    }
    static double elTotalMs = 0.0;
    static unsigned elPackets = 0;
    elTotalMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - elStart).count();
    ++elPackets;
    if (elLayerFrames_ <= 3 || (elLayerFrames_ && elLayerFrames_ % 100 == 0))
        veyra::log::info("source-dovi-el", std::format("decoded={} status={} format={} {}x{} avgCost={:.2f}ms over {} packets held={} waiting={}",
            elLayerFrames_, int(elDecoder_.receiveStatus()),
            elFrame_ ? int(elFrame_->format) : -1,
            elFrame_ ? elFrame_->width : 0, elFrame_ ? elFrame_->height : 0,
            elPackets ? elTotalMs / double(elPackets) : 0.0, elPackets,
            deliveredHeld_ != nullptr ? 1 : 0, baseWaiting_.size()));
    // The packet carried layer data; whether its frame has decoded yet is what
    // drainElFrames reports through the pairing table.
    return true;
}

void MediaFileSource::closeEnhancementLayer() {
    elDecoder_.close();
    if (elFrame_ != nullptr) { av_frame_free(&elFrame_); elFrame_ = nullptr; }
#if VEYRA_HAVE_LIBDOVI
    if (elDoviMeta_ != nullptr) { av_free(elDoviMeta_); elDoviMeta_ = nullptr; elDoviMetaValid_ = false; }
    // Custom (完整 C): the base-layer RPU buffer and its anchors go with the layer.
    elDoviCm4_ = {};
    cm4Reported_ = false;
    if (cm4Meta_ != nullptr) { av_free(cm4Meta_); cm4Meta_ = nullptr; }
    baseCm4_ = pipeline::DoviCm4Info{}; baseCm4Valid_ = false;
#endif
    elParamSets_.clear();
    elLayerOpen_ = false;
}


// Custom (P5): pull every decodable enhancement frame into the PTS table.
void MediaFileSource::drainElFrames() {
    if (!elLayerOpen_) return;
    static unsigned drainDbg = 0;
    for (;;) {
        const AVFrame* decoded = elDecoder_.receiveFrame();
        if (decoded == nullptr) {
            if (drainDbg < 6 || drainDbg % 500 == 0)
                log::info("source-dovi-el", std::format("drain: empty call={} cache={}", drainDbg, elByPts_.size()));
            ++drainDbg;
            break;
        }
        AVFrame* copy = av_frame_clone(decoded);
        if (copy == nullptr) continue;
        const int64_t elPts = copy->best_effort_timestamp != AV_NOPTS_VALUE
            ? copy->best_effort_timestamp : copy->pts;
        if (elPts == AV_NOPTS_VALUE) { av_frame_free(&copy); continue; }
        auto it = elByPts_.find(elPts);
        if (it != elByPts_.end()) av_frame_free(&it->second);
        elByPts_[elPts] = copy;
        ++elLayerFrames_;   // stats moved here with the single-consumer change
        if (drainDbg < 6 || drainDbg % 500 == 0)
            log::info("source-dovi-el", std::format("drain: got elPts={} cache={}", elPts, elByPts_.size()));
        ++drainDbg;
        while (elByPts_.size() > 8) {
            av_frame_free(&elByPts_.begin()->second);
            elByPts_.erase(elByPts_.begin());
        }
    }
}

// Custom (P5): hold a base frame for at most a couple of frames while its
// enhancement layer catches up, then deliver it without one. This is the only way
// to pair them: the EL decoder reorders, so the layer for frame N is only decoded
// after frame N has already been produced by the base decoder.
SourceReadStatus MediaFileSource::readPicture(pipeline::FramePacket& out, const AVFrame** decodedFrame) {
    if (decodedFrame != nullptr) *decodedFrame = nullptr;
    // Custom (P7 fix): the caller has finished with the frame it borrowed from
    // the previous call. Releasing it here is what keeps the fixed d3d11va
    // surface array from running dry; see the member comment in the header.
    if (deliveredHeld_ != nullptr) av_frame_free(&deliveredHeld_);
    if (!elLayerEnabled_) return readBase(out, decodedFrame);

    // Custom (P7): a MEL layer declares in its RPU that the layer carries no
    // residual at all, so composing it only burns decode time. readBase() raises
    // the flag once the evidence is consistent, and the EL path is dropped here,
    // before anything is handed out.
    if (elMelDrop_) {
        elMelDrop_ = false;
        elLayerEnabled_ = false;
        veyra::log::info("source-dovi-el",
            "RPU declares no usable residual on the observed frames; MEL layer, composing skipped");
        closeEnhancementLayer();
        for (auto& entry : elByPts_) av_frame_free(&entry.second);
        elByPts_.clear();
        return readBase(out, decodedFrame);
    }

    auto ptsOf = [](const AVFrame* f) -> int64_t {
        if (f == nullptr) return AV_NOPTS_VALUE;
        return f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    };

    for (int spin = 0; spin < 4; ++spin) {
        drainElFrames();
        // Only the OLDEST waiting base frame may be delivered. Handing out a newer
        // one because it happens to have its layer reorders the picture, and on a
        // stream where only half the frames carry a layer that is exactly what the
        // viewer sees as a frame jumping back and forth. mpv's pairing filter keeps
        // the same rule for the same reason.
        if (!baseWaiting_.empty()) {
            const int64_t headPts = ptsOf(baseWaiting_.front().second);
            dropStaleEl(headPts);   // anything older than the head can never be used
            AVFrame* el = nullptr;
            bool deliver = false;
            bool withLayer = false;
            if (std::getenv("VEYRA_DOVI_EL_PTS") != nullptr) {
                static unsigned waitDbg = 0;
                if (++waitDbg <= 10 || waitDbg % 100 == 0) {
                    std::string keys;
                    for (const auto& kv : elByPts_) keys += std::format("{} ", kv.first);
                    log::info("source-dovi-el", std::format("wait check pts={} cached=[{}] held={}",
                        headPts, keys, baseWaiting_.size()));
                }
            }
            if (takeElNear(headPts, &el)) {
                deliver = true;
                withLayer = true;
            } else if (!elByPts_.empty() && elByPts_.begin()->first > headPts + elMatchTolerance_) {
                // The layer stream is ordered and has already moved past this frame, so
                // its layer is never coming: this base frame genuinely has none. Deliver
                // it now instead of waiting for the queue to overflow - waiting would
                // cost three frames of latency and still force the same decision.
                deliver = true;
            } else if (baseWaiting_.size() >= 3) {
                deliver = true;   // safety valve: never stall playback for a layer
            }
            if (deliver) {
                if (withLayer) {
                    if (std::getenv("VEYRA_DOVI_EL_PTS") != nullptr) {
                        static unsigned okDbg = 0;
                        if (++okDbg <= 8)
                            log::info("source-dovi-el", std::format("PAIRED held pts={} el=1", headPts));
                    }
                    // Ownership moves to the member: takeElNear removed it from the
                    // table, so someone has to free it on the next match.
                    if (elFrame_ != nullptr) av_frame_free(&elFrame_);
                    elFrame_ = el;
                } else {
                    ++elForcedDeliveries_;
                }
                out = baseWaiting_.front().first;
                out.doviEl = withLayer ? elFrame_ : nullptr;
                if (decodedFrame != nullptr) *decodedFrame = baseWaiting_.front().second;
                deliveredHeld_ = baseWaiting_.front().second;   // freed on the next read()
                baseWaiting_.pop_front();
                return SourceReadStatus::Frame;
            }
        }


        pipeline::FramePacket pkt{};
        const AVFrame* frame = nullptr;
        const auto status = readBase(pkt, &frame);
        if (status != SourceReadStatus::Frame) return status;
        drainElFrames();

        AVFrame* el = nullptr;
        {
            static unsigned dbg = 0;
            if (std::getenv("VEYRA_DOVI_EL_PTS") != nullptr && ++dbg <= 12) {
                const int64_t bp = ptsOf(frame);
                std::string keys;
                for (const auto& kv : elByPts_) keys += std::format("{} ", kv.first);
                log::info("source-dovi-el", std::format("attempt base_pts={} cached=[{}] held={}", bp, keys, baseWaiting_.size()));
            }
        }
        if (takeElNear(ptsOf(frame), &el)) {
            if (std::getenv("VEYRA_DOVI_EL_PTS") != nullptr) {
                static unsigned okDbg2 = 0;
                if (++okDbg2 <= 8)
                    log::info("source-dovi-el", std::format("PAIRED direct pts={} el={}", ptsOf(frame), el?1:0));
            }
            if (elFrame_ != nullptr) av_frame_free(&elFrame_);
            elFrame_ = el;
            pkt.doviEl = elFrame_;
            out = pkt;
            if (decodedFrame != nullptr) *decodedFrame = frame;
            return SourceReadStatus::Frame;
        }

        // No layer yet: keep this frame and fetch the next one so the EL decoder
        // advances. The caller sees the frames in the same order, one frame later.
        AVFrame* held = av_frame_clone(frame);
        if (held == nullptr) {
            out = pkt;
            if (decodedFrame != nullptr) *decodedFrame = frame;
            return SourceReadStatus::Frame;
        }
        baseWaiting_.emplace_back(std::move(pkt), held);
    }

    // Defensive: deliver whatever is oldest so playback cannot stall.
    if (!baseWaiting_.empty()) {
        out = baseWaiting_.front().first;
        out.doviEl = nullptr;
        if (decodedFrame != nullptr) *decodedFrame = baseWaiting_.front().second;
        deliveredHeld_ = baseWaiting_.front().second;
        baseWaiting_.pop_front();
        return SourceReadStatus::Frame;
    }
    return readBase(out, decodedFrame);
}

pipeline::ColorDescription MediaFileSource::parseColor(const AVCodecParameters* params) const
{    pipeline::ColorDescription cd;
    switch (params->format) {
    case AV_PIX_FMT_NV12: cd.pixelFormat = pipeline::SourcePixelFormat::NV12; break;
    case AV_PIX_FMT_P010: cd.pixelFormat = pipeline::SourcePixelFormat::P010; break;
    case AV_PIX_FMT_YUV420P: cd.pixelFormat = pipeline::SourcePixelFormat::Yuv420P; break;
    case AV_PIX_FMT_YUYV422: cd.pixelFormat = pipeline::SourcePixelFormat::Yuy2; break;
    case AV_PIX_FMT_BGRA: cd.pixelFormat = pipeline::SourcePixelFormat::Bgra8; break;
    default: cd.pixelFormat = pipeline::SourcePixelFormat::Unknown; break;
    }
    switch (params->color_range) {
    case AVCOL_RANGE_MPEG: cd.range = pipeline::ColorRange::Limited; break;
    case AVCOL_RANGE_JPEG: cd.range = pipeline::ColorRange::Full; break;
    default: cd.range = pipeline::ColorRange::Unknown; break;
    }
    switch (params->color_space) {
    case AVCOL_SPC_BT470BG: cd.matrix = pipeline::YuvMatrix::BT601; break;
    case AVCOL_SPC_SMPTE170M: cd.matrix = pipeline::YuvMatrix::BT601; break;
    case AVCOL_SPC_BT709: cd.matrix = pipeline::YuvMatrix::BT709; break;
    case AVCOL_SPC_BT2020_NCL: cd.matrix = pipeline::YuvMatrix::BT2020NCL; break;
    case AVCOL_SPC_BT2020_CL: cd.matrix = pipeline::YuvMatrix::BT2020CL; break;
    default: cd.matrix = pipeline::YuvMatrix::Unknown; break;
    }
    switch (params->color_trc) {
    case AVCOL_TRC_BT709: cd.transfer = pipeline::TransferFunction::BT709; break;
    case AVCOL_TRC_IEC61966_2_1: cd.transfer = pipeline::TransferFunction::SRGB; break;
    case AVCOL_TRC_BT2020_10: cd.transfer = pipeline::TransferFunction::BT2020_10; break;
    case AVCOL_TRC_LINEAR: cd.transfer = pipeline::TransferFunction::Linear; break;
    default: cd.transfer = pipeline::TransferFunction::Unknown; break;
    }
    switch (params->color_primaries) {
    case AVCOL_PRI_BT470M:
    case AVCOL_PRI_BT470BG: cd.primaries = pipeline::ColorPrimaries::BT601_625; break;
    case AVCOL_PRI_SMPTE170M: cd.primaries = pipeline::ColorPrimaries::BT601_525; break;
    case AVCOL_PRI_BT709: cd.primaries = pipeline::ColorPrimaries::BT709; break;
    case AVCOL_PRI_BT2020: cd.primaries = pipeline::ColorPrimaries::BT2020; break;
    default: cd.primaries = pipeline::ColorPrimaries::Unknown; break;
    }

    if (cd.primaries == pipeline::ColorPrimaries::Unknown) {
        cd.primaries = cd.matrix==pipeline::YuvMatrix::BT2020NCL||cd.matrix==pipeline::YuvMatrix::BT2020CL?pipeline::ColorPrimaries::BT2020:pipeline::ColorPrimaries::BT709;
        cd.primariesAssumed = true;
    }
    // Standard desktop SDR playback retains RGB signal levels after range
    // expansion and YUV matrix conversion. Match the working decode to the
    // sink encode; don't apply a reference-monitor gamma adjustment here.
    cd.preserveSdrCodeValues = true;
    if(const auto* data=av_packet_side_data_get(params->coded_side_data,params->nb_coded_side_data,AV_PKT_DATA_MASTERING_DISPLAY_METADATA);data&&data->size>=sizeof(AVMasteringDisplayMetadata)){
        const auto* m=reinterpret_cast<const AVMasteringDisplayMetadata*>(data->data);
        if(m->has_luminance&&m->max_luminance.den>0)cd.hdrMasteringPeakNits=float(av_q2d(m->max_luminance));
    }
    if(const auto* data=av_packet_side_data_get(params->coded_side_data,params->nb_coded_side_data,AV_PKT_DATA_CONTENT_LIGHT_LEVEL);data&&data->size>=sizeof(AVContentLightMetadata)){
        const auto* m=reinterpret_cast<const AVContentLightMetadata*>(data->data);cd.hdrMaxCllNits=float(m->MaxCLL);cd.hdrMaxFallNits=float(m->MaxFALL);
    }
    AVFrame metadata{};metadata.format=params->format;metadata.height=info_.height;metadata.color_range=params->color_range;metadata.colorspace=params->color_space;metadata.color_trc=params->color_trc;
    return pipeline::resolveFrameColor(metadata,cd);
}

bool MediaFileSource::open(const SourceOpenDesc& desc)
{
    close();
    // A previous file's enhancement layer must not leak into this one: the
    // fallback below only assigns these when it actually finds a second stream.
    elStreamIndex_ = -1;
    elFromStream_ = false;
    path_ = desc.path;
    cancelled_ = desc.cancelled;
    d3d12Device_=static_cast<ID3D12Device*>(desc.d3d12Device);d3d12AdapterLuid_=desc.d3d12AdapterLuid;d3d11vaAtKeyframe_=false;
    deinterlaceEnabled_=desc.deinterlace;filterDraining_=false;closeFieldParser();
    preferHardwareDecode_ = desc.preferHardwareDecode && desc.d3d12Device != nullptr && desc.d3d12Queue != nullptr;
    requireHardwareDecode_ = desc.requireHardwareDecode;
    nonBlocking_ = desc.nonBlocking;
    evenRhythm_ = desc.evenRhythm;
    corruptPolicy_ = desc.network.corrupt;
    resetCorruptionState();
    if (media::sharedDemuxInput(desc.path, desc.nonBlocking)) {
        // Network addresses and files on a server: one connection, read ahead of playback,
        // shared with the audio pipeline (docs/NETWORK_BUFFER_48_PLAN_2026-10-17.md).
        media::DemuxSession::OpenParams session;
        session.path = desc.path;
        session.settings = desc.network;
        session.cancelled = desc.cancelled;
        session.audioStream = desc.nonBlocking ? -2 : -1;   // offline readers (export, tools) take no audio
        std::wstring failure;
        auto opened = media::DemuxSession::open(session, &failure);
        if (!opened || !demuxer_.openShared(std::move(opened))) {
            errorMessage_ = failure.empty() ? L"无法打开视频，请查看诊断" : failure;
            veyra::log::error("source-file", "shared demux session open failed");
            return false;
        }
    } else if (!demuxer_.open(desc.path,cancelled_)) {
        veyra::log::error("source-file", "demuxer open failed");
        return false;
    }
    // Damaged data is tolerated on the player's network sources and MPEG-TS; export
    // and every offline user keep the strict stop.
    tolerant_ = desc.tolerateCorruption && (media::networkMediaInput(desc.path) || demuxer_.formatName().find("mpegts") != std::string::npos);
    veyra::log::info("source-file", "stage: demux opened, reading codec parameters");
    const AVCodecParameters* params = demuxer_.videoCodecParameters();
    if (params == nullptr) {
        veyra::log::error("source-file", "no video codec parameters");
        return false;
    }
    veyra::log::info("source-file", std::format("stage: codec={} {}x{} preferHw={} device={}",
        avcodec_get_name(params->codec_id), params->width, params->height,
        desc.preferHardwareDecode ? 1 : 0, desc.d3d12Device ? 1 : 0));
    // Field-coded H.264 whose two fields share one picture order count, with
    // picture timing SEI (CCTV-13 HD, #362): FFmpeg then flags every picture
    // bottom field first without looking at which field came first.
    if (params->codec_id == AV_CODEC_ID_H264 && deinterlaceEnabled_) openFieldParser(params);

    bool decoderOpen = false;
    if (desc.preferHardwareDecode && desc.d3d12Device != nullptr && desc.d3d12Queue != nullptr) {
        // HEVC uses D3D11VA on purpose. On some drivers (RTX 5070 + 616.56) the
        // first HEVC picture of the D3D12VA decoder faults the driver and the
        // SHARED D3D12 device is removed, which took the whole session down
        // instead of falling back (docs/DIAG_HEVC_D3D12VA_AND_EXPORT_CFR_2026-09-17.md).
        // The D3D11VA path decodes on its own device and shares the surfaces as
        // NT handles, so a failure there can only cost a software fallback.
        // A live H.264 stream joined at a single field reports no field order yet,
        // and a TV stream can start with progressive pictures. Both take this path
        // too when they may be deinterlaced: only these surfaces get the repeated
        // bottom edge that keeps the video processor's background line out of the
        // picture (#47, #362).
        const bool tvStream=media::networkMediaInput(desc.path)||demuxer_.formatName().find("mpegts")!=std::string::npos;
        const bool hasH264Sps=params->codec_id==AV_CODEC_ID_H264&&params->extradata&&params->extradata_size>=8;
        const bool h264MayBeInterlaced=hasH264Sps?allowsInterlacedPictures(*params):true;
        const bool interlaced=(params->field_order!=AV_FIELD_UNKNOWN&&params->field_order!=AV_FIELD_PROGRESSIVE)||
            (deinterlaceEnabled_&&((params->field_order==AV_FIELD_UNKNOWN&&params->codec_id==AV_CODEC_ID_H264&&h264MayBeInterlaced)||
                (tvStream&&allowsInterlacedPictures(*params))));
        if (params->codec_id == AV_CODEC_ID_HEVC||interlaced) {
            decoderOpen = openD3D11Decoder(params, interlaced);
        } else {
            decoderOpen = decoder_.openD3D12VA(params, demuxer_.videoTimeBaseNum(),
                demuxer_.videoTimeBaseDen(),
                static_cast<ID3D12Device*>(desc.d3d12Device),
                static_cast<ID3D12CommandQueue*>(desc.d3d12Queue));
            if (decoderOpen) {
                veyra::log::info("source-file", "D3D12VA decode active (shared device)");
            } else {
                veyra::log::warn("source-file", "D3D12VA open failed; falling back to software decode (explicit)");
            }
        }
    }
    if (!decoderOpen && desc.requireHardwareDecode) {
        veyra::log::error("source-file", "hardware decode required by the user setting and not available; not falling back to software");
        return false;
    }
    if (!decoderOpen) {
        decoderOpen = decoder_.openSoftware(params, demuxer_.videoTimeBaseNum(),
            demuxer_.videoTimeBaseDen(), softwareDecodeThreads(params->width, params->height));
    }
    if (!decoderOpen) {
        veyra::log::error("source-file", "decoder open failed");
        close();
        return false;
    }

    info_ = SourceInfo{};
    info_.opened = true;
    info_.kind = pipeline::SourceKind::File;
    info_.width = static_cast<uint32_t>(decoder_.width());
    info_.height = static_cast<uint32_t>(decoder_.height());
    // Display aspect for the window fit: coded size, the stream's sample aspect
    // ratio (anamorphic DVD/HD content), then 90/270 rotations swap the axes.
    // A stream without a usable ratio keeps displayAspect = 0 (caller uses the
    // coded size), which is what every pre-existing caller already assumed.
    {
        int num = 0, den = 0;
        demuxer_.sampleAspect(num, den);
        info_.rotationDegrees = demuxer_.rotationDegrees();
        if (num > 0 && den > 0 && info_.width > 0 && info_.height > 0) {
            double aspect = (double(info_.width) * num) / (double(info_.height) * den);
            if (info_.rotationDegrees == 90 || info_.rotationDegrees == 270) aspect = 1.0 / aspect;
            if (std::isfinite(aspect) && aspect > 0.0) info_.displayAspect = aspect;
        }
        veyra::log::info("source-file", std::format("display aspect={:.4f} sar={}/{} rotation={}", info_.displayAspect, num, den, info_.rotationDegrees));
    }
    const int64_t durUs = demuxer_.durationUs();
    if (durUs > 0) {
        info_.duration = pipeline::Rational{durUs, 1000000};
    } else {
        info_.duration = pipeline::Rational::unknown();
    }
    info_.averageFps = demuxer_.averageFps();
    info_.nominalRateNum = demuxer_.nominalRateNum();
    info_.nominalRateDen = demuxer_.nominalRateDen();
    info_.timestampQuantum = demuxer_.videoTimeBaseDen() > 0 ? double(demuxer_.videoTimeBaseNum()) / demuxer_.videoTimeBaseDen() : 0;
    info_.hardwareDecodeActive = decoder_.hardwareActive();
    info_.videoDecodePath = decoder_.decodePathName();
    rhythm_.reset();
    rhythmFits_ = -1;
    rhythmAdapter_.reset();
    rhythmReserved_ = evenRhythm_ && info_.videoDecodePath == "d3d12va" && rhythmPossible() && rhythmFits();
    if (rhythmReserved_) decoder_.setExtraHardwareFrames(PictureRhythm::kHeld);
    info_.containerName = demuxer_.formatName();
    info_.videoCodecName = avcodec_get_name(params->codec_id);
    info_.videoPixelFormatName = params->format >= 0 && av_get_pix_fmt_name(static_cast<AVPixelFormat>(params->format))
        ? av_get_pix_fmt_name(static_cast<AVPixelFormat>(params->format)) : "unknown";
    startTimeUs_ = demuxer_.startTimeUs();
    veyra::log::info("source-file", std::format("container start_us={} (PTS are absolute; frame timestamps subtract this)", startTimeUs_));
    info_.color = parseColor(params);
    // Some IPTV 4K feeds carry HLG while declaring no transfer anywhere (the SPS
    // VUI omits the colour fields and SEI 147 writes 0). With the switch on such a
    // stream is read as HLG; with it off the SDR reading stands and the finding is
    // recorded so the player can hint the viewer. The 8-bit level also covers the
    // carrier transcodes that re-encode 4K to 8 bits and look washed out.
    iptvHlg_ = desc.iptvHlgMode;
    if (source::applyIptvHlgInference(info_.color, desc.iptvHlgMode)) {
        veyra::log::info("source-file", std::format(
            "HLG auto-detect: BT2020 NCL + {} with no declared transfer -> HLG "
            "(inferred, source=iptv-hlg, mode={}; turn the switch off if the picture darkens)",
            info_.videoPixelFormatName, static_cast<int>(desc.iptvHlgMode)));
    } else if (desc.iptvHlgMode != source::IptvHlgMode::OnWith8Bit
               && source::looksLikeUndeclaredIptvHlg(info_.color, true)) {
        // Off (or 10-bit-only on an 8-bit feed): keep SDR, only record the finding
        // for the hint so a viewer on an 8-bit feed is still told that the 8-bit
        // compatible level exists.
        info_.looksLikeUndeclaredHlg = true;
        veyra::log::info("source-file", std::format(
            "looks like an undeclared IPTV HLG feed: BT2020 NCL + {} and no declared "
            "transfer; keeping SDR and suggesting the HLG auto-detect switch",
            info_.videoPixelFormatName));
    }
    // Dolby Vision identification has two entry points: FFmpeg's DOVI
    // configuration record (from the base-layer SPS) and - when that record is
    // absent - a separate HEVC enhancement-layer stream, which only profile 7
    // has. Some profile-7 test encodes carry the EL and the RPU but never write
    // dolby_vision_configuration into the BL SPS, so they read as plain HDR10.
    auto& dv=info_.dolbyVision;
    if(const auto* side=av_packet_side_data_get(params->coded_side_data,params->nb_coded_side_data,AV_PKT_DATA_DOVI_CONF)){
        if(side->size<offsetof(AVDOVIDecoderConfigurationRecord,dv_bl_signal_compatibility_id)+sizeof(uint8_t)){
            errorMessage_=L"Dolby Vision 配置信息不完整";return false;
        }
        const auto& config=*reinterpret_cast<const AVDOVIDecoderConfigurationRecord*>(side->data);
        dv.present=true;dv.profile=config.dv_profile;dv.level=config.dv_level;
        dv.baseLayer=config.bl_present_flag!=0;dv.enhancementLayer=config.el_present_flag!=0;
        dv.rpuDeclared=config.rpu_present_flag!=0;dv.compatibility=config.dv_bl_signal_compatibility_id;
        log::info("source-dovi",std::format("profile={} level={} compatibility={} bl={} el={} rpuDeclared={} route={} nativeOutput=0 rpuApplied=0",dv.profile,dv.level,dv.compatibility,dv.baseLayer,dv.enhancementLayer,dv.rpuDeclared,int(dv.route())));
        if(dv.route()==DolbyBaseLayer::Unsupported){errorMessage_=dv.description();return false;}
        // Profile 5 (and any routed DoVi whose base layer omits VUI color tags)
        // keeps the real color in the RPU, which compatibility playback does
        // not apply. Pin the base layer to the routed HDR container instead of
        // letting it fall back to BT.709 SDR (which then mismatches / washes
        // out). A declared Profile 8.4 HLG layer can also carry a stale PQ VUI.
        if(dv.route()==DolbyBaseLayer::Hdr10||dv.route()==DolbyBaseLayer::Hlg){
            auto& c=info_.color;
            c.dolbyVisionP84=params->codec_id==AV_CODEC_ID_HEVC&&dv.isProfile84();
            const auto routed=dv.route()==DolbyBaseLayer::Hlg
                ?pipeline::TransferFunction::HLG:pipeline::TransferFunction::PQ;
            if(c.dolbyVisionP84&&c.transfer==pipeline::TransferFunction::PQ){
                c.transfer=routed;c.transferAssumed=false;
            }else if(c.transfer==pipeline::TransferFunction::Unknown||c.transferAssumed){
                c.transfer=routed;c.transferAssumed=true;}
            if(c.matrix==pipeline::YuvMatrix::Unknown||c.matrixAssumed){
                c.matrix=pipeline::YuvMatrix::BT2020NCL;c.matrixAssumed=true;}
            if(c.primaries==pipeline::ColorPrimaries::Unknown||c.primariesAssumed){
                c.primaries=pipeline::ColorPrimaries::BT2020;c.primariesAssumed=true;}
            log::info("source-dovi",std::format("base layer pinned to {} for profile {} (8.1 is a PQ base, 8.4 is an HLG base)",
                dv.route()==DolbyBaseLayer::Hlg?"HLG":"PQ", int(dv.profile)));
        }
    } else if(params->codec_id==AV_CODEC_ID_HEVC){
        // Fallback: a second HEVC video stream is the enhancement layer, which
        // only profile 7 carries. The RPU (SEI) drives the per-frame curve; the
        // base layer is a normal HDR10 encoding.
        int elIndex=-1;
        const AVCodecParameters* elParams=nullptr;
        for(int index=0;index<demuxer_.streamCount();++index){
            if(index==demuxer_.videoStreamIndex())continue;
            const auto* params=demuxer_.streamParameters(index);
            if(params==nullptr||params->codec_type!=AVMEDIA_TYPE_VIDEO)continue;
            if(params->codec_id!=AV_CODEC_ID_HEVC)continue;
            elIndex=index;elParams=params;break;
        }
        if(elIndex>=0){
            elStreamIndex_=elIndex;
            demuxer_.setElStreamIndex(elIndex);
            dv.present=true;dv.profile=7;dv.level=0;
            dv.baseLayer=true;dv.enhancementLayer=true;dv.rpuDeclared=false;
            dv.compatibility=6;   // profile 7's base layer is an HDR10 encoding
            log::info("source-dovi",std::format("no DOVI config in the base-layer SPS; EL stream {} ({}x{}) implies profile 7 route={}",
                elIndex,elParams?elParams->width:0,elParams?elParams->height:0,int(dv.route())));
        }
    }
    // Enhancement-layer playback applies to any profile-7 stream, whichever path
    // above identified it.
    // Custom (P5): bring-up switch for the enhancement layer. Off unless the
    // environment asks for it, so BL playback stays byte identical until the
    // compositing path is complete.
    elLayerEnabled_ = dv.profile == 7 && dv.enhancementLayer && desc.decodeDolbyEnhancementLayer;
    if (elLayerEnabled_) {
        // The pairing path keeps up to three base frames in baseWaiting_ plus
        // the one handed to the caller, on top of whatever the decode loop
        // already retains. d3d11va allocates a FIXED surface array sized for
        // the codec alone, so the pool runs dry a dozen frames into playback
        // and avcodec_send_packet fails with ENOMEM (-12). Reserve headroom
        // before the first frame creates the hardware frames context.
        decoder_.setExtraHardwareFrames(10);
        // The EL frame inherits the base packet's timestamp, but the layer's own
        // time base differs from the base stream's by a few milliseconds after
        // rescaling (measured ~3753 us on the AVS test material). Half a frame is
        // still smaller than the frame interval, so a tolerance that wide cannot
        // pair a neighbouring picture.
        elMatchTolerance_ = 20000;
        elMelStrikes_ = 0;
        elMelDrop_ = false;
        p7CurveReported_ = false;
        p7CurveReady_ = false;
        doviExtReported_ = false;
        p7CurveSupportedFrames_ = 0;
        p7CurveRefusedFrames_ = 0;
        // Prefer FFmpeg's splitter: it also supplies the EL's own parameter
        // sets, which the walk below can only sniff from the first access unit
        // that happens to carry them (and cannot recover after a seek).
        bool elDecoderOpened = false;
        if (openEnhancementSplitter(params)) {
            elDecoderOpened = openEnhancementDecoder(elSplitter_->par_out,
                demuxer_.videoTimeBaseNum(), demuxer_.videoTimeBaseDen());
            if (!elDecoderOpened) closeEnhancementSplitter();
        } else if (elStreamIndex_ >= 0) {
            // The layer is its own stream (no hvcE record for FFmpeg's splitter):
            // open the decoder from that stream's parameters and let
            // feedEnhancementLayer pop those packets directly.
            const AVCodecParameters* elParams = demuxer_.streamParameters(elStreamIndex_);
            if (elParams != nullptr &&
                openEnhancementDecoder(elParams, demuxer_.videoTimeBaseNum(), demuxer_.videoTimeBaseDen())) {
                elDecoderOpened = true;
                elFromStream_ = true;
            }
        }
        if (!elDecoderOpened && !elFromStream_) {
            // Neither route produced a decoder: the built-in NAL walk still gets a
            // chance when the layer rides inside the base packets.
            if (elSplitterActive_) { elLayerEnabled_ = false; }
        }
        if (elLayerEnabled_) log::info("source-dovi-el", "enhancement layer decode requested");
    }
    // Profile-5 conversion state belongs to the stream position, never to the
    // previous open: a stale value would let a fresh play start from parameters
    // this file did not provide.
    info_.color.dolbyVisionP5 = {};

    sequence_ = 0;
    framesRead_ = 0;
    firstRateSecond_ = 0;
    seekCount_ = 0;
    draining_ = false;
    eofSignalled_ = false;
    pendingSeekFlag_ = false;
    lastPtsUs_ = INT64_MIN;
    resumeAfterUs_ = INT64_MIN;
    epoch_ = 1;
    ++epoch_; // fresh open = new epoch

    veyra::log::info("source-file", std::format(
        "opened {}x{} dur={}s avgFps={:.3f} container={} codec={} pixelFmt={} hw={} matrix={}{} range={}{} transfer={}{}",
        info_.width, info_.height,
        info_.duration.isUnknown() ? -1.0 : info_.duration.toDouble(),
        info_.averageFps, info_.containerName, info_.videoCodecName, info_.videoPixelFormatName, info_.hardwareDecodeActive,
        static_cast<int>(info_.color.matrix), info_.color.matrixAssumed ? "(assumed)" : "",
        static_cast<int>(info_.color.range), info_.color.rangeAssumed ? "(assumed)" : "",
        static_cast<int>(info_.color.transfer), info_.color.transferAssumed ? "(assumed)" : ""));
    return true;
}

SourceReadStatus MediaFileSource::read(pipeline::FramePacket& out, const AVFrame** decodedFrame)
{
    if (!evenRhythm_ && !rhythm_) return readPicture(out, decodedFrame);
    const bool even = evenRhythm_ && rhythmPossible() && rhythmFits();
    if (!rhythm_) {
        if (!even) return readPicture(out, decodedFrame);
        rhythm_ = std::make_unique<PictureRhythm>();
        rhythm_->open(info_.averageFps, nonBlocking_);
    }
    const bool spare = !even || rhythm_->gaveUp();
    if (spare && rhythm_->empty()) decoder_.keepInteropPictures(0);
    rhythm_->setSurfacesReserved(!spare && (rhythmReserved_ || decoder_.keepInteropPictures(PictureRhythm::kHeld)));
    rhythm_->setEnabled(even);
    return rhythm_->read([this](pipeline::FramePacket& packet, const AVFrame** frame) { return readPicture(packet, frame); }, out, decodedFrame);
}

double MediaFileSource::evenRhythmFps() const
{
    if (!evenRhythm_ || !info_.opened) return 0;
    if (rhythmFits_ == 0) return -2;
    return rhythmPossible() && (!rhythm_ || !rhythm_->leftAlone()) ? rhythm_ ? rhythm_->evenFps() : 0 : -1;
}

// The pictures it holds, those it makes and its own buffers may take a quarter of the video memory that is left. What
// comes after it is made later: now and then it is looked at again whether everything together still has room.
bool MediaFileSource::rhythmFits()
{
    const bool first = rhythmFits_ < 0;
    if (!first && (rhythmFits_ == 0 || ++rhythmLooks_ % 64)) return rhythmFits_ != 0;
    rhythmFits_ = 1;
    if (!d3d12Device_ || !info_.hardwareDecodeActive) return true;
    if (!rhythmAdapter_) {
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory; IDXGIAdapter3* adapter = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapterByLuid(d3d12Device_->GetAdapterLuid(), IID_PPV_ARGS(&adapter)))) return true;
        rhythmAdapter_.reset(adapter, [](IDXGIAdapter3* a) { a->Release(); });
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO memory{};
    if (FAILED(rhythmAdapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory))) return true;
    const auto* params = demuxer_.videoCodecParameters();
    const auto* format = params ? av_pix_fmt_desc_get(static_cast<AVPixelFormat>(params->format)) : nullptr;
    const uint64_t picture = uint64_t(info_.width) * info_.height * 3 / 2 * (format && format->comp[0].depth > 8 ? 2 : 1), need = picture * (PictureRhythm::kHeld + 3) + (uint64_t(24) << 20);
    const uint64_t left = memory.Budget > memory.CurrentUsage ? memory.Budget - memory.CurrentUsage : 0;
    if (first ? need > left / 4 : left == 0) {
        rhythmFits_ = 0;
        log::warn("source-rhythm", std::format("off: {} MB needed, {} MB of video memory left", need >> 20, left >> 20));
    }
    return rhythmFits_ != 0;
}

// Up to 50 pictures a second. A live stream without a buffer has no pictures to look ahead at, those of the enhancement
// layer are only borrowed, and deinterlaced ones come evenly from the filter.
bool MediaFileSource::rhythmPossible() const
{
    const auto& session = demuxer_.session();
    return !(session && session->live() && !session->plan().holds) && !elLayerEnabled_ && !deinterlacer_.active() && !info_.deinterlaced &&
        info_.averageFps >= 5 && info_.averageFps <= 50.5;
}

SourceReadStatus MediaFileSource::readBase(pipeline::FramePacket& out, const AVFrame** decodedFrame)
{
    if (decodedFrame != nullptr) { *decodedFrame = nullptr; }
    out = pipeline::FramePacket{};
    if (!info_.opened || !errorMessage_.empty()) { return SourceReadStatus::Error; }

    {
        // A long gap between read() calls (pause, stall) must not count as "no output".
        const auto now = std::chrono::steady_clock::now();
        if (now - lastReadCall_ > std::chrono::seconds(2)) noOutputSince_ = {};
        lastReadCall_ = now;
    }
    if (!decodeAheadError_.empty()) {
        errorMessage_ = decodeAheadError_;
        decodeAheadError_.clear();
        return SourceReadStatus::Error;
    }
    if (decodeAheadSoftwareFallback_) {
        // The packet sent ahead was rejected; the frame handed out last time is no
        // longer in use, so the decoder may be replaced now.
        decodeAheadSoftwareFallback_ = false;
        if (!fallbackToSoftware("send-packet-error")) {
            errorMessage_ = L"视频解码失败，已停止处理，请检查源文件是否损坏";
            return SourceReadStatus::Error;
        }
    }
readAgain:   // a damaged picture was dropped (corrupt policy WaitKeyframe): fetch the next one
    const AVFrame* frame = nullptr;
    // Whether the packet that produced this frame carried enhancement layer data;
    // stale EL must not be reused for a frame that has none.
    bool lastFrameHadEnhancementLayer = false;
    for (;;) {
        if(deinterlacer_.active()){
            const int result=deinterlacer_.receive(&frame);
            if(result>=0){
                if(const auto pictureRate=deinterlacer_.observedPictureRate();pictureRate>0&&
                        std::abs(info_.averageFps-pictureRate*2)>0.01){
                    const auto rate=av_d2q(pictureRate*2,1000000);
                    log::info("deinterlace",std::format("decoded PTS pictureRate={:.3f} progressiveRate={:.3f} prior={:.3f}",
                        pictureRate,pictureRate*2,info_.averageFps));
                    info_.averageFps=pictureRate*2;info_.nominalRateNum=rate.num;info_.nominalRateDen=rate.den;
                }
                break;
            }
            if(result==AVERROR_EOF)return SourceReadStatus::Eos;
            if(result!=AVERROR(EAGAIN)||filterDraining_){errorMessage_=L"去隔行输出失败，请查看诊断";return SourceReadStatus::Error;}
        }
        auto deinterlaceInput = media::DeinterlaceInput::Disabled;
        if (deinterlacer_.usesExtendedEdge()) {
            deinterlaceInput = media::DeinterlaceInput::AllFrames;
        } else if (deinterlaceEnabled_ && !deinterlacer_.active()) {
            deinterlaceInput = media::DeinterlaceInput::InterlacedOnly;
        }
        frame = decoder_.receiveFrame(deinterlaceInput);
        if(frame){
            if(resumeAfterUs_!=INT64_MIN){
                const auto pts=framePts(frame,decoder_.frameTimeBaseNum(),decoder_.frameTimeBaseDen(),startTimeUs_);
                if(!pts.isUnknown()&&rationalToUs(pts)<=resumeAfterUs_)continue;
                resumeAfterUs_=INT64_MIN;
            }
            if(deinterlaceEnabled_&&((frame->flags&AV_FRAME_FLAG_INTERLACED)||deinterlacer_.active())){
                const bool damaged=frame->decode_error_flags||(frame->flags&AV_FRAME_FLAG_CORRUPT);
                if(frame->width!=int(info_.width)||frame->height!=int(info_.height)||(damaged&&!tolerant_)){
                    errorMessage_=L"隔行视频画面损坏或尺寸改变，已停止处理";return SourceReadStatus::Error;
                }
                // Interlaced network TV (1080i IPTV) loses packets like any other stream:
                // the same damaged-picture policy applies before the picture reaches the filter.
                if(damaged&&!keepDamagedPicture(frame))continue;
                const auto* surface=decoder_.usingD3D11Frames()?&decoder_.hardwareSurface():nullptr;
                if(!deinterlacer_.active()&&decoder_.hardwareActive()&&!decoder_.usingD3D11Frames()){
                    // Probed progressive, so D3D12VA is open and nothing repeats the bottom
                    // edge (#47, #362). A file goes back to this picture with D3D11VA. A
                    // network session or a stream without timestamps cannot, it changes
                    // over at the next keyframe.
                    if(demuxer_.shared()||!demuxer_.seekable()||
                            framePts(frame,decoder_.frameTimeBaseNum(),decoder_.frameTimeBaseDen(),startTimeUs_).isUnknown())d3d11vaAtKeyframe_=true;
                    else if(reopenDecoder(false,true))continue;
                    else{errorMessage_=L"视频解码失败，已停止处理，请检查源文件是否损坏";return SourceReadStatus::Error;}
                }
                const auto topFirst=sentTopFieldFirst(frame);
                if(!deinterlacer_.active()){
                    AVRational rate{demuxer_.nominalRateNum(),demuxer_.nominalRateDen()};
                    if(demuxer_.averageFps()>0)rate=av_d2q(demuxer_.averageFps(),1000000);
                    if(frame->duration>0)av_reduce(&rate.num,&rate.den,decoder_.frameTimeBaseDen(),frame->duration*decoder_.frameTimeBaseNum(),INT_MAX);
                    if(!deinterlacer_.open(frame,surface,decoder_.frameTimeBaseNum(),decoder_.frameTimeBaseDen(),rate.num,rate.den,topFirst)){
                        errorMessage_=L"去隔行组件不可用或不支持当前格式；请关闭去隔行或改用软解";return SourceReadStatus::Error;
                    }
                    info_.deinterlaced=true;info_.deinterlacePath=deinterlacer_.path();
                    info_.averageFps=av_q2d(rate)*2;info_.nominalRateNum=rate.num*2;info_.nominalRateDen=rate.den;
                }
                const int result=deinterlacer_.push(frame,surface,topFirst);
                if(result<0){log::error("deinterlace",std::format("filter push failed code={}",result));errorMessage_=L"去隔行处理失败，请查看诊断";return SourceReadStatus::Error;}
                continue;
            }
            break;
        }
        if (decoder_.receiveStatus() == media::DecodeReceiveStatus::EndOfStream) {
            if(deinterlacer_.active()){
                if(deinterlacer_.push(nullptr)<0){errorMessage_=L"去隔行尾帧输出失败";return SourceReadStatus::Error;}
                filterDraining_=true;continue;
            }
            return SourceReadStatus::Eos;
        }
        if (decoder_.receiveStatus() == media::DecodeReceiveStatus::Error) {
            // Network data that the decoder rejects is skipped up to the next keyframe.
            if (tolerant_ && tolerateDecoderError()) {
                continue;
            }
            if (fallbackToSoftware("decoder-error")) {
                continue;
            }
            errorMessage_ = L"视频解码失败，已停止处理，请检查源文件是否损坏";
            return SourceReadStatus::Error;
        }
        if (draining_) {
            errorMessage_ = L"视频解码失败，已停止处理，请检查源文件是否损坏";
            return SourceReadStatus::Error;
        }
        const auto got = demuxer_.readVideoPacketEx(!nonBlocking_ ? 50 : rhythm_ && rhythm_->ready() ? 0 : 20, nonBlocking_);
        if (got == media::FFmpegDemuxer::ReadResult::Waiting) {
            // Playback is paused for buffering (or the next packet has not arrived):
            // nothing is lost, the caller retries and the picture stays on screen.
            if (nonBlocking_) {
                return SourceReadStatus::Waiting;
            }
            continue;
        }
        if (got == media::FFmpegDemuxer::ReadResult::Cancelled) {
            return SourceReadStatus::Error;   // the owner is stopping; no message
        }
        if (got == media::FFmpegDemuxer::ReadResult::Error) {
            const auto failure = demuxer_.shared() ? demuxer_.session()->failureMessage() : std::wstring{};
            errorMessage_ = failure.empty() ? L"源视频读取失败，已停止处理" : failure;
            return SourceReadStatus::Error;
        }
        if (got == media::FFmpegDemuxer::ReadResult::Eof) {
            draining_ = true;
            if (!decoder_.sendPacket(nullptr)) {
                errorMessage_ = L"视频尾帧解码失败，已停止处理";
                return SourceReadStatus::Error;
            }
            continue;
        }
        if (demuxer_.packetDiscontinuity()) {
            beginDiscontinuity();
        }
        // Packets keep arriving but nothing decodable comes out for 10 s: the connection
        // is delivering garbage. Start over on a fresh one (at most once per 30 s).
        if (tolerant_ && demuxer_.shared()) {
            const auto now = std::chrono::steady_clock::now();
            if (noOutputSince_ == std::chrono::steady_clock::time_point{}) noOutputSince_ = now;
            else if (now - noOutputSince_ >= std::chrono::seconds(10) && now - lastForcedReconnect_ >= std::chrono::seconds(30)) {
                lastForcedReconnect_ = now;
                noOutputSince_ = {};
                veyra::log::warn("source-file", "no decodable picture for 10 s while data keeps arriving; reconnecting");
                demuxer_.session()->requestReconnect("no decodable picture for 10 s");
            }
        }
        const AVPacket* packet = demuxer_.currentPacket();
        if (packet->flags & AV_PKT_FLAG_CORRUPT) {
            if (!tolerant_) {
                veyra::log::error("source-file", "corrupt video packet; refusing to skip source data");
                errorMessage_ = L"源视频包含损坏数据，已停止处理";
                return SourceReadStatus::Error;
            }
            ++corruptPacketsSeen_;
            const auto now = std::chrono::steady_clock::now();
            if (now - lastCorruptLog_ >= std::chrono::seconds(1)) {
                lastCorruptLog_ = now;
                veyra::log::warn("source-file", std::format("damaged video packet from the network (policy={} packetsSoFar={}); decoding continues",
                    corruptPolicy_ == media::CorruptPolicy::WaitKeyframe ? "wait-keyframe" : "conceal", corruptPacketsSeen_));
            }
            if (corruptPolicy_ == media::CorruptPolicy::WaitKeyframe) {
                startKeyframeWait();
            }
        }
        if (waitKeyframe_) {
            // A clean start after a damaged stretch is a keyframe that is not itself damaged. A stream
            // that never flags one must not freeze the picture: after 5 s decoding just continues.
            const bool clean = (packet->flags & AV_PKT_FLAG_KEY) && !(packet->flags & AV_PKT_FLAG_CORRUPT);
            if (!clean && std::chrono::steady_clock::now() - waitKeyframeSince_ < std::chrono::seconds(5)) {
                continue;
            }
            if (!clean) veyra::log::warn("source-file", "no clean keyframe within 5 s after damaged data; decoding continues without waiting");
            waitKeyframe_ = false;
        }
        // Custom (P5): feed the enhancement layer BEFORE the base layer so its
        // decoder has one frame of head start; otherwise the decoded EL frame lags
        // the base frame and stale residuals land on the picture.
        lastFrameHadEnhancementLayer = feedEnhancementLayer(packet);
        if (d3d11vaAtKeyframe_ && (packet->flags & AV_PKT_FLAG_KEY) && !reopenDecoder(false, false)) {
            errorMessage_ = L"视频解码失败，已停止处理，请检查源文件是否损坏";
            return SourceReadStatus::Error;
        }
        noteFieldPacket(packet);
        if (!decoder_.sendPacket(packet)) {
            if (tolerant_ && tolerateDecoderError()) {
                continue;
            }
            if (fallbackToSoftware("send-packet-error")) {
                continue;
            }
            errorMessage_ = L"视频解码失败，已停止处理，请检查源文件是否损坏";
            return SourceReadStatus::Error;
        }
    }

    // A drained filter owns its output independently of the decoder's latest
    // frame, which is cleared at decoder EOF. Validate the actual output.
    if (deinterlacer_.active() && frame->format == AV_PIX_FMT_D3D12) {
        const auto* surface = reinterpret_cast<const AVD3D12VAFrame*>(frame->data[0]);
        const auto desc = surface && surface->texture ? surface->texture->GetDesc() : D3D12_RESOURCE_DESC{};
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.MipLevels != 1 ||
            desc.SampleDesc.Count != 1 || desc.DepthOrArraySize != 1 ||
            (desc.Format != DXGI_FORMAT_NV12 && desc.Format != DXGI_FORMAT_P010) ||
            desc.Width < UINT64(frame->width) || desc.Height < UINT(frame->height)) {
            errorMessage_ = L"去隔行输出格式无法导入，已停止处理";
            return SourceReadStatus::Error;
        }
    } else if (!deinterlacer_.active() && decoder_.hardwareActive() && !decoder_.hardwareFrameImportable()) {
        if (fallbackToSoftware("unsupported-d3d12-surface")) {
            return readPicture(out, decodedFrame);
        }
        errorMessage_ = L"硬件解码输出格式无法导入，且软件回退失败";
        return SourceReadStatus::Error;
    }

    // Deinterlaced output inherits the flags of a picture the policy already accepted
    // before the filter; checking it again would count the same loss once per field.
    if (!deinterlacer_.active() && ((frame->flags & AV_FRAME_FLAG_CORRUPT) || frame->decode_error_flags)) {
        if (!tolerant_) {
            veyra::log::error("source-file", std::format("corrupt decoded frame flags={} decodeErrors={}", frame->flags, frame->decode_error_flags));
            errorMessage_ = L"源视频包含损坏画面，已停止处理";
            return SourceReadStatus::Error;
        }
        if (!keepDamagedPicture(frame)) {
            goto readAgain;
        }
    }
    if (frame->width <= 0 || frame->height <= 0 || uint32_t(frame->width) != info_.width || uint32_t(frame->height) != info_.height) {
        veyra::log::error("source-file", std::format("frame extent changed: opened={}x{} decoded={}x{}; file processing stopped before upload", info_.width, info_.height, frame->width, frame->height));
        errorMessage_ = L"视频中途改变分辨率，当前文件处理不支持，已安全停止";
        return SourceReadStatus::Error;
    }

    ++sequence_;
    out.sequence = sequence_;
    const int tbNum = deinterlacer_.active()?deinterlacer_.timeBaseNum():decoder_.frameTimeBaseNum();
    const int tbDen = deinterlacer_.active()?deinterlacer_.timeBaseDen():decoder_.frameTimeBaseDen();
    out.pts = framePts(frame, tbNum, tbDen, startTimeUs_);
    if (!out.pts.isUnknown() && frame->pts == AV_NOPTS_VALUE && (ptsFallbacks_++ % 300) == 0)
        veyra::log::info("source-file", std::format("frame pts missing; using {} (count={})", frame->best_effort_timestamp != AV_NOPTS_VALUE ? "best_effort_timestamp" : "pkt_dts", ptsFallbacks_));
    if (frame->duration > 0 && tbDen > 0) {
        out.duration = pipeline::Rational{frame->duration * static_cast<int64_t>(tbNum), tbDen};
    } else if (info_.averageFps > 0.0) {
        out.duration = pipeline::Rational{1000000, static_cast<int32_t>(1000000.0 * info_.averageFps + 0.5)};
    } else {
        out.duration = pipeline::Rational::unknown();
    }
    out.sourceKind = pipeline::SourceKind::File;
    out.colorInfo = pipeline::resolveFrameColor(*frame,info_.color);
    auto& dv=info_.dolbyVision;
    // Level 1 (per-frame brightness). Read for every Dolby Vision profile and
    // logged under VEYRA_DOVI_TRACE so the wiring is provable.
    // The value belongs to THIS frame: assigning it before the extraction made
    // every frame carry the previous one's brightness, which the curve then
    // followed one frame late (and the first frame had none at all).
    doviFrameInfo = pipeline::DoviFrameInfo{};
    if (dv.present) {
        if (const auto* l1Side = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA);
            l1Side != nullptr && l1Side->size >= sizeof(AVDOVIMetadata)) {
            doviFrameInfo = extractDoviFrameInfo(
                *reinterpret_cast<const AVDOVIMetadata*>(l1Side->data), dv.profile);
            // Custom (完整 C): the creative anchors. L8 only comes from libdovi, so
            // this is the one place the expansion can see it at all.
            const bool elCm4Usable = elDoviMetaValid_ && elDoviCm4_.valid();
            if (elCm4Usable) doviFrameInfo.cm4 = elDoviCm4_;
            else if (baseCm4Valid_) doviFrameInfo.cm4 = baseCm4_;
            dumpDoviMapping(*reinterpret_cast<const AVDOVIMetadata*>(l1Side->data), sequence_);
        }
    }
    // Custom (P5): compare the base frame's timestamp with the enhancement frame''s.
    if (std::getenv("VEYRA_DOVI_EL_PTS") != nullptr && elFrame_ != nullptr && frame != nullptr) {
        static unsigned ptsPairs = 0;
        if (++ptsPairs <= 6) {
            const int64_t bp = frame->best_effort_timestamp != AV_NOPTS_VALUE
                ? frame->best_effort_timestamp : frame->pts;
            const int64_t ep = elFrame_->best_effort_timestamp != AV_NOPTS_VALUE
                ? elFrame_->best_effort_timestamp : elFrame_->pts;
            log::info("source-dovi-el", std::format("pair base_pts={} el_pts={} match={}",
                bp, ep, bp == ep ? 1 : 0));
        }
    }
    out.dovi = doviFrameInfo;
    // Custom (P5): hand the enhancement layer to whoever renders this frame. Null
    // for the base frames that carry none, which the reconstruction treats as zero
    // residual, and null entirely unless the EL path is enabled.
    out.doviEl = nullptr;
    if (elLayerEnabled_ && lastFrameHadEnhancementLayer && elFrame_ != nullptr && frame != nullptr) {
        const int64_t basePts = frame->best_effort_timestamp != AV_NOPTS_VALUE
            ? frame->best_effort_timestamp : frame->pts;
        const int64_t elPts = elFrame_->best_effort_timestamp != AV_NOPTS_VALUE
            ? elFrame_->best_effort_timestamp : elFrame_->pts;
        // Only a frame-for-frame match is usable. A lagging or repeated EL frame
        // would paint residuals from another picture onto this one.
        if (basePts != AV_NOPTS_VALUE && basePts == elPts) out.doviEl = elFrame_;
    }
    // Custom (P5): pack the reconstruction parameters now, where the RPU metadata
    // is still alive, so the renderer only has to read them. This must not depend on
    // the enhancement frame: pairing happens one layer up, so out.doviEl is still
    // null at this point even when this frame will get one.
    {
        const AVDOVIMetadata* metaPtr = nullptr;
        if (const auto* metaSide = av_frame_get_side_data(frame, AV_FRAME_DATA_DOVI_METADATA);
            metaSide != nullptr && metaSide->size >= sizeof(AVDOVIMetadata)) {
            metaPtr = reinterpret_cast<const AVDOVIMetadata*>(metaSide->data);
        }
#if VEYRA_HAVE_LIBDOVI
        else if (elDoviMetaValid_ && elDoviMeta_ != nullptr) {
            // RPU came from the enhancement layer via libdovi (see attachEnhancementLayer).
            metaPtr = elDoviMeta_;
        }
#endif
        if (metaPtr != nullptr) {
            const auto& meta = *metaPtr;
            // Custom (DV extension blocks): which metadata levels this stream
            // declares, and the L5 active-area rectangle when there is one. L5 says
            // where the real picture sits inside the coded frame, which is what a
            // letterbox mask or crop would use. Nothing applies it yet: this is the
            // measurement that decides whether applying it is worth doing.
            if (!doviExtReported_ && meta.num_ext_blocks > 0) {
                std::string levels;
                bool sawL5 = false;
                for (int i = 0; i < meta.num_ext_blocks; ++i) {
                    const auto* block = av_dovi_get_ext(&meta, i);
                    if (block == nullptr) continue;
                    if (!levels.empty()) levels += ',';
                    levels += std::to_string(int(block->level));
                    if (block->level != 5) continue;
                    sawL5 = true;
                    log::info("source-dovi", std::format(
                        "L5 active area left={} right={} top={} bottom={} of {}x{} (recorded only; not applied)",
                        block->l5.left_offset, block->l5.right_offset,
                        block->l5.top_offset, block->l5.bottom_offset,
                        info_.width, info_.height));
                }
                doviExtReported_ = true;
                log::info("source-dovi", std::format("extension blocks={} levels=[{}] L5={}",
                    meta.num_ext_blocks, levels, sawL5 ? 1 : 0));
            }
            // Profile 5 also carries a reshaping curve in its RPU, and for a frame
            // whose curve happens to be identity or single-piece MMR it would pass the
            // check below and overwrite the profile 5 conversion constants. It is only
            // safe today because profile 5 has no enhancement layer to bind, which is
            // an indirect guarantee - exclude it explicitly instead.
            pipeline::DoviP7CurveReport curveReport;
            const bool curveOk = info_.dolbyVision.profile == 7 &&
                pipeline::doviP7ConstantsSupported(
                *av_dovi_get_mapping(&meta), *av_dovi_get_header(&meta),
                elLastWidth_ != 0 ? elLastWidth_ : uint32_t(elFrame_ ? elFrame_->width : 1920),
                elLastHeight_ != 0 ? elLastHeight_ : uint32_t(elFrame_ ? elFrame_->height : 1080),
                out.doviP7, &curveReport);
            // Custom (P7): count usable and refused frames. A stream that alternates
            // between an evaluable curve and a multi-piece one composites some frames
            // and not others, which is visible as flicker; the ratio says whether
            // supporting the rest is worth the work rather than a guess.
            // Only profile 7 has a reconstruction curve, so only profile 7 can be
            // "refused": without this guard a profile 8.4 stream reported
            // "refused=300 (100.0% base-layer-only)", which reads as a defect when it
            // simply has no enhancement layer to evaluate.
            if (info_.dolbyVision.profile == 7) {
                if (curveOk) ++p7CurveSupportedFrames_; else ++p7CurveRefusedFrames_;
                const uint64_t total = p7CurveSupportedFrames_ + p7CurveRefusedFrames_;
                if (total % 300 == 0) {
                    log::info("source-dovi-el", std::format(
                        "P7 mapping frames supported={} refused={} ({:.1f}% base-layer-only)",
                        p7CurveSupportedFrames_, p7CurveRefusedFrames_,
                        total != 0 ? 100.0 * double(p7CurveRefusedFrames_) / double(total) : 0.0));
                }
            }
            // Custom (P7): say WHY the mapping was accepted or refused. A bare "not
            // ready" left MEL, multi-piece curves and unsupported methods looking
            // identical in the log.
            // Only profile 7 has a curve worth reporting. The packer is short-circuited
            // for other profiles, so its report is a default-constructed "supported"
            // that would read as a claim about a stream that has no enhancement layer.
            if (info_.dolbyVision.profile == 7 && (!p7CurveReported_ || curveOk != p7CurveReady_)) {
                p7CurveReported_ = true;
                p7CurveReady_ = curveOk;
                log::info("source-dovi-el", std::format("RPU mapping {}",
                    pipeline::doviP7CurveSummary(curveReport, *av_dovi_get_header(&meta))));
            }
            if (out.doviP7.ready) {
                static bool p7Logged = false;
                if (!p7Logged) {
                    p7Logged = true;
                    log::info("source-dovi-el", std::format("reconstruction parameters packed nlqOffset={:.0f} slope={:.0f} coefDenom={:.0f} modes={:.0f}/{:.0f}/{:.0f} mmrOrders={:.0f}/{:.0f}/{:.0f}",
                        out.doviP7.params[0], out.doviP7.params[1], out.doviP7.params[12],
                        out.doviP7.params[21], out.doviP7.params[22], out.doviP7.params[23],
                        out.doviP7.params[24], out.doviP7.params[25], out.doviP7.params[26]));
                }
            }
            // Custom (P7): MEL versus FEL. A MEL layer sets disable_residual_flag,
            // which means the layer carries no correction at all: decoding and
            // compositing it is pure cost. Require a consistent run before telling
            // read() to drop the path.
            if (elLayerEnabled_ && frame != nullptr) {
                if (av_dovi_get_header(&meta)->disable_residual_flag != 0) {
                    if (++elMelStrikes_ >= 24) elMelDrop_ = true;
                } else {
                    elMelStrikes_ = 0;
                }
            }
        }
    }
    if (std::getenv("VEYRA_DOVI_TRACE")) {
        static int doviProbeCount = 0;
        if (doviProbeCount < 3 || doviProbeCount % 200 == 0) {
            log::info("dovi-probe", std::format("n={} present={} profile={} valid={} maxPq={:.4f}",
                      doviProbeCount++, dv.present ? 1 : 0, static_cast<int>(dv.profile),
                      doviFrameInfo.valid ? 1 : 0, doviFrameInfo.maxPq));
        }
    }
    // Profile 5: the base layer is IPT-PQ-C2 and only the RPU says how to reach
    // display colour, so carry the per-frame conversion parameters the YUV pass
    // needs. Every other profile leaves this inactive and keeps the old path.
    // The shaping curves are re-sent per scene refresh, so this runs per frame;
    // the matrices arrive with them and are stable, but re-reading is cheap.
    if(dv.present&&dv.profile==5&&dv.baseLayer){
        // Per frame, from the identity: nothing another frame established may
        // leak into this one, so a frame converts the same way no matter how
        // playback reached it.
        info_.color.dolbyVisionP5=pipeline::DolbyVisionP5{};
        bool usable=false;
        if(const auto* side=av_frame_get_side_data(frame,AV_FRAME_DATA_DOVI_METADATA);
           side!=nullptr&&side->size>=sizeof(AVDOVIMetadata)){
            const auto* meta=reinterpret_cast<const AVDOVIMetadata*>(side->data);
            const auto built=buildDolbyVisionP5(*meta,info_.color.dolbyVisionP5);
		doviFrameInfo=extractDoviFrameInfo(*meta,info_.dolbyVision.profile);
		if(doviFrameInfo.valid&&std::getenv("VEYRA_DOVI_TRACE"))
			log::info("dovi-trace",std::format("profile={} minPq={:.4f} maxPq={:.4f} avgPq={:.4f}",
			           static_cast<int>(doviFrameInfo.profile),doviFrameInfo.minPq,doviFrameInfo.maxPq,doviFrameInfo.avgPq));
            usable=built.usable;
            if(built.usable&&!dv.profile5Converted){
                // Only reported once the parameters really reproduce the RPU, so
                // the status line never claims a conversion that is not running.
                dv.profile5Converted=true;
                log::info("source-dovi","profile 5 base layer converted as IPT-PQ-C2: RPU reshaping (per-frame, projected on {1,sqrt(x),x}) -> RPU ycc_to_rgb -> PQ EOTF -> RPU rgb_to_lms x fixed HPE LMS->BT.2020 -> PQ OETF; the routed HDR10/SDR path then consumes it unchanged");
                const auto& p=info_.color.dolbyVisionP5;
                log::info("source-dovi",std::format(
                    "profile 5 constants ycc_to_rgb=[{:.6f},{:.6f},{:.6f}|{:.6f},{:.6f},{:.6f}|{:.6f},{:.6f},{:.6f}] "
                    "lms_to_rgb=[{:.6f},{:.6f},{:.6f}|{:.6f},{:.6f},{:.6f}|{:.6f},{:.6f},{:.6f}] "
                    "curve0=[{:.6f},{:.6f},{:.6f}] curve1=[{:.6f},{:.6f},{:.6f}] curve2=[{:.6f},{:.6f},{:.6f}]",
                    p.yccToRgb[0],p.yccToRgb[1],p.yccToRgb[2],p.yccToRgb[3],p.yccToRgb[4],p.yccToRgb[5],p.yccToRgb[6],p.yccToRgb[7],p.yccToRgb[8],
                    p.lmsToRgb[0],p.lmsToRgb[1],p.lmsToRgb[2],p.lmsToRgb[3],p.lmsToRgb[4],p.lmsToRgb[5],p.lmsToRgb[6],p.lmsToRgb[7],p.lmsToRgb[8],
                    p.curve[0][0],p.curve[0][1],p.curve[0][2],p.curve[1][0],p.curve[1][1],p.curve[1][2],p.curve[2][0],p.curve[2][1],p.curve[2][2]));
            }
            if(built.colorMetadataMissing&&!dv.profile5MissingColor){
                dv.profile5MissingColor=true;
                log::warn("source-dovi","profile 5 RPU carries no colour block; the base layer colour is undefined and the frame is refused");
            }
            if(built.unsupportedMapping&&!dv.profile5UnsupportedMapping){
                dv.profile5UnsupportedMapping=true;
                log::warn("source-dovi","profile 5 reshaping uses a mapping method this decoder cannot reproduce; such a frame is refused instead of converted with the identity");
            }
            if(built.placeholderMapping&&!dv.profile5Placeholder){
                dv.profile5Placeholder=true;
                log::info("source-dovi","profile 5 RPU carries a flat (placeholder) reshaping on this frame; the affected components use the identity");
            }
        }
        // A profile-5 base layer is IPT-PQ-C2 and carries no usable VUI colour:
        // reading it with the ordinary YUV matrix is what renders it green. The
        // tags pinned in open() only satisfy matches(), they convert nothing, so
        // refuse the frame when the RPU did not supply usable parameters instead
        // of silently returning a wrong picture.
        if(!usable){
            errorMessage_=L"Dolby Vision P5：这一帧没有可用的 RPU 转换参数（缺少 RPU、颜色块为空或整形方式不受支持），无法正确转换，已停止以避免错误颜色";
            log::error("source-dovi","profile 5 base layer has no usable RPU conversion parameters; refusing the ordinary YUV fallback");
            return SourceReadStatus::Error;
        }
        out.colorInfo.dolbyVisionP5=info_.color.dolbyVisionP5;
    }
    const bool hasRpu=av_frame_get_side_data(frame,AV_FRAME_DATA_DOVI_METADATA)||av_frame_get_side_data(frame,AV_FRAME_DATA_DOVI_RPU_BUFFER);
    if(hasRpu&&!dv.present){
        errorMessage_=L"检测到 Dolby Vision RPU，但缺少基础层兼容声明，无法确认颜色，已停止";
        return SourceReadStatus::Error;
    }
    if(hasRpu&&!dv.rpuObserved){dv.rpuObserved=true;log::info("source-dovi","decoded RPU observed; dynamic metadata (L1) drives the HDR curve only when the Dolby Vision follow switch is on (ProPage), otherwise the static curve is used");}
    if(!dv.matches(out.colorInfo)){
        errorMessage_=L"Dolby Vision 基础层颜色与兼容声明不匹配，已停止以避免错误颜色";
        return SourceReadStatus::Error;
    }
    // The hardware frame format does not encode bit depth. In particular,
    // 10-bit SDR AV1 can use a P010 surface just like HDR.
    if (frame->format == AV_PIX_FMT_D3D12) {
        const auto* frames=frame->hw_frames_ctx
            ? reinterpret_cast<const AVHWFramesContext*>(frame->hw_frames_ctx->data) : nullptr;
        switch(frames?frames->sw_format:AV_PIX_FMT_NONE){
        case AV_PIX_FMT_NV12:out.colorInfo.pixelFormat=pipeline::SourcePixelFormat::NV12;break;
        case AV_PIX_FMT_P010:out.colorInfo.pixelFormat=pipeline::SourcePixelFormat::P010;break;
        case AV_PIX_FMT_P016:out.colorInfo.pixelFormat=pipeline::SourcePixelFormat::P016;break;
        default:
            if(out.colorInfo.pixelFormat==pipeline::SourcePixelFormat::Unknown)
                out.colorInfo.pixelFormat=out.colorInfo.isHdrPath()
                    ? pipeline::SourcePixelFormat::P010 : pipeline::SourcePixelFormat::NV12;
            break;
        }
    }
    // Re-apply the auto-detect inference on every decoded frame BEFORE updating
    // info_.color so both the returned FramePacket (including frame 0 when live
    // MPEG-TS/UDP streams or D3D12 hw frames only resolve BT.2020/NV12 after the
    // first IDR) and info_.color stay in lockstep.
    if (source::applyIptvHlgInference(out.colorInfo, iptvHlg_)) {
        if (info_.color.colorSource != pipeline::ColorSource::IptvHlg) {
            veyra::log::info("source-file", std::format(
                "HLG auto-detect (frame): BT2020 NCL + {} with no declared transfer -> HLG "
                "(inferred, source=iptv-hlg, mode={}; turn the switch off if the picture darkens)",
                info_.videoPixelFormatName, static_cast<int>(iptvHlg_)));
        }
    } else if (!info_.looksLikeUndeclaredHlg
               && iptvHlg_ != source::IptvHlgMode::OnWith8Bit
               && source::looksLikeUndeclaredIptvHlg(out.colorInfo, true)) {
        info_.looksLikeUndeclaredHlg = true;
        veyra::log::info("source-file", std::format(
            "looks like an undeclared IPTV HLG feed (frame): BT2020 NCL + {} and no declared "
            "transfer; keeping SDR and suggesting the HLG auto-detect switch",
            info_.videoPixelFormatName));
    }
    info_.color = out.colorInfo;
    // Custom (HDR Vivid): the HEVC parser attaches the CUVA 005.1 dynamic metadata
    // to the frame it belongs to. Report the stream as carrying it; the colour
    // chain deliberately stays on the static curve (no Vivid tone mapping yet),
    // and this only states what the bitstream contains.
    if (const auto* vivid = av_frame_get_side_data(frame, AV_FRAME_DATA_DYNAMIC_HDR_VIVID);
        vivid != nullptr && vivid->size >= sizeof(AVDynamicHDRVivid)) {
        const auto& meta = *reinterpret_cast<const AVDynamicHDRVivid*>(vivid->data);
        auto& info = info_.hdrVivid;
        info.systemStartCode = meta.system_start_code;
        info.numWindows = meta.num_windows;
        ++info.framesWithMetadata;
        const auto& window = meta.params[0];
        auto level = [](const AVRational& value) {
            return value.den > 0 ? av_q2d(value) : -1.0;
        };
        if (!info.present) {
            info.present = true;
            log::info("source-hdr", std::format(
                "HDR Vivid dynamic metadata observed startCode={} windows={} minMaxRgb={:.4f} averageMaxRgb={:.4f} maxMaxRgb={:.4f} toneMapping={} toneMapParams={} saturation={} satParams={} (identification only; the static curve still drives the mapping)",
                int(meta.system_start_code), int(meta.num_windows),
                level(window.minimum_maxrgb), level(window.average_maxrgb), level(window.maximum_maxrgb),
                window.tone_mapping_mode_flag, window.tone_mapping_param_num,
                window.color_saturation_mapping_flag, window.color_saturation_num));
        } else if (info.framesWithMetadata % 600 == 0) {
            // The window levels move with the picture; that is what makes this
            // dynamic metadata rather than a static declaration.
            log::info("source-hdr", std::format(
                "HDR Vivid frames={} window0 minMaxRgb={:.4f} averageMaxRgb={:.4f} maxMaxRgb={:.4f}",
                info.framesWithMetadata, level(window.minimum_maxrgb),
                level(window.average_maxrgb), level(window.maximum_maxrgb)));
        }
    }
    // Custom (HDR10+): SMPTE ST 2094-40 metadata arrives the same way.
    if (const auto* plusSide = av_frame_get_side_data(frame, AV_FRAME_DATA_DYNAMIC_HDR_PLUS);
        plusSide != nullptr && plusSide->size >= sizeof(AVDynamicHDRPlus)) {
        auto& info = info_.hdr10Plus;
        ++info.framesWithMetadata;
        const auto& plus = *reinterpret_cast<const AVDynamicHDRPlus*>(plusSide->data);
        // Custom (HDR10+): SMPTE ST 2094-40 scene metadata. maxscl[] and
        // average_maxrgb are linear, normalised to 10000 nits; DoviFrameInfo carries
        // PQ because that is what the Dolby path feeds the same follow logic.
        // Never set when an RPU is present - the two must not both drive one frame.
        if (!out.dovi.valid && plus.num_windows > 0) {
            const auto& win = plus.params[0];
            // av_q2d divides by den, and these streams do contain {num, 0} rationals.
            // That produced +inf, which nitsToPq then pinned to 1.0 - a "10000 nit"
            // frame appearing out of nowhere every 10 s on the FF Pictures test clip.
            const auto ratio = [](const AVRational& r) {
                return r.den != 0 ? double(r.num) / double(r.den) : 0.0;
            };
            const double peakLinear = std::max({ratio(win.maxscl[0]), ratio(win.maxscl[1]), ratio(win.maxscl[2])});
            const double avgLinear = ratio(win.average_maxrgb);
            if (peakLinear > 0.0) {
                const double peakNits = peakLinear * 10000.0;
                const double avgNits = avgLinear * 10000.0;
                out.dovi.valid = true;
                out.dovi.profile = pipeline::kHdr10PlusProfile;
                out.dovi.minPq = 0.0f;
                out.dovi.maxPq = float(pipeline::nitsToPq(peakNits));
                out.dovi.avgPq = float(pipeline::nitsToPq(avgNits));
                if (!info.present) {
                    info.present = true;
                    log::info("source-hdr", std::format(
                        "HDR10+ scene metadata peak={:.1f} nits avg={:.1f} nits (maxscl raw {}/{}/{} avg raw {}/{}; drives the HDR curve while the follow switch is on)",
                        peakNits, avgNits,
                        win.maxscl[0].num, win.maxscl[1].num, win.maxscl[2].num,
                        win.average_maxrgb.num, win.average_maxrgb.den));
                }
            }
        }
    }
    if (frame->format == AV_PIX_FMT_D3D12) {
        info_.videoPixelFormatName = out.colorInfo.pixelFormat == pipeline::SourcePixelFormat::P010 ? "p010(d3d12)" : "nv12(d3d12)";
    } else if (const auto* name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format))) {
        info_.videoPixelFormatName = name;
    }
    if (framesRead_ == 0) {
        veyra::log::info("source-file", std::format(
            "first-frame codec={} format={} hw={} hdr={} matrix={} transfer={} range={} chromaLocation={}",
            info_.videoCodecName, info_.videoPixelFormatName, decoder_.hardwareActive(), out.colorInfo.isHdrPath(),
            static_cast<int>(out.colorInfo.matrix), static_cast<int>(out.colorInfo.transfer),
            static_cast<int>(out.colorInfo.range), static_cast<int>(out.colorInfo.chromaLocation)));
        if(out.colorInfo.isHdrPath()){
            const auto* parameters=demuxer_.videoCodecParameters();
            auto side=[&](AVFrameSideDataType frameType,AVPacketSideDataType packetType,size_t minimum,const char*& origin)->const uint8_t*{
                if(const auto* data=av_frame_get_side_data(frame,frameType);data&&data->size>=minimum){origin="frame";return data->data;}
                if(parameters)if(const auto* data=av_packet_side_data_get(parameters->coded_side_data,parameters->nb_coded_side_data,packetType);data&&data->size>=minimum){origin="stream";return data->data;}
                origin="unavailable";return nullptr;
            };
            const char *masteringOrigin=nullptr,*contentOrigin=nullptr;double minNits=-1,maxNits=-1;int64_t maxCll=-1,maxFall=-1;
            if(const auto* data=side(AV_FRAME_DATA_MASTERING_DISPLAY_METADATA,AV_PKT_DATA_MASTERING_DISPLAY_METADATA,sizeof(AVMasteringDisplayMetadata),masteringOrigin)){
                const auto& value=*reinterpret_cast<const AVMasteringDisplayMetadata*>(data);
                if(value.has_luminance&&value.min_luminance.den>0&&value.max_luminance.den>0){minNits=av_q2d(value.min_luminance);maxNits=av_q2d(value.max_luminance);}
            }
            if(const auto* data=side(AV_FRAME_DATA_CONTENT_LIGHT_LEVEL,AV_PKT_DATA_CONTENT_LIGHT_LEVEL,sizeof(AVContentLightMetadata),contentOrigin)){
                const auto& value=*reinterpret_cast<const AVContentLightMetadata*>(data);maxCll=value.MaxCLL;maxFall=value.MaxFALL;
            }
            log::info("hdr-metadata",std::format("masteringSource={} masteringMinNits={} masteringMaxNits={} contentSource={} maxCLL={} maxFALL={} (-1=unavailable; 0 content level=unspecified); SDR mapping validates peak declarations separately",masteringOrigin,minNits,maxNits,contentOrigin,maxCll,maxFall));
        }
    }
    out.sourceEpoch = epoch_;

    uint32_t flags = 0;
    const int64_t ptsUs = rationalToUs(out.pts);
    if (framesRead_ == 0) { flags |= static_cast<uint32_t>(pipeline::FrameFlagBits::Open); }
    if (pendingSeekFlag_) {
        // A program-stream seek can land inside a picture. The first usable
        // picture may be in a later second than the requested seek point.
        firstRateSecond_ = out.pts.isUnknown() ? 0 : ptsUs / 1000000 + (ptsUs % 1000000 > 0);
        flags |= static_cast<uint32_t>(pipeline::FrameFlagBits::Seek);
        pendingSeekFlag_ = false;
    }
    if (pendingDiscontinuity_) {
        // First picture after a live reconnect: temporal history from the old connection
        // does not apply to it.
        flags |= static_cast<uint32_t>(pipeline::FrameFlagBits::Discontinuity);
        pendingDiscontinuity_ = false;
    }
    if (lastPtsUs_ != INT64_MIN && !out.pts.isUnknown() && ptsUs < lastPtsUs_) {
        flags |= static_cast<uint32_t>(pipeline::FrameFlagBits::Discontinuity);
    }
    if (!out.pts.isUnknown()) { lastPtsUs_ = ptsUs; }
    out.flags = flags;

    // The canonical linear working texture is produced by the graph's
    // ingress conversion; the source hands over the decoded frame view.
    out.color.resource = nullptr;
    // Hardware surfaces that do not travel inside the AVFrame (D3D11VA) are
    // published per frame; every other path clears the field so the ingress
    // never sees a stale texture from an earlier frame.
    if (decoder_.usingD3D11Frames()&&frame->format==AV_PIX_FMT_D3D11) {
        const auto& view = decoder_.hardwareSurface();
        out.hardwareSurface.texture = view.texture;
        out.hardwareSurface.subresourceIndex = view.subresourceIndex;
        out.hardwareSurface.waitFence = view.waitFence;
        out.hardwareSurface.waitValue = view.waitValue;
        out.hardwareSurface.textureWidth = view.textureWidth;
        out.hardwareSurface.textureHeight = view.textureHeight;
    } else {
        out.hardwareSurface = pipeline::HardwareSurfaceInput{};
    }

    ++framesRead_;
    noOutputSince_ = {};
    if (decodedFrame != nullptr) { *decodedFrame = frame; }
    if (decodeAheadEligible(frame)) decodeAhead();
    return SourceReadStatus::Frame;
}

bool MediaFileSource::decodeAheadEligible(const AVFrame* frame) const
{
    static const bool disabled = std::getenv("VEYRA_TEST_NO_DECODE_AHEAD") != nullptr;
    // nonBlocking_ identifies the playback consumer. Local files use a direct
    // demuxer even in playback; network inputs use the shared demuxer and keep
    // their existing buffering and recovery. Leave offline readers unchanged.
    return decodeAheadAllowed_ && !disabled && frame != nullptr && frame->format == AV_PIX_FMT_D3D12 && decoder_.usingD3D12Frames() &&
        nonBlocking_ && !tolerant_ && !demuxer_.shared() && !elLayerEnabled_ && !elLayerOpen_ &&
        !deinterlacer_.active() && !draining_ && errorMessage_.empty() && decodeAheadError_.empty() &&
        !decodeAheadSoftwareFallback_ && !waitKeyframe_;
}

void MediaFileSource::decodeAhead()
{
    // One packet. The handed-out frame lives in the decoder's own AVFrame; sending
    // decodes into libavcodec's internal buffer (or the wrapper's bounded queue), on
    // another pool surface (extra hardware frames are reserved at open).
    const auto got = demuxer_.readVideoPacketEx(50, false);
    if (got == media::FFmpegDemuxer::ReadResult::Eof) {
        draining_ = true;
        if (!decoder_.sendPacket(nullptr)) decodeAheadError_ = L"视频尾帧解码失败，已停止处理";
        return;
    }
    if (got == media::FFmpegDemuxer::ReadResult::Cancelled) return;   // the owner is stopping; the next read sees it
    if (got == media::FFmpegDemuxer::ReadResult::Error) {
        decodeAheadError_ = L"源视频读取失败，已停止处理";
        return;
    }
    // Only a shared demuxer can supply a reconnect discontinuity. This call
    // must never flush the decoder while its current frame is borrowed.
    if (got != media::FFmpegDemuxer::ReadResult::Packet) return;
    const AVPacket* packet = demuxer_.currentPacket();
    if (packet->flags & AV_PKT_FLAG_CORRUPT) {
        veyra::log::error("source-file", "corrupt video packet; refusing to skip source data");
        decodeAheadError_ = L"源视频包含损坏数据，已停止处理";
        return;
    }
    noteFieldPacket(packet);
    if (!decoder_.sendPacket(packet)) { decodeAheadSoftwareFallback_ = true; return; }
    if (!decodeAheadLogged_) {
        decodeAheadLogged_ = true;
        veyra::log::info("source-file", "decode-ahead active: the next packet is sent to the D3D12 decoder when a frame is handed out (VEYRA_TEST_NO_DECODE_AHEAD=1 turns it off)");
    }
}

media::NetworkStats MediaFileSource::networkStats() const
{
    if (const auto& session = demuxer_.session()) return session->stats();
    return {};
}

void MediaFileSource::setPlaybackPositionMs(double ms)
{
    if (const auto& session = demuxer_.session()) {
        if (std::isfinite(ms) && ms >= 0) session->setPlaybackPositionUs(int64_t(ms * 1000.0));
    }
}

void MediaFileSource::resetCorruptionState()
{
    waitKeyframe_ = false;
    pendingDiscontinuity_ = false;
    corruptPacketsSeen_ = corruptFramesSeen_ = decoderErrorsSeen_ = 0;
    errorsInWindow_ = 0;
    errorWindowStart_ = lastCorruptLog_ = lastReadCall_ = noOutputSince_ = {};
    lastForcedReconnect_ = std::chrono::steady_clock::now();
}

// The first packet after a live reconnect: the old connection's decoder state and
// temporal history do not apply. The session has already cut to a keyframe and kept
// the timeline continuous.
void MediaFileSource::beginDiscontinuity()
{
    veyra::log::info("source-file", "network source reconnected: resetting the decoder at the new keyframe");
    deinterlacer_.close();
    filterDraining_ = false;
    resetFieldParser();
    decoder_.flushBuffers();   // the session starts the new connection at a keyframe
    waitKeyframe_ = false;
    pendingDiscontinuity_ = true;
    lastPtsUs_ = INT64_MIN;
    ++epoch_;
}

// A damaged packet the decoder rejects is a few lost frames, not a dead source: skip
// to the next keyframe. A burst of failures (a broken decoder or hardware path) is
// not tolerated, so the usual software fallback / error applies.
bool MediaFileSource::tolerateDecoderError()
{
    const auto now = std::chrono::steady_clock::now();
    if (errorsInWindow_ == 0 || now - errorWindowStart_ > std::chrono::seconds(2)) {
        errorWindowStart_ = now;
        errorsInWindow_ = 0;
    }
    ++decoderErrorsSeen_;
    if (++errorsInWindow_ > 12) {
        veyra::log::warn("source-file", std::format("decoder rejected {} packets within 2 s; treating it as a decoder failure", errorsInWindow_));
        return false;
    }
    if (decoder_.lastError() != AVERROR_INVALIDDATA && decoderErrorsSeen_ > 3 && decoder_.hardwareActive()) {
        return false;   // not damaged data: let the hardware fallback decide
    }
    startKeyframeWait();
    return true;
}

// Damaged data reached the decoder: drop what it holds and feed it again from the next clean keyframe.
void MediaFileSource::startKeyframeWait()
{
    deinterlacer_.close();
    filterDraining_ = false;
    resetFieldParser();
    decoder_.flushBuffers();
    waitKeyframe_ = true;
    waitKeyframeSince_ = std::chrono::steady_clock::now();
}

// Network loss: FFmpeg has concealed what it could. Keep that picture, or drop it and
// wait for the next keyframe, as the user chose. Only called for tolerant sources.
bool MediaFileSource::keepDamagedPicture(const AVFrame* frame)
{
    ++corruptFramesSeen_;
    const bool drop = corruptPolicy_ == media::CorruptPolicy::WaitKeyframe;
    if (const auto& session = demuxer_.session()) session->addCorruptFrames(1, drop ? 1 : 0);
    const auto now = std::chrono::steady_clock::now();
    if (now - lastCorruptLog_ >= std::chrono::seconds(1)) {
        lastCorruptLog_ = now;
        veyra::log::warn("source-file", std::format("damaged picture flags={} decodeErrors={} policy={} picturesSoFar={}",
            frame->flags, frame->decode_error_flags, drop ? "wait-keyframe" : "conceal", corruptFramesSeen_));
    }
    if (drop) startKeyframeWait();
    return !drop;
}

bool MediaFileSource::seek(const pipeline::Rational& targetSeconds)
{
    if (!info_.opened) { return false; }
    if((media::networkMediaInput(path_)||demuxer_.shared())&&!demuxer_.seekable()&&
       !(demuxer_.session()&&demuxer_.session()->timeshiftEnabled()))return false;
    if (targetSeconds.isUnknown() || targetSeconds.den == 0 || targetSeconds.isNegative()) {
        veyra::log::error("source-file", "seek target must be a known non-negative rational");
        return false;
    }
    const int64_t targetUs = rationalToUs(targetSeconds);
    if (!demuxer_.seekToUs(targetUs)) { return false; }
        // Custom (P5): the enhancement decoder keeps state across a seek too, and a
        // stale reference chain there produces garbage on the first new frame.
        if (elLayerOpen_) elDecoder_.flushBuffers();
        // Custom (P7): the splitter holds one packet in flight; a seek invalidates it.
        if (elSplitter_ != nullptr) av_bsf_flush(elSplitter_);
    // Custom (P7 fix): every frame decoded before the seek belongs to the old
    // position and is never delivered again, and each held clone keeps one
    // d3d11va surface checked out for the rest of the session.
    for (auto& held : baseWaiting_) av_frame_free(&held.second);
    baseWaiting_.clear();
    if (deliveredHeld_ != nullptr) av_frame_free(&deliveredHeld_);
    for (auto& entry : elByPts_) av_frame_free(&entry.second);
    elByPts_.clear();
    // Report the curves again after a jump: the new position may land in a
    // segment with a different reshaping.
    p7CurveReported_ = false;
    p7CurveReady_ = false;
    doviExtReported_ = false;
    d3d11vaAtKeyframe_ = false;
    deinterlacer_.close();filterDraining_=false;
    resetFieldParser();
    decoder_.flushBuffers();
    if (rhythm_) rhythm_->restart(targetSeconds);
    // No profile-5 conversion state survives a seek: the next frame has to
    // convert from its own RPU, exactly like the same frame after a fresh open.
    info_.color.dolbyVisionP5 = {};
    errorMessage_.clear();
    decodeAheadError_.clear();
    decodeAheadSoftwareFallback_ = false;
    draining_ = false;
    eofSignalled_ = false;
    pendingSeekFlag_ = true;
    pendingDiscontinuity_ = false;
    waitKeyframe_ = false;
    noOutputSince_ = {};
    lastPtsUs_ = INT64_MIN;
    resumeAfterUs_ = INT64_MIN;
    ++epoch_;
    ++seekCount_;
    veyra::log::info("source-file", std::format("seek targetUs={} epoch={}", targetUs, epoch_));
    return true;
}

void MediaFileSource::openFieldParser(const AVCodecParameters* params)
{
    closeFieldParser();
    fieldParser_ = av_parser_init(AV_CODEC_ID_H264);
    fieldParserContext_ = avcodec_alloc_context3(nullptr);
    if (!fieldParser_ || !fieldParserContext_ || avcodec_parameters_to_context(fieldParserContext_, params) < 0) {
        closeFieldParser();
        return;
    }
    fieldParser_->flags |= PARSER_FLAG_COMPLETE_FRAMES;   // one packet holds one picture or one field
}

void MediaFileSource::resetFieldParser()
{
    pictureStarts_.fill({});
    pictureStartNext_ = 0;
    openField_ = AV_PICTURE_STRUCTURE_UNKNOWN;
    openFieldOrderCount_ = 0;
    lastPairTopFirst_.reset();
    fieldOrderLogged_ = false;
    if (fieldParser_) {
        av_parser_close(fieldParser_);
        fieldParser_ = av_parser_init(AV_CODEC_ID_H264);
        if (fieldParser_) fieldParser_->flags |= PARSER_FLAG_COMPLETE_FRAMES;
    }
}

void MediaFileSource::closeFieldParser()
{
    if (fieldParser_) av_parser_close(fieldParser_);
    fieldParser_ = nullptr;
    avcodec_free_context(&fieldParserContext_);
    pictureStarts_.fill({});
    pictureStartNext_ = 0;
    openField_ = AV_PICTURE_STRUCTURE_UNKNOWN;
    openFieldOrderCount_ = 0;
    lastPairTopFirst_.reset();
    fieldOrderLogged_ = false;
}

void MediaFileSource::noteFieldPacket(const AVPacket* packet)
{
    if (!fieldParser_ || !packet || !packet->data || packet->size <= 0) return;
    // The parser gets one field at a time. From a packet with both it reads only
    // the first one, and FFmpeg after 9.1 calls such a packet a frame picture
    // without saying which field came first.
    const uint8_t* extra = fieldParserContext_->extradata;
    const int lengthSize = extra && fieldParserContext_->extradata_size > 4 && extra[0] == 1 ? (extra[4] & 3) + 1 : 0;
    const int second = secondPictureStart(packet->data, packet->size, lengthSize);
    noteField(packet->data, second, packet->pts);
    if (second < packet->size) noteField(packet->data + second, packet->size - second, packet->pts);
}

void MediaFileSource::noteField(const uint8_t* data, int size, int64_t pts)
{
    uint8_t* picture = nullptr;
    int pictureSize = 0;
    av_parser_parse2(fieldParser_, fieldParserContext_, &picture, &pictureSize, data, size,
        AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
    const int structure = fieldParser_->picture_structure;
    if (structure == AV_PICTURE_STRUCTURE_UNKNOWN) return;
    // Only the first field of a pair is noted: the second one may carry a PTS
    // that belongs to another picture. The parser gives a field an order only
    // when it has the frame_num of the field before it and the other parity, so
    // a lost field does not shift the pairing. openField_ is still needed:
    // non-reference pairs in a row all share one frame_num.
    const bool second = openField_ != AV_PICTURE_STRUCTURE_UNKNOWN && structure != AV_PICTURE_STRUCTURE_FRAME &&
        structure != openField_ && fieldParser_->field_order != AV_FIELD_UNKNOWN;
    openField_ = second || structure == AV_PICTURE_STRUCTURE_FRAME ? AV_PICTURE_STRUCTURE_UNKNOWN : structure;
    if (second) {
        // The field with the lower picture order count is shown first, even when it is sent second.
        if (fieldParser_->output_picture_number < openFieldOrderCount_) lastPictureStart().structure = structure;
        return;
    }
    openFieldOrderCount_ = fieldParser_->output_picture_number;
    ++pictureStartNext_;
    lastPictureStart() = {pts, structure};
}

MediaFileSource::PictureStart& MediaFileSource::lastPictureStart()
{
    return pictureStarts_[(pictureStartNext_ + pictureStarts_.size() - 1) % pictureStarts_.size()];
}

// Whether a field pair goes top field first: the way the stream sends it. Frame
// pictures keep their flag (FFmpeg reads it from pic_struct), a stream without
// timestamps follows the latest packet, and a picture whose packet is not known
// follows the last field pair.
std::optional<bool> MediaFileSource::sentTopFieldFirst(const AVFrame* frame)
{
    if (!fieldParser_) return {};
    int structure = AV_PICTURE_STRUCTURE_UNKNOWN;
    if (frame->pts == AV_NOPTS_VALUE) {
        structure = lastPictureStart().structure;
    } else {
        for (size_t back = 1; back <= pictureStarts_.size(); ++back) {   // the newest note wins
            const auto& start = pictureStarts_[(pictureStartNext_ + pictureStarts_.size() - back) % pictureStarts_.size()];
            if (start.pts == frame->pts) { structure = start.structure; break; }
        }
    }
    if (structure == AV_PICTURE_STRUCTURE_FRAME) return {};
    if (structure != AV_PICTURE_STRUCTURE_UNKNOWN) lastPairTopFirst_ = structure == AV_PICTURE_STRUCTURE_TOP_FIELD;
    const bool flagged = (frame->flags & AV_FRAME_FLAG_TOP_FIELD_FIRST) != 0;
    if (lastPairTopFirst_.value_or(flagged) != flagged && !fieldOrderLogged_) {
        fieldOrderLogged_ = true;
        veyra::log::info("deinterlace", std::format("H.264 pictures say {} field first, the stream sends the {} field first: deinterlacing in the order sent",
            flagged ? "top" : "bottom", flagged ? "bottom" : "top"));
    }
    return lastPairTopFirst_;
}

void MediaFileSource::close() noexcept
{
    errorMessage_.clear();
    decodeAheadError_.clear();
    decodeAheadSoftwareFallback_ = false;
    decodeAheadLogged_ = false;
    d3d11vaAtKeyframe_ = false;
    deinterlacer_.close();filterDraining_=false;
    closeFieldParser();
    closeEnhancementLayer();       // Custom (P5): release the EL decoder and its frame
    closeEnhancementSplitter();    // Custom (P7): and the bitstream filter feeding it
    for (auto& entry : elByPts_) av_frame_free(&entry.second);
    elByPts_.clear();
    for (auto& held : baseWaiting_) av_frame_free(&held.second);
    baseWaiting_.clear();
    if (deliveredHeld_ != nullptr) av_frame_free(&deliveredHeld_);
    rhythm_.reset();               // holds pictures of the decoder
    elLayerEnabled_ = false;
    elLayerFrames_ = 0;
    elLayerMisses_ = 0;
    decoder_.close();
    demuxer_.close();
    info_ = SourceInfo{};
    path_.clear();
    preferHardwareDecode_ = false;
    requireHardwareDecode_ = false;
    cancelled_ = nullptr;
}

} // namespace veyra::source
