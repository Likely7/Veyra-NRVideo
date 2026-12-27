// PCM audio tracks through the exporter's packet path (no GPU): what the finished
// file declares about its speakers, and whether every sample survives in its channel.
#include "veyra/engine/ExportStreams.h"
#include "veyra/Log.h"
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

using namespace veyra::engine;
namespace {
constexpr int kRate = 48000, kPacketFrames = 1920, kPackets = 25; // 25 video frames of 40 ms

void require(bool value, const std::string& message) { if (!value) throw std::runtime_error(message); }
void ffmpeg(int code, const char* stage) { require(code >= 0, std::format("{} failed: {}", stage, code)); }
std::string utf8(const std::filesystem::path& path) { const auto s = path.u8string(); return {s.begin(), s.end()}; }

struct Muxer {
    AVFormatContext* context = nullptr;
    Muxer(const char* format, const std::filesystem::path& path) {
        ffmpeg(avformat_alloc_output_context2(&context, nullptr, format, utf8(path).c_str()), "create muxer");
        ffmpeg(avio_open(&context->pb, utf8(path).c_str(), AVIO_FLAG_WRITE), "create file");
    }
    ~Muxer() { avio_closep(&context->pb); avformat_free_context(context); }
};

// The value names its frame and its channel, so a swapped or lost channel cannot match.
std::vector<uint8_t> pcm(int channels, int sampleBytes) {
    std::vector<uint8_t> bytes(size_t(kPackets) * kPacketFrames * channels * sampleBytes);
    size_t at = 0;
    for (int frame = 0; frame < kPackets * kPacketFrames; ++frame)
        for (int channel = 0; channel < channels; ++channel) {
            bytes[at + sampleBytes - 1] = uint8_t(channel + 1);
            bytes[at + sampleBytes - 2] = uint8_t(frame);
            at += sampleBytes;
        }
    return bytes;
}

void writeSource(const std::filesystem::path& path, const char* format, AVCodecID codec,
                 const AVChannelLayout& layout, const std::vector<uint8_t>& samples) {
    Muxer mux(format, path);
    auto* video = avformat_new_stream(mux.context, nullptr);
    auto* audio = avformat_new_stream(mux.context, nullptr);
    require(video && audio, "create source tracks");
    video->time_base = {1, 25};
    auto* v = video->codecpar;
    v->codec_type = AVMEDIA_TYPE_VIDEO; v->codec_id = AV_CODEC_ID_RAWVIDEO; v->format = AV_PIX_FMT_RGB24;
    v->width = v->height = 16; v->bits_per_coded_sample = 24;
    v->codec_tag = avcodec_pix_fmt_to_codec_tag(AV_PIX_FMT_RGB24);
    // Matroska asks for this option before it takes RGB pictures; MOV has its own tag for them.
    if (av_opt_set(mux.context, "allow_raw_vfw", "1", AV_OPT_SEARCH_CHILDREN) < 0) v->codec_tag = 0;
    audio->time_base = {1, kRate};
    auto* a = audio->codecpar;
    a->codec_type = AVMEDIA_TYPE_AUDIO; a->codec_id = codec; a->sample_rate = kRate;
    a->bits_per_coded_sample = av_get_bits_per_sample(codec);
    a->block_align = layout.nb_channels * a->bits_per_coded_sample / 8;
    ffmpeg(av_channel_layout_copy(&a->ch_layout, &layout), "source layout");
    ffmpeg(avformat_write_header(mux.context, nullptr), "source header");
    const std::vector<uint8_t> picture(16 * 16 * 3, 128);
    const size_t packetBytes = samples.size() / kPackets;
    for (int i = 0; i < kPackets; ++i)
        for (auto* stream : {video, audio}) {
            const auto* data = stream == video ? picture.data() : samples.data() + i * packetBytes;
            const size_t size = stream == video ? picture.size() : packetBytes;
            AVPacket* packet = av_packet_alloc();
            ffmpeg(av_new_packet(packet, int(size)), "source packet");
            memcpy(packet->data, data, size);
            packet->stream_index = stream->index; packet->flags = AV_PKT_FLAG_KEY;
            packet->pts = packet->dts = av_rescale_q(i, {1, 25}, stream->time_base);
            packet->duration = av_rescale_q(1, {1, 25}, stream->time_base);
            const int rc = av_interleaved_write_frame(mux.context, packet);
            av_packet_free(&packet);
            ffmpeg(rc, "source write");
        }
    ffmpeg(av_write_trailer(mux.context), "source trailer");
}

ExportMediaOptions options(ExportContainer container, bool picked) {
    ExportMediaOptions media;
    media.container = container;
    media.audio.policy = picked ? ExportTrackPolicy::Selected : ExportTrackPolicy::All;
    if (picked) { media.audio.count = 1; media.audio.indices[0] = 1; }
    return media;
}

// The exporter's own order of calls: prepare, header, packets, trailer.
void exportAudio(const std::filesystem::path& input, const std::filesystem::path& output, ExportContainer container) {
    std::atomic<bool> cancel{false};
    std::wstring error;
    Muxer mux(container == ExportContainer::Matroska ? "matroska" : "mp4", output);
    ExportStreams streams;
    require(streams.prepare(input.wstring(), mux.context, options(container, false), -1, 0, 0, cancel, error), "prepare failed");
    require(streams.info().skipped.empty() && mux.context->nb_streams == 1, "audio track was not kept");
    ffmpeg(avformat_write_header(mux.context, nullptr), "output header");
    require(streams.writeUntil(kPackets / 25.0, 0, true, error), "writing audio failed");
    ffmpeg(av_write_trailer(mux.context), "output trailer");
}

void verify(const std::filesystem::path& path, AVCodecID codec, const AVChannelLayout& expected, const std::vector<uint8_t>& samples) {
    AVFormatContext* input = nullptr;
    ffmpeg(avformat_open_input(&input, utf8(path).c_str(), nullptr, nullptr), "open output");
    std::vector<uint8_t> read;
    AVPacket* packet = av_packet_alloc();
    std::string found = "no single audio track";
    bool layoutOk = false, codecOk = false;
    if (avformat_find_stream_info(input, nullptr) >= 0 && input->nb_streams == 1) {
        const auto* p = input->streams[0]->codecpar;
        char text[128]{};
        av_channel_layout_describe(&p->ch_layout, text, sizeof(text));
        found = text;
        layoutOk = p->ch_layout.order == expected.order && !av_channel_layout_compare(&p->ch_layout, &expected);
        codecOk = p->codec_id == codec;
        while (av_read_frame(input, packet) >= 0) {
            read.insert(read.end(), packet->data, packet->data + packet->size);
            av_packet_unref(packet);
        }
    }
    av_packet_free(&packet);
    avformat_close_input(&input);
    require(codecOk && layoutOk, "output declares " + found);
    require(read == samples, "output samples differ from the source");
}

AVChannelLayout undeclared(int channels) {
    AVChannelLayout layout{};
    layout.order = AV_CHANNEL_ORDER_UNSPEC;
    layout.nb_channels = channels;
    return layout;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path root = argv[1];
    std::filesystem::create_directories(root);
    veyra::Logger::instance().setConsoleEnabled(false);
    av_log_set_level(AV_LOG_ERROR);
    unsigned checks = 0, failures = 0;
    const auto check = [&](const std::string& name, const auto& body) {
        ++checks;
        try { body(); std::cout << "PASS " << name << std::endl; }
        catch (const std::exception& e) { ++failures; std::cout << "FAIL " << name << ": " << e.what() << std::endl; }
    };
    const auto roundTrip = [&](const std::string& name, const char* sourceFormat, AVCodecID codec, const AVChannelLayout& declared,
                               ExportContainer container, const AVChannelLayout& expected) {
        check(name, [&] {
            const bool mkv = container == ExportContainer::Matroska;
            const auto input = root / ("source." + std::string(sourceFormat)), output = root / (mkv ? "output.mkv" : "output.mp4");
            const auto samples = pcm(declared.nb_channels, av_get_bits_per_sample(codec) / 8);
            writeSource(input, sourceFormat, codec, declared, samples);
            exportAudio(input, output, container);
            verify(output, codec, expected, samples);
        });
    };

    // PCM in MKV usually declares no speakers; MP4 cannot be finished without them.
    for (const int channels : {1, 2, 3, 4, 5, 6, 7, 8, 10, 16}) {
        AVChannelLayout expected{};
        av_channel_layout_default(&expected, channels);
        if (channels == 1) expected = undeclared(1); // mono needs no speaker list and stays as it was
        roundTrip(std::format("undeclared PCM to MP4, {} channels", channels), "matroska", AV_CODEC_ID_PCM_S16LE, undeclared(channels), ExportContainer::Mp4, expected);
    }
    const AVChannelLayout surround = AV_CHANNEL_LAYOUT_5POINT1_BACK, side = AV_CHANNEL_LAYOUT_5POINT1;
    roundTrip("undeclared 24-bit PCM to MP4", "matroska", AV_CODEC_ID_PCM_S24LE, undeclared(6), ExportContainer::Mp4, surround);
    roundTrip("undeclared float PCM to MP4", "matroska", AV_CODEC_ID_PCM_F32LE, undeclared(6), ExportContainer::Mp4, surround);
    // Not the default for six channels, so a replaced declaration would show.
    roundTrip("declared 5.1(side) is kept in MP4", "mov", AV_CODEC_ID_PCM_S16LE, side, ExportContainer::Mp4, side);
    for (const int channels : {2, 6, 9})
        roundTrip(std::format("undeclared PCM to MKV stays undeclared, {} channels", channels), "matroska", AV_CODEC_ID_PCM_S16LE, undeclared(channels), ExportContainer::Matroska, undeclared(channels));

    // No default speakers exist for nine channels: say so before rendering, not after.
    check("nine undeclared channels are refused for MP4 before the export", [&] {
        const auto input = root / "nine.mkv";
        writeSource(input, "matroska", AV_CODEC_ID_PCM_S16LE, undeclared(9), pcm(9, 2));
        std::atomic<bool> cancel{false};
        const auto all = ExportStreams::probe(input.wstring(), options(ExportContainer::Mp4, false), 0, 0, cancel);
        require(all.error.empty() && !all.skipped.empty() && !all.tracks.at(0).compatible, "track was not reported as skipped");
        const auto picked = ExportStreams::probe(input.wstring(), options(ExportContainer::Mp4, true), 0, 0, cancel);
        require(!picked.error.empty(), "hand-picked track was not refused");
    });
    std::cout << "EXPORT_PCM_LAYOUT checks=" << checks << " failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
