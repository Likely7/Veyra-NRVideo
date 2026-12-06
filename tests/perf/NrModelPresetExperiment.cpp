#include "NrExperimentalFixture.h"
#include "NrWeightAxisSweep.h"
#include "veyra/FileIdentity.h"
#include "veyra/Log.h"
#include <d3d12sdklayers.h>
#include <algorithm>
#include <cmath>
#include <optional>

namespace {

using WeightModel = veyra::ngx::DlssNrRuntimeAdapter::WeightModel;
using WeightBlob = std::shared_ptr<const std::vector<uint8_t>>;
enum class WeightCase { Stock, Neutral, Edited };

constexpr unsigned kWidth = 1920;
constexpr unsigned kHeight = 1080;

WeightBlob readWeightBlob(const std::filesystem::path& file)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size < sizeof(uint64_t) || size > 148'000'000) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    std::ifstream input(file, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return {};
    return std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
}

bool debugClean(nrperf::Session& session)
{
    using namespace nrperf;
    ComPtr<ID3D12InfoQueue> debug;
    if (!hrOK(session.device.device()->QueryInterface(IID_PPV_ARGS(&debug)), "Debug.Query")) return false;
    unsigned errors = 0;
    for (UINT64 i = 0; i < debug->GetNumStoredMessages(); ++i) {
        SIZE_T size = 0;
        if (!hrOK(debug->GetMessage(i, nullptr, &size), "Debug.Size")) return false;
        std::vector<uint8_t> message(size);
        auto* entry = reinterpret_cast<D3D12_MESSAGE*>(message.data());
        if (!hrOK(debug->GetMessage(i, entry, &size), "Debug.Read")) return false;
        if (entry->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
            ++errors;
            std::printf("DEBUG_ERROR %s\n", entry->pDescription);
        }
    }
    const auto removed = session.device.device()->GetDeviceRemovedReason();
    std::printf("DEBUG errors=%u removed=0x%08X\n", errors, unsigned(removed));
    return errors == 0 && SUCCEEDED(removed);
}

std::vector<uint8_t> captureWeights(const std::wstring& runtime, const std::filesystem::path& output,
    const char* phase, WeightModel model, int32_t preset, WeightCase testCase, const WeightBlob& edited)
{
    using namespace nrperf;
    Session session;
    const auto beforeInit = [&](ngx::DlssNrRuntimeAdapter& adapter, Status& status) {
        if (testCase == WeightCase::Stock) return true;
        WeightBlob payload = edited;
        if (testCase == WeightCase::Neutral) {
            if (preset == 0) {
                if (!adapter.stockWeightBytes(WeightModel::B, status).empty() || status != Status::VersionInfoFailure)
                    return false;
                std::printf("RESOURCE originalModelBRejected=1\n");
            }
            const auto stock = adapter.stockWeightBytes(model, status);
            if (stock.empty()) return false;
            const auto wrongSize = std::make_shared<const std::vector<uint8_t>>(8, 0);
            if (adapter.installWeightOverride(model, wrongSize, status) || status != Status::InvalidArgument) return false;
            std::printf("RESOURCE negativeLengthRejected=1\n");
            payload = std::make_shared<const std::vector<uint8_t>>(stock.begin(), stock.end());
        }
        return adapter.installWeightOverride(model, std::move(payload), status);
    };
    if (!session.init(runtime, beforeInit)) return {};

    const auto initReads = session.adapter.weightOverrideReads(model);
    uint64_t createReads = 0;
    uint64_t firstEvaluateReads = 0;
    std::vector<uint8_t> pixels;
    std::vector<double> times;
    {
        Feature feature(session); // Every run receives a fresh parameter block and history.
        if (!feature.create(session.ring, kWidth, kHeight, preset)) return {};
        createReads = session.adapter.weightOverrideReads(model);
        if (!feature.textures(session.ring, kWidth, kHeight, kWidth, kHeight)) return {};
        for (unsigned frame = 0; frame < 30; ++frame) {
            if (!feature.evaluate(session.ring, kWidth, kHeight, frame == 0)) return {};
            if (frame == 0) firstEvaluateReads = session.adapter.weightOverrideReads(model);
            if (frame >= 10) times.push_back(feature.lastGpuEvaluateMs);
        }
        pixels = feature.read(session.ring);
        if (!feature.release()) return {};
    }
    const auto modelReads = session.adapter.weightOverrideReads(model);
    const auto otherReads = session.adapter.weightOverrideReads(model == WeightModel::A ? WeightModel::B : WeightModel::A);
    std::printf("RESOURCE timing phase=%s preset=%d afterInit=%llu afterCreate=%llu afterFirstEvaluate=%llu\n",
        phase, preset, static_cast<unsigned long long>(initReads), static_cast<unsigned long long>(createReads),
        static_cast<unsigned long long>(firstEvaluateReads));
    if (!session.ring.drainQueue() || !session.closeSnippet() || !debugClean(session)
        || pixels.size() != size_t(kWidth) * kHeight * 4) return {};

    uint64_t changed = 0;
    uint64_t nonBlack = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        changed += pixels[i] != 17 || pixels[i + 1] != 23 || pixels[i + 2] != 29;
        nonBlack += pixels[i] + pixels[i + 1] + pixels[i + 2] > 15;
    }
    std::sort(times.begin(), times.end());
    const double median = times[times.size() / 2];
    const auto hash = sha256Hex(pixels.data(), pixels.size());
    std::printf("RESOURCE phase=%s preset=%d selectedReads=%llu otherReads=%llu medianGpuMs=%.6f "
        "changed=%llu nonBlack=%llu sha256=%s\n", phase, preset,
        static_cast<unsigned long long>(modelReads), static_cast<unsigned long long>(otherReads),
        median, static_cast<unsigned long long>(changed), static_cast<unsigned long long>(nonBlack), hash.c_str());
    if (hash.empty() || nonBlack < size_t(kWidth) * kHeight / 2
        || changed < size_t(kWidth) * kHeight / 2 || median <= 0 || otherReads != 0
        || (testCase == WeightCase::Stock ? modelReads != 0 : modelReads == 0)) return {};

    std::ofstream raw(output / (std::string(phase) + ".rgba"), std::ios::binary);
    if (!raw.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()))) return {};
    return pixels;
}

struct PixelDifference {
    size_t changed = 0;
    int maximum = 0;
    double meanAbsolute = 0.0;
};

PixelDifference comparePixels(const std::vector<uint8_t>& stock, const std::vector<uint8_t>& other)
{
    PixelDifference result;
    uint64_t total = 0;
    for (size_t i = 0; i < stock.size(); i += 4) {
        bool changed = false;
        for (size_t c = 0; c < 3; ++c) {
            const int difference = std::abs(int(stock[i + c]) - int(other[i + c]));
            changed |= difference != 0;
            total += difference;
            result.maximum = std::max(result.maximum, difference);
        }
        result.changed += changed;
    }
    result.meanAbsolute = static_cast<double>(total) / (stock.size() / 4 * 3);
    return result;
}

int probeWeights(const std::wstring& runtime, const std::filesystem::path& output,
    WeightModel model, int32_t preset, const std::filesystem::path& resource)
{
    std::filesystem::create_directories(output);
    veyra::Logger::instance().openFile((output / L"engine.log").wstring());
    const auto edited = readWeightBlob(resource);
    if (!edited) return 2;
    const auto identity = veyra::sha256Hex(edited->data(), edited->size());
    std::printf("RESOURCE replacementBytes=%zu sha256=%s\n", edited->size(), identity.c_str());
    const auto stock = captureWeights(runtime, output, "stock", model, preset, WeightCase::Stock, edited);
    if (stock.empty()) return 1;
    std::ofstream csv(output / L"weights.csv");
    csv << "phase,preset,changedPixels,maxColorDelta,meanAbsoluteColorDelta\n";
    const std::pair<const char*, WeightCase> phases[]{
        {"stock-repeat", WeightCase::Stock}, {"neutral", WeightCase::Neutral},
        {"edited", WeightCase::Edited}, {"restored", WeightCase::Stock},
    };
    bool passed = true;
    for (const auto& [name, testCase] : phases) {
        const auto result = captureWeights(runtime, output, name, model, preset, testCase, edited);
        if (result.size() != stock.size()) return 1;
        const auto delta = comparePixels(stock, result);
        const bool valid = testCase == WeightCase::Edited ? delta.changed > 0 : result == stock;
        std::printf("PIXELS phase=%s preset=%d changed=%zu max=%d mean=%.6f pass=%d\n",
            name, preset, delta.changed, delta.maximum, delta.meanAbsolute, valid);
        csv << name << ',' << preset << ',' << delta.changed << ',' << delta.maximum
            << ',' << delta.meanAbsolute << '\n';
        csv.flush();
        passed &= valid;
    }
    std::printf("RESULT pass=%d preset=%d override=1\n", passed, preset);
    return passed ? 0 : 1;
}

using WeightVariants = std::array<WeightBlob, 2>;
using SharedOutputs = std::array<std::vector<uint8_t>, 2>;

std::optional<SharedOutputs> captureSharedWeights(const std::wstring& runtime,
    const std::filesystem::path& output, const char* phase, const WeightVariants& replacements)
{
    using namespace nrperf;
    constexpr WeightModel models[]{WeightModel::A, WeightModel::B};
    Session session;
    const bool bothEdited = replacements[0] && replacements[1];
    const auto apply = [&](ngx::DlssNrRuntimeAdapter& adapter, Status& status) {
        for (size_t i = 0; i < std::size(models); ++i) {
            if (replacements[i] && !adapter.installWeightOverride(models[i], replacements[i], status)) return false;
        }
        if (bothEdited) {
            // Attempt a conflicting A recipe while both model replacements are
            // installed. Equal size, valid identity, different tensor bytes.
            const auto stock = adapter.stockWeightBytes(WeightModel::A, status);
            if (stock.empty() || std::equal(stock.begin(), stock.end(), replacements[0]->begin())) return false;
            const auto otherRecipe = std::make_shared<const std::vector<uint8_t>>(stock.begin(), stock.end());
            if (adapter.installWeightOverride(WeightModel::A, otherRecipe, status) || status != Status::InvalidArgument)
                return false;
            std::printf("SHARED conflictSameModelRejected=1\n");
        }
        return true;
    };
    if (!session.init(runtime, apply)) return std::nullopt;
    if (bothEdited) {
        Status status;
        if (session.adapter.installWeightOverride(WeightModel::B, replacements[1], status) || status != Status::InvalidArgument)
            return std::nullopt;
        std::printf("SHARED afterInitRejected=1\n");
    }

    SharedOutputs images;
    {
        Feature a(session), b(session);
        Feature* const features[]{&a, &b};
        if (a.params == b.params) return std::nullopt;
        for (size_t i = 0; i < std::size(models); ++i) {
            if (!features[i]->create(session.ring, kWidth, kHeight, static_cast<int32_t>(models[i]))
                || !features[i]->textures(session.ring, kWidth, kHeight, kWidth, kHeight)) return std::nullopt;
        }
        if (a.handle == b.handle) return std::nullopt;
        for (unsigned frame = 0; frame < 30; ++frame) {
            if (!a.evaluate(session.ring, kWidth, kHeight, frame == 0)
                || !b.evaluate(session.ring, kWidth, kHeight, frame == 0)) return std::nullopt;
        }
        for (size_t i = 0; i < std::size(models); ++i) {
            images[i] = features[i]->read(session.ring);
            if (images[i].size() != size_t(kWidth) * kHeight * 4) return std::nullopt;
            // Reject black or unwritten output independently for each handle.
            size_t written = 0;
            for (size_t pixel = 0; pixel < images[i].size(); pixel += 4) {
                const auto* color = images[i].data() + pixel;
                written += (color[0] != 17 || color[1] != 23 || color[2] != 29)
                    && color[0] + color[1] + color[2] > 15;
            }
            if (written < size_t(kWidth) * kHeight / 2) return std::nullopt;
        }
        if (!b.release() || !a.release()) return std::nullopt;
    }

    if (!session.ring.drainQueue() || !session.closeSnippet() || !debugClean(session))
        return std::nullopt;
    for (size_t i = 0; i < std::size(models); ++i) {
        const auto reads = session.adapter.weightOverrideReads(models[i]);
        if ((reads > 0) != bool(replacements[i])) return std::nullopt;
        const auto label = std::string(phase) + '-' + char('A' + i);
        const auto hash = sha256Hex(images[i].data(), images[i].size());
        std::printf("SHARED phase=%s model=%c reads=%llu sha256=%s\n",
            phase, int('A' + i), static_cast<unsigned long long>(reads), hash.c_str());
        std::ofstream raw(output / (label + ".rgba"), std::ios::binary);
        if (hash.empty() || !raw.write(reinterpret_cast<const char*>(images[i].data()),
            static_cast<std::streamsize>(images[i].size()))) return std::nullopt;
    }
    return images;
}

int probeSharedWeights(const std::wstring& runtime, const std::filesystem::path& output,
    const std::filesystem::path& resourceA, const std::filesystem::path& resourceB)
{
    std::filesystem::create_directories(output);
    veyra::Logger::instance().openFile((output / L"engine.log").wstring());
    const WeightVariants replacements{readWeightBlob(resourceA), readWeightBlob(resourceB)};
    if (!replacements[0] || !replacements[1]) return 2;
    const auto stock = captureSharedWeights(runtime, output, "stock", {});
    const auto onlyA = captureSharedWeights(runtime, output, "only-a", {replacements[0], {}});
    const auto onlyB = captureSharedWeights(runtime, output, "only-b", {WeightBlob{}, replacements[1]});
    const auto both = captureSharedWeights(runtime, output, "both", replacements);
    const auto restored = captureSharedWeights(runtime, output, "restored", {});
    if (!stock || !onlyA || !onlyB || !both || !restored) return 1;

    const auto aChanged = comparePixels((*stock)[0], (*onlyA)[0]).changed;
    const auto bChanged = comparePixels((*stock)[1], (*onlyB)[1]).changed;
    const bool aIsolated = (*stock)[0] == (*onlyB)[0] && (*onlyA)[0] == (*both)[0];
    const bool bIsolated = (*stock)[1] == (*onlyA)[1] && (*onlyB)[1] == (*both)[1];
    const bool reverted = *restored == *stock;
    const bool passed = aChanged > 0 && bChanged > 0 && aIsolated && bIsolated && reverted;
    std::printf("SHARED_RESULT pass=%d aChanged=%zu bChanged=%zu aIsolated=%d bIsolated=%d restored=%d\n",
        passed, aChanged, bChanged, aIsolated, bIsolated, reverted);
    return passed ? 0 : 1;
}

} // namespace

// Test-only runtime contract probe. Readbacks/waits never enter playback.
// Compare explicit hints with the same input/resources after warmup; do not
// infer enum meaning from a preset name or from an unprocessed black image.
int wmain(int argc,wchar_t** argv) {
    using namespace nrperf;
    if (argc > 3 && std::wstring_view(argv[3]) == L"axis-sweep") return axisSweepMain(argc, argv);
    // Extra modes: runtime-dir output-dir A|B|original-a resource, or
    // runtime-dir output-dir shared-ab resourceA resourceB.
    if (argc == 6 && std::wstring_view(argv[3]) == L"shared-ab")
        return probeSharedWeights(argv[1], argv[2], argv[4], argv[5]);
    if (argc == 5) {
        const std::wstring_view model(argv[3]);
        if (model == L"A") return probeWeights(argv[1], argv[2], WeightModel::A, 1, argv[4]);
        if (model == L"B") return probeWeights(argv[1], argv[2], WeightModel::B, 2, argv[4]);
        if (model == L"original-a") return probeWeights(argv[1], argv[2], WeightModel::A, 0, argv[4]);
        return 2;
    }
    if(argc!=3)return 2;
    const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
    Logger::instance().openFile((out/L"engine.log").wstring());
    Session s;if(!s.init(argv[1]))return 2;
    bool pass=true;std::ofstream csv(out/L"presets.csv");
    csv<<"run,preset,medianEvaluateMs,changedPixels,nonBlackPixels\n";
    const int32_t presets[]={0,1,2,2,1};
    for(unsigned run=0;run<std::size(presets);++run){
        Feature f(s);if(!f.create(s.ring,1920,1080,presets[run])||
            !f.textures(s.ring,1920,1080,1920,1080))return 2;
        std::vector<double> times;
        for(unsigned frame=0;frame<30;++frame){
            if(!f.evaluate(s.ring,1920,1080,frame==0))return 2;
            if(frame>=10)times.push_back(f.lastGpuEvaluateMs);
        }
        auto pixels=f.read(s.ring);if(pixels.size()!=size_t(1920)*1080*4)return 2;
        uint64_t changed=0,nonBlack=0;
        for(size_t i=0;i<pixels.size();i+=4){
            changed+=pixels[i]!=17||pixels[i+1]!=23||pixels[i+2]!=29;
            nonBlack+=pixels[i]+pixels[i+1]+pixels[i+2]>15;
        }
        std::sort(times.begin(),times.end());const double median=times[times.size()/2];
        csv<<run<<','<<presets[run]<<','<<median<<','<<changed<<','<<nonBlack<<'\n';csv.flush();
        std::ofstream raw(out/(L"preset-"+std::to_wstring(run)+L".rgba"),std::ios::binary);
        raw.write(reinterpret_cast<const char*>(pixels.data()),std::streamsize(pixels.size()));
        std::printf("PRESET run=%u hint=%d medianGpuMs=%.6f changed=%llu nonBlack=%llu\n",
            run,presets[run],median,changed,nonBlack);
        pass=pass&&median>0&&changed>size_t(1920)*1080/2&&nonBlack>size_t(1920)*1080/2;
    }
    s.ring.drainQueue();Microsoft::WRL::ComPtr<ID3D12InfoQueue> debug;unsigned errors=0;
    if(!hrOK(s.device.device()->QueryInterface(IID_PPV_ARGS(&debug)),"Debug.Query"))return 2;
    for(UINT64 i=0;i<debug->GetNumStoredMessages();++i){SIZE_T n=0;debug->GetMessage(i,nullptr,&n);
        std::vector<uint8_t> data(n);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());
        if(!hrOK(debug->GetMessage(i,m,&n),"Debug.Read"))return 2;
        if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){++errors;std::printf("DEBUG_ERROR %s\n",m->pDescription);}}
    const auto removed=s.device.device()->GetDeviceRemovedReason();
    std::printf("RESULT pass=%d debugErrors=%u deviceRemoved=0x%08X\n",pass,errors,unsigned(removed));
    return pass&&errors==0&&SUCCEEDED(removed)?0:1;
}
