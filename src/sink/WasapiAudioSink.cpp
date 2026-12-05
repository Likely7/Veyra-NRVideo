#include "veyra/sink/WasapiAudioSink.h"
#include "veyra/Log.h"
#include <limits>
namespace veyra::sink {
namespace {
constexpr const char* kRemoved = "audio removed from this fork";
}

std::vector<RenderEndpoint> enumerateRenderEndpoints() { return {}; }
void setPreferredRenderEndpoint(std::wstring) {}
std::wstring preferredRenderEndpoint() { return {}; }
void setForceStereoDownmix(bool) {}
bool forceStereoDownmix() { return false; }
ActiveRenderEndpoint activeRenderEndpoint() { return {}; }
uint64_t renderEndpointGeneration() { return 0; }
void setBitstreamRenderEndpoint(const std::wstring&) {}
bool bitstreamRenderEndpointReserved() { return false; }

AudioPipeline::AudioPipeline() = default;
AudioPipeline::~AudioPipeline() { stopThread(); }

bool AudioPipeline::open(const std::wstring&, const std::atomic<bool>*, const std::wstring&, const std::wstring&) {
    veyra::log::info("audio", kRemoved);
    return false;
}
bool AudioPipeline::open(std::shared_ptr<media::DemuxSession>) {
    veyra::log::info("audio", kRemoved);
    return false;
}
bool AudioPipeline::selectTrack(int) { return false; }
double AudioPipeline::bufferedMs() const { return 0; }
double AudioPipeline::headPtsMs() const { return -1; }
double AudioPipeline::tailPtsMs() const { return -1; }
uint64_t AudioPipeline::underruns() const { return 0; }
uint64_t AudioPipeline::overruns() const { return 0; }
uint64_t AudioPipeline::seekCount() const { return 0; }
double AudioPipeline::lastPrefillMs() const { return 0; }
double AudioPipeline::firstPtsAfterLastSeek() const { return -1; }
size_t AudioPipeline::pull(float*, size_t, double* firstPtsMs) {
    if (firstPtsMs) *firstPtsMs = -1;
    return 0;
}
std::optional<double> AudioPipeline::lastPullEndPtsMs() const { return {}; }
bool AudioPipeline::setPlaybackRate(double) { return false; }
void AudioPipeline::stopThread() {}
void AudioPipeline::holdForVideo() {}
void AudioPipeline::videoReady(double) {}
void AudioPipeline::videoPresented(double) {}
double AudioPipeline::queuedMs() { return 0; }
double AudioPipeline::requestSeek(double) { return std::numeric_limits<double>::quiet_NaN(); }
void AudioPipeline::runOnAudioThread(AudioRenderer*, bool, double) {}
void AudioPipeline::startThread(AudioRenderer*, bool, double) {}

bool AudioRenderer::start(AudioFormat, double, std::wstring_view) { return false; }
void AudioRenderer::recordPcm(const float*, size_t, const AudioFormat&, int64_t, bool) {}
bool AudioRenderer::startAnchored(AudioPcmSource&, bool) { return false; }
void AudioRenderer::setPaused(bool) {}
bool AudioRenderer::waitForEvent() { return false; }
bool AudioRenderer::pumpOnce(AudioPcmSource&, double* firstWrittenPtsMs, bool) {
    if (firstWrittenPtsMs) *firstWrittenPtsMs = std::numeric_limits<double>::quiet_NaN();
    return false;
}
double AudioRenderer::mediaTimeMs() const { return std::numeric_limits<double>::quiet_NaN(); }
void AudioRenderer::stopAndReset() {}
AudioFadeResult AudioRenderer::fadeAndReset(AudioPcmSource&, const std::atomic<bool>&) { return AudioFadeResult::NotPlaying; }
bool AudioRenderer::started() const { return false; }
uint64_t AudioRenderer::underruns() const { return 0; }
uint64_t AudioRenderer::underrunFrames() const { return 0; }
uint64_t AudioRenderer::silenceFrames() const { return 0; }
uint64_t AudioRenderer::framesWritten() const { return 0; }
void AudioRenderer::shutdown() {}
}
