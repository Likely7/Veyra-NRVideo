#include "veyra/ngx/NrModelWeights.h"

#include "veyra/FileIdentity.h"

#include <Windows.h>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {

using namespace veyra::ngx;

class WeightResources {
public:
    explicit WeightResources(const wchar_t* path)
        : module_(LoadLibraryExW(path, nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))
    {
        if (!module_)
            throw std::runtime_error("Cannot map NVIDIA test resources, Windows error " + std::to_string(GetLastError()));
    }

    WeightResources(const WeightResources&) = delete;
    WeightResources& operator=(const WeightResources&) = delete;

    ~WeightResources() { FreeLibrary(module_); }

    std::span<const uint8_t> get(const wchar_t* name) const
    {
        const HRSRC resource = FindResourceW(module_, name, MAKEINTRESOURCEW(10));
        const HGLOBAL memory = resource ? LoadResource(module_, resource) : nullptr;
        const auto* data = memory ? static_cast<const uint8_t*>(LockResource(memory)) : nullptr;
        if (!data)
            throw std::runtime_error("Missing NVIDIA test weight resource");
        return {data, SizeofResource(module_, resource)};
    }

private:
    HMODULE module_ = nullptr;
};

void check(bool condition, std::string_view detail)
{
    if (!condition)
        throw std::runtime_error(std::string(detail));
}

std::string digest(std::span<const uint8_t> bytes)
{
    return veyra::sha256Hex(bytes.data(), bytes.size());
}

uint64_t readLength(std::span<const uint8_t> bytes, size_t at)
{
    uint64_t length = 0;
    std::memcpy(&length, bytes.data() + at, sizeof(length));
    return length;
}

struct Payload {
    std::string_view name;
    size_t offset;
    size_t bytes;
};

struct Archive {
    std::vector<std::pair<size_t, size_t>> metadata;
    std::vector<Payload> payloads;
};

Archive readArchive(std::span<const uint8_t> stock, size_t expectedTensors)
{
    Archive archive;
    archive.metadata.emplace_back(0, sizeof(uint64_t));
    size_t cursor = sizeof(uint64_t);
    while (cursor < stock.size()) {
        const size_t nameEnd = cursor + 8 + readLength(stock, cursor);
        const size_t dataStart = nameEnd + 28;
        const size_t dataEnd = dataStart + readLength(stock, nameEnd + 16);
        const size_t recordEnd = nameEnd + 8 + readLength(stock, nameEnd);
        check(dataStart <= dataEnd && dataEnd < recordEnd && recordEnd <= stock.size(),
            "Bad weight test fixture envelope");
        archive.metadata.emplace_back(cursor, dataStart - cursor);
        archive.metadata.emplace_back(dataEnd, recordEnd - dataEnd);
        archive.payloads.push_back({
            {reinterpret_cast<const char*>(stock.data() + cursor + 8), nameEnd - cursor - 8},
            dataStart, dataEnd - dataStart});
        cursor = recordEnd;
    }
    check(archive.payloads.size() == expectedTensors, "Wrong stock tensor count");
    return archive;
}

void writeChanges(std::ostream& csv, std::span<const uint8_t> stock, const Archive& archive,
    std::span<const uint8_t> edited)
{
    std::string names;
    size_t changedBytes = 0;
    for (const auto& payload : archive.payloads) {
        const auto source = stock.subspan(payload.offset, payload.bytes);
        const auto target = edited.subspan(payload.offset, payload.bytes);
        if (std::memcmp(source.data(), target.data(), payload.bytes) == 0)
            continue;
        if (!names.empty())
            names += '|';
        names += payload.name;
        for (size_t index = 0; index < source.size(); ++index)
            changedBytes += source[index] != target[index];
    }
    csv << ',' << changedBytes << ',' << names;
}

void checkChanged(const NrWeightEditResult& edit, std::span<const uint8_t> stock,
    const Archive& archive, const NrWeightAxisSpec& axis, float value)
{
    const std::string context = "Axis " + std::to_string(axis.id) + " " + std::string(axis.key) +
        " at " + std::to_string(value);
    check(edit.error.empty(), context + " failed: " + edit.error);
    check(edit.bytes && edit.bytes->size() == stock.size(), context + " returned an invalid buffer");
    check(std::memcmp(stock.data(), edit.bytes->data(), stock.size()) != 0, context + " changed no weights");
    for (const auto& [offset, bytes] : archive.metadata) {
        check(std::memcmp(stock.data() + offset, edit.bytes->data() + offset, bytes) == 0,
            context + " changed a serialized tensor header");
    }
}

NrWeightEditResult applyOne(std::span<const uint8_t> stock, NrWeightModel model, uint16_t id, float value)
{
    const std::array recipe{NrWeightAxisValue{id, value}};
    return editNrModelWeights(stock, model, recipe);
}

void checkRejected(const NrWeightEditResult& result)
{
    check(!result.bytes && !result.error.empty(), "Invalid input should return an error without a snapshot");
}

void checkStock(const NrWeightEditResult& result)
{
    check(!result.bytes && result.error.empty(), "Neutral recipe should use the original resource");
}

struct Reference {
    uint16_t axis;
    float value;
    std::string_view hash;
};

constexpr std::array kReferencesA{
    Reference{149, .9f, "D9FC2547EACEFBA40ED2AB1E5C26E9D68AFB96F1EFDC6FB9B22B021B2A1432E0"},
    Reference{152, .9f, "0DF60FD17D7E920356081B71E0C46D03D5CBAF6342A8D2485B326777C6486B79"},
    Reference{304, .9f, "3D82CF32644F6609D88A9D38D546047B6815D6BA36180B0BBF6B473866B76B67"},
    Reference{335, .9f, "EFA50A4CA38255ABC7C7A41EF87EB7067914B0D9A0D9E2B1592EEE4E62483B28"},
    Reference{342, .9f, "91FFB6D87040CCE2394FCF88B6730C41FFB93B41EB8BF9D7EBF3700802D6CF3D"},
    Reference{374, .9f, "72EC6B43F5A761E939680ECFB41F73B5F91EF445DC0756BF996CF273F06095B2"},
    Reference{436, .9f, "982275E3593E5F3D5516FA51C57F4983C24CF7B3F5AB63FB6330AA16B7A203C9"},
};

constexpr std::array kReferencesB{
    Reference{442, .9f, "0F136C5DA1EC7A2E49CA2DAA8C9FF5EE06B1B77BD66F59DBED72B5D996234EA0"},
    Reference{445, .9f, "F2F3A70F0FC8BFECBA2B805F6E4D852F00F2CDF264BCBC3D749C1D1C66610205"},
    Reference{470, .9f, "230B3328FFDD910C28973BDD8FD137B3C8B8DC1C24D066ED3ACAC0170E5691DB"},
    Reference{481, .9f, "C3F85478BF99363F611B33CD74B4D07E53EF095A9059828B0F8496E8CFF9520D"},
    Reference{501, .9f, "DF373BB630C8EC150AC584FE8C6DE17B44DCDBA38CCEAE91D2D9A19CF9AF3726"},
    Reference{522, .9f, "8E4D0A6B050B296037D439BCCAB03A20CCF9A371554F2218FA6F9D817C436CDE"},
};

void testModel(std::span<const uint8_t> stock, NrWeightModel model, size_t count, size_t tensorCount,
    uint16_t outputAxis, std::span<const Reference> references, std::ostream* csv)
{
    check(identifyNrWeightModel(stock) == model, "Wrong stock weight model");
    const auto before = digest(stock);
    const auto archive = readArchive(stock, tensorCount);
    const auto axes = nrWeightAxes(model);
    const char modelName = model == NrWeightModel::A ? 'A' : 'B';
    check(axes.size() == count, "Wrong number of NR axes");

    std::vector<NrWeightAxisValue> neutral;
    uint16_t previous = 0;
    for (const auto& axis : axes) {
        check(axis.id > previous && axis.model == model && axis.supported &&
            !axis.key.empty() && !axis.label.empty() && axis.minimum < axis.neutral && axis.neutral < axis.maximum,
            "Invalid axis specification");
        previous = axis.id;
        neutral.push_back({axis.id, axis.neutral});
    }
    checkStock(editNrModelWeights(stock, model, neutral));
    checkStock(editNrModelWeights(stock, model, {}));

    for (const auto& axis : axes) {
        if (csv) {
            *csv << modelName << ',' << axis.id << ',' << axis.key << ',' << axis.label
                 << ',' << axis.minimum << ',' << axis.neutral << ',' << axis.maximum;
        }
        for (const float endpoint : {axis.minimum, axis.maximum}) {
            const auto edited = applyOne(stock, model, axis.id, endpoint);
            checkChanged(edited, stock, archive, axis, endpoint);
            if (csv)
                writeChanges(*csv, stock, archive, *edited.bytes);
        }
        if (csv)
            *csv << '\n';
    }

    for (const auto& reference : references) {
        const auto edit = applyOne(stock, model, reference.axis, reference.value);
        check(edit.bytes && digest(*edit.bytes) == reference.hash,
            "Axis " + std::to_string(reference.axis) + " differs from the independently measured fixture");
    }

    const auto first = axes.front();
    const auto second = axes[1];
    const std::array combined{NrWeightAxisValue{first.id, 0.7f}, NrWeightAxisValue{second.id, -0.35f}};
    const std::array reversed{combined[1], combined[0]};
    {
        const auto out1 = editNrModelWeights(stock, model, combined);
        const auto out2 = editNrModelWeights(stock, model, reversed);
        check(out1.bytes && out2.bytes && *out1.bytes == *out2.bytes,
            "Reordering overlapping conditioning axes changed their output");
    }

    const std::array duplicate{combined[0], combined[0]};
    checkRejected(editNrModelWeights(stock, model, duplicate));
    checkRejected(applyOne(stock, model, first.id, std::numeric_limits<float>::quiet_NaN()));
    checkRejected(applyOne(stock, model, first.id, std::numeric_limits<float>::infinity()));
    checkRejected(applyOne(stock, model, first.id, first.maximum + 0.01f));
    checkRejected(applyOne(stock, model, first.id, first.minimum - 0.01f));
    checkRejected(applyOne(stock, model, model == NrWeightModel::A ? 437 : 143, 0.4f));
    checkRejected(applyOne(stock.first(stock.size() - 1), model, outputAxis, 0.9f));
    check(!identifyNrWeightModel(stock.first(stock.size() - 1)), "Truncated input matched a model");
    {
        auto corrupted = std::vector<uint8_t>(stock.begin(), stock.end());
        corrupted[corrupted.size() / 2] ^= 1;
        checkRejected(applyOne(corrupted, model, outputAxis, 0.9f));
    }
    checkStock(editNrModelWeights(stock, model, neutral));
    check(digest(stock) == before, "An edit mutated the original resource");
    std::cout << "Model " << modelName << ": " << count
              << " axes, both endpoints, original archive unchanged" << std::endl;
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2 || argc > 4) {
        std::cerr << "Usage: veyra_nr_model_weight_codec_tests SF-NR.dll [original-NR.dll [axis-results.csv]]\n";
        return 2;
    }

    try {
        const WeightResources sf(argv[1]);
        const auto stockA = sf.get(L"WEIGHTS_HT");
        const auto stockB = sf.get(L"WEIGHTS_CC_SMALL_FP8");
        std::ofstream csv;
        if (argc == 4) {
            csv.open(std::filesystem::path(argv[3]), std::ios::binary);
            check(csv.is_open(), "Cannot open the axis results file");
            csv << "model,id,key,label,minimum,neutral,maximum,minChangedBytes,minChangedTensors,"
                   "maxChangedBytes,maxChangedTensors\n";
        }
        testModel(stockA, NrWeightModel::A, 168, 153, 152, kReferencesA, csv.is_open() ? &csv : nullptr);
        testModel(stockB, NrWeightModel::B, 86, 77, 445, kReferencesB, csv.is_open() ? &csv : nullptr);
        checkRejected(applyOne(stockB, NrWeightModel::A, 152, 0.9f));
        checkRejected(applyOne(stockA, NrWeightModel::B, 445, 0.9f));
        if (argc >= 3) {
            const WeightResources original(argv[2]);
            const auto stockOriginal = original.get(L"WEIGHTS_HT");
            check(identifyNrWeightModel(stockOriginal) == NrWeightModel::A && digest(stockOriginal) == digest(stockA),
                "Original runtime and SF use different model A archives");
            std::cout << "Original runtime model A matches SF model A" << std::endl;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
