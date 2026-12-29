#pragma once

// Area frame generation: every area of the picture is brought to the output rate from the
// rhythm it is drawn on. AreaFgEye measures, AreaFgRules decides which area has which
// rhythm, DLSS or VFG fills in the pictures between two drawings, AreaFgMix puts them together.
// Figures of all rhythms go through it together: first each is brought to the place it has
// at the times of the source pictures, then one pair of such pictures serves all of them.
// Of every step of a figure some filled pictures are looked at before the step is shown
// (AreaFgSpot): with pieces that look like nothing in the drawings it keeps the original.
// Pictures come out kDelay pictures after they went in: the rhythm is only known afterwards.
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>

#include "AreaFgEye.h"
#include "AreaFgRules.h"

namespace veyra::pipeline {

class AreaFg {
public:
    static constexpr int kDelay = AreaFgRules::kDelay + 1;      // one more until the measurements are back
    struct Desc {
        ngx::NgxCoreHost* core = nullptr;
        unsigned width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        bool hdr = false;                                       // 10 bit PQ
        std::filesystem::path model;
        int lanes = 5;                                          // DLSS instances
        VfgAmdDmlBackend* vfg = nullptr;                        // instead of DLSS; has to outlast this
        unsigned most = 5;                                      // pictures per interval, with the original
    };
    AreaFg() = default;
    ~AreaFg();
    AreaFg(const AreaFg&) = delete;
    AreaFg& operator=(const AreaFg&) = delete;

    // `run` records one list with the given function, submits it and waits (set-up only).
    using Run = std::function<bool(const std::function<bool(ID3D12GraphicsCommandList*)>&)>;
    bool create(ID3D12Device* device, const Desc& desc, const Run& run);

    // Takes the next picture (state COPY_SOURCE); `first` starts over after a jump.
    bool push(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, bool first);
    // After every list with push() or prepare() was submitted: the worker waits for it and decides.
    void submitted(ID3D12Fence* fence, uint64_t value);

    // The interval that can be shown now, after at least kDelay more pictures; -1 = not yet.
    int64_t interval() const { return pushed_ - 1 - kDelay; }
    // Waits until that interval is decided (normally long done). `times` as for compose(); `check` false:
    // nothing between its pictures will be shown. Pictures of the interval with a time above 0 need another
    // list after this one was submitted.
    bool prepare(AreaFgList& list, const std::vector<double>& times, bool check);
    // The picture at times[i] (0 <= time < 1, ascending) of the interval into `target` (state
    // UNORDERED_ACCESS). The others are named because several of a pair are made for less.
    bool compose(AreaFgList& list, const std::vector<double>& times, size_t i, ID3D12Resource* target);
    // The original picture at the start of the interval into `target` (state COPY_DEST).
    bool plain(ID3D12GraphicsCommandList* list, ID3D12Resource* target);
    // The original picture n steps after the start.
    ID3D12Resource* original(int64_t n) const { return pictures_[size_t(n % kPictures)].Get(); }

    const AreaFgDecision& decision() const { return decision_; }
    AreaFgGpu& gpu() { return gpu_; }
    uint64_t generated() const { uint64_t n = 0; for (auto& l : lanes_) n += l->evaluations(); return n; }
    uint64_t givenBack() const { return givenBack_; }              // intervals with a step that kept the original
    uint64_t primings() const { uint64_t n = 0; for (auto& l : lanes_) n += l->primings(); return n; }
    double decideMilliseconds() const { return decideMs_; }

private:
    static constexpr int kPictures = kDelay + 5;                // two before the interval, one spare
    // How a time between two pictures is reached: place index/count of the pair, and for DLSS with
    // fine > 0 from there place fineIndex/fine on the way to the next one (a second round).
    struct Route { int count = 1, index = 0, fine = 0, fineIndex = 0; bool operator==(const Route&) const = default; };
    static Route route(double t);
    Route inStep(int gap, int p) const;
    std::vector<Route> routes(const std::vector<double>& times) const;
    // A picture between originals a and a + gap; `clean`: without the figures that keep the original.
    // gap 0: between the two pictures of figures() of interval a.
    struct Between { int64_t a = -1; bool clean = false; int gap = 0; Route way; bool operator==(const Between&) const = default; };
    struct Cached { ComPtr<ID3D12Resource> texture; Between what; uint64_t key = 0, used = 0; };
    struct Parts { std::array<ID3D12Resource*, 7> from{}; ID3D12Resource* clean = nullptr; };
    struct Job { ComPtr<ID3D12Fence> fence; uint64_t value; bool measured; int64_t checked; int looked; bool finished; };

    bool wait(std::unique_lock<std::mutex>& lock, const std::function<bool()>& done, double* spent = nullptr);
    bool upload(ID3D12GraphicsCommandList* list);
    bool look(AreaFgList& list, const std::vector<double>& times);
    // What the check left of the decision, before the first picture inside the interval.
    bool confirm(ID3D12GraphicsCommandList* list);
    size_t ahead(const std::vector<Route>& ways) const;
    // The pictures compose() puts together at ways[i], and doing so.
    bool parts(AreaFgList& list, const std::vector<Route>& ways, size_t i, Parts& out);
    bool draw(ID3D12GraphicsCommandList* list, const Parts& p, ID3D12Resource* target);

    // From the store, or made now; `key` names the picture for the lanes.
    ID3D12Resource* between(AreaFgList& list, const Between& what, uint64_t& key);
    bool generate(AreaFgList& list, ID3D12Resource* a, uint64_t ka, ID3D12Resource* b, uint64_t kb, double end, unsigned count, unsigned index, ID3D12Resource* out);
    // At ways[i] of an interval (gap 1: the originals, 0: the figures); what is missing is made for the following ones too.
    ID3D12Resource* at(AreaFgList& list, int gap, bool clean, const std::vector<Route>& ways, size_t i, size_t ahead);
    // All figures where they are at the start and at the end of the interval, each on its own rhythm.
    bool figures(AreaFgList& list);
    bool hasFigures() const;
    size_t kinds() const { return size_t(decision_.used[1] > 0) + (decision_.clean ? 1 : 0) + (hasFigures() ? 1 : 0); }
    ID3D12Resource* source(ID3D12GraphicsCommandList* list, int64_t n, bool clean) { return clean ? cleaned(list, n) : original(n); }
    ID3D12Resource* cleaned(ID3D12GraphicsCommandList* list, int64_t n);
    uint64_t keyOf(int64_t n, bool clean) const { return (uint64_t(clean) << 59) + (generation_ << 40) + uint64_t(n) + 1; }
    void work();
    void stop();

    Desc desc_;
    AreaFgGpu gpu_;
    AreaFgEye eye_;
    AreaFgRules rules_;
    std::vector<std::unique_ptr<AreaFgLane>> lanes_;            // several, each stays on one rhythm
    std::vector<double> laneEnd_;                               // source time each has reached
    std::array<ComPtr<ID3D12Resource>, kPictures> pictures_;
    std::vector<Cached> cache_;
    const Parts* gathering_ = nullptr;                          // its pictures must stay until they are drawn
    std::array<ComPtr<ID3D12Resource>, 3> clean_;
    std::array<int64_t, 3> cleanOf_{ -1, -1, -1 };
    // The classes of the figures with what is around them, 960x540, and the two pictures made with them.
    ComPtr<ID3D12Resource> around_;
    std::array<ComPtr<ID3D12Resource>, 2> figures_;
    std::array<uint64_t, 2> figuresKey_{};
    uint64_t figuresBefore_ = 0;                                // the end of the interval before
    int64_t figuresOf_ = -1;
    std::vector<uint8_t> spread_;                               // what `around_` holds
    std::array<ComPtr<ID3D12Resource>, 5> holes_;
    std::vector<ComPtr<ID3D12Resource>> down_, up_;             // colours around the holes, coarse to fine
    ComPtr<ID3D12Resource> beside_, share_;
    std::array<ComPtr<ID3D12Resource>, 2> stray_;
    ComPtr<ID3D12Resource> depth_, motion_, scratch_, classes_;
    std::array<ComPtr<ID3D12Resource>, 8> upload_;
    std::array<ComPtr<ID3D12Resource>, 3> middle_;              // 480x270, one filled picture of a step, per gap
    ComPtr<ID3D12Resource> middleGray_, marks_;
    static constexpr size_t kLooks = 4;
    std::array<ComPtr<ID3D12Resource>, kLooks> spots_;
    std::array<ComPtr<ID3D12Resource>, 2> spotsBack_;
    ComPtr<ID3D12Resource> finished_;
    ComPtr<ID3D12PipelineState> shrink_, spot_, spotFinished_, mix_, cleanSmall_, cleanFull_, fillDown_, fillUp_, strayFirst_, strayAcross_, strayDown_;
    int64_t pushed_ = 0;
    uint64_t generation_ = 1, clock_ = 0, nextKey_ = 1, uploads_ = 0;
    AreaFgDecision decision_;
    bool confirmed_ = true, pushedNow_ = false, preparedNow_ = false;
    bool finishedNow_ = false;                                  // the finished picture too
    int lookedNow_ = 0;                                         // pictures looked at per step

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable wake_, done_;
    std::deque<Job> jobs_;
    std::deque<AreaFgDecision> decided_;
    AreaFgDecision open_, left_;                                // worker: being checked; what the check left of it
    int64_t settled_ = -1;                                      // last interval whose check is done
    int measuring_ = 0;                                         // measurements not read yet
    std::atomic<uint64_t> givenBack_ = 0;
    bool busy_ = false, quit_ = false, failed_ = false;
    HANDLE event_ = nullptr;
    double decideMs_ = 0, workMs_ = 0;
    // What the pictures since the last line in the log took, in milliseconds.
    struct Spent { double add = 0, decide = 0, settle = 0, check = 0, decision = 0; int64_t pictures = 0; uint64_t runs = 0; } spent_;
    void tell();
};

} // namespace veyra::pipeline
