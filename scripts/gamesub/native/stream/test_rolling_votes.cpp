// Independent brute-force recount against a changing stream (including repeated postings).
#include "rolling_votes.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <tuple>
using namespace gs_stream;
static void check(bool ok) { if(!ok) { std::fputs("rolling vote mismatch\n",stderr); std::abort(); } }
struct Hit { int track,offset,anchor,end,hash; };
int main() {
    RollingVotes rolling(16,6); std::vector<Hit> history;
    std::mt19937 rng(42);
    for(int now=0;now<160;++now) {
        for(int i=0;i<20;++i) {
            int age=int(rng()%4), anchor=std::max(0,now-age), track=int(rng()%4);
            int offset=int(rng()%20), h=int(rng()%9);
            auto add=[&] { history.push_back({track,offset,anchor,now,h}); rolling.add(track,anchor+offset,anchor,now,h); };
            add(); if(i%3==0)add();
        }
        rolling.advance(now);
        auto actual=rolling.top(now,3,3);
        using Row=std::tuple<int,int,int,int,int,int,int,int>;
        std::vector<Row> expected;
        for(int t=0;t<4;++t) for(int d=0;d<20;++d) {
            std::set<std::tuple<int,int,int>> votes; std::set<int> hashes,ends,closed;
            int first=10000,last=-1,newest=-1;
            for(auto v:history) if(v.track==t && v.anchor>=now-16 && std::abs(v.offset-d)<=1) {
                closed.insert(v.offset); hashes.insert(v.hash);votes.insert({v.hash,v.anchor,v.end});
                if(v.end>=now-6)ends.insert(v.end);
                first=std::min(first,v.anchor);last=std::max(last,v.anchor);newest=std::max(newest,v.end);
            }
            if ((!closed.count(d) && closed.size()<2) || hashes.size()<3 || ends.empty())continue;
            expected.emplace_back(-int(hashes.size()),-int(votes.size()),-int(ends.size()),-newest,t,d,first,last);
        }
        std::sort(expected.begin(),expected.end()); std::vector<Row> selected;
        for(auto r:expected) {
            bool dup=false;for(auto s:selected)if(std::get<4>(s)==std::get<4>(r) && std::abs(std::get<5>(s)-std::get<5>(r))<=4)dup=true;
            if(!dup)selected.push_back(r);
            if(selected.size()==3)break;
        }
        check(actual.size()==selected.size());
        for(size_t i=0;i<actual.size();++i){
            auto r=actual[i];
            check(selected[i]==Row{-int(r.distinct_hashes),-int(r.votes),-int(r.fresh_ends),-int(r.latest_end),int(r.track),int(r.offset_frames),int(r.first_anchor),int(r.last_anchor)});
        }
    }
    RollingVotes limited(4,2,2);limited.add(1,7,1,1,42);limited.add(1,7,1,1,42);limited.add(1,8,2,2,43);
    limited.advance(2);check(!limited.complete() && limited.top(2,1,3).empty());
    limited.advance(7);check(limited.complete() && limited.size()==0);
    limited.add(1,1,7,7,1);check(limited.top(7,1,3)[0].offset_frames==-6);
    limited.reset();check(limited.size()==0 && limited.complete());
    puts("rolling votes match independent exhaustive recount at 160 consecutive windows; capacity/reset OK");
}
