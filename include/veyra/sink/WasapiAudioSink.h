#pragma once
// Playback audio was removed from this fork. The names stay so the engine
// loop still compiles; nothing opens a device or starts a thread.
#include "veyra/media/DemuxSession.h"
#include "veyra/sink/AudioPcmSource.h"
#include "veyra/media/AudioTrack.h"
#include <atomic>
#include <string_view>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
namespace veyra::sink {
constexpr double kAudioLowWatermarkMs = 250.0;
constexpr double kAudioPrefillMs = 500.0;
constexpr double kAudioHighWatermarkMs = 1000.0;
constexpr uint32_t kAudioRate = 48000;
constexpr double kAudioResyncBehindMs = 300.0;
struct RenderEndpoint { std::wstring id, name; bool isDefault = false; };
std::vector<RenderEndpoint> enumerateRenderEndpoints();
void setPreferredRenderEndpoint(std::wstring id);
std::wstring preferredRenderEndpoint();
void setForceStereoDownmix(bool enabled);
bool forceStereoDownmix();
struct ActiveRenderEndpoint { std::wstring id, name; bool fallback = false; unsigned channels = 0; bool downmix = false; bool valid = false; };
ActiveRenderEndpoint activeRenderEndpoint();
uint64_t renderEndpointGeneration();
void setBitstreamRenderEndpoint(const std::wstring& id);
bool bitstreamRenderEndpointReserved();
inline constexpr HRESULT kRenderReservedForBitstream = HRESULT_FROM_WIN32(ERROR_BUSY);
class AudioRenderer;
enum class AudioFadeResult { NotPlaying, Drained, Cancelled, TimedOut, Failed };
class AudioPipeline : public AudioPcmSource {
public:
    AudioPipeline();
    ~AudioPipeline();
    bool open(const std::wstring& path,const std::atomic<bool>* cancelled=nullptr,
              const std::wstring& requestHeaders={},const std::wstring& userAgent={});
    bool open(std::shared_ptr<media::DemuxSession> session);
    bool sharedSession() const { return false; }
    const std::vector<media::AudioTrack>& tracks() const { return tracks_; }
    int selectedTrack() const { return -1; }
    bool selectTrack(int streamIndex);
    AudioFormat pcmFormat()const override { return {}; }
    double bufferedMs() const;
    double headPtsMs() const;
    double tailPtsMs() const;
    uint64_t underruns() const;
    uint64_t overruns() const;
    uint64_t seekCount() const;
    double lastPrefillMs() const;
    double firstPtsAfterLastSeek() const;
    bool decodingComplete() const { return true; }
    size_t pull(float* dst, size_t maxFrames, double* firstPtsMs) override;
    std::optional<double> lastPullEndPtsMs()const override;
    bool setPlaybackRate(double rate);
    void stopThread();
    void setPaused(bool) {}
    void holdForVideo();
    void videoReady(double ptsMs);
    void videoPresented(double nextPtsMs);
    bool waitingForVideo() const { return false; }
    void setNetworkHold(bool) {}
    uint64_t videoWaitCount() const { return 0; }
    double queuedMs();
    double requestSeek(double targetMs);
    void runOnAudioThread(AudioRenderer* renderer, bool ownEndpoint = false, double initialMs = -1);
    void startThread(AudioRenderer* renderer, bool ownEndpoint = false, double initialMs = -1);
    bool endpointRecovering() const { return false; }
    HRESULT endpointError() const { return S_OK; }
    uint64_t endpointRecoveries() const { return 0; }
    bool clockExhausted() const { return false; }
    bool retryingRead() const { return false; }
    void requestEndpointLossForTest() {}
private:
    std::vector<media::AudioTrack> tracks_;
};
class AudioRenderer {
public:
    ~AudioRenderer() { shutdown(); }
    bool start(AudioFormat input = {}, double requestedBufferMs = 10.0, std::wstring_view excludedEndpoint = {});
    void recordPcm(const float* samples, size_t frames, const AudioFormat& format, int64_t estimatedUs, bool withoutOutput);
    AudioFormat outputFormat() const { return {}; }
    void setGain(float) {}
    bool startAnchored(AudioPcmSource& pipeline, bool paused = false);
    void setPaused(bool);
    bool waitForEvent();
    bool pumpOnce(AudioPcmSource& pipeline, double* firstWrittenPtsMs, bool wait = true);
    double mediaTimeMs() const;
    void stopAndReset();
    AudioFadeResult fadeAndReset(AudioPcmSource& source, const std::atomic<bool>& cancel);
    bool started() const;
    uint64_t underruns() const;
    uint64_t underrunFrames() const;
    uint64_t silenceFrames() const;
    uint64_t emptyPulls() const { return 0; }
    uint64_t recoveryFades() const { return 0; }
    uint64_t clockStalledGaps() const { return 0; }
    uint64_t framesWritten() const;
    HRESULT lastError() const { return S_OK; }
    double bufferedMs() const { return 0; }
    double capacityMs() const { return 0; }
    void shutdown();
};
}
