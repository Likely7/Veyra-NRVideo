// One instance per logical index and audio view. Times use absolute hop frames.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gs_stream {
struct Rank {
    uint32_t track;
    int64_t offset_frames;
    uint32_t votes, distinct_hashes, fresh_ends;
    int64_t first_anchor, last_anchor, latest_end;
};

class RollingVotes {
    struct Key {
        uint32_t track;
        int64_t offset;
        bool operator==(const Key&) const = default;
    };
    static size_t mix(uint64_t x) {
        x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27; x *= 0x94d049bb133111ebULL;
        return size_t(x ^ (x >> 31));
    }
    struct KeyHash {
        size_t operator()(const Key& k) const { return mix(uint64_t(k.offset) ^ (uint64_t(k.track) * 0x9e3779b97f4a7c15ULL)); }
    };
    struct Landmark {
        uint32_t hash;
        int64_t anchor, end;
        bool operator==(const Landmark&) const = default;
    };
    struct LandmarkHash {
        size_t operator()(const Landmark& p) const { return mix(uint64_t(p.anchor) ^ (uint64_t(p.hash) << 27) ^ mix(uint64_t(p.end))); }
    };
    struct Node { Key key; Landmark lm; Node *prev, *next; };
    struct Cell { Node* head = nullptr; uint32_t count = 0; };
    using Cells = std::unordered_map<Key,Cell,KeyHash>;
    Cells cells_;
    // Target peaks can finalize out of anchor order. Expire by *anchor*
    // rather than arrival order; deque end insertions preserve node addresses.
    std::map<int64_t,std::deque<Node>> by_anchor_;
    size_t size_ = 0, budget_;
    int window_, fresh_;
    int64_t now_ = 0, dropped_anchor_ = -1;
    static constexpr int64_t max_frame_ = std::numeric_limits<int64_t>::max()/4;
    const Cell* cell(Key k) const {
        auto it = cells_.find(k); return it == cells_.end() ? nullptr : &it->second;
    }
public:
    RollingVotes(int window_frames, int fresh_frames=26, size_t budget=2000000)
        :budget_(budget),window_(window_frames),fresh_(fresh_frames) {
        if (window_ <= 0 || fresh_ < 0 || !budget_) throw std::invalid_argument("invalid rolling window or capacity");
    }
    RollingVotes(const RollingVotes&)=delete;
    RollingVotes& operator=(const RollingVotes&)=delete;
    RollingVotes(RollingVotes&&) noexcept = default;
    RollingVotes& operator=(RollingVotes&&) noexcept = default;
    void reset() { cells_.clear(); by_anchor_.clear(); size_=0; now_=0; dropped_anchor_=-1; }
    bool complete() const { return dropped_anchor_ < 0 || dropped_anchor_ < now_-window_; }
    size_t size() const { return size_; }
    void advance(int64_t now_frame) {
        if (now_frame<now_ || now_frame>max_frame_) throw std::invalid_argument("discontinuous rolling clock; reset required");
        now_=now_frame;
        while (!by_anchor_.empty() && by_anchor_.begin()->first < now_-window_) {
            auto bucket=by_anchor_.begin();
            for (Node& entry : bucket->second) {
                auto i=cells_.find(entry.key);
                if (entry.prev) entry.prev->next=entry.next; else i->second.head=entry.next;
                if (entry.next) entry.next->prev=entry.prev;
                if (!--i->second.count) cells_.erase(i);
                --size_;
            }
            by_anchor_.erase(bucket);
        }
    }
    void add(uint32_t track,int32_t reference_anchor,int64_t query_anchor,int64_t query_end,uint32_t hash) {
        if (reference_anchor<0 || query_anchor<0 || query_end<query_anchor || query_end>max_frame_)
            throw std::invalid_argument("invalid landmark coordinates");
        if (query_anchor<now_-window_) return;
        if (size_>=budget_) { dropped_anchor_=std::max(dropped_anchor_,query_anchor); return; }
        const Key key{track,int64_t(reference_anchor)-query_anchor};
        auto& c=cells_[key];
        auto& n=by_anchor_[query_anchor].emplace_back(Node{key,{hash,query_anchor,query_end},nullptr,c.head});
        if (c.head) c.head->prev=&n;
        c.head=&n; ++c.count; ++size_;
    }
    std::vector<Rank> top(int64_t now_frame,unsigned min_votes,unsigned max_candidates) const {
        return top_if(now_frame,min_votes,max_candidates,[](uint32_t,int64_t){return true;});
    }
    template<class Valid>
    std::vector<Rank> top_if(int64_t now_frame,unsigned min_votes,unsigned max_candidates, Valid valid) const {
        if (now_frame!=now_ || !min_votes) throw std::invalid_argument("advance to query time before ranking");
        if (!complete() || !max_candidates) return {};
        struct Center { Key key; const Cell* bins[3]; uint64_t upper; };
        std::vector<Center> centers;
        auto submit=[&](Key key,const Cell* a,const Cell* b,const Cell* c){
            uint64_t raw=uint64_t(a?a->count:0)+(b?b->count:0)+(c?c->count:0);
            if(raw>=min_votes && valid(key.track,key.offset)) centers.push_back({key,{a,b,c},raw});
        };
        for (const auto& kv:cells_) {
            const auto [t,d]=kv.first;
            auto left=cell({t,d-1}), right=cell({t,d+1});
            submit({t,d},left,&kv.second,right);
            if (!right) if(auto r2=cell({t,d+2})) submit({t,d+1},&kv.second,nullptr,r2);
        }
        std::sort(centers.begin(),centers.end(),[](const Center& a,const Center& b){return a.upper>b.upper;});
        std::vector<Rank> good;
        std::vector<Landmark> landmarks;
        std::vector<int64_t> ends;
        // A score from each of K distinct tracks certifies K survivors even
        // after suppressing nearby offsets within a track. An unscanned bin is
        // skipped only if its raw posting count cannot tie that lower bound.
        std::unordered_map<uint32_t,unsigned> best_by_track;
        std::set<std::pair<unsigned,uint32_t>> leaders;
        auto stronger=[](const Landmark& a,const Landmark& b){
            return std::tie(a.hash,a.anchor,a.end)<std::tie(b.hash,b.anchor,b.end);
        };
        for (const auto& center:centers) {
            if(leaders.size()==max_candidates && center.upper<leaders.begin()->first)break;
            landmarks.clear();ends.clear();
            for(auto c:center.bins) if(c) for(auto n=c->head;n;n=n->next)
                if(n->lm.end<=now_)landmarks.push_back(n->lm);
            std::sort(landmarks.begin(),landmarks.end(),stronger);
            landmarks.erase(std::unique(landmarks.begin(),landmarks.end()),landmarks.end());
            Rank r{center.key.track,center.key.offset,uint32_t(landmarks.size()),0,0,max_frame_,0,0};
            uint64_t prev=uint64_t(1)<<32;
            for(const auto& l:landmarks) {
                r.distinct_hashes+=l.hash!=prev;prev=l.hash;
                if(l.end>=now_-fresh_)ends.push_back(l.end);
                r.first_anchor=std::min(r.first_anchor,l.anchor);
                r.last_anchor=std::max(r.last_anchor,l.anchor);
                r.latest_end=std::max(r.latest_end,l.end);
            }
            if(r.distinct_hashes<min_votes || ends.empty())continue;
            std::sort(ends.begin(),ends.end());
            r.fresh_ends=uint32_t(std::unique(ends.begin(),ends.end())-ends.begin());
            good.push_back(r);
            auto& best=best_by_track[r.track];
            if(r.distinct_hashes>best){
                leaders.erase({best,r.track});best=r.distinct_hashes;leaders.emplace(best,r.track);
                if(leaders.size()>max_candidates)leaders.erase(leaders.begin());
            }
        }
        std::sort(good.begin(),good.end(),[](const Rank& a,const Rank& b){
            if(a.distinct_hashes!=b.distinct_hashes)return a.distinct_hashes>b.distinct_hashes;
            if(a.votes!=b.votes)return a.votes>b.votes;
            if(a.fresh_ends!=b.fresh_ends)return a.fresh_ends>b.fresh_ends;
            if(a.latest_end!=b.latest_end)return a.latest_end>b.latest_end;
            if(a.track!=b.track)return a.track<b.track;
            return a.offset_frames<b.offset_frames;
        });
        std::vector<Rank> result;
        for (auto r:good) {
            if (std::none_of(result.begin(),result.end(),[&](const Rank& old){
                return old.track==r.track && std::abs(old.offset_frames-r.offset_frames)<=4;
            })) result.push_back(r);
            if(result.size()>=max_candidates)break;
        }
        return result;
    }
};
} // namespace gs_stream
