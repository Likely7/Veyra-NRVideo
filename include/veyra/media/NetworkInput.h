#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>
#include <mutex>
#include <windows.h>
#include "veyra/media/NetworkScheme.h"
#include "veyra/media/NetworkSettings.h"
extern "C" {
#include <libavformat/avformat.h>
}
namespace veyra::media {
// Network deadlines (#48). The old single 5 s limit applied to open, probe and every
// read alike, so a slow server or a Wi-Fi hiccup was reported as a failed source.
// Opening a connection and reading media now have separate limits; the owner's
// cancel flag (stop / source switch) still aborts every blocking call at once.
constexpr int kConnectTimeoutMs = 40000;     // avformat_open_input as a whole (a dead connection is cut at 15 s by rw_timeout)
constexpr int kProbeTimeoutMs = 30000;       // avformat_find_stream_info
constexpr int kReadTimeoutVodMs = 20000;     // one av_read_frame / seek on a seekable source
constexpr int kReadTimeoutLiveMs = 10000;    // one av_read_frame on a live source

inline bool httpMediaInput(std::wstring_view path) {
    return (path.size() >= 7 && _wcsnicmp(path.data(), L"http://", 7) == 0) ||
           (path.size() >= 8 && _wcsnicmp(path.data(), L"https://", 8) == 0);
}

// A file on a server: a UNC path (\\host\share\...) or a drive letter mapped to a
// network share (GetDriveType == DRIVE_REMOTE). Local extended paths (\\?\C:\...)
// are local. Implemented in DemuxSession.cpp.
bool remoteMediaPath(std::wstring_view path);
// VEYRA_TEST_FORCE_DEMUX_SESSION=1: send local files through the shared demux
// session too, to compare it against the direct path frame by frame.
bool forceDemuxSessionForTest();
// Playback sources that read through the shared demux session. Offline users
// (export, tools) pass playback=false and keep the direct file path for NAS files.
inline bool sharedDemuxInput(std::wstring_view path, bool playback) {
    return networkMediaInput(path) || (playback && remoteMediaPath(path)) || forceDemuxSessionForTest();
}

inline int seekMediaInput(AVFormatContext& input, int64_t targetUs, int64_t startTimeUs) {
    // In MPEG-TS the first video keyframe's DTS can precede the first PTS.
    // Rewind the byte stream so a timestamp seek cannot skip the initial GOP.
    if (targetUs == 0 && input.pb && (input.pb->seekable & AVIO_SEEKABLE_NORMAL) &&
        input.iformat == av_find_input_format("mpegts")) {
        const int64_t position = avio_seek(input.pb, 0, SEEK_SET);
        if (position < 0) return static_cast<int>(position);
        return avformat_flush(&input);
    }
    // With stream index -1 the target is in AV_TIME_BASE units.
    // Match MediaFileSource::framePts() / AudioPipeline: only add positive container start_time.
    const int64_t startOffsetUs = startTimeUs > 0 ? startTimeUs : 0;
    return av_seek_frame(&input, -1, targetUs + startOffsetUs, AVSEEK_FLAG_BACKWARD);
}

// Per-operation deadlines only on networks; immediate owner cancellation on all inputs.
class InputInterrupt {
public:
    void configure(bool network,const std::atomic<bool>* owner,const std::atomic<bool>* local=nullptr,bool live=false){network_=network;owner_=owner;local_=local;live_=live;deadline_=0;}
    // Read / seek deadline.
    void arm(){deadline_=network_?now()+int64_t(live_?kReadTimeoutLiveMs:kReadTimeoutVodMs)*1000000ll:0;}
    void armConnect(){deadline_=network_?now()+int64_t(kConnectTimeoutMs)*1000000ll:0;}
    void armProbe(){deadline_=network_?now()+int64_t(kProbeTimeoutMs)*1000000ll:0;}
    void disarm(){deadline_=0;}
    static int callback(void* opaque){
        const auto& self=*static_cast<InputInterrupt*>(opaque);const auto deadline=self.deadline_.load();
        return (self.owner_&&self.owner_->load())||(self.local_&&self.local_->load())||(deadline&&now()>=deadline);
    }
private:
    static int64_t now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
    const std::atomic<bool>* owner_=nullptr;const std::atomic<bool>* local_=nullptr;
    bool network_=false,live_=false;std::atomic<int64_t> deadline_{0};
};
inline void networkMediaOptions(AVDictionary** options){
    static std::once_flag initialized;std::call_once(initialized,[]{avformat_network_init();});
    av_dict_set(options,"rw_timeout","15000000",0);av_dict_set(options,"timeout","15000000",0);
    av_dict_set(options,"rtsp_transport","tcp",0);
}
// Shared HTTP(S) transport reconnect options used by both DemuxSession and the
// separate DASH AudioPipeline so transient CDN drops and 429/5xx bursts recover
// inside FFmpeg's HTTP layer before outer reconnect logic takes over.
inline void networkHttpReconnectOptions(AVDictionary** options){
    av_dict_set(options,"reconnect","1",0);
    av_dict_set(options,"reconnect_streamed","1",0);
    av_dict_set(options,"reconnect_on_network_error","1",0);
    av_dict_set(options,"reconnect_on_http_error","429,5xx",0);
    av_dict_set(options,"reconnect_delay_max","2",0);
    av_dict_set(options,"seg_max_retry","3",0);
    av_dict_set(options,"multiple_requests","1",0);
}
// The protocols FFmpeg may open for a network source, nested playlists, keys and
// redirects included: those of its own scheme family, never file: or other local
// protocols a remote HLS/DASH manifest could name.
inline void networkProtocolWhitelist(AVDictionary** options,std::wstring_view path){
    const auto colon=path.find(L':');
    std::wstring scheme(path.substr(0,colon==std::wstring_view::npos?0:colon));
    for(auto& ch:scheme)ch=std::towlower(ch);
    const char* allowed=nullptr;
    if(scheme==L"http"||scheme==L"https")allowed="http,https,httpproxy,tcp,tls,crypto,data";
    else if(scheme==L"rtsp")allowed="rtsp,rtsps,rtp,srtp,tcp,udp,tls,http,https,httpproxy";
    else if(scheme==L"udp"||scheme==L"rtp")allowed="udp,rtp,srtp";
    if(allowed)av_dict_set(options,"protocol_whitelist",allowed,0);
}
// Extra HTTP request headers, one "Name: value" per line.
//
// Some hosts (Bilibili's CDN among them) reject a media request that does not carry
// the site's Referer and User-Agent, so a resolved stream URL alone is not enough.
// FFmpeg takes them as one CRLF-separated "headers" option, and the UA has its own
// option: putting User-Agent inside `headers` sends it twice and the CDN refuses.
inline void networkMediaHeaders(AVDictionary** options,const std::wstring& headers,
                                const std::wstring& userAgent={}){
    auto setOption=[options](const char* name,const std::wstring& value){
        if(value.empty())return;
        const int size=WideCharToMultiByte(CP_UTF8,0,value.c_str(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
        if(size<=0)return;
        std::string utf8(static_cast<size_t>(size),'\0');
        WideCharToMultiByte(CP_UTF8,0,value.c_str(),static_cast<int>(value.size()),utf8.data(),size,nullptr,nullptr);
        av_dict_set(options,name,utf8.c_str(),0);
    };
    setOption("headers",headers);
    setOption("user_agent",userAgent);
}
}
