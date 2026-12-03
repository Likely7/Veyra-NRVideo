#pragma once

#include "NrExperimentalFixture.h"
#include "veyra/FileIdentity.h"
#include "veyra/Log.h"
#include "veyra/ngx/NrModelWeights.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <d3d12sdklayers.h>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>

namespace nrperf {

using AxisBytes = std::vector<uint8_t>;
using AxisFrames = std::vector<AxisBytes>;

struct AxisSweepInputs {
    uint32_t width = 0;
    uint32_t height = 0;
    AxisFrames color;
    AxisFrames motion;
};

inline bool readAxisFrames(const std::filesystem::path& path, size_t bytesPerFrame,
                           AxisFrames& frames)
{
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes % bytesPerFrame != 0) return false;
    const auto frameCount = bytes / bytesPerFrame;
    if (frameCount < 2 || frameCount > 60) return false;
    frames.resize(static_cast<size_t>(frameCount));
    std::ifstream input(path, std::ios::binary);
    for (auto& frame : frames) {
        frame.resize(bytesPerFrame);
        if (!input.read(reinterpret_cast<char*>(frame.data()), static_cast<std::streamsize>(bytesPerFrame)))
            return false;
    }
    return true;
}

inline std::optional<uint32_t> axisExtent(wchar_t* arg)
{
    wchar_t* end = nullptr;
    const auto value = std::wcstoul(arg, &end, 10);
    if (end == arg || *end != L'\0' || value < 64 || value > 1920 || value % 2 != 0) return {};
    return static_cast<uint32_t>(value);
}

struct AxisSweepRecipe {
    const ngx::NrWeightAxisSpec* axis = nullptr;
    float value = 0;
};

inline std::vector<AxisSweepRecipe> axisRecipes(const std::filesystem::path& path, ngx::NrWeightModel model)
{
    const auto specs = ngx::nrWeightAxes(model);
    std::vector<AxisSweepRecipe> result;
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::istringstream entry(line);
        entry.imbue(std::locale::classic());
        unsigned id = 0;
        float value = 0;
        if (!(entry >> id >> value)) return {};
        entry >> std::ws;
        if (!entry.eof()) return {};
        const auto axis = std::ranges::lower_bound(specs, id, {}, &ngx::NrWeightAxisSpec::id);
        if (axis == specs.end() || axis->id != id || !axis->supported || !std::isfinite(value)
            || value < axis->minimum || value > axis->maximum || value == axis->neutral)
            return {};
        if (std::ranges::any_of(result, [&](const auto& recipe) { return recipe.axis == &*axis; }))
            return {};
        result.push_back({&*axis, value});
    }
    return result;
}

struct AxisSweepEpoch {
    AxisFrames stock;
    AxisBytes representative;
    bool identicalRgba = true;
    uint64_t changedPixelFrames = 0;
    uint64_t absoluteDelta = 0;
    uint64_t peakChangedPixels = 0;
    uint64_t peakDifference = 0;
    unsigned changedFrames = 0;
    unsigned firstChangedFrame = 0;
    unsigned representativeFrame = 0;
    unsigned maxRgbDelta = 0;
    unsigned unwrittenFrames = 0;
    unsigned blackFrames = 0;
    uint64_t resourceReads = 0;
    uint64_t localBefore = 0;
    uint64_t localPeak = 0;
    uint64_t localAfter = 0;
    double createMs = 0;
    double epochMs = 0;
    double medianGpuMs = 0;
};

inline unsigned scanOutput(const AxisBytes& pixels)
{
    bool changed = false;
    bool lit = false;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        changed |= pixels[i] != 17 || pixels[i + 1] != 23 || pixels[i + 2] != 29;
        lit |= pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0;
        if (changed && lit) break;
    }
    return unsigned(changed) | (unsigned(lit) << 1);
}

inline void compareAxisFrame(AxisSweepEpoch& result, unsigned frame, const AxisBytes& baseline,
                             AxisBytes pixels, bool last)
{
    result.identicalRgba &= pixels == baseline;
    uint64_t changedPixels = 0;
    uint64_t difference = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        bool changed = false;
        for (size_t c = 0; c < 3; ++c) {
            const auto delta = static_cast<unsigned>(std::abs(int(pixels[i + c]) - int(baseline[i + c])));
            changed |= delta != 0;
            result.maxRgbDelta = std::max(result.maxRgbDelta, delta);
            difference += delta;
        }
        changedPixels += changed;
    }
    result.changedPixelFrames += changedPixels;
    result.absoluteDelta += difference;
    if (changedPixels != 0) {
        if (result.changedFrames == 0) result.firstChangedFrame = frame;
        ++result.changedFrames;
    }
    if (difference > result.peakDifference || (last && result.representative.empty())) {
        result.representativeFrame = frame;
        result.peakChangedPixels = changedPixels;
        result.peakDifference = difference;
        result.representative = std::move(pixels);
    }
}

inline std::optional<AxisSweepEpoch> evaluateAxisEpoch(Session& session, const AxisSweepInputs& input,
    ngx::NrWeightModel model, const ModelControls& controls, const AxisSweepRecipe* recipe,
    const AxisFrames* reference)
{
    AxisSweepEpoch result;
    const size_t bytes = size_t(input.width) * input.height * 4;
    const auto weight = static_cast<ngx::DlssNrRuntimeAdapter::WeightModel>(model);
    auto sampleMemory = [&]() {
        uint64_t budget = 0;
        uint64_t usage = 0;
        if (session.device.videoMemoryInfo(budget, usage))
            result.localPeak = std::max(result.localPeak, usage);
        return usage;
    };
    result.localBefore = sampleMemory();
    const double started = nowMs();
    const auto prepare = [&](ngx::DlssNrRuntimeAdapter& adapter, Status& status) {
        if (recipe == nullptr) return true;
        const auto stock = adapter.stockWeightBytes(weight, status);
        if (stock.empty()) return false;
        const ngx::NrWeightAxisValue setting{recipe->axis->id, recipe->value};
        auto edited = ngx::editNrModelWeights(stock, model, std::span(&setting, 1));
        if (!edited.bytes) {
            std::printf("AXIS_CODEC_ERROR id=%u error=%s\n", unsigned(setting.id), edited.error.c_str());
            return false;
        }
        return adapter.installWeightOverride(weight, std::move(edited.bytes), status);
    };
    if (!session.initSnippet(prepare)) return std::nullopt;

    std::vector<double> gpuTimes;
    {
        Feature feature(session);
        const double createStarted = nowMs();
        if (!feature.create(session.ring, input.width, input.height, static_cast<int32_t>(model))) return std::nullopt;
        result.createMs = nowMs() - createStarted;
        if ((session.adapter.weightOverrideReads(weight) > 0) != (recipe != nullptr)) return std::nullopt;
        (void)sampleMemory();
        if (!feature.textures(session.ring, input.width, input.height, input.width, input.height)) return std::nullopt;

        unsigned frame = 0;
        for (const auto& color : input.color) {
            if (!feature.upload(session.ring, feature.color.Get(), color)
                || (!input.motion.empty() && !feature.upload(session.ring, feature.motion.Get(), input.motion[frame]))
                || !feature.evaluate(session.ring, input.width, input.height, frame == 0, false, controls))
                return std::nullopt;
            auto pixels = feature.read(session.ring);
            if (pixels.size() != bytes) return std::nullopt;
            const auto observed = scanOutput(pixels);
            result.unwrittenFrames += (observed & 1u) == 0;
            result.blackFrames += (observed & 2u) == 0;
            if (frame > 0) gpuTimes.push_back(feature.lastGpuEvaluateMs);
            if (reference)
                compareAxisFrame(result, frame, (*reference)[frame], std::move(pixels), frame + 1 == input.color.size());
            else
                result.stock.push_back(std::move(pixels));
            ++frame;
        }
        (void)sampleMemory();
        if (!feature.release()) return std::nullopt;
    }
    result.resourceReads = session.adapter.weightOverrideReads(weight);
    if (!session.ring.drainQueue() || !session.closeSnippet() || session.core.liveParameterBlockCount() != 0)
        return std::nullopt;
    session.adapter.unload();
    result.localAfter = sampleMemory();
    result.epochMs = nowMs() - started;
    std::sort(gpuTimes.begin(), gpuTimes.end());
    result.medianGpuMs = gpuTimes[gpuTimes.size() / 2];
    return result;
}

inline bool saveAxisFrame(const std::filesystem::path& file, const AxisBytes& pixels)
{
    std::ofstream image(file, std::ios::binary);
    return bool(image.write(reinterpret_cast<const char*>(pixels.data()),
                            static_cast<std::streamsize>(pixels.size())));
}

inline std::optional<unsigned> axisSweepDebugErrors(Session& session)
{
    ComPtr<ID3D12InfoQueue> debug;
    if (FAILED(session.device.device()->QueryInterface(IID_PPV_ARGS(&debug)))) return {};
    unsigned errors = 0;
    for (UINT64 i = 0; i < debug->GetNumStoredMessages(); ++i) {
        SIZE_T size = 0;
        if (FAILED(debug->GetMessage(i, nullptr, &size))) return {};
        std::vector<uint8_t> message(size);
        auto* entry = reinterpret_cast<D3D12_MESSAGE*>(message.data());
        if (FAILED(debug->GetMessage(i, entry, &size))) return {};
        if (entry->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
            ++errors;
            std::printf("AXIS_DEBUG_ERROR %s\n", entry->pDescription);
        }
    }
    return errors;
}

inline int runAxisSweep(const std::wstring& runtime, const std::filesystem::path& output,
    ngx::NrWeightModel model, AxisSweepInputs input, const std::filesystem::path& recipePath,
    bool alternateControls)
{
    const auto recipes = axisRecipes(recipePath, model);
    if (recipes.empty()) return 2;
    std::filesystem::create_directories(output);
    Logger::instance().openFile((output / L"engine.log").wstring());

    Session session;
    if (!session.initDeviceAndCore(runtime)) return 2;
    const ModelControls controls = alternateControls ? ModelControls{2, 0.6f, 0.7f, 0.0f, 1}
                                                      : ModelControls{1, 0.8f, 0.85f, 0.6f, 1};
    const auto baseline = evaluateAxisEpoch(session, input, model, controls, nullptr, nullptr);
    if (!baseline || baseline->unwrittenFrames != 0 || baseline->blackFrames != 0) return 1;
    std::printf("AXIS_BATCH model=%d width=%u height=%u frames=%zu motion=%d style=%d cases=%zu\n",
        int(model), input.width, input.height, input.color.size(), !input.motion.empty(), controls.style, recipes.size());
    const auto stocks = output / L"stock";
    std::filesystem::create_directories(stocks);
    for (size_t frame = 0; frame < baseline->stock.size(); ++frame) {
        if (!saveAxisFrame(stocks / (std::to_string(frame) + ".rgba"), baseline->stock[frame])) return 1;
    }

    std::ofstream csv(output / L"axes.csv");
    csv.imbue(std::locale::classic());
    csv << std::setprecision(9)
        << "model,axis,key,value,neutral,frames,changedFrames,firstChangedFrame,changedPixelFrames,peakFrame,"
           "peakChangedPixels,maxRgbDelta,meanRgbDelta,unwrittenFrames,blackFrames,resourceReads,"
           "createMs,epochMs,medianGpuMs,localBeforeBytes,localPeakSampleBytes,localAfterBytes,pass\n";
    const auto totalRgbValues = double(input.width) * input.height * input.color.size() * 3.0;
    bool success = true;
    size_t processed = 0;
    for (const auto& recipe : recipes) {
        const auto edited = evaluateAxisEpoch(session, input, model, controls, &recipe, &baseline->stock);
        const auto& axis = *recipe.axis;
        if (!edited) {
            std::printf("AXIS_ERROR model=%d id=%u\n", int(model), unsigned(axis.id));
            success = false;
            break;
        }
        const bool usableOutput = edited->unwrittenFrames == 0 && edited->resourceReads > 0;
        const auto filename = "axis-" + std::to_string(axis.id) + ".rgba";
        const bool saved = saveAxisFrame(output / filename, edited->representative);
        const bool passed = usableOutput && saved;
        csv << int(model) << ',' << axis.id << ',' << axis.key << ',' << recipe.value << ',' << axis.neutral
            << ',' << input.color.size() << ',' << edited->changedFrames << ',';
        if (edited->changedFrames > 0) csv << edited->firstChangedFrame;
        csv << ',' << edited->changedPixelFrames << ',' << edited->representativeFrame << ','
            << edited->peakChangedPixels << ',' << edited->maxRgbDelta << ','
            << edited->absoluteDelta / totalRgbValues << ',' << edited->unwrittenFrames << ','
            << edited->blackFrames << ',' << edited->resourceReads << ',' << edited->createMs << ','
            << edited->epochMs << ',' << edited->medianGpuMs << ',' << edited->localBefore << ','
            << edited->localPeak << ',' << edited->localAfter << ',' << passed << '\n';
        csv.flush();
        success &= passed && bool(csv);
        ++processed;
        std::printf("AXIS model=%d id=%u frames=%u maxDelta=%u elapsedMs=%.3f pass=%d\n",
            int(model), unsigned(axis.id), edited->changedFrames, edited->maxRgbDelta, edited->epochMs, passed);
        std::fflush(stdout);
    }

    // Even on a failed case, test the stock reset if its adapter failed after
    // clean unload. A partially initialized adapter remains the current owner.
    const auto restored = session.adapter.loaded() ? std::optional<AxisSweepEpoch>{}
        : evaluateAxisEpoch(session, input, model, controls, nullptr, &baseline->stock);
    const bool recovered = restored && restored->identicalRgba && restored->unwrittenFrames == 0;
    const auto debugErrors = axisSweepDebugErrors(session);
    const HRESULT removed = session.device.device()->GetDeviceRemovedReason();
    const bool passed = success && recovered && processed == recipes.size() && debugErrors == 0 && SUCCEEDED(removed);
    std::ofstream summary(output / L"summary.json");
    summary << "{\"pass\":" << (passed ? "true" : "false")
            << ",\"stockRecovered\":" << (recovered ? "true" : "false")
            << ",\"model\":" << int(model) << ",\"frames\":" << input.color.size()
            << ",\"width\":" << input.width << ",\"height\":" << input.height
            << ",\"cases\":" << recipes.size() << ",\"processed\":" << processed
            << ",\"debugErrors\":" << (debugErrors ? std::to_string(*debugErrors) : "null")
            << ",\"deviceRemoved\":" << unsigned(removed) << "}\n";
    std::printf("AXIS_RESULT pass=%d stockRecovered=%d model=%d cases=%zu processed=%zu removed=0x%08X\n",
        passed, recovered, int(model), recipes.size(), processed, unsigned(removed));
    return passed && summary ? 0 : 1;
}

inline int axisSweepMain(int argc, wchar_t** argv)
{
    // axis-sweep A|B width height color.rgba motion.rg16f|- recipes.txt [alternate]
    if (argc != 10 && argc != 11) return 2;
    const std::wstring_view model(argv[4]);
    if (model != L"A" && model != L"B") return 2;
    const auto width = axisExtent(argv[5]);
    const auto height = axisExtent(argv[6]);
    if (!width || !height) return 2;
    const bool alternate = argc == 11;
    if (alternate && std::wstring_view(argv[10]) != L"alternate") return 2;
    AxisSweepInputs input;
    input.width = *width;
    input.height = *height;
    const size_t bytes = size_t(*width) * *height * 4;
    if (!readAxisFrames(argv[7], bytes, input.color)) return 2;
    if (std::wstring_view(argv[8]) != L"-" &&
        (!readAxisFrames(argv[8], bytes, input.motion) || input.motion.size() != input.color.size())) return 2;
    return runAxisSweep(argv[1], argv[2], model == L"A" ? ngx::NrWeightModel::A : ngx::NrWeightModel::B,
        std::move(input), argv[9], alternate);
}

} // namespace nrperf
