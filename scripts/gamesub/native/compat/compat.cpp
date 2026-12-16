// Lossless candidate retrieval for the existing GameSub packed landmark index.
// The caller retains acoustic thresholds, temporal filtering and PCM verification.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _WIN32
#define GS_EXPORT extern "C" __declspec(dllexport)
#else
#define GS_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
constexpr std::uint32_t abi = 2;
struct Result {
    std::vector<std::uint64_t> centers;
    std::vector<std::uint64_t> hit_offsets;
    std::vector<std::int64_t> hit_pairs;  // hash, query time, in original insertion order
};
std::uint64_t unsigned_at(const void* data, std::uint32_t width, std::uint64_t index) {
    if (width == 2) return static_cast<const std::uint16_t*>(data)[index];
    if (width == 4) return static_cast<const std::uint32_t*>(data)[index];
    if (width == 8) return static_cast<const std::uint64_t*>(data)[index];
    throw std::invalid_argument("integer width");
}
// Every vote supporting an eligible center lies within two frames of
// every other supporting vote. Count an upper bound per 8-frame bucket,
// including the two adjacent frames on both sides. Collisions can only
// retain extra work. The exact sort and vote test below still own ranking.
void prune_sparse(std::vector<std::uint64_t>& keys, std::uint32_t minimum) {
    if (keys.size() < 8192 || minimum > 255) return;
    constexpr std::size_t size = 1 << 19;
    auto bin = [](std::uint64_t key) {
        return ((key>>3) ^ ((key>>32)*2654435761u)) & (size-1);
    };
    std::vector<unsigned char> counts(size);
    for (auto key : keys) {
        auto left = bin(key-2), right = bin(key+2);
        if (counts[left] < minimum) ++counts[left];
        if (left != right && counts[right] < minimum) ++counts[right];
    }
    std::size_t kept = 0;
    for (auto key : keys)
        if (counts[bin(key)] >= minimum) keys[kept++] = key;
    keys.resize(kept);
}

void sort_keys(std::vector<std::uint64_t>& keys) {
    if (keys.size() < 2048) { std::sort(keys.begin(), keys.end()); return; }
    // Stable integer radix passes retain exactly the ascending packed-key order.
    // No floating-point ranking or acoustic decisions move into this routine.
    constexpr std::size_t buckets = 2048;
    std::array<std::size_t, buckets> positions{};
    std::vector<std::uint64_t> scratch(keys.size());
    for (unsigned shift = 0; shift < 64; shift += 11) {
        positions.fill(0);
        for (auto key : keys) ++positions[(key >> shift) & (buckets - 1)];
        if (positions[(keys.front() >> shift) & (buckets - 1)] == keys.size()) continue;
        std::size_t sum = 0;
        for (auto& count : positions) { auto size = count; count = sum; sum += size; }
        for (auto key : keys) scratch[positions[(key >> shift) & (buckets - 1)]++] = key;
        keys.swap(scratch);
    }
}

struct Hit {
    std::int64_t hash;
    std::int64_t time;
    bool operator==(const Hit&) const = default;
};
struct HitHash {
    std::size_t operator()(const Hit& hit) const noexcept {
        return std::hash<std::int64_t>{}(hit.hash) ^
               (std::hash<std::int64_t>{}(hit.time) + 0x9e3779b9U +
                (std::hash<std::int64_t>{}(hit.hash) << 6));
    }
};
struct Query {
    std::int64_t hash;
    std::uint64_t posting_begin, posting_end, time_begin, time_end;
};
}

// C ABI uses fixed-width integers and opaque ownership, including on Windows x64.
struct GamesubCompatResultView {
    std::uint32_t abi_version;
    std::uint32_t reserved;
    std::uint64_t center_count;
    std::uint64_t hit_count;
    const std::uint64_t* centers;
    const std::uint64_t* hit_offsets;
    const std::int64_t* hit_pairs;
};

GS_EXPORT std::uint32_t gamesub_compat_abi_version() noexcept { return abi; }

GS_EXPORT int gamesub_compat_target_candidates(
    const void* counts, std::uint32_t count_width, std::uint64_t count_length,
    const void* offsets, std::uint32_t offset_width, std::uint64_t offset_length,
    const std::uint32_t* packed, std::uint64_t packed_length,
    std::uint32_t frame_bits, std::uint32_t cap,
    const std::int64_t* query_hashes, const std::uint64_t* query_offsets,
    std::uint64_t query_count, const std::int64_t* query_times, std::uint64_t time_count,
    std::uint32_t minimum_votes, std::uint32_t offset_limit, void** output) noexcept {
    if (output == nullptr) return 1;
    *output = nullptr;
    try {
        if (counts == nullptr || offsets == nullptr || packed == nullptr ||
            (query_count && (query_hashes == nullptr || query_offsets == nullptr)) ||
            (time_count && query_times == nullptr) ||
            (count_width != 2 && count_width != 4) ||
            (offset_width != 4 && offset_width != 8) ||
            offset_length != count_length + 1 || !frame_bits || frame_bits >= 32 ||
            !cap || minimum_votes < 3 || !offset_limit ||
            query_count > 1048576 || time_count > 16777216) return 1;
        if (query_count && (query_offsets[0] != 0 || query_offsets[query_count] != time_count)) return 1;
        const auto mask = (std::uint64_t{1} << frame_bits) - 1;
        std::vector<Query> queries;
        std::uint64_t total = 0;
        for (std::uint64_t i = 0; i < query_count; ++i) {
            const auto begin = query_offsets[i], end = query_offsets[i + 1];
            if (begin > end || end > time_count) return 1;
            for (auto j = begin; j < end; ++j) {
                if (query_times[j] < -(std::int64_t{1} << 30) ||
                    query_times[j] > (std::int64_t{1} << 30)) return 1;
            }
            const auto hash = query_hashes[i];
            if (hash < 0 || static_cast<std::uint64_t>(hash) >= count_length) continue;
            const auto count = unsigned_at(counts, count_width, static_cast<std::uint64_t>(hash));
            if (!count || count > cap || begin == end) continue;
            const auto a = unsigned_at(offsets, offset_width, static_cast<std::uint64_t>(hash));
            const auto b = unsigned_at(offsets, offset_width, static_cast<std::uint64_t>(hash) + 1);
            if (a > b || b > packed_length || b - a != count) return 1;
            if (count > (std::numeric_limits<std::uint64_t>::max() - total) / (end - begin)) return 1;
            total += count * (end - begin);
            queries.push_back({hash, a, b, begin, end});
        }
        auto result = std::make_unique<Result>();
        result->hit_offsets.push_back(0);
        if (!total) { *output = result.release(); return 0; }
        if (total > std::numeric_limits<std::size_t>::max() / sizeof(std::uint64_t)) return 1;
        std::vector<std::uint64_t> keys;
        keys.reserve(static_cast<std::size_t>(total));
        for (const auto& query : queries) {
            for (auto row = query.posting_begin; row < query.posting_end; ++row) {
                const std::uint64_t value = packed[row];
                const auto track = value >> frame_bits;
                const auto frame = value & mask;
                if (track >= (std::uint64_t{1} << 31)) return 1;
                const auto base = static_cast<std::int64_t>((track << 32) + frame + (std::uint64_t{1} << 31));
                for (auto t = query.time_begin; t < query.time_end; ++t)
                    keys.push_back(static_cast<std::uint64_t>(base - query_times[t]));
            }
        }
        prune_sparse(keys, minimum_votes);
        if (keys.empty()) { *output = result.release(); return 0; }
        sort_keys(keys);
        // Merge keys-1, keys, keys+1, retaining exactly the baseline ascending centers.
        std::vector<std::pair<std::uint64_t, std::uint64_t>> centers;
        centers.reserve(keys.size());
        std::size_t i = 0, j = 0, k = 0;
        const auto sentinel = std::numeric_limits<std::uint64_t>::max();
        while (i < keys.size() || j < keys.size() || k < keys.size()) {
            const auto a = i < keys.size() ? keys[i] - 1 : sentinel;
            const auto b = j < keys.size() ? keys[j] : sentinel;
            const auto c = k < keys.size() ? keys[k] + 1 : sentinel;
            const auto center = std::min({a, b, c});
            std::uint64_t count = 0;
            while (i < keys.size() && keys[i] - 1 == center) { ++i; ++count; }
            while (j < keys.size() && keys[j] == center) { ++j; ++count; }
            while (k < keys.size() && keys[k] + 1 == center) { ++k; ++count; }
            if (count >= minimum_votes) centers.emplace_back(center, count);
        }
        const auto retained = std::min(centers.size(), static_cast<std::size_t>(offset_limit));
        std::partial_sort(centers.begin(), centers.begin() + retained, centers.end(),
            [](const auto& left, const auto& right) {
                return left.second != right.second ? left.second > right.second : left.first < right.first;
            });
        centers.resize(retained);
        std::unordered_map<std::uint64_t, std::size_t> selected;
        // This is a prefilter only. selected.find still checks the full key.
        std::array<unsigned char, 65536> tracks{};
        for (const auto& center : centers) {
            selected.emplace(center.first, result->centers.size());
            tracks[(center.first >> 32) & 65535] = 1;
            result->centers.push_back(center.first);
        }
        std::vector<std::vector<Hit>> hits(centers.size());
        std::vector<std::unordered_set<Hit, HitHash>> seen(centers.size());
        // Preserve hash, posting row, query-time order before Python reconstructs each set.
        for (const auto& query : queries) {
            for (auto row = query.posting_begin; row < query.posting_end; ++row) {
                const std::uint64_t value = packed[row];
                const auto track = value >> frame_bits;
                if (!tracks[track & 65535]) continue;
                const auto frame = value & mask;
                const auto base = static_cast<std::int64_t>((track << 32) + frame + (std::uint64_t{1} << 31));
                for (auto t = query.time_begin; t < query.time_end; ++t) {
                    const auto position = static_cast<std::uint64_t>(base - query_times[t]);
                    for (int shift = -1; shift <= 1; ++shift) {
                        const auto found = selected.find(position + shift);
                        if (found == selected.end()) continue;
                        const Hit hit{query.hash, query_times[t]};
                        auto slot = found->second;
                        if (seen[slot].insert(hit).second) hits[slot].push_back(hit);
                    }
                }
            }
        }
        for (const auto& group : hits) {
            for (const auto& hit : group) {
                result->hit_pairs.push_back(hit.hash);
                result->hit_pairs.push_back(hit.time);
            }
            result->hit_offsets.push_back(result->hit_pairs.size() / 2);
        }
        *output = result.release();
        return 0;
    } catch (const std::bad_alloc&) { return 2; }
      catch (...) { return 3; }
}

GS_EXPORT int gamesub_compat_result_view(const void* handle, GamesubCompatResultView* view) noexcept {
    if (handle == nullptr || view == nullptr) return 1;
    const auto& result = *static_cast<const Result*>(handle);
    *view = {abi, 0, static_cast<std::uint64_t>(result.centers.size()),
        static_cast<std::uint64_t>(result.hit_pairs.size() / 2), result.centers.data(),
        result.hit_offsets.data(), result.hit_pairs.data()};
    return 0;
}
GS_EXPORT void gamesub_compat_result_free(void* handle) noexcept {
    delete static_cast<Result*>(handle);
}
