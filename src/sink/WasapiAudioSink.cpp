#include "veyra/sink/AudioGain.h"
#include "veyra/sink/WasapiAudioSink.h"
#include "veyra/sink/RecordingAudioTap.h"
#include "veyra/engine/PlaybackRate.h"
#include "veyra/media/NetworkInput.h"
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#pragma comment(lib, "propsys.lib")

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <utility>
#include <SoundTouch.h>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

namespace veyra::sink {

AudioPipeline::AudioPipeline()
    : packet_(av_packet_alloc())
{
}

AudioPipeline::~AudioPipeline()
{
    stopThread();
    closeAll();
}

bool AudioPipeline::open(const std::wstring& path,const std::atomic<bool>* cancelled,
                         const std::wstring& requestHeaders,const std::wstring& userAgent)
{
    if(path.empty())return false;
    // The shared-session overload refuses to open while a thread is still running;
    // this one has to do the same. Starting a second thread over a live one is what
    // surfaced as "bad allocation" when a DASH source re-opened its audio address.
    if(thread_.joinable())return false;
    // Reset stopFlag_ before wiring InputInterrupt: stopThread() leaves stopFlag_ = true,
    // which would otherwise abort avformat_open_input() in 0.1 ms on reopen/reconnect.
    // Re-check openAborted_ after clearing stopFlag_ (store-load Dekker order) so a
    // concurrent abortOpen() from ParallelAudioOpener can never be lost before avformat_open_input().
    if(openAborted_.load())return false;
    stopFlag_.store(false);
    if(openAborted_.load()){stopFlag_.store(true);return false;}
    damagedSkipCount_=0;readFailureRun_=0;readFailureSince_={};authExpired_.store(false);
    // 上一次播放的缓冲状态不能残留到这一次，否则新音轨一上来就被判成「要暂停」。
    // The previous playback's buffering state must not leak into this one, or the new
    // track starts out judged as "should pause".
    networkHoldExternal_=false;
    // A failed conversion returns 0, and building a std::string from a negative length
    // throws std::bad_alloc, which is indistinguishable from running out of memory.
    const int length=WideCharToMultiByte(CP_UTF8,0,path.data(),static_cast<int>(path.size()),nullptr,0,nullptr,nullptr);
    if(length<=0)return false;
    std::string narrow(static_cast<size_t>(length),'\0');
    WideCharToMultiByte(CP_UTF8,0,path.data(),static_cast<int>(path.size()),narrow.data(),length,nullptr,nullptr);
    if(fmt_)avformat_close_input(&fmt_);
    fmt_=avformat_alloc_context();
    if(!fmt_)return false;
    // 记下这是不是网络目标：B 站（DASH）的音轨是单独一条 CDN 请求，走这个重载，
    // session_ 为空，容错判断要靠这个标志。
    // Remember whether this is a network target: a DASH source's audio is its own CDN
    // request opened here, with session_ null, so the tolerance check needs this flag.
    networkTarget_ = media::networkMediaInput(path);
    inputInterrupt_.configure(media::networkMediaInput(path),cancelled,&stopFlag_);
    fmt_->interrupt_callback={media::InputInterrupt::callback,&inputInterrupt_};
    AVDictionary* options=nullptr;
    if(media::networkMediaInput(path)){
        media::networkMediaOptions(&options);
        media::networkProtocolWhitelist(&options,path);
        // The DASH audio address is a separate CDN request and needs the same
        // Referer/UA the video one carries; the shared helper spells them.
        media::networkMediaHeaders(&options,requestHeaders,userAgent);
        if(media::httpMediaInput(path))media::networkHttpReconnectOptions(&options);
    }
    inputInterrupt_.armConnect();
    const int opened=avformat_open_input(&fmt_,narrow.c_str(),nullptr,&options);
    av_dict_free(&options);
    if(opened<0)return false;
    inputInterrupt_.armProbe();
    const int found=avformat_find_stream_info(fmt_,nullptr);
    inputInterrupt_.disarm();
    if(found<0){avformat_close_input(&fmt_);return false;}
    tracks_.clear();
    for(unsigned i=0;i<fmt_->nb_streams;++i){
        const auto* stream=fmt_->streams[i];const auto* p=stream->codecpar;
        if(p->codec_type!=AVMEDIA_TYPE_AUDIO)continue;
        const auto* language=av_dict_get(stream->metadata,"language",nullptr,0);
        const auto* title=av_dict_get(stream->metadata,"title",nullptr,0);
        tracks_.push_back({int(i),language?language->value:"",title?title->value:"",avcodec_get_name(p->codec_id),
            unsigned(p->ch_layout.nb_channels), av_channel_layout_index_from_channel(&p->ch_layout, AV_CHAN_LOW_FREQUENCY) >= 0});
    }
    const AVCodec* codec = nullptr;
    const int si = av_find_best_stream(fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (si < 0 || codec == nullptr) {
        veyra::log::info("audio", "no audio stream in source");
        avformat_close_input(&fmt_);
        return false;
    }
    if (!selectTrack(si)) {
        avformat_close_input(&fmt_);
        return false;
    }
    return true;
}

void AudioPipeline::noteDamagedAudio(int code)
{
    ++damagedAudioPackets_;
    const auto now = std::chrono::steady_clock::now();
    if (now - damagedAudioLogAt_ >= std::chrono::seconds(1)) {
        damagedAudioLogAt_ = now;
        log::warn("audio", std::format("damaged audio data from the network skipped (code={}, packets so far {})", code, damagedAudioPackets_));
    }
}

bool AudioPipeline::open(std::shared_ptr<media::DemuxSession> session)
{
    if(!session||thread_.joinable())return false;
    stopFlag_.store(false);
    damagedSkipCount_=0;readFailureRun_=0;readFailureSince_={};authExpired_.store(false);
    networkHoldExternal_=false;
    session_=std::move(session);
    queueMode_=true;
    // 共享会话模式：音频数据来自 DemuxSession，不走独立网络请求，清掉标志。
    // Shared-session mode: packets come from the DemuxSession, not a separate request.
    networkTarget_ = false;
    tracks_.clear();
    for(const auto& stream:session_->streams()){
        if(stream.type!=AVMEDIA_TYPE_AUDIO||!stream.parameters)continue;
        const auto* p=stream.parameters.get();
        tracks_.push_back({stream.index,stream.language,stream.title,avcodec_get_name(p->codec_id),
            unsigned(p->ch_layout.nb_channels), av_channel_layout_index_from_channel(&p->ch_layout, AV_CHAN_LOW_FREQUENCY) >= 0});
    }
    const int si=session_->audioStream();
    if(si<0){
        veyra::log::info("audio", "no audio stream in source");
        return false;
    }
    return selectTrack(si);
}

bool AudioPipeline::selectTrack(int si)
{
    if(thread_.joinable()||(!fmt_&&!session_)||si<0)return false;
    const AVCodecParameters* parameters=nullptr;
    AVRational timeBase{1,1000};
    if(session_){
        const auto* stream=session_->stream(si);
        if(!stream||!stream->parameters)return false;
        parameters=stream->parameters.get();
        timeBase={stream->timeBaseNum,std::max(stream->timeBaseDen,1)};
    }else{
        if(unsigned(si)>=fmt_->nb_streams)return false;
        parameters=fmt_->streams[si]->codecpar;
        timeBase=fmt_->streams[si]->time_base;
    }
    if(parameters->codec_type!=AVMEDIA_TYPE_AUDIO)return false;
    const auto* codec=avcodec_find_decoder(parameters->codec_id);
    if(!codec)return false;
    auto* candidate=avcodec_alloc_context3(codec);
    if(!candidate)return false;
    int result=avcodec_parameters_to_context(candidate,parameters);
    if(result>=0)result=avcodec_open2(candidate,codec,nullptr);
    AudioFormat format;
    const auto& layout=candidate->ch_layout;
    if(layout.order==AV_CHANNEL_ORDER_NATIVE&&layout.u.mask<=UINT32_MAX)format={unsigned(layout.nb_channels),uint32_t(layout.u.mask)};
    else if(layout.nb_channels==1)format={1,SPEAKER_FRONT_CENTER};
    else if(layout.nb_channels!=2)result=AVERROR(EINVAL);
    if(result<0||!format.valid()){
        log::error("audio-track",std::format("decoder rejected stream={} code={}",si,result));
        avcodec_free_context(&candidate);return false;
    }
    // The session queues packets of one audio stream; switching tells it which.
    if(session_&&!session_->selectAudioStream(si)){
        log::error("audio-track",std::format("session refused audio stream {}",si));
        avcodec_free_context(&candidate);return false;
    }
    avcodec_free_context(&codecCtx_);codecCtx_=candidate;streamIndex_=si;streamTimeBase_=timeBase;pcmFormat_=format;
    const int64_t rawStartUs = session_ ? session_->startTimeUs()
        : (fmt_ && fmt_->start_time != AV_NOPTS_VALUE
            ? av_rescale_q(fmt_->start_time, AV_TIME_BASE_Q, AVRational{1, 1000000}) : 0);
    // Match MediaFileSource::framePts(): only normalize positive container start_time
    // so negative priming offsets (AAC/Opus edit lists) stay aligned with video and subtitles.
    startTimeUs_ = rawStartUs > 0 ? rawStartUs : 0;
    bitrate_.reset(startTimeUs_);
    sessionDiscontinuity_=false;
    if(swr_)swr_free(&swr_);
    resetTempo();
    av_packet_unref(packet_);havePacket_=demuxEof_=drainSent_=false;decodedEof_=false;
    {std::lock_guard lock(mutex_);ring_.clear();segments_.clear();ringFrames_=0;}
    log::info("audio-format",std::format("file input channels={} mask=0x{:X}; preserve to renderer",pcmFormat_.channels,pcmFormat_.mask));
    veyra::log::info("audio", std::format("audio stream idx={} codec={} rate={}",
        si, codec->name, codecCtx_->sample_rate));
    return true;
}

double AudioPipeline::bufferedMs() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return 1000.0 * static_cast<double>(ringFrames_) / kAudioRate;
}

double AudioPipeline::queuedMs()
{
    std::lock_guard<std::mutex> lock(readerMutex_);
    return queuedMs_;
}

double AudioPipeline::headPtsMs() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (segments_.empty()) return -1.0;
    return segments_.front().startPtsMs;
}

double AudioPipeline::tailPtsMs() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (segments_.empty()) return -1.0;
    const Segment& t = segments_.back();
    return t.startPtsMs + static_cast<double>(t.frames) * t.stepMs;
}

uint64_t AudioPipeline::underruns() const { return underruns_.load(); }
uint64_t AudioPipeline::overruns() const { return overruns_.load(); } // must stay 0
uint64_t AudioPipeline::seekCount() const { return seekCount_.load(); }
double AudioPipeline::lastPrefillMs() const { return lastPrefillMs_.load(); }
double AudioPipeline::firstPtsAfterLastSeek() const { return firstPtsAfterSeek_.load(); }

size_t AudioPipeline::pull(float* dst, size_t maxFrames, double* firstPtsMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (firstPtsMs) *firstPtsMs = segments_.empty() ? -1.0 : segments_.front().startPtsMs;
    lastPullEnd_=-1;
    size_t copied = 0;
    while (copied < maxFrames && !segments_.empty()) {
        Segment& seg = segments_.front();
        const size_t n = std::min(maxFrames - copied, seg.frames);
        if (seg.silent) {
            std::fill_n(dst + copied * pcmFormat_.channels, n * pcmFormat_.channels, 0.0f);
        } else {
            // Copy n interleaved frames, retaining every source channel.
            for (size_t i = 0; i < n * pcmFormat_.channels; ++i) {
                dst[copied * pcmFormat_.channels + i] = ring_.front();
                ring_.pop_front();
            }
            ringFrames_ -= n;
        }
        copied += n;
        seg.frames -= n;
        seg.startPtsMs += static_cast<double>(n) * seg.stepMs;
        lastPullEnd_=seg.startPtsMs;
        if (seg.frames == 0) segments_.pop_front();
    }
    return copied;
}

void AudioPipeline::stopThread()
{
    stopFlag_ = true;
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
    stopReader();
}

int AudioPipeline::readPacket(AVPacket* packet)
{
    const auto begin=std::chrono::steady_clock::now();
    if(readStallMs_>0&&begin>=nextReadStall_){
        // Test-only slow storage: the first read schedules, later reads stall.
        if(nextReadStall_!=std::chrono::steady_clock::time_point{})std::this_thread::sleep_for(std::chrono::duration<double,std::milli>(readStallMs_));
        nextReadStall_=std::chrono::steady_clock::now()+std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double,std::milli>(readStallEveryMs_));
    }
    inputInterrupt_.arm();
    const int result=av_read_frame(fmt_,packet);
    inputInterrupt_.disarm();
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    for(double seen=maxReadMs_.load();ms>seen&&!maxReadMs_.compare_exchange_weak(seen,ms);){}
    if(result>=0&&packet->pts!=AV_NOPTS_VALUE){
        const int64_t startTicks = av_rescale_q(startTimeUs_, AVRational{1, 1000000}, streamTimeBase_);
        lastGoodReadMs_.store((packet->pts - startTicks)*av_q2d(streamTimeBase_)*1000.0);
    }
    // 返回 av_read_frame 的原始结果，而不是把它压成 bool：调用方必须能区分「流真的
    // 结束了」和「这一次没读到」。网络源的瞬时失败（超时、连接抖动）如果被当成 EOF，
    // 音频线程就会认为整条音轨播完了 —— 表现是画面继续、声音永久消失。
    // Return av_read_frame's own result instead of collapsing it to a bool: callers must
    // tell "the stream really ended" from "this read returned nothing". Treating a
    // transient network failure as EOF makes the audio thread believe the whole track is
    // over - the picture keeps going and the sound is gone for good.
    return result;
}

void AudioPipeline::readerLoop()
{
    AVPacket* scratch=av_packet_alloc();
    std::unique_lock lock(readerMutex_);
    while(scratch){
        readerCv_.wait(lock,[&]{return readerStop_||(!readerPaused_&&!readerEof_&&queuedMs_<kReadAheadMs&&
            queuedBytes_<kReadAheadBytes&&queuedPackets_.size()<kReadAheadPackets);});
        if(readerStop_)break;
        readerBusy_=true;
        lock.unlock();
        const int read=readPacket(scratch);
        lock.lock();
        readerBusy_=false;
        if(readerPaused_||readerStop_){
            // A seek or stop superseded this read position; the owner re-seeks.
            av_packet_unref(scratch);readerCv_.notify_all();continue;
        }
        if(read<0){
            // Inspect underlying AVIO error BEFORE treating AVERROR_EOF as normal end:
            // FFmpeg mov/mp4/matroska demuxers turn HTTP 403/401/410 on range reads into
            // AVERROR_EOF while preserving the real HTTP code in fmt_->pb->error.
            const int pbErr=(fmt_&&fmt_->pb)?fmt_->pb->error:0;
            const bool httpExpired=
                read==AVERROR_HTTP_FORBIDDEN||read==AVERROR_HTTP_UNAUTHORIZED||read==AVERROR_HTTP_OTHER_4XX||
                pbErr==AVERROR_HTTP_FORBIDDEN||pbErr==AVERROR_HTTP_UNAUTHORIZED||pbErr==AVERROR_HTTP_OTHER_4XX;
            if((networkTarget_||session_)&&httpExpired){
                log::warn("audio", std::format(
                    "audio read hit HTTP expiry code={} pbErr={} at {:.0f} ms; requesting URL refresh",
                    read, pbErr, lastGoodReadMs_.load()));
                authExpired_.store(true);
                readFailureRun_=0;
                readFailureSince_={};
                readerEof_=true;
                readRetrying_=false;
                readRetryingSince_={};
                continue;
            }
            // 只有真正的结束才算 EOF；网络瞬时失败留到下一轮重试，否则一次抖动就会让
            // 预读线程永久停摆。
            // Only a real end counts as EOF; a transient network failure is retried on the
            // next round, otherwise one hiccup stops the read-ahead thread for good.
            if(read==AVERROR_EOF){
                // 打印最后读到的位置：如果它远小于视频时长，说明音频流被提前截断
                // （CDN 只给了前面一段），而不是真的播完了。
                // Log the last position reached: if it is far short of the video duration
                // the audio stream was truncated early (the CDN served only part of it)
                // rather than genuinely ending.
                log::warn("audio", std::format(
                    "audio read hit EOF at {:.0f} ms (session duration {:.0f} ms)",
                    lastGoodReadMs_.load(),
                    fmt_&&fmt_->duration!=AV_NOPTS_VALUE?double(fmt_->duration)/1000.0:-1.0));
                readerEof_=true;
                continue;
            }
            if(networkTarget_||session_){
                // Sustained backoff recovery up to 30 s (matching DemuxSession) so temporary
                // CDN/Wi-Fi hiccups do not permanently kill a separate DASH audio track after
                // 200 ms, while respecting readerStop_ and seek (readerPaused_) immediately.
                const auto now=std::chrono::steady_clock::now();
                if(readFailureSince_==std::chrono::steady_clock::time_point{})readFailureSince_=now;
                ++readFailureRun_;
                static const int64_t kRetryBudgetMs=[]{
                    wchar_t v[32]{};
                    return GetEnvironmentVariableW(L"VEYRA_TEST_AUDIO_RETRY_BUDGET_MS",v,32)
                        ? std::max<int64_t>(200, _wtoi64(v)) : 30000ll;
                }();
                const auto elapsedMs=std::chrono::duration_cast<std::chrono::milliseconds>(now-readFailureSince_).count();
                if(elapsedMs>=kRetryBudgetMs){
                    readFailureRun_=0;
                    readFailureSince_={};
                    const double last=lastGoodReadMs_.load();
                    const double total=fmt_&&fmt_->duration!=AV_NOPTS_VALUE?double(fmt_->duration)/1000.0:-1.0;
                    log::warn("audio", std::format(
                        "audio unreadable for {} ms at {:.0f} ms of {:.0f} ms; closing the track",
                        elapsedMs, last, total));
                    readerEof_=true;
                    readRetrying_=false;
                    readRetryingSince_={};
                    continue;
                }
                if (++damagedAudioRuns_ <= 8 || damagedAudioRuns_ % 50 == 0)
                    log::warn("audio",std::format("read-ahead failed code={} (attempt {}, elapsed {} ms); retrying",
                                                  read, damagedAudioRuns_, elapsedMs));
                const int backoffMs = readFailureRun_ <= 2 ? 50
                                    : readFailureRun_ <= 6 ? 100
                                    : readFailureRun_ <= 14 ? 250 : 500;
                readerCv_.wait_for(lock, std::chrono::milliseconds(backoffMs),
                                   [&]{ return readerStop_ || readerPaused_; });
                continue;
            }
            readerEof_=true;continue;
        }
        readFailureRun_=0;
        readFailureSince_={};
        if(scratch->stream_index!=streamIndex_){av_packet_unref(scratch);continue;}
        AVPacket* queued=av_packet_alloc();
        if(!queued){av_packet_unref(scratch);readerEof_=true;continue;}
        av_packet_move_ref(queued,scratch);
        queuedMs_+=queued->duration>0?queued->duration*av_q2d(streamTimeBase_)*1000.0:0.0;
        queuedBytes_+=size_t(std::max(queued->size,0));
        queuedPackets_.push_back(queued);
    }
    lock.unlock();
    av_packet_free(&scratch);
}

void AudioPipeline::startReader()
{
    if(directReadForTest_||!fmt_||reader_.joinable())return;
    {std::lock_guard lock(readerMutex_);readerStop_=readerPaused_=readerBusy_=readerEof_=false;readFailureRun_=0;readFailureSince_={};}
    queueMode_=true;
    reader_=std::thread(&AudioPipeline::readerLoop,this);
}

void AudioPipeline::pauseReader()
{
    if(!reader_.joinable())return;
    queueMode_=false;
    std::unique_lock lock(readerMutex_);
    readerPaused_=true;readerCv_.notify_all();
    readerCv_.wait(lock,[&]{return !readerBusy_;});
    for(auto*& packet:queuedPackets_)av_packet_free(&packet);
    queuedPackets_.clear();queuedMs_=0;queuedBytes_=0;readerEof_=false;readFailureRun_=0;readFailureSince_={};
}

void AudioPipeline::resumeReader()
{
    if(!reader_.joinable())return;
    {std::lock_guard lock(readerMutex_);readerPaused_=readerEof_=false;}
    queueMode_=true;
    readerCv_.notify_all();
}

void AudioPipeline::stopReader()
{
    if(!session_)queueMode_=false;   // a session is always read through its queue
    if(!reader_.joinable())return;
    {std::lock_guard lock(readerMutex_);readerStop_=true;}
    readerCv_.notify_all();
    reader_.join();
    std::lock_guard lock(readerMutex_);
    for(auto*& packet:queuedPackets_)av_packet_free(&packet);
    queuedPackets_.clear();queuedMs_=0;queuedBytes_=0;
}

bool AudioPipeline::takeQueuedPacket(bool& eof,int waitMs)
{
    eof=false;
    if(session_){
        // The demux thread of the session is the reader; this only moves a packet over.
        media::DemuxSession::Meta meta;
        switch(session_->popAudio(packet_,meta,waitMs)){
        case media::DemuxSession::Pop::Packet:
            if(meta.discontinuity)sessionDiscontinuity_=true;
            return true;
        case media::DemuxSession::Pop::Eof:
        case media::DemuxSession::Pop::Failed:   // the video side reports a failed source
            eof=true;return false;
        default:return false;
        }
    }
    std::lock_guard lock(readerMutex_);
    if(queuedPackets_.empty()){eof=readerEof_;return false;}
    AVPacket* front=queuedPackets_.front();queuedPackets_.pop_front();
    queuedMs_=std::max(0.0,queuedMs_-(front->duration>0?front->duration*av_q2d(streamTimeBase_)*1000.0:0.0));
    queuedBytes_-=std::min(queuedBytes_,size_t(std::max(front->size,0)));
    av_packet_move_ref(packet_,front);av_packet_free(&front);
    readerCv_.notify_all();
    return true;
}

double AudioPipeline::requestSeek(double targetMs)
{
    if(videoSync_)holdForVideo();
    std::unique_lock<std::mutex> lock(mutex_);
    seekTargetMs_ = targetMs;
    seekInMemoryOnly_ = false;
    seekSucceeded_ = false;
    seekDone_ = false;
    seekRequested_ = true;
    wake_.notify_all();
    // The audio thread signals when the ring is prefilled past target.
    if (!seekDoneCv_.wait_for(lock, std::chrono::milliseconds(3000), [this] { return seekDone_; })) {
        // On a shared session the prefill waits for the network and finishes in the background.
        if (session_) veyra::log::info("audio", "seek prefill still waiting for network data; the audio thread finishes it in the background");
        else veyra::log::error("audio", "seek prefill timed out");
    }
    return seekDone_ ? firstPtsAfterSeek_.load() : std::numeric_limits<double>::quiet_NaN();
}

bool AudioPipeline::discardUntil(double targetMs)
{
    if (!std::isfinite(targetMs)) return false;
    if (!thread_.joinable()) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (segments_.empty()) return false;
        const double head = segments_.front().startPtsMs;
        const double tail = segments_.back().startPtsMs + double(segments_.back().frames) * segments_.back().stepMs;
        if (targetMs < head - 5.0 || targetMs > tail - 40.0) return false;
        trimRingBefore(targetMs);
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (segments_.empty()) return false;
        const double head = segments_.front().startPtsMs;
        const double tail = segments_.back().startPtsMs + double(segments_.back().frames) * segments_.back().stepMs;
        if (targetMs < head - 5.0 || targetMs > tail - 50.0) return false;
    }
    if (videoSync_) holdForVideo();
    std::unique_lock<std::mutex> lock(mutex_);
    seekTargetMs_ = targetMs;
    seekInMemoryOnly_ = true;
    seekSucceeded_ = false;
    seekDone_ = false;
    seekRequested_ = true;
    wake_.notify_all();
    seekDoneCv_.wait_for(lock, std::chrono::milliseconds(500), [this] { return seekDone_; });
    return seekDone_ && seekSucceeded_;
}

void AudioPipeline::pushDecoded(const AVFrame* frame)
{
    // Fail closed on an unannounced format change instead of reusing an old
    // channel stride/rate and reading the wrong planes. Seek clears swr_.
    const auto& layout=frame->ch_layout;
    const bool layoutMatches=layout.nb_channels==int(pcmFormat_.channels)&&
        ((layout.order==AV_CHANNEL_ORDER_NATIVE&&layout.u.mask==pcmFormat_.mask)||
         (layout.order==AV_CHANNEL_ORDER_UNSPEC&&layout.nb_channels<=2));
    if(!layoutMatches||frame->sample_rate<=0){
        log::error("audio-format","Decoded audio channel layout changed; reopen source required");
        stopFlag_=true;return;
    }
    if(swr_&&(frame->sample_rate!=swrInputRate_||frame->format!=swrInputFormat_)){
        // Sample rate / sample format changes (common at chapter or ad
        // boundaries) rebuild the resampler instead of going silent
        // (sweep 2026-09-22 C7). The output layout is unchanged.
        log::info("audio-format",std::format("decoded audio rate/format changed {}Hz/{} -> {}Hz/{}; rebuilding resampler",swrInputRate_,int(swrInputFormat_),frame->sample_rate,frame->format));
        swr_free(&swr_);swr_=nullptr;
    }
    // Convert to 48 kHz float in converted_, preserving the speaker layout.
    if (swr_ == nullptr) {
        AVChannelLayout outLayout{};av_channel_layout_from_mask(&outLayout,pcmFormat_.mask);
        AVChannelLayout inLayout = frame->ch_layout.order == AV_CHANNEL_ORDER_NATIVE
            ? frame->ch_layout : outLayout;
        swrInputRate_=frame->sample_rate;swrInputFormat_=frame->format;
        const int result = swr_alloc_set_opts2(&swr_,
            &outLayout, AV_SAMPLE_FMT_FLT, kAudioRate,
            &inLayout, static_cast<AVSampleFormat>(frame->format), frame->sample_rate,
            0, nullptr);
        if (result < 0 || swr_ == nullptr || swr_init(swr_) < 0) {
            log::error("audio", "resampler initialization failed");
            return;
        }
    }
    // Output begins at this input PTS minus the samples retained by swr.
    // Tagging it with the input block end shifts audio by one whole block.
    const auto timestamp = frame->best_effort_timestamp != AV_NOPTS_VALUE
        ? frame->best_effort_timestamp : frame->pts;
    if (timestamp != AV_NOPTS_VALUE) {
        const int64_t startTicks = av_rescale_q(startTimeUs_, AVRational{1, 1000000}, streamTimeBase_);
        const double ptsMs = (timestamp - startTicks) * av_q2d(streamTimeBase_) * 1000.0;
        nextPtsMs_ = ptsMs - 1000.0 * swr_get_delay(swr_, frame->sample_rate) / frame->sample_rate;
    }
    const auto capacity = swr_get_out_samples(swr_, frame->nb_samples);
    if (capacity <= 0 || capacity > static_cast<int>(kMaxRingFrames)) {
        log::error("audio", "decoded audio block exceeds bounded conversion capacity");
        return;
    }
    converted_.resize(static_cast<size_t>(capacity) * pcmFormat_.channels);
    uint8_t* planes[1] = { reinterpret_cast<uint8_t*>(converted_.data()) };
    const int outSamples = swr_convert(swr_, planes,
        static_cast<int>(converted_.size() / pcmFormat_.channels),
        const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
    if (outSamples < 0) { log::error("audio", std::format("swr_convert failed code={}", outSamples)); return; }
    pushConverted(outSamples);
}

void AudioPipeline::holdForVideo()
{
    if(!videoHold_.exchange(true))log::info("audio-continuity",std::format("event=hold coverageMs={:.3f}",std::isfinite(videoLimitMs_.load())?videoLimitMs_.load():-1.0));
    videoSync_=true;wake_.notify_all();
}

void AudioPipeline::videoReady(double ptsMs)
{
    // Initial/reset prefill must wait for an actual Present, not GPU readiness.
    if(videoSync_&&!videoHold_&&std::isfinite(ptsMs))
        videoLimitMs_=std::max(videoLimitMs_.load(),ptsMs+2.0);
    wake_.notify_all();
}

void AudioPipeline::videoPresented(double nextPtsMs)
{
    if(!videoSync_||!std::isfinite(nextPtsMs))return;
    const bool released=videoHold_.exchange(false);
    videoLimitMs_=nextPtsMs;
    if(released)log::info("audio-continuity",std::format("event=release coverageMs={:.3f}",nextPtsMs));
    wake_.notify_all();
}

bool AudioPipeline::setPlaybackRate(double rate)
{
    if(!engine::validPlaybackRate(rate))return false;
    requestedRate_=rate;return true;
}

std::optional<double> AudioPipeline::lastPullEndPtsMs()const
{
    const double end=lastPullEnd_.load();
    return activeRate_.load()!=1.0&&end>=0?std::optional<double>(end):std::nullopt;
}

void AudioPipeline::resetTempo()
{
    activeRate_=requestedRate_.load();tempo_.reset();tempoAnchored_=tempoFlushed_=false;lastPullEnd_=-1;
    if(activeRate_!=1.0){
        tempo_=std::make_unique<soundtouch::SoundTouch>();
        tempo_->setSampleRate(kAudioRate);tempo_->setChannels(pcmFormat_.channels);
        tempo_->setTempo(activeRate_.load());
        tempoBuffer_.resize(4096*pcmFormat_.channels);
    }
}

void AudioPipeline::pushPcm(const float* samples,size_t frames,double pts,double step)
{
    if(!frames)return;
    std::lock_guard lock(mutex_);
    if(ringFrames_+frames>kMaxRingFrames){
        ++overruns_;log::error("audio","ring overflow despite watermarks (bug)");return;
    }
    ring_.insert(ring_.end(),samples,samples+frames*pcmFormat_.channels);ringFrames_+=frames;
    if(!segments_.empty()){
        auto& last=segments_.back();
        if(!last.silent&&std::abs(last.stepMs-step)<1e-9&&std::abs(last.startPtsMs+last.frames*last.stepMs-pts)<1.0){last.frames+=frames;return;}
    }
    segments_.push_back({pts,frames,step});
}

void AudioPipeline::drainTempo(bool finish)
{
    if(!tempo_||!tempoAnchored_)return;
    if(finish&&!tempoFlushed_){tempo_->flush();tempoFlushed_=true;}
    for(unsigned count;(count=tempo_->receiveSamples(tempoBuffer_.data(),4096))!=0;){
        const double end=std::min(tempoInputEndMs_,tempoPtsMs_+count*1000.0*activeRate_.load()/kAudioRate);
        if(end>tempoPtsMs_)pushPcm(tempoBuffer_.data(),count,tempoPtsMs_,(end-tempoPtsMs_)/count);
        tempoPtsMs_=end;
    }
}

void AudioPipeline::pushConverted(int frames)
{
    if(frames<=0)return;
    size_t skip=0;
    if(discardUntilPtsMs_>=0&&nextPtsMs_<discardUntilPtsMs_)
        skip=std::min(size_t(frames),size_t(std::ceil((discardUntilPtsMs_-nextPtsMs_)*kAudioRate/1000.0-1e-7)));
    nextPtsMs_+=1000.0*skip/kAudioRate;
    const size_t count=size_t(frames)-skip;
    if(!count)return;
    const double start=nextPtsMs_;nextPtsMs_+=1000.0*count/kAudioRate;
    const float* samples=converted_.data()+skip*pcmFormat_.channels;
    if(!tempo_){pushPcm(samples,count,start,1000.0/kAudioRate);return;}
    if(tempoAnchored_&&std::abs(start-tempoInputEndMs_)>1.0){
        drainTempo(true);tempo_->clear();tempoAnchored_=tempoFlushed_=false;
    }
    if(!tempoAnchored_){tempoPtsMs_=start;tempoAnchored_=true;}
    tempoInputEndMs_=nextPtsMs_;
    tempo_->putSamples(samples,static_cast<unsigned>(count));drainTempo();
}

void AudioPipeline::decodeBlock()
{
    AVFrame* frame = av_frame_alloc();
    if (!frame) return;
    // Seeking a program stream by video timestamp can land inside an AC-3
    // frame. Only the first packet of that seek may be a truncated prefix.
    bool firstAfterSeek = discardUntilPtsMs_ >= 0 && fmt_ && !networkTarget_ &&
        fmt_->iformat == av_find_input_format("mpeg") && codecCtx_->codec_id == AV_CODEC_ID_AC3;
    // Always receive pending frames before sending another packet. EAGAIN
    // leaves the packet owned here until the decoder actually accepts it.
    while (bufferedMs() < kAudioHighWatermarkMs && !stopFlag_ && !seekRequested_ && !decodedEof_) {
        const int received = avcodec_receive_frame(codecCtx_, frame);
        if (received == 0) {
            pushDecoded(frame);
            av_frame_unref(frame);
            continue;
        }
        if (received == AVERROR_EOF) {
            if (swr_) {
                uint8_t* planes[] = {reinterpret_cast<uint8_t*>(converted_.data())};
                const int count = swr_convert(swr_, planes, static_cast<int>(converted_.size() / pcmFormat_.channels), nullptr, 0);
                if (count > 0) { pushConverted(count); continue; }
                if (count < 0) log::error("audio", std::format("resampler drain failed code={}", count));
            }
            drainTempo(true);
            decodedEof_ = true;
            break;
        }
        if (received != AVERROR(EAGAIN)) {
            // A shared network session delivers packets from a link that loses data: one damaged
            // audio packet is skipped, not the end of the sound (local files stay strict).
            // 单独打开的网络音轨（B 站 DASH）同样是会丢数据的链路，必须一并容错 ——
            // 之前只看 session_，于是 DASH 音频的一个坏包直接走到下面 decodedEof_=true，
            // 声音永久消失，只有 seek 才能恢复。
            // A separately opened network audio track (Bilibili DASH) is just as lossy and
            // has to be tolerated too - checking session_ alone sent one bad DASH packet
            // down to decodedEof_=true below, silencing playback until a seek.
            if ((session_ || networkTarget_) && received == AVERROR_INVALIDDATA && ++damagedAudioRuns_ <= 8) {
                noteDamagedAudio(received);
                continue;
            }
            log::error("audio", std::format("decode receive failed code={}", received));
            decodedEof_ = true;
            break;
        }
        if (demuxEof_) {
            if (drainSent_) { log::error("audio", "decoder requested input after drain"); decodedEof_ = true; break; }
            const int sent = avcodec_send_packet(codecCtx_, nullptr);
            if (sent < 0 && sent != AVERROR_EOF) { log::error("audio", std::format("decoder drain failed code={}", sent)); break; }
            drainSent_ = true;
            continue;
        }
        if (!havePacket_) {
            if (queueMode_) {
                bool eof = false;
                // Open / seek prefill waits for the session's packets (the endpoint is stopped, the
                // network may be slow); steady playback never waits - the endpoint has to be fed.
                if (!takeQueuedPacket(eof, prefillWait_ ? 50 : 0)) {
                    if (eof) { demuxEof_ = true; continue; }
                    if (prefillWait_ && !stopFlag_ && !seekRequested_ && std::chrono::steady_clock::now() < prefillDeadline_) continue;
                    break; // nothing read ahead yet: go back to pumping the endpoint
                }
            } else {
                const int read = readPacket(packet_);
                if (read < 0) {
                    if (read == AVERROR_EOF) {
                        demuxEof_ = true;
                        readRetrying_ = false;
                        continue;
                    }
                    // 网络源的瞬时读失败（超时、连接抖动）不是「这条音轨播完了」。
                    // 以前这里一律 demuxEof_ = true —— 后面必然 drain → decodedEof_，
                    // 声音从此永久消失，只有 seek 能救回来。现在记一条日志、回泵端点，
                    // 下一轮接着读。
                    // A transient read failure on a network source is not "this track is
                    // over". This used to set demuxEof_ unconditionally, which drains the
                    // decoder and sets decodedEof_ - the sound was gone until a seek. Now it
                    // logs once and returns to pumping the endpoint so the next round
                    // retries.
                    if (networkTarget_ || session_) {
                        const auto nowBurst = std::chrono::steady_clock::now();
                        if (readRetryingSince_ == std::chrono::steady_clock::time_point{}) {
                            readRetryingSince_ = nowBurst;
                            readRetrying_ = true;
                        } else if (nowBurst - readRetryingSince_ >
                                   std::chrono::seconds(10)) {
                            // 十秒还没读到：别再冻住画面了，网络可能真断了。音频继续
                            // 重试，恢复后由落后校正追上。
                            // Ten seconds without a packet: stop freezing the picture, the
                            // link may really be gone. The audio keeps retrying and the drift
                            // correction catches it up when it recovers.
                            if (readRetrying_) {
                                readRetrying_ = false;
                                log::warn("audio", "audio read failing for 10 s; letting the picture continue");
                            }
                        }
                        if (++damagedAudioRuns_ <= 8 || damagedAudioRuns_ % 200 == 0)
                            log::warn("audio", std::format(
                                "read failed code={} (attempt {}); holding the picture", read, damagedAudioRuns_));
                        break;
                    }
                    demuxEof_ = true;
                    continue;
                }
            }
            havePacket_ = true;
            // 读到数据了：网络重试结束，引擎可以继续推进画面。
            // Packets are flowing again: the engine may resume the picture.
            readRetrying_ = false;
            readRetryingSince_ = {};
            if (packet_->stream_index != streamIndex_) {
                av_packet_unref(packet_);
                havePacket_ = false;
                continue;
            }
            if (sessionDiscontinuity_) {
                // First packet of a new live connection: the old decoder state is meaningless.
                sessionDiscontinuity_ = false;
                bitrate_.reset(startTimeUs_);
                avcodec_flush_buffers(codecCtx_);
                if (swr_) swr_free(&swr_);
                log::info("audio", "network source reconnected: audio decoder reset");
            }
        }
        const int sent = avcodec_send_packet(codecCtx_, packet_);
        if (firstAfterSeek && sent == AVERROR_INVALIDDATA) {
            firstAfterSeek = false;
            log::warn("audio", std::format("skipped incomplete AC-3 packet after MPEG-PS seek bytes={} code={}", packet_->size, sent));
            av_packet_unref(packet_);
            havePacket_ = false;
            continue;
        }
        if (sent == 0) {
            firstAfterSeek = false;
            const auto ts = packet_->pts != AV_NOPTS_VALUE ? packet_->pts : packet_->dts;
            if (ts != AV_NOPTS_VALUE)
                bitrate_.add(av_rescale_q(ts, streamTimeBase_, {1, 1000000}), packet_->size);
            av_packet_unref(packet_);
            havePacket_ = false;
            damagedAudioRuns_ = 0;
        } else if (sent != AVERROR(EAGAIN)) {
            if ((session_ || networkTarget_) && sent == AVERROR_INVALIDDATA) {
                // Damaged network data (a live source re-joined mid-frame, lost packets): skip this packet.
                // 单独打开的网络音轨（B 站 DASH）也走这里：跳过坏包，不要结束整条音轨。
                // A separately opened network track (Bilibili DASH) lands here too: skip the
                // bad packet instead of ending the whole track.
                noteDamagedAudio(sent);
                av_packet_unref(packet_);
                havePacket_ = false;
                continue;
            }
            log::error("audio", std::format("decode send failed code={}", sent));
            decodedEof_ = true;
            break;
        }
    }
    av_frame_free(&frame);
}

void AudioPipeline::closeAll()
{
    if (swr_ != nullptr) swr_free(&swr_);
    if (packet_ != nullptr) av_packet_free(&packet_);
    if (codecCtx_ != nullptr) avcodec_free_context(&codecCtx_);
    if (fmt_ != nullptr) avformat_close_input(&fmt_);
    session_.reset();
    networkTarget_ = false;
}

// Drops PCM before targetMs from the front of the ring (mutex_ held).
void AudioPipeline::trimRingBefore(double targetMs)
{
    while (!segments_.empty()) {
        Segment& seg = segments_.front();
        if (seg.startPtsMs >= targetMs || seg.stepMs <= 0) break;
        const size_t drop = std::min(seg.frames, static_cast<size_t>(std::ceil((targetMs - seg.startPtsMs) / seg.stepMs - 1e-7)));
        if (drop == 0) break;
        if (!seg.silent) {
            ring_.erase(ring_.begin(), ring_.begin() + static_cast<std::ptrdiff_t>(drop * pcmFormat_.channels));
            ringFrames_ -= drop;
        }
        seg.frames -= drop;
        seg.startPtsMs += static_cast<double>(drop) * seg.stepMs;
        if (seg.frames == 0) segments_.pop_front();
        else break;
    }
}

// A track can end before the picture. The endpoint clock then needs silence with a position of
// its own: at any speed other than 1x, padding has none and the picture would stop there.
void AudioPipeline::addSilenceAfterEnd(double emptyMs)
{
    if (!decodedEof_ || (!segments_.empty() && segments_.back().silent)) return;
    const double fromMs = segments_.empty() ? emptyMs
        : segments_.back().startPtsMs + static_cast<double>(segments_.back().frames) * segments_.back().stepMs;
    constexpr size_t kOpenEndedFrames = size_t(kAudioRate) * 3600 * 24 * 7;
    segments_.push_back({fromMs, kOpenEndedFrames, 1000.0 * activeRate_.load() / kAudioRate, true});
    log::info("audio", std::format("no audio from {:.3f} ms on; the clock runs on silence", fromMs));
}

// The endpoint clock is the media clock and starts at the first sample it is given. A track
// that starts later than the requested position would start the clock there and expire every
// picture before it; a track without a sample would never start it.
void AudioPipeline::addSilenceFrom(double targetMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    addSilenceAfterEnd(targetMs);
    if (segments_.empty()) return;   // more may still come
    const double firstMs = segments_.front().startPtsMs, gapMs = firstMs - targetMs;
    if (gapMs <= 1.0) return;
    const double rateStepMs = 1000.0 * activeRate_.load() / kAudioRate;
    const auto frames = std::max<size_t>(1, static_cast<size_t>(std::llround(gapMs / rateStepMs)));
    segments_.push_front({targetMs, frames, gapMs / static_cast<double>(frames), true});
    log::info("audio", std::format("audio starts at {:.3f} ms; silence from {:.3f} ms", firstMs, targetMs));
}

// Shared session: the demuxer is not ours to move. After an engine seek the session was
// already repositioned (new generation), so everything decoded so far is stale; otherwise
// (alignment to the first picture, endpoint recovery) only the PCM before `target` is dropped.
bool AudioPipeline::rewindSession(double target)
{
    const uint32_t generation = session_->generation();
    std::lock_guard lock(mutex_);
    if (generation != sessionGeneration_) {
        sessionGeneration_ = generation;
        bitrate_.reset(startTimeUs_, int64_t(target * 1000));
        ring_.clear();ringFrames_=0;segments_.clear();
        if(havePacket_){av_packet_unref(packet_);havePacket_=false;}
        avcodec_flush_buffers(codecCtx_);
        if(swr_)swr_free(&swr_);
        resetTempo();
        sessionDiscontinuity_ = false;
        demuxEof_=drainSent_=false;decodedEof_=false;
        nextPtsMs_=target;discardUntilPtsMs_=target;
    } else {
        trimRingBefore(target);
        discardUntilPtsMs_ = target;
        // The ring may now end before the target: decoding continues and discards up to it.
    }
    return true;
}

bool AudioRenderer::copyPcm(BYTE* destination,const float* input,size_t frames,bool boosted){
    if(!channelMix_){
        std::memcpy(destination,input,frames*outputFormat_.channels*sizeof(float));
        if(boosted)limitPcmPeaks(reinterpret_cast<float*>(destination),frames,outputFormat_.channels);
        return true;
    }
    mixed_.resize(frames*outputFormat_.channels);
    uint8_t* out[]={reinterpret_cast<uint8_t*>(mixed_.data())};const uint8_t* in[]={reinterpret_cast<const uint8_t*>(input)};
    const int converted=swr_convert(channelMix_,out,int(frames),in,int(frames));
    if(converted!=int(frames))return checked(E_FAIL,"Channel mapping unexpectedly changed frame count");
    // Limit after mapping: clipping individual input channels before a downmix
    // would distort signals which fit the final endpoint's range.
    if(boosted)limitPcmPeaks(mixed_.data(),frames,outputFormat_.channels);
    std::memcpy(destination,mixed_.data(),frames*outputFormat_.channels*sizeof(float));return true;
}

namespace {
std::mutex gEndpointMutex;
std::wstring gPreferredEndpoint;
std::wstring gBitstreamEndpoint;
bool gForceStereo = false;
ActiveRenderEndpoint gActiveEndpoint;
std::atomic<uint64_t> gEndpointGeneration{1};
std::wstring endpointName(IMMDevice* device){
    std::wstring name;IPropertyStore* store=nullptr;
    if(device&&SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store))){
        PROPVARIANT value;PropVariantInit(&value);
        if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)name=value.pwszVal;
        PropVariantClear(&value);store->Release();
    }
    return name;
}
std::wstring endpointId(IMMDevice* device){
    std::wstring id;LPWSTR raw=nullptr;
    if(device&&SUCCEEDED(device->GetId(&raw))&&raw){id=raw;CoTaskMemFree(raw);}
    return id;
}
std::string narrowName(const std::wstring& w){
    if(w.empty())return {};
    const int n=WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);
    std::string out(size_t(std::max(n,0)),'\0');
    if(n>0)WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),out.data(),n,nullptr,nullptr);
    return out;
}
}
std::vector<RenderEndpoint> enumerateRenderEndpoints(){
    std::vector<RenderEndpoint> out;
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enumerator=nullptr;
    if(SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,__uuidof(IMMDeviceEnumerator),reinterpret_cast<void**>(&enumerator)))){
        std::wstring defaultId;IMMDevice* fallback=nullptr;
        if(SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender,eConsole,&fallback))){defaultId=endpointId(fallback);fallback->Release();}
        IMMDeviceCollection* devices=nullptr;
        if(SUCCEEDED(enumerator->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&devices))){
            UINT count=0;devices->GetCount(&count);
            for(UINT i=0;i<count;++i){
                IMMDevice* device=nullptr;
                if(FAILED(devices->Item(i,&device)))continue;
                RenderEndpoint e;e.id=endpointId(device);e.name=endpointName(device);e.isDefault=e.id==defaultId;
                device->Release();
                if(!e.id.empty())out.push_back(std::move(e));
            }
            devices->Release();
        }
        enumerator->Release();
    }
    if(SUCCEEDED(com))CoUninitialize();
    return out;
}
void setPreferredRenderEndpoint(std::wstring id){
    std::lock_guard lock(gEndpointMutex);
    if(gPreferredEndpoint==id)return;
    gPreferredEndpoint=std::move(id);
    gEndpointGeneration.fetch_add(1);
    log::info("audio-endpoint",std::format("preferred endpoint set id={}",gPreferredEndpoint.empty()?std::string("<system default>"):narrowName(gPreferredEndpoint)));
}
std::wstring preferredRenderEndpoint(){std::lock_guard lock(gEndpointMutex);return gPreferredEndpoint;}
void setForceStereoDownmix(bool enabled){
    std::lock_guard lock(gEndpointMutex);
    if(gForceStereo==enabled)return;
    gForceStereo=enabled;gEndpointGeneration.fetch_add(1);
    log::info("audio-endpoint",std::format("force stereo downmix={}",enabled));
}
bool forceStereoDownmix(){std::lock_guard lock(gEndpointMutex);return gForceStereo;}
ActiveRenderEndpoint activeRenderEndpoint(){std::lock_guard lock(gEndpointMutex);return gActiveEndpoint;}
uint64_t renderEndpointGeneration(){return gEndpointGeneration.load();}
void setBitstreamRenderEndpoint(const std::wstring& id){
    std::lock_guard lock(gEndpointMutex);
    if(gBitstreamEndpoint==id)return;
    gBitstreamEndpoint=id;
    ++gEndpointGeneration;
}
bool bitstreamRenderEndpointReserved(){
    std::lock_guard lock(gEndpointMutex);
    return !gBitstreamEndpoint.empty();
}

struct AudioRenderer::EndpointNotifier : IMMNotificationClient {
    // Self-contained lifetime guard: COM callbacks run on MMDevApi worker threads
    // and can outlive AudioRenderer or race with shutdown()/start(). Immutable
    // endpoint snapshots avoid reading AudioRenderer's std::wstring members across
    // threads, and mutex protects only the owner pointer check + atomic store so
    // it is never held across COM calls or logging.
    struct State {
        std::mutex mutex;
        AudioRenderer* owner = nullptr;
        std::wstring deviceId;
        std::wstring preferredId;
        bool followsDefault = true;
        bool onFallback = false;
    };

    std::shared_ptr<State> state;
    std::atomic<unsigned long> refs{1};

    explicit EndpointNotifier(std::shared_ptr<State> shared) : state(std::move(shared)) {}

    void detach() noexcept {
        if (!state) return;
        std::lock_guard lock(state->mutex);
        state->owner = nullptr;
    }

    static bool sameEndpointId(const std::wstring& stored, LPCWSTR incoming) noexcept {
        if (!incoming || stored.empty()) return false;
        return CompareStringOrdinal(stored.c_str(), -1, incoming, -1, TRUE) == CSTR_EQUAL;
    }

    void invalidate(const char* why) noexcept {
        if (!state) return;
        bool notified = false;
        {
            std::lock_guard lock(state->mutex);
            if (state->owner) {
                state->owner->lastError_.store(AUDCLNT_E_DEVICE_INVALIDATED);
                notified = true;
            }
        }
        if (notified) {
            try {
                log::info("audio", std::format("{}; scheduling endpoint rebuild", why));
            } catch (...) {}
        }
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(++refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = ULONG(--refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** pp) override {
        if (!pp) return E_POINTER;
        if (id == __uuidof(IUnknown) || id == __uuidof(IMMNotificationClient)) {
            *pp = this;
            AddRef();
            return S_OK;
        }
        *pp = nullptr;
        return E_NOINTERFACE;
    }
    // The chosen device going away drops to the default; its return switches back.
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR id, DWORD deviceState) override {
        if (!id || !state) return S_OK;
        if (!state->followsDefault && sameEndpointId(state->deviceId, id) && deviceState != DEVICE_STATE_ACTIVE)
            invalidate("chosen render endpoint left the active state");
        else if (state->onFallback && sameEndpointId(state->preferredId, id) && deviceState == DEVICE_STATE_ACTIVE)
            invalidate("chosen render endpoint is back");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR id) override {
        if (id && state && state->onFallback && sameEndpointId(state->preferredId, id))
            invalidate("chosen render endpoint was added");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR id) override {
        if (id && state && !state->followsDefault && sameEndpointId(state->deviceId, id))
            invalidate("chosen render endpoint was removed");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole && state && state->followsDefault) {
            // Same code the write path reports when the device disappears; the
            // pipeline thread treats it as a recoverable endpoint loss.
            invalidate("default render endpoint changed");
        }
        return S_OK;
    }
};
void AudioRenderer::registerEndpointNotification(){
    if(!enum_||notifier_)return;
    auto shared=std::make_shared<EndpointNotifier::State>();
    shared->owner=this;
    shared->deviceId=deviceId_;
    shared->preferredId=preferredId_;
    shared->followsDefault=followsDefault_.load();
    shared->onFallback=onFallback_.load();
    notifier_=new EndpointNotifier(std::move(shared));
    const HRESULT hr=enum_->RegisterEndpointNotificationCallback(notifier_);
    if(FAILED(hr)){
        log::warn("audio",std::format("RegisterEndpointNotificationCallback hr=0x{:08X}; device changes recover on the next write error",unsigned(hr)));
        notifier_->detach();
        notifier_->Release();
        notifier_=nullptr;
    }
}
void AudioRenderer::unregisterEndpointNotification(){
    if(!notifier_)return;
    // Detach before unregistering so any in-flight MMDevApi callback stops
    // touching AudioRenderer immediately without holding state->mutex across COM.
    notifier_->detach();
    if(enum_)enum_->UnregisterEndpointNotificationCallback(notifier_);
    notifier_->Release();
    notifier_=nullptr;
}
void AudioRenderer::recordPcm(const float* samples,size_t frames,const AudioFormat& format,int64_t estimatedUs,bool withoutOutput)
{
    if(auto tap=recordingAudioSink()){
        const auto earliest=withoutOutput||lastTapWithoutOutput_!=withoutOutput?lastTapEndUs_:lastTapUs_;
        const auto stamp=std::max(estimatedUs,earliest);
        tap->renderedPcm(samples,frames,format,stamp,this);
        lastTapUs_=stamp;
        lastTapEndUs_=stamp+int64_t(frames)*1000000/kAudioRate;
        lastTapWithoutOutput_=withoutOutput;
    }
}

bool AudioRenderer::start(AudioFormat input,double requestedBufferMs,std::wstring_view excludedEndpoint)
{
    std::lock_guard endpointLock(endpointMutex_);
    if(client_||enum_)return checked(E_UNEXPECTED,"Endpoint already initialized");
    lastError_=S_OK;bufferedMs_=0;smoothedGain_=0;fadeInRemaining_=0;underruns_=0;underrunFrames_=0;silenceFrames_=0;
    liveGap_.reset();
    emptyPulls_=0;recoveryFades_=0;
    clockStalledGaps_=0;
    if(!input.valid())return checked(E_INVALIDARG,"Invalid input channel layout");
    inputFormat_=input;lastRaw_.assign(input.channels,0);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    comInited_ = SUCCEEDED(hr);
    if(FAILED(hr)&&hr!=RPC_E_CHANGED_MODE)return checked(hr,"Initialize COM");
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enum_));
    if (!checked(hr,"Create MMDeviceEnumerator")) return false;
    // Read the choice and its generation together, so a change made while this
    // endpoint opens is seen as stale on the next check and rebuilds again.
    bool stereo=false;
    std::wstring bitstreamEndpoint;
    {std::lock_guard lock(gEndpointMutex);preferredId_=gPreferredEndpoint;bitstreamEndpoint=gBitstreamEndpoint;stereo=gForceStereo;endpointGeneration_.store(gEndpointGeneration.load());}
    followsDefault_=true;onFallback_=false;
    if(!preferredId_.empty()){
        IMMDevice* chosen=nullptr;DWORD state=0;
        if(SUCCEEDED(enum_->GetDevice(preferredId_.c_str(),&chosen))&&SUCCEEDED(chosen->GetState(&state))&&state==DEVICE_STATE_ACTIVE){
            device_=chosen;followsDefault_=false;
        }else{
            if(chosen)chosen->Release();
            onFallback_=true;
            log::warn("audio-endpoint","chosen render endpoint unavailable; using the system default until it returns");
        }
    }
    if(!device_){
        hr = enum_->GetDefaultAudioEndpoint(eRender, eConsole, &device_);
        if (!checked(hr,"GetDefaultAudioEndpoint")) return false;
    }
    deviceId_=endpointId(device_);
    if(!bitstreamEndpoint.empty()&&deviceId_==bitstreamEndpoint){
        lastError_=kRenderReservedForBitstream;
        return false;
    }
    // A dedicated loopback session must never feed its own source, including
    // when a saved speaker is missing and Windows falls back to the default.
    if(!excludedEndpoint.empty()&&(deviceId_.empty()||
        CompareStringOrdinal(deviceId_.data(),int(deviceId_.size()),excludedEndpoint.data(),int(excludedEndpoint.size()),TRUE)==CSTR_EQUAL))
        return checked(HRESULT_FROM_WIN32(ERROR_CIRCULAR_DEPENDENCY),"Choose a real output for virtual speaker audio");
    const std::wstring deviceName=endpointName(device_);
    registerEndpointNotification();
    hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
        reinterpret_cast<void**>(&client_));
    if (!checked(hr,"Activate AudioClient")) return false;
    WAVEFORMATEX* deviceMix=nullptr;
    if(!checked(client_->GetMixFormat(&deviceMix),"GetMixFormat"))return false;
    WavePcmFormat deviceFormat;const bool known=parseWavePcm(deviceMix,sizeof(WAVEFORMATEX)+deviceMix->cbSize,deviceFormat);
    outputFormat_=input;
    if(!known||(deviceFormat.layout.mask&input.mask)!=input.mask)
        outputFormat_=known?deviceFormat.layout:AudioFormat{};
    // Forced stereo: the engine's own swr downmix, then Windows maps stereo onto
    // the device (AUTOCONVERTPCM), exactly as for any stereo source.
    if(stereo&&input.channels>2)outputFormat_=AudioFormat{};
    CoTaskMemFree(deviceMix);
    {
        std::lock_guard lock(gEndpointMutex);
        gActiveEndpoint={deviceId_,deviceName,onFallback_.load(),outputFormat_.channels,outputFormat_.channels<input.channels,true};
    }
    log::info("audio-endpoint",std::format("opened name={} chosen={} fallback={} forceStereo={}",
        narrowName(deviceName),!followsDefault_.load(),onFallback_.load(),stereo));
    auto mix=floatWave(outputFormat_);
    if(outputFormat_!=inputFormat_){
        AVChannelLayout from{},to{};av_channel_layout_from_mask(&from,inputFormat_.mask);av_channel_layout_from_mask(&to,outputFormat_.mask);
        const int result=swr_alloc_set_opts2(&channelMix_,&to,AV_SAMPLE_FMT_FLT,kAudioRate,&from,AV_SAMPLE_FMT_FLT,kAudioRate,0,nullptr);
        av_channel_layout_uninit(&from);av_channel_layout_uninit(&to);
        if(result<0||!channelMix_||swr_init(channelMix_)<0)return checked(E_FAIL,"Configure endpoint channel mapping");
    }
    log::info("audio-format",std::format("input={} mask=0x{:X} output={} mask=0x{:X} downmix={} deviceLayoutKnown={}",input.channels,input.mask,outputFormat_.channels,outputFormat_.mask,outputFormat_.channels<input.channels,known));
    sampleRate_ = kAudioRate;
    requestedBufferMs=std::clamp(requestedBufferMs,5.0,50.0);
    const REFERENCE_TIME requestedBufferHns=static_cast<REFERENCE_TIME>(std::llround(requestedBufferMs*10000.0));
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        requestedBufferHns, 0, &mix.Format, nullptr);
    const bool initOk = checked(hr,"Initialize AudioClient");
    if (!initOk) return false;
    if (!checked(client_->GetBufferSize(&bufferFrames_),"GetBufferSize")) return false;
    REFERENCE_TIME devicePeriod=0;
    if(!checked(client_->GetDevicePeriod(&devicePeriod,nullptr),"GetDevicePeriod"))return false;
    devicePeriodMs_=std::max(.1,double(devicePeriod)/10000.0);
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if(event_==nullptr)return checked(HRESULT_FROM_WIN32(GetLastError()),"CreateEvent");
    if(!checked(client_->SetEventHandle(event_),"SetEventHandle"))return false;
    if (!checked(client_->GetService(__uuidof(IAudioRenderClient),
            reinterpret_cast<void**>(&render_)),"Get RenderClient")) return false;
    if (!checked(client_->GetService(__uuidof(IAudioClock),
            reinterpret_cast<void**>(&clock_)),"Get AudioClock")) return false;
    UINT64 freq = 0;
    if(!checked(clock_->GetFrequency(&freq),"GetFrequency"))return false;
    if(!freq)return checked(E_UNEXPECTED,"Zero audio clock frequency");
    clockFrequency_=freq;
    running_ = true;
    veyra::log::info("audio", std::format("renderer opened {}Hz event-mode requestedBufferMs={:.1f} actualBufferMs={:.3f} buffer={} frames (not started; prefill first)",
        sampleRate_,requestedBufferMs,1000.0*bufferFrames_/sampleRate_,bufferFrames_));
    return true;
}

bool AudioRenderer::startAnchored(AudioPcmSource& pipeline, bool paused)
{
    std::lock_guard endpointLock(endpointMutex_);
    double firstBufferPtsMs = -1;
    if (!pumpOnce(pipeline, &firstBufferPtsMs) || framesWritten_ == 0) return false;
    UINT64 pos = 0, qpc = 0;
    if (!checked(clock_->GetPosition(&pos, &qpc),"Anchor GetPosition") || !clockFrequency_) return false;
    anchorPos_ = pos;
    anchorPtsMs_.store(firstBufferPtsMs);
    if (!paused && !checked(client_->Start(),"Start")) return false;
    pausedEndpoint_=paused;
    started_ = true;
    veyra::log::info("audio", std::format("renderer ANCHORED ptsMs={:.1f} devicePos={} freq={} paused={}",
        firstBufferPtsMs, pos, clockFrequency_,paused));
    return true;
}

bool AudioRenderer::waitForEvent()
{
    if(!running_)return false;
    if(started_){const auto wait=WaitForSingleObject(event_,50);if(wait==WAIT_FAILED)return checked(HRESULT_FROM_WIN32(GetLastError()),"Wait audio event");}
    return true;
}

bool AudioRenderer::pumpOnce(AudioPcmSource& pipeline, double* firstWrittenPtsMs, bool wait)
{
    if (!running_) return false;
    if(wait&&!waitForEvent())return false;
    UINT32 padding = 0;
    if (!checked(client_->GetCurrentPadding(&padding),"GetCurrentPadding")) return false;
    if(padding>bufferFrames_)return checked(E_UNEXPECTED,"Invalid endpoint padding");
    bufferedMs_=1000.0*padding/sampleRate_;
    const UINT32 avail = bufferFrames_ - padding;
    if (avail == 0) return true;
    // The endpoint can play silence after a live source runs dry. Its device
    // clock may then pass our last write; leave that gap unmapped.
    if(started_&&!padding&&!pipeline.padUnderruns()){
        UINT64 pos=0,qpc=0;
        if(!checked(clock_->GetPosition(&pos,&qpc),"Live write GetPosition"))return false;
        if(pos<anchorPos_)return checked(AUDCLNT_E_DEVICE_INVALIDATED,"Live audio clock moved backwards");
        const auto consumed=static_cast<uint64_t>(double(pos-anchorPos_)*sampleRate_/clockFrequency_);
        const auto gap=liveGap_.observe(padding,consumed,timelineWriteFrame_.load());
        if(gap.frames){
            underrunFrames_.fetch_add(gap.frames);
            if(gap.began){underruns_.fetch_add(1);fadeInRemaining_=240;recoveryFades_.fetch_add(1);}
        }
        timelineWriteFrame_=std::max(timelineWriteFrame_.load(),consumed);
    }
    if(pipeline.pcmFormat()!=inputFormat_)return checked(E_INVALIDARG,"PCM source channel layout changed without reset");
    chunk_.resize(static_cast<size_t>(avail) * inputFormat_.channels);
    BYTE* dest = nullptr;
    if (!checked(render_->GetBuffer(avail, &dest),"GetBuffer")) return false;
    double firstPts = -1.0;
    const size_t got = pipeline.pull(chunk_.data(), avail, &firstPts);
    const auto endPts=pipeline.lastPullEndPtsMs();
    if (firstWrittenPtsMs) *firstWrittenPtsMs = firstPts;
    // Live recording: the source PCM before gain and mute, stamped with the
    // time its first frame plays. Once the stream runs that comes from the
    // device clock, which the player's A/V sync follows; frames queued in the
    // shared buffer alone read ~40 ms early (engine and device latency).
    // Prefill before Start uses the queue plus the latency measured meanwhile.
    if(got&&!pausedEndpoint_&&recordingAudioActive()){
        {
            const int64_t queuedUs=recordingClockUs()+int64_t(padding)*1000000/int64_t(sampleRate_);
            int64_t playoutUs=queuedUs+tapLatencyUs_;
            UINT64 pos=0,qpc=0;
            if(started_&&clockFrequency_&&SUCCEEDED(clock_->GetPosition(&pos,&qpc))&&qpc&&pos>=anchorPos_){
                const double played=double(pos-anchorPos_)*sampleRate_/double(clockFrequency_);
                playoutUs=int64_t(qpc/10)+int64_t((double(timelineWriteFrame_.load())-played)*1e6/sampleRate_);
                tapLatencyUs_=std::clamp<int64_t>((tapLatencyUs_*7+(playoutUs-queuedUs))/8,0,250000);
            }
            recordPcm(chunk_.data(),got,inputFormat_,playoutUs,false);
        }
    }
    if (!started_ && !got) return checked(render_->ReleaseBuffer(0, 0),"Release empty prefill");
    // File playback owns a continuous media timeline, so it may explicitly
    // fill an empty read with silence. Live capture must not invent media
    // frames for a short gap: doing so advances the timeline with synthetic
    // audio and creates a clock jump when the next real block arrives. The
    // endpoint remains silent when ReleaseBuffer(0) is used; the capture
    // owner applies the bounded fade/re-anchor policy only for a persistent
    // starvation.
    const bool padSilence=started_&&pipeline.padUnderruns();
    const UINT32 written=padSilence?avail:static_cast<UINT32>(got);
    if(started_&&!pausedEndpoint_&&!padSilence){
        const double nowMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if(liveGap_.observeEmpty(padding,got,nowMs,devicePeriodMs_)){
            underruns_.fetch_add(1);clockStalledGaps_.fetch_add(1);
            fadeInRemaining_=240;recoveryFades_.fetch_add(1);
            log::warn("audio-gap",std::format("persistent empty endpoint periodMs={:.3f} clockMeasuredMissingFrames=unknown recoveryFadeArmed=true",devicePeriodMs_));
        }
    }
    if (got > 0) {
        for(unsigned c=0;c<inputFormat_.channels;++c)lastRaw_[c]=chunk_[(got-1)*inputFormat_.channels+c];
        const float target=clampAudioGain(gain_.load());
        const bool boosted=std::max(target,smoothedGain_)>1.0f;
        applyPcmGain(chunk_.data(),got,inputFormat_.channels,target,smoothedGain_);
        if(fadeInRemaining_)fadePcmHead(chunk_.data(),got,inputFormat_.channels,fadeInRemaining_);
        if(target!=loggedGain_&&std::abs(smoothedGain_-target)<.00001f){loggedGain_=target;log::info("audio-gain",std::format("target={} reached={} framesWritten={} clockPreserved=true applicationPCM=true",target,smoothedGain_,framesWritten_.load()));}
        if(!copyPcm(dest,chunk_.data(),got,boosted)){render_->ReleaseBuffer(0,0);return false;}
        if (got < written) {
            std::memset(dest + got * outputFormat_.channels*4, 0, (written - got) * outputFormat_.channels*4);
            underruns_.fetch_add(1);
            underrunFrames_.fetch_add(written-got);
            silenceFrames_.fetch_add(written-got);
        }
    } else {
        std::memset(dest, 0, static_cast<size_t>(written) * outputFormat_.channels*4);
        if(started_&&!padSilence)emptyPulls_.fetch_add(1);
        if(padSilence){
            underruns_.fetch_add(1);
            underrunFrames_.fetch_add(written);
            silenceFrames_.fetch_add(written);
        }
    }
    // ReleaseBuffer invalidates dest. The same gain/mapped samples remain in
    // our owned staging storage for the source-specific diagnostic observer.
    if (!checked(render_->ReleaseBuffer(written, 0),"ReleaseBuffer")) return false;
    if(got)pipeline.observeRenderedPcm(channelMix_?mixed_.data():chunk_.data(),got,outputFormat_.channels,padding);
    liveGap_.submitted(got);
    if(written>got)std::fill(lastRaw_.begin(),lastRaw_.end(),0);
    {
        std::lock_guard lock(timelineMutex_);
        if(got&&endPts){timedPcm_=true;outputTimeline_.append(timelineWriteFrame_,got,firstPts,*endPts);}
        outputTimeline_.discardBefore(timelineWriteFrame_>sampleRate_?timelineWriteFrame_-sampleRate_:0);
        timelineWriteFrame_+=written;
    }
    bufferedMs_=1000.0*(padding+written)/sampleRate_;
    framesWritten_ += written;
    return true;
}

double AudioRenderer::mediaTimeMs() const
{
    std::lock_guard endpointLock(endpointMutex_);
    if (!running_ || !started_ || fading_) return std::numeric_limits<double>::quiet_NaN();
    UINT64 pos = 0, qpc = 0;
    if (!checked(clock_->GetPosition(&pos, &qpc),"Clock GetPosition") || clockFrequency_ == 0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if(pos<anchorPos_)return std::numeric_limits<double>::quiet_NaN();
    const double consumedMs = 1000.0 * static_cast<double>(pos - anchorPos_) /
        static_cast<double>(clockFrequency_);
    {std::lock_guard lock(timelineMutex_);if(timedPcm_){
        const double frame=consumedMs*sampleRate_/1000;
        if(frame>=timelineWriteFrame_)return std::numeric_limits<double>::quiet_NaN();
        return outputTimeline_.at(frame).value_or(std::numeric_limits<double>::quiet_NaN());
    }}
    return anchorPtsMs_.load() + consumedMs;
}

void AudioRenderer::stopAndReset()
{
    std::lock_guard endpointLock(endpointMutex_);
    started_ = false;
    if (client_) { checked(client_->Stop(),"Stop for reset");checked(client_->Reset(),"Reset"); }
    framesWritten_ = 0;
    timelineWriteFrame_=0;
    bufferedMs_=0;smoothedGain_=0;
    {std::lock_guard lock(timelineMutex_);outputTimeline_.clear();timedPcm_=false;}
    fading_=false;pausedEndpoint_=false;fadeInRemaining_=0;liveGap_.reset();std::fill(lastRaw_.begin(),lastRaw_.end(),0);
}

AudioFadeResult AudioRenderer::fadeAndReset(AudioPcmSource& source,const std::atomic<bool>& cancel)
{
    if(!running_||!started_||pausedEndpoint_||FAILED(lastError_)){
        stopAndReset();return AudioFadeResult::NotPlaying;
    }
    fading_=true;
    const auto begin=std::chrono::steady_clock::now();
    constexpr UINT32 frames=kAudioRate/200;
    std::vector<float> tail(size_t(frames)*inputFormat_.channels);
    bool submitted=false;AudioFadeResult result=AudioFadeResult::TimedOut;
    while(std::chrono::steady_clock::now()-begin<std::chrono::milliseconds(80)){
        if(cancel){result=AudioFadeResult::Cancelled;break;}
        UINT32 padding=0;
        if(!checked(client_->GetCurrentPadding(&padding),"Fade GetCurrentPadding")){result=AudioFadeResult::Failed;break;}
        if(padding>bufferFrames_){checked(E_UNEXPECTED,"Fade invalid padding");result=AudioFadeResult::Failed;break;}
        if(submitted&&!padding){result=AudioFadeResult::Drained;break;}
        if(!submitted&&bufferFrames_-padding>=frames){
            BYTE* dest=nullptr;
            if(!checked(render_->GetBuffer(frames,&dest),"Fade GetBuffer")){result=AudioFadeResult::Failed;break;}
            double pts=-1;const size_t got=source.pull(tail.data(),frames,&pts);
            for(unsigned c=0;c<inputFormat_.channels;++c){const float last=got?tail[(got-1)*inputFormat_.channels+c]:(padding?lastRaw_[c]:0);for(size_t i=got;i<frames;++i)tail[i*inputFormat_.channels+c]=last;}
            fadePcmTail(tail.data(),frames,inputFormat_.channels,smoothedGain_);
            if(!copyPcm(dest,tail.data(),frames,smoothedGain_>1.0f)){render_->ReleaseBuffer(0,0);result=AudioFadeResult::Failed;break;}
            if(!checked(render_->ReleaseBuffer(frames,0),"Fade ReleaseBuffer")){result=AudioFadeResult::Failed;break;}
            submitted=true;framesWritten_+=frames;
            log::info("audio-fade",std::format("submitted frames={} realPcm={} finalLeft={} finalRight={}",frames,got,tail[tail.size()-inputFormat_.channels],tail.back()));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    log::info("audio-fade",std::format("result={} submitted={} durationMs={:.3f} endpoint-consumption-not-speaker-measurement",int(result),submitted,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count()));
    stopAndReset();return result;
}

bool AudioRenderer::started() const { return started_; }
uint64_t AudioRenderer::underruns() const { return underruns_.load(); }
uint64_t AudioRenderer::underrunFrames() const { return underrunFrames_.load(); }
uint64_t AudioRenderer::silenceFrames() const { return silenceFrames_.load(); }
uint64_t AudioRenderer::framesWritten() const { return framesWritten_; }

void AudioRenderer::shutdown()
{
    EndpointNotifier* notifier = nullptr;
    IMMDeviceEnumerator* enumerator = nullptr;
    IAudioClock* clock = nullptr;
    IAudioRenderClient* render = nullptr;
    IAudioClient* client = nullptr;
    IMMDevice* device = nullptr;
    SwrContext* channelMix = nullptr;
    HANDLE event = nullptr;
    bool comInited = false;
    {
        std::lock_guard endpointLock(endpointMutex_);
        running_ = false;
        started_ = false;
        fading_ = false;
        pausedEndpoint_ = false;
        fadeInRemaining_ = 0;
        liveGap_.reset();
        bufferedMs_ = 0;
        framesWritten_ = 0;
        clockFrequency_ = 0;
        timelineWriteFrame_ = 0;
        {std::lock_guard lock(timelineMutex_);outputTimeline_.clear();timedPcm_=false;}
        // Detach before dropping endpointMutex_ and calling COM unregister/release
        // so readers (mediaTimeMs) never stall behind MMDevApi teardown and no
        // lock inversion with MMDevApi callback threads is possible.
        notifier = std::exchange(notifier_, nullptr);
        if (notifier) notifier->detach();
        enumerator = std::exchange(enum_, nullptr);
        clock = std::exchange(clock_, nullptr);
        render = std::exchange(render_, nullptr);
        client = std::exchange(client_, nullptr);
        device = std::exchange(device_, nullptr);
        channelMix = std::exchange(channelMix_, nullptr);
        event = std::exchange(event_, nullptr);
        comInited = std::exchange(comInited_, false);
    }
    if (client) { (void)client->Stop(); (void)client->Reset(); }
    if (notifier) {
        if (enumerator) enumerator->UnregisterEndpointNotificationCallback(notifier);
        notifier->Release();
    }
    #define REL(x) if (x) { x->Release(); x = nullptr; }
    REL(clock); REL(render); REL(client); REL(device); REL(enumerator);
    #undef REL
    swr_free(&channelMix);
    if (event != nullptr) CloseHandle(event);
    if (comInited) CoUninitialize();
}

void AudioRenderer::setPaused(bool value)
{
    std::lock_guard endpointLock(endpointMutex_);
    if (!client_ || !started_) return;
    if(checked(value ? client_->Stop() : client_->Start(),"Pause/resume")){pausedEndpoint_=value;liveGap_.reset();}
}

void AudioPipeline::runOnAudioThread(AudioRenderer* renderer, bool ownEndpoint, double initialMs)
{
    const auto t0 = std::chrono::steady_clock::now();
    bool endpointReady = renderer && (!ownEndpoint || renderer->start(pcmFormat_));
    double lastClockMs = 0, recoveryTargetMs = 0;
    auto retryAt = t0;
    // Steady-state under-rate must never stop sound: the audio device clock is
    // the master timeline and slow video enhancement drops preview frames
    // instead (engine-side, plan P1). Only explicit transport holds — open,
    // seek, settings rebuild, pause — gate the endpoint here.
    auto videoBlocked=[&]{return videoSync_&&videoHold_.load();};
    // A network source that ran dry (or is still collecting its start-up buffer) stops the
    // device clock exactly like a pause, so picture and sound wait together.
    auto networkHold=[&]{
        if(session_)return session_->holding();
        // 独立打开的音轨（B 站 DASH）看不到视频会话，只能由引擎推状态进来。
        // A separately opened track (Bilibili DASH) cannot see the video session, so the
        // engine has to push its phase in.
        return networkHoldExternal_.load();
    };
    auto shouldPause=[&]{return paused_.load()||videoBlocked()||networkHold();};
    auto publishVideoWait=[&](bool paused){const bool waiting=paused&&videoBlocked();if(videoWaiting_.exchange(waiting)!=waiting&&waiting)++videoWaitCount_;};
    auto nextContinuitySummary=t0+std::chrono::milliseconds(1000);
    auto recovering = [&](HRESULT error) {
        endpointError_ = FAILED(error) ? error : E_FAIL;
        endpointRecovering_ = true;
        recoveryTargetMs = lastClockMs;
        endpointReady = false;
        if (ownEndpoint) renderer->shutdown();
        retryAt = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        log::warn("audio-recovery",std::format("endpoint unavailable hr=0x{:08X} holdPtsMs={:.3f}",unsigned(endpointError_.load()),recoveryTargetMs));
    };
    // The track has nothing left to play and the endpoint only plays silence without end.
    auto onlySilenceLeft = [&] {   // mutex_ held
        return decodedEof_ && ring_.empty() && segments_.size() == 1 && segments_.front().silent;
    };
    // A running endpoint went away. With no sound left there is nothing to wait for: the
    // engine's wall clock takes over at once.
    auto endpointLost = [&](HRESULT error) {
        recovering(error);
        std::lock_guard<std::mutex> lock(mutex_);
        if (onlySilenceLeft()) clockExhausted_ = true;
    };
    // Without an endpoint an exhausted track stays exhausted and the engine uses the wall clock.
    auto anchorAt = [&](double target) {
        if(!endpointReady)return;
        addSilenceFrom(target);
        clockExhausted_=false;
    };
    // Where the last seek looked into the file and found no sound any more.
    double noSoundFromMs = std::numeric_limits<double>::quiet_NaN();
    auto rewind = [&](double target, bool inMemoryOnly = false) {
        const auto seekBegin=std::chrono::steady_clock::now();
        // Moving on a little within endless silence, as the engine does to meet the first picture
        // after a seek: that seek already read the file to its end, do not read all of it again.
        // A real jump does look again: the track may have broken off here, with sound behind it.
        if(!session_&&endpointReady){
            std::lock_guard lock(mutex_);
            if(onlySilenceLeft()&&target>=segments_.front().startPtsMs&&
               target>=noSoundFromMs&&target-noSoundFromMs<1000.0&&
               std::abs(segments_.front().stepMs-1000.0*requestedRate_.load()/kAudioRate)<1e-9){
                segments_.front().startPtsMs=target;
                discardUntilPtsMs_=-1.0;clockExhausted_=false;
                return true;
            }
        }
        // Fast path: when target is already decoded inside our PCM ring (common for small
        // initial A/V offsets on DASH streams), trim in memory instead of doing a remote HTTP seek.
        if(!session_&&(inMemoryOnly||networkTarget_)){
            std::lock_guard lock(mutex_);
            if(!segments_.empty()){
                const double head=segments_.front().startPtsMs;
                const Segment& last=segments_.back();
                // Endless silence is no reason for a real jump to stay in memory, see above.
                const double tail=last.silent&&!inMemoryOnly?last.startPtsMs:last.startPtsMs+double(last.frames)*last.stepMs;
                const double minAhead=inMemoryOnly?40.0:100.0;
                if(target>=head-5.0&&target<=tail-minAhead){
                    trimRingBefore(target);
                    discardUntilPtsMs_=-1.0;
                    clockExhausted_=decodedEof_&&segments_.empty();
                    log::info("audio-seek",std::format("targetMs={:.3f} firstPtsMs={:.3f} totalMs={:.3f} (in-memory ring trim)",
                        target,!segments_.empty()?segments_.front().startPtsMs:-1.0,
                        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-seekBegin).count()));
                    return true;
                }
            }
            if(inMemoryOnly)return false;
        }
        // The seek and its prefill read synchronously, as before; read-ahead
        // resumes from the new position afterwards.
        pauseReader();
        struct ResumeReader{AudioPipeline* self;~ResumeReader(){self->resumeReader();}} resumeReader{this};
        if(session_){
            // Shared session: no file to seek. The prefill may have to wait for the network.
            prefillWait_=true;prefillDeadline_=std::chrono::steady_clock::now()+std::chrono::seconds(20);
            rewindSession(target);
            if(!inMemoryOnly)decodeBlock();
            prefillWait_=false;
            discardUntilPtsMs_=-1;
            clockExhausted_=decodedEof_&&headPtsMs()<0;
            anchorAt(target);
            log::info("audio-seek",std::format("targetMs={:.3f} firstPtsMs={:.3f} totalMs={:.3f} (shared session)",target,headPtsMs(),std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-seekBegin).count()));
            return true;
        }
        {
            std::lock_guard lock(mutex_);
            ring_.clear();ringFrames_=0;segments_.clear();
            if(havePacket_){av_packet_unref(packet_);havePacket_=false;}
            avcodec_flush_buffers(codecCtx_);
            if(swr_)swr_free(&swr_);
            resetTempo();
            // Matroska commonly indexes only video keyframes. Seeking an audio
            // stream can use its sparse, previously observed packet index and
            // decode minutes of audio. Seek the container's video index, then
            // trim decoded PCM to the exact requested audio timestamp.
            const int video=av_find_best_stream(fmt_,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0);
            const int seekStream=video>=0?video:streamIndex_;
            const auto tb=fmt_->streams[seekStream]->time_base;
            const int64_t tbTarget=av_rescale_q(int64_t(target*1000)+startTimeUs_,{1,1000000},tb);
            int result=av_seek_frame(fmt_,seekStream,tbTarget,AVSEEK_FLAG_BACKWARD);
            bitrate_.reset(startTimeUs_, int64_t(target * 1000));
            // B 站这类 DASH 源的音轨是单独的 m4a，容器里没有视频流，而它的 duration
            // 元数据只覆盖 sidx 声明的范围（实测标称十几秒，视频本体 97 秒）。往后拖时
            // av_seek_frame 会拿这个错误时长判断越界，直接返回 AVERROR_EOF；上层每
            // 500ms 重试一次，整段时间没有声音。
            // 回退到 avformat_seek_file：它用调用方给的范围，不看文件标称时长，因此能
            // 越过错误的元数据。只在原调用失败时尝试，正常路径行为不变。
            // A DASH source's audio is its own m4a with no video stream, and its duration
            // metadata only covers what the sidx declares (measured: a dozen seconds for a
            // 97 s video). Seeking forward then trips av_seek_frame's out-of-range check with
            // AVERROR_EOF, the caller retries every 500 ms, and there is no sound meanwhile.
            // Fall back to avformat_seek_file, which uses the range the caller supplies
            // instead of the container's claim. Only tried when the first call fails, so the
            // normal path is unchanged.
            if(result<0){
                const int retried=avformat_seek_file(fmt_,seekStream,INT64_MIN,tbTarget,INT64_MAX,0);
                if(retried>=0)log::info("audio",std::format(
                    "seek recovered via avformat_seek_file targetMs={:.3f} (container duration unreliable)",target));
                result=retried;
            }
            if(result<0){log::error("audio",std::format("seek failed code={}",result));clockExhausted_=false;return false;}
            demuxEof_=drainSent_=false;decodedEof_=false;damagedSkipCount_=0;readRetrying_=false;
            nextPtsMs_=target;discardUntilPtsMs_=target;
        }
        decodeBlock();
        discardUntilPtsMs_=-1;
        clockExhausted_=decodedEof_&&headPtsMs()<0;
        noSoundFromMs=clockExhausted_?target:std::numeric_limits<double>::quiet_NaN();
        anchorAt(target);
        log::info("audio-seek",std::format("targetMs={:.3f} firstPtsMs={:.3f} totalMs={:.3f}",target,headPtsMs(),std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-seekBegin).count()));
        return true;
    };
    if(renderer&&ownEndpoint&&!endpointReady)recovering(renderer->lastError());
    resetTempo();
    // Initial prefill (open case). A shared session may still be collecting its start-up buffer.
    if(session_){sessionGeneration_=session_->generation();prefillWait_=true;prefillDeadline_=std::chrono::steady_clock::now()+std::chrono::seconds(60);}
    if(initialMs>=0){if(!rewind(initialMs))recovering(E_FAIL);}
    else decodeBlock();
    prefillWait_=false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (segments_.empty()) {
            veyra::log::warn("audio", "no audio decoded at startup");
        }
    }
    // rewind() has already done this for an explicit start position.
    if(initialMs<0){clockExhausted_=decodedEof_&&bufferedMs()<=0.0;anchorAt(0);}
    const double firstPts = headPtsMs();
    const auto anchorable=[&]{std::lock_guard<std::mutex> lock(mutex_);return !segments_.empty();};
    bool pauseApplied = shouldPause();
    // A/V containers commonly give the first AAC frame a small negative PTS
    // for encoder priming (this MOV starts at about -1.3 ms).  Negative does
    // not mean "no audio"; headPtsMs() also uses -1 as its empty sentinel.
    // Use the buffered segments to distinguish those cases and anchor the
    // renderer whenever a finite audio timeline is available.
    // A shared session can still be empty here (slow network): anchor as soon as PCM arrives.
    bool needAnchor = session_ && endpointReady && !clockExhausted_ && !(anchorable() && std::isfinite(firstPts));
    if (endpointReady && anchorable() && std::isfinite(firstPts)) {
        if (!renderer->startAnchored(*this,pauseApplied)) recovering(renderer->lastError());
        else endpointRecovering_=false;
    }
    lastPrefillMs_.store(std::chrono::duration<double>(
        std::chrono::steady_clock::now() - t0).count() * 1000.0);
    veyra::log::info("audio", std::format("startup prefill done in {:.0f}ms firstPtsMs={:.1f} bufferedMs={:.0f}",
        lastPrefillMs_.load(), firstPts, bufferedMs()));
    startReader();
    veyra::log::info("audio", std::format("packet read-ahead {} (limit {:.0f} ms of audio packets; the endpoint thread never reads the file)",
        reader_.joinable()?"on":directReadForTest_?"off (VEYRA_TEST_AUDIO_DIRECT_READ)":"off",kReadAheadMs));

    double maxLoopMs=0;auto loopBegin=std::chrono::steady_clock::now();
    while (!stopFlag_.load()) {
        {
            // A long iteration means the endpoint went unfed for that long.
            const auto now=std::chrono::steady_clock::now();
            maxLoopMs=std::max(maxLoopMs,std::chrono::duration<double,std::milli>(now-loopBegin).count());loopBegin=now;
        }
        const bool pauseNow = shouldPause();
        if(endpointReady){
            const double current=renderer->mediaTimeMs();
            if(std::isfinite(current))lastClockMs=current;
            if(ownEndpoint&&endpointLossForTest_.exchange(false)){
                log::info("audio-recovery-test","release own endpoint on its audio thread; no system device change");
                endpointLost(AUDCLNT_E_DEVICE_INVALIDATED);
            }else if(ownEndpoint&&FAILED(renderer->lastError()))endpointLost(renderer->lastError());
        }
        if (pauseNow != pauseApplied && endpointReady) renderer->setPaused(pauseNow);
        pauseApplied = pauseNow;
        publishVideoWait(pauseApplied);
        // Bounded per-second audio state: master clock, video coverage and
        // lead make steady under-rate observable without per-frame logging.
        if (videoSync_ && !pauseNow && std::chrono::steady_clock::now() >= nextContinuitySummary) {
            nextContinuitySummary = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
            const double coverage = videoLimitMs_.load();
            double queuedMs=0;{std::lock_guard lock(readerMutex_);queuedMs=queuedMs_;}
            // underruns: cumulative endpoint gaps (a starved endpoint stops the
            // master clock, which freezes video). maxReadMs: slowest file read
            // since the last summary, on the reader or (seek/legacy) audio thread.
            log::info("audio-continuity", std::format("event=summary clockMs={:.3f} coverageMs={:.3f} leadMs={:.3f} hold={} recovering={} underruns={} pcmMs={:.0f} queuedPacketMs={:.0f} maxReadMs={:.1f} maxLoopMs={:.1f} readAhead={}",
                lastClockMs, std::isfinite(coverage) ? coverage : -1.0,
                std::isfinite(coverage) ? lastClockMs - coverage : -1.0,
                videoHold_.load(), endpointRecovering_.load(), renderer ? renderer->underruns() : 0,
                bufferedMs(), queuedMs, maxReadMs_.exchange(0), maxLoopMs, reader_.joinable()));
            maxLoopMs=0;
        }
        // 落后校正：音频时钟比画面落后太多，就主动跳到画面位置重新对齐。
        // 读包失败后恢复、端点长时间欠载之后，音频会停在原处而视频继续走；没有这一步
        // 就会一直不同步下去（观感是「声音回来了但对不上口型」）。
        // 阈值 kAudioResyncBehindMs，最多每秒校正一次，避免和目标来回抖。
        // Drift correction: when the audio clock has fallen well behind the picture, seek
        // to the picture and carry on aligned. After recovering from a failed read or a
        // long endpoint underrun the audio stalls while the video keeps going; without this
        // it never catches up again - heard as "the sound is back but out of sync".
        // Uses kAudioResyncBehindMs and corrects at most once per second so it cannot
        // oscillate against the target.
        if (videoSync_ && !pauseNow && !decodedEof_ && renderer != nullptr) {
            const double coverage = videoLimitMs_.load();
            static std::chrono::steady_clock::time_point nextDriftFix{};
            const auto nowPoint = std::chrono::steady_clock::now();
            if (std::isfinite(coverage) && coverage > 0.0 && nowPoint >= nextDriftFix &&
                (lastClockMs - coverage) < -kAudioResyncBehindMs) {
                nextDriftFix = nowPoint + std::chrono::milliseconds(1000);
                log::warn("audio", std::format(
                    "audio {:.0f} ms behind the picture; re-syncing to it", coverage - lastClockMs));
                std::lock_guard<std::mutex> lock(mutex_);
                seekTargetMs_ = coverage;
                seekDone_ = false;
                seekRequested_ = true;
            }
        }
        // 预读线程请求跳过损坏区段：转成一次普通 seek，走同一条路径。
        // The read-ahead thread asked to skip a damaged stretch: turn it into an ordinary
        // seek so it goes through the same path.
        {
            const double skipTo = skipDamagedToMs_.exchange(-1.0);
            if (skipTo >= 0.0 && !seekRequested_.load()) {
                log::warn("audio", std::format(
                    "audio read was stuck on damaged data; skipping to {:.0f} ms", skipTo));
                std::lock_guard<std::mutex> lock(mutex_);
                seekTargetMs_ = skipTo;
                seekDone_ = false;
                seekRequested_ = true;
            }
        }
        // Seek request? Atomic re-sequence.
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (seekRequested_) {
                seekRequested_ = false;
                const double target = seekTargetMs_;
                const bool inMemoryOnly = seekInMemoryOnly_;
                seekInMemoryOnly_ = false;
                if (inMemoryOnly && !session_) {
                    const bool inRange = !segments_.empty() &&
                        target >= segments_.front().startPtsMs - 5.0 &&
                        target <= (segments_.back().startPtsMs + double(segments_.back().frames) * segments_.back().stepMs) - 40.0;
                    if (!inRange) {
                        seekSucceeded_ = false;
                        seekDone_ = true;
                        lock.unlock();
                        seekDoneCv_.notify_all();
                        continue;
                    }
                }
                seekCount_.fetch_add(1);
                lock.unlock();
                needAnchor = false;   // the seek anchors the endpoint itself
                if (endpointReady) renderer->fadeAndReset(*this,stopFlag_);
                lastClockMs=recoveryTargetMs=target;
                const bool seekOk=rewind(target,inMemoryOnly);
                double startPts = seekOk?headPtsMs():std::numeric_limits<double>::quiet_NaN();
                if (seekOk&&startPts < 0.0) startPts = target;
                firstPtsAfterSeek_.store(startPts);
                if(!seekOk&&!inMemoryOnly&&renderer)recovering(E_FAIL);
                if (seekOk&&endpointReady && !clockExhausted_) {
                    pauseApplied=shouldPause();
                    if (!renderer->startAnchored(*this,pauseApplied)) recovering(renderer->lastError());
                    // A seek can interrupt the first prefill before it clears
                    // startup recovery. Publish the newly anchored endpoint.
                    else endpointRecovering_=false;
                }
                if(seekOk&&endpointReady&&clockExhausted_)endpointRecovering_=false;
                {
                    std::lock_guard<std::mutex> l2(mutex_);
                    discardUntilPtsMs_ = -1.0;
                    seekSucceeded_ = seekOk;
                    seekDone_ = true;
                }
                seekDoneCv_.notify_all();
                veyra::log::info("audio", std::format("seek done targetMs={:.0f} startPtsMs={:.1f} bufferedMs={:.0f} inMemory={}",
                    target, startPts, bufferedMs(), inMemoryOnly ? 1 : 0));
                continue;
            }
        }
        if(renderer&&ownEndpoint&&!endpointReady){
            if(clockExhausted_){endpointRecovering_=false;}
            else if(std::chrono::steady_clock::now()>=retryAt){
                if(renderer->start(pcmFormat_)){
                    endpointReady=true;
                    const bool rewound=rewind(recoveryTargetMs);
                    pauseApplied=shouldPause();
                    if(rewound&&(clockExhausted_||renderer->startAnchored(*this,pauseApplied))){
                        endpointRecovering_=false;++endpointRecoveries_;
                        log::info("audio-recovery",std::format("restored mediaPtsMs={:.3f} paused={} recoveries={}",recoveryTargetMs,pauseNow,endpointRecoveries_.load()));
                    }else recovering(renderer->lastError());
                }else recovering(renderer->lastError());
            }
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock,std::chrono::milliseconds(5),[&]{return stopFlag_||seekRequested_;});
            continue;
        }
        if (needAnchor && endpointReady) {
            // Shared session whose first PCM had not arrived at start-up: nothing may reach the
            // endpoint before it is anchored to the first sample's PTS.
            // A track that ended first has no more to wait for.
            if (decodedEof_ || (bufferedMs() >= kAudioLowWatermarkMs && std::isfinite(headPtsMs()))) {
                needAnchor = false;
                anchorAt(std::max(0.0,initialMs));
                pauseApplied = shouldPause();
                if (!renderer->startAnchored(*this,pauseApplied)) recovering(renderer->lastError());
                else endpointRecovering_=false;
                continue;
            }
            if (bufferedMs() < kAudioHighWatermarkMs) decodeBlock();
            std::unique_lock lock(mutex_);wake_.wait_for(lock,std::chrono::milliseconds(5));
            continue;
        }
        if (pauseNow) { std::unique_lock lock(mutex_);wake_.wait_for(lock,std::chrono::milliseconds(2));continue; }
        // Regular cycle: pump the endpoint, then top up below high watermark.
        if (renderer != nullptr) {
            double firstPts = -1.0;
            // Re-check after the endpoint wait: a video hold/seek can arrive
            // during it. Do not submit another block before applying the hold.
            if(!renderer->waitForEvent()){
                if(!ownEndpoint)break;
                endpointLost(renderer->lastError());continue;
            }
            if(shouldPause())continue;
            if (!renderer->pumpOnce(*this, &firstPts,false)) {
                if(!ownEndpoint){log::error("audio","pumpOnce failed");break;}
                endpointLost(renderer->lastError());continue;
            }
        }
        if (bufferedMs() < kAudioHighWatermarkMs) {
            decodeBlock();
            if (renderer) { std::lock_guard lock(mutex_); addSilenceAfterEnd(lastClockMs); }
            // Without an endpoint nothing paces this loop; wait for read-ahead.
            if (!renderer && queueMode_ && !demuxEof_ && bufferedMs() < kAudioHighWatermarkMs)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (demuxEof_ && bufferedMs() < 1.0) {
            // End of media: park (engine loops the clip via its own seek).
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    stopReader();
    if(renderer&&ownEndpoint)renderer->shutdown();
}

void AudioPipeline::startThread(AudioRenderer* renderer, bool ownEndpoint, double initialMs)
{
    if(thread_.joinable())return;
    const auto envMs=[](const wchar_t* name,double fallback){
        wchar_t text[32]{};const DWORD n=GetEnvironmentVariableW(name,text,32);
        return n>0&&n<32?_wtof(text):fallback;
    };
    directReadForTest_=GetEnvironmentVariableW(L"VEYRA_TEST_AUDIO_DIRECT_READ",nullptr,0)>0;
    readStallMs_=std::max(0.0,envMs(L"VEYRA_TEST_AUDIO_READ_STALL_MS",0));
    readStallEveryMs_=std::max(10.0,envMs(L"VEYRA_TEST_AUDIO_READ_STALL_EVERY_MS",1000));
    nextReadStall_={};maxReadMs_=0;
    if(readStallMs_>0)log::warn("audio-test",std::format("injected file read stall {:.0f} ms every {:.0f} ms (test only) directRead={}",readStallMs_,readStallEveryMs_,directReadForTest_));
    stopFlag_=false;seekRequested_=false;seekDone_=true;seekInMemoryOnly_=false;seekSucceeded_=true;discardUntilPtsMs_=-1;readRetrying_=false;
    endpointRecovering_=renderer&&ownEndpoint;endpointError_=S_OK;endpointRecoveries_=0;clockExhausted_=false;
    queueMode_=session_!=nullptr;   // a shared session is always read through its queue
    thread_ = std::thread(&AudioPipeline::runOnAudioThread, this, renderer, ownEndpoint, initialMs);
}

} // namespace veyra::sink
