// NPC's original SQLite reads and landmark votes, without Python per-hit loops.
// SQLite is the player's existing runtime library; no private database format.
#include <algorithm>
#include <cstdint>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#define GS_EXPORT extern "C" __declspec(dllexport)
#else
#include <dlfcn.h>
#define GS_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
struct sqlite3;
struct sqlite3_stmt;
struct Sqlite {
#ifdef _WIN32
    HMODULE module=nullptr;
#else
    void* module=nullptr;
#endif
    int (*open)(const char*,sqlite3**,int,const char*)=nullptr;
    int (*close)(sqlite3*)=nullptr;
    int (*prepare)(sqlite3*,const char*,int,sqlite3_stmt**,const char**)=nullptr;
    int (*step)(sqlite3_stmt*)=nullptr;
    int (*reset)(sqlite3_stmt*)=nullptr;
    int (*finalize)(sqlite3_stmt*)=nullptr;
    int (*bind)(sqlite3_stmt*,int,std::int64_t)=nullptr;
    std::int64_t (*column)(sqlite3_stmt*,int)=nullptr;
    int (*timeout)(sqlite3*,int)=nullptr;
    explicit Sqlite(const char* path) {
#ifdef _WIN32
        const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,nullptr,0);
        if(!length)throw std::runtime_error("SQLite library path");
        std::wstring wide(length,L'\0');
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,wide.data(),length);
        module=LoadLibraryExW(wide.c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
#else
        module=dlopen(path,RTLD_NOW|RTLD_LOCAL);
#endif
        if(!module)throw std::runtime_error("SQLite library load");
    }
    ~Sqlite(){
#ifdef _WIN32
        if(module)FreeLibrary(module);
#else
        if(module)dlclose(module);
#endif
    }
    template<class T> void symbol(T& fn,const char* name){
#ifdef _WIN32
        fn=reinterpret_cast<T>(GetProcAddress(module,name));
#else
        fn=reinterpret_cast<T>(dlsym(module,name));
#endif
        if(!fn)throw std::runtime_error("SQLite symbol");
    }
    void resolve(){
        symbol(open,"sqlite3_open_v2");symbol(close,"sqlite3_close_v2");
        symbol(prepare,"sqlite3_prepare_v2");symbol(step,"sqlite3_step");
        symbol(reset,"sqlite3_reset");symbol(finalize,"sqlite3_finalize");
        symbol(bind,"sqlite3_bind_int64");symbol(column,"sqlite3_column_int64");
        symbol(timeout,"sqlite3_busy_timeout");
    }
};
struct Statement {
    Sqlite& api;
    sqlite3_stmt* stmt=nullptr;
    Statement(Sqlite& api_,sqlite3* db,const std::string& sql):api(api_){
        if(api.prepare(db,sql.c_str(),-1,&stmt,nullptr)!=0)throw std::runtime_error("SQLite prepare");
    }
    ~Statement(){if(stmt)api.finalize(stmt);}
    void bind(int slot,std::int64_t value){if(api.bind(stmt,slot,value)!=0)throw std::runtime_error("SQLite bind");}
    bool next(){const int status=api.step(stmt);if(status==100)return true;
        if(status!=101)throw std::runtime_error("SQLite step");return false;}
    std::int64_t col(int n){return api.column(stmt,n);}
    void reset(){if(api.reset(stmt)!=0)throw std::runtime_error("SQLite reset");}
};
using Key=std::pair<std::int64_t,std::int64_t>;
std::uint64_t unsigned_at(const void* data,std::uint32_t width,std::uint64_t i){
    if(width==2)return static_cast<const std::uint16_t*>(data)[i];
    if(width==4)return static_cast<const std::uint32_t*>(data)[i];
    if(width==8)return static_cast<const std::uint64_t*>(data)[i];
    throw std::invalid_argument("index width");
}
struct PackedIndex {
    const void* counts;
    const void* offsets;
    const std::uint32_t* packed;
    std::uint32_t count_width,offset_width,bits,cap;
    std::uint64_t hashes,rows;
    std::uint64_t mask()const{return (std::uint64_t{1}<<bits)-1;}
    std::uint64_t offset(std::uint64_t h)const{return unsigned_at(offsets,offset_width,h);}
    void validate()const{
        if(!counts||!offsets||(rows&&!packed)||(count_width!=2&&count_width!=4)||
           (offset_width!=4&&offset_width!=8)||!bits||bits>=32||!cap||hashes>1048576||offset(0)!=0||offset(hashes)!=rows)
            throw std::invalid_argument("packed NPC index");
        for(std::uint64_t h=0;h<hashes;++h){
            const auto a=offset(h),b=offset(h+1);
            if(a>b||b>rows||b-a!=unsigned_at(counts,count_width,h))throw std::invalid_argument("NPC index directory");
            if(b>a&&!std::is_sorted(packed+a,packed+b))throw std::invalid_argument("NPC posting order");
        }
    }
    std::pair<std::uint64_t,std::uint64_t> range(std::int64_t h,std::int64_t n,
                                               std::int64_t first,std::int64_t last)const{
        if(h<0||std::uint64_t(h)>=hashes||n<0||std::uint64_t(n)>=(std::uint64_t{1}<<(32-bits))||
           last<first||last<0||first>std::int64_t(mask()))return {0,0};
        const auto a=offset(h),b=offset(h+1);
        if(a==b)return {a,b};
        const auto base=std::uint64_t(n)<<bits;
        const auto lo=std::uint32_t(base+std::max(std::int64_t{0},first));
        const auto hi=std::uint32_t(base+std::min(std::int64_t(mask()),last));
        const auto left=std::lower_bound(packed+a,packed+b,lo);
        const auto right=std::upper_bound(left,packed+b,hi);
        return {std::uint64_t(left-packed),std::uint64_t(right-packed)};
    }
    std::vector<Key> lookup(std::int64_t h,const std::int64_t* tracks,std::uint64_t count,bool scoped)const{
        std::vector<Key> out;
        if(h<0||std::uint64_t(h)>=hashes)return out;
        if(!scoped){
            if(unsigned_at(counts,count_width,h)>cap)return out;
            for(auto i=offset(h);i<offset(h+1);++i)out.emplace_back(packed[i]>>bits,packed[i]&mask());
        }else{
            std::vector<std::int64_t> ns;
            if(count)ns.assign(tracks,tracks+count);
            std::sort(ns.begin(),ns.end());ns.erase(std::unique(ns.begin(),ns.end()),ns.end());
            for(auto n:ns){
                const auto [a,b]=range(h,n,0,mask());
                for(auto i=a;i<b;++i){
                    out.emplace_back(n,packed[i]&mask());
                    if(out.size()>cap)return {};
                }
            }
        }
        return out;
    }
};
struct Context {
    std::unique_ptr<Sqlite> api;
    std::unique_ptr<PackedIndex> index;
    sqlite3* db=nullptr;
    std::uint32_t cap;
    std::unique_ptr<Statement> global,times,scoped;
    std::vector<std::int64_t> scoped_tracks;
    explicit Context(std::uint32_t cap_):cap(cap_){}
    ~Context(){scoped.reset();times.reset();global.reset();if(db)api->close(db);}
    void open(const char* runtime,const char* path){
        api=std::make_unique<Sqlite>(runtime);api->resolve();
        // SQLITE_OPEN_READONLY | SQLITE_OPEN_URI | SQLITE_OPEN_NOMUTEX.
        if(api->open(path,&db,1|0x40|0x8000,nullptr)!=0)throw std::runtime_error("SQLite readonly open");
        api->timeout(db,10000);
        Statement cache(*api,db,"PRAGMA cache_size=-8192");cache.next();
        global=std::make_unique<Statement>(*api,db,"SELECT n,t FROM fp WHERE h=? LIMIT ?");
        times=std::make_unique<Statement>(*api,db,
            "SELECT t FROM fp WHERE h=? AND n=? AND t BETWEEN ? AND ? ORDER BY t");
    }
    Statement& scope(const std::int64_t* tracks,std::uint64_t count){
        std::vector<std::int64_t> ns(tracks,tracks+count);
        if(!scoped || ns!=scoped_tracks){
            std::string sql="SELECT n,t FROM fp WHERE h=? AND n IN (";
            for(std::uint64_t i=0;i<count;++i){if(i)sql+=",";sql+="?";}
            sql+=") ORDER BY n,t LIMIT ?";
            auto next=std::make_unique<Statement>(*api,db,sql);
            scoped=std::move(next);scoped_tracks=std::move(ns);
        }
        return *scoped;
    }
    std::vector<Key> lookup(std::int64_t h,const std::int64_t* tracks,std::uint64_t count,bool is_scoped){
        if(index)return index->lookup(h,tracks,count,is_scoped);
        auto& stmt=is_scoped?scope(tracks,count):*global;
        stmt.reset();stmt.bind(1,h);
        if(is_scoped)for(std::uint64_t j=0;j<count;++j)stmt.bind(int(j+2),tracks[j]);
        stmt.bind(int(is_scoped?count+2:2),std::int64_t(cap)+1);
        std::vector<Key> rows;
        while(stmt.next())rows.emplace_back(stmt.col(0),stmt.col(1));
        if(rows.size()>cap)rows.clear();
        return rows;
    }
    std::vector<std::int64_t> range(std::int64_t h,std::int64_t n,std::int64_t first,std::int64_t last){
        std::vector<std::int64_t> out;
        if(index){
            const auto [a,b]=index->range(h,n,first,last);
            for(auto i=a;i<b;++i)out.push_back(index->packed[i]&index->mask());
        }else{
            auto& stmt=*times;stmt.reset();stmt.bind(1,h);stmt.bind(2,n);stmt.bind(3,first);stmt.bind(4,last);
            while(stmt.next())out.push_back(stmt.col(0));
        }
        return out;
    }
};
struct KeyHash {std::size_t operator()(const Key& k) const noexcept{
    return std::hash<std::int64_t>{}(k.first) ^ (std::hash<std::int64_t>{}(k.second)+0x9e3779b9U+
        (std::hash<std::int64_t>{}(k.first)<<6));}};
struct Votes {
    std::vector<Key> keys;
    std::vector<std::vector<Key>> groups;
    std::unordered_map<Key,std::uint64_t,KeyHash> slots;
    std::vector<std::uint64_t> offsets;
    std::vector<Key> hits,score_keys;
    std::vector<std::uint64_t> score_values;
    std::unordered_map<Key,std::uint64_t,KeyHash> score_slots;
    void add(Key key,Key hit){
        auto [it,inserted]=slots.emplace(key,keys.size());
        if(inserted){keys.push_back(key);groups.emplace_back();}
        groups[it->second].push_back(hit);
    }
    void finish(){
        offsets.push_back(0);
        std::vector<Key> first_keys;
        std::vector<std::uint64_t> counts;
        for(std::size_t i=0;i<keys.size();++i){
            const auto key=keys[i];const auto& group=groups[i];
            hits.insert(hits.end(),group.begin(),group.end());offsets.push_back(hits.size());
            for(int shift=-1;shift<=1;++shift){
                Key center{key.first,key.second+shift};
                auto [it,inserted]=score_slots.emplace(center,first_keys.size());
                if(inserted){first_keys.push_back(center);counts.push_back(0);}
                counts[it->second]+=group.size();
            }
        }
        std::vector<std::uint64_t> order(first_keys.size());std::iota(order.begin(),order.end(),0);
        std::stable_sort(order.begin(),order.end(),[&](auto a,auto b){return counts[a]>counts[b];});
        score_slots.clear();
        for(auto i:order){score_slots.emplace(first_keys[i],score_keys.size());
            score_keys.push_back(first_keys[i]);score_values.push_back(counts[i]);}
        groups.clear();groups.shrink_to_fit();
    }
};
static_assert(sizeof(Key)==2*sizeof(std::int64_t));
bool valid_query(const std::int64_t* hashes,const std::uint64_t* offsets,std::uint64_t count,
                 const std::int64_t* times,std::uint64_t size){
    if(!offsets || (count&&!hashes) || (size&&!times) || count>1048576 || size>16777216)return false;
    if(offsets[0]!=0 || offsets[count]!=size)return false;
    for(std::uint64_t i=0;i<count;++i)if(offsets[i]>offsets[i+1])return false;
    // Protect offset +/-1 arithmetic; genuine fingerprint coordinates are far smaller.
    constexpr auto bound=std::int64_t{1}<<40;
    for(std::uint64_t i=0;i<size;++i)if(times[i]<-bound || times[i]>bound)return false;
    return true;
}
}

struct GamesubNpcVoteView {
    std::uint64_t groups,hits,scores;
    const std::int64_t* keys;
    const std::uint64_t* offsets;
    const std::int64_t* pairs;
    const std::int64_t* score_keys;
    const std::uint64_t* score_values;
};
GS_EXPORT std::uint32_t gs_npc_api_version() noexcept{return 1;}
GS_EXPORT int gs_npc_open(const char* runtime,const char* database,std::uint32_t cap,void** output) noexcept{
    if(!output)return 1;*output=nullptr;
    try{if(!runtime||!database||!cap)return 1;auto ctx=std::make_unique<Context>(cap);
        ctx->open(runtime,database);*output=ctx.release();return 0;}catch(...){return 2;}
}
GS_EXPORT int gs_npc_open_index(const void* counts,std::uint32_t count_width,std::uint64_t hash_count,
    const void* offsets,std::uint32_t offset_width,std::uint64_t offset_count,
    const std::uint32_t* packed,std::uint64_t row_count,std::uint32_t frame_bits,std::uint32_t cap,void** output) noexcept{
    if(!output)return 1;*output=nullptr;
    try{
        if(offset_count!=hash_count+1)return 1;
        auto ctx=std::make_unique<Context>(cap);
        ctx->index=std::make_unique<PackedIndex>(PackedIndex{counts,offsets,packed,count_width,offset_width,frame_bits,cap,hash_count,row_count});
        ctx->index->validate();*output=ctx.release();return 0;
    }catch(...){return 2;}
}
GS_EXPORT void gs_npc_close(void* handle) noexcept{delete static_cast<Context*>(handle);}
GS_EXPORT int gs_npc_votes(void* handle,const std::int64_t* hashes,const std::uint64_t* offsets,
    std::uint64_t count,const std::int64_t* times,std::uint64_t size,
    std::uint32_t scoped,const std::int64_t* tracks,std::uint64_t track_count,void** output) noexcept{
    if(!output)return 1;*output=nullptr;
    try{
        if(!handle||scoped>1||(track_count&&!tracks)||track_count>10000||
           !valid_query(hashes,offsets,count,times,size))return 1;
        auto& ctx=*static_cast<Context*>(handle);auto result=std::make_unique<Votes>();
        if(!scoped||track_count){
            for(std::uint64_t i=0;i<count;++i){
                const auto rows=ctx.lookup(hashes[i],tracks,track_count,scoped!=0);
                for(const auto& row:rows){
                    if(row.first<0||row.second<0||row.second>(std::int64_t{1}<<40))return 1;
                    for(auto j=offsets[i];j<offsets[i+1];++j)
                        result->add({row.first,row.second-times[j]},{hashes[i],times[j]});
                }
            }
        }
        result->finish();*output=result.release();return 0;
    }catch(...){return 2;}
}
GS_EXPORT int gs_npc_vote_view(const void* handle,GamesubNpcVoteView* view) noexcept{
    if(!handle||!view)return 1;const auto& v=*static_cast<const Votes*>(handle);
    *view={v.keys.size(),v.hits.size(),v.score_keys.size(),
        reinterpret_cast<const std::int64_t*>(v.keys.data()),v.offsets.data(),
        reinterpret_cast<const std::int64_t*>(v.hits.data()),
        reinterpret_cast<const std::int64_t*>(v.score_keys.data()),v.score_values.data()};return 0;
}
GS_EXPORT std::uint64_t gs_npc_vote_slot(const void* handle,std::int64_t n,std::int64_t d) noexcept{
    if(!handle)return UINT64_MAX;const auto& v=*static_cast<const Votes*>(handle);
    auto it=v.slots.find({n,d});return it==v.slots.end()?UINT64_MAX:it->second;
}
GS_EXPORT std::uint64_t gs_npc_score(const void* handle,std::int64_t n,std::int64_t d) noexcept{
    if(!handle)return 0;const auto& v=*static_cast<const Votes*>(handle);
    auto it=v.score_slots.find({n,d});return it==v.score_slots.end()?0:v.score_values[it->second];
}
GS_EXPORT void gs_npc_vote_free(void* handle) noexcept{delete static_cast<Votes*>(handle);}
GS_EXPORT int gs_npc_times(void* handle,std::int64_t hash,std::int64_t track,
    std::int64_t first,std::int64_t last,void** output) noexcept{
    if(!output)return 1;*output=nullptr;
    try{if(!handle)return 1;auto& ctx=*static_cast<Context*>(handle);auto result=std::make_unique<Votes>();
        for(auto t:ctx.range(hash,track,first,last))result->hits.emplace_back(hash,t);
        result->offsets.push_back(0);*output=result.release();return 0;
    }catch(...){return 2;}
}
GS_EXPORT int gs_npc_support(void* handle,const std::int64_t* hashes,const std::uint64_t* offsets,
    std::uint64_t count,const std::int64_t* times,std::uint64_t size,
    std::int64_t track,std::int64_t center,void** output) noexcept{
    if(!output)return 1;*output=nullptr;
    try{
        if(!handle||center<-(std::int64_t{1}<<40)||center>(std::int64_t{1}<<40)||
           !valid_query(hashes,offsets,count,times,size))return 1;
        auto& ctx=*static_cast<Context*>(handle);auto result=std::make_unique<Votes>();
        for(std::uint64_t i=0;i<count;++i){
            if(offsets[i]==offsets[i+1])continue;
            const auto a=times+offsets[i],b=times+offsets[i+1];
            for(auto rt:ctx.range(hashes[i],track,*std::min_element(a,b)+center-1,*std::max_element(a,b)+center+1)){
                for(auto t=a;t!=b;++t)if(rt-*t-center>=-1&&rt-*t-center<=1)result->hits.emplace_back(hashes[i],*t);
            }
        }
        result->offsets.push_back(0);*output=result.release();return 0;
    }catch(...){return 2;}
}
// Fast decision path for full packed indexes. A winning center needs 'floor'
// votes in [center-1,center+1]. Keep every contributing hit in input order,
// including all the expected track's weak hits used by the switch guard.
// Ordinary vote enumeration and scoped dialogue searches remain unfiltered.
GS_EXPORT int gs_packed_probe(
    const void* counts, std::uint32_t cw, std::uint64_t length,
    const void* offsets, std::uint32_t ow, const std::uint32_t* packed,
    std::uint64_t rows, std::uint32_t bits, std::uint32_t cap,
    const std::int64_t* hashes, const std::uint64_t* starts, std::uint64_t count,
    const std::int64_t* times, std::uint64_t size,
    std::uint32_t floor, std::int64_t expected, void** output) noexcept {
    if (!output) return 1;
    *output = nullptr;
    try {
        if (!counts || !offsets || (rows && !packed) || !bits || bits >= 32 ||
            !floor || !cap || (cw!=2 && cw!=4) || (ow!=4 && ow!=8) ||
            !valid_query(hashes,starts,count,times,size)) return 1;
        struct Hit { Key position, pair; };
        std::vector<Hit> hits;
        // Collisions only overestimate the support. Expand each vote by two
        // frames, covering both extreme positions of every possible center.
        constexpr std::size_t bins = 1 << 18;
        std::vector<std::uint8_t> totals(bins);
        auto bucket = [](std::int64_t n, std::int64_t d) {
            return (std::uint64_t(n)*2654435761u ^ (std::uint64_t(d)>>2)) & (bins-1);
        };
        const auto mask=(std::uint32_t{1}<<bits)-1;
        for (std::uint64_t i=0; i<count; ++i) {
            const auto h=hashes[i];
            if (h<0 || std::uint64_t(h)>=length) continue;
            const auto amount=unsigned_at(counts,cw,h);
            if (!amount || amount>cap) continue;
            const auto a=unsigned_at(offsets,ow,h), b=unsigned_at(offsets,ow,h+1);
            if (b>rows || a>b || b-a!=amount) return 1;
            for (auto row=a; row<b; ++row) {
                const auto n=packed[row]>>bits;
                for (auto k=starts[i]; k<starts[i+1]; ++k) {
                    const auto d=std::int64_t(packed[row]&mask)-times[k];
                    hits.push_back({{n,d},{h,times[k]}});
                    auto& left=totals[bucket(n,d-2)];
                    auto& right=totals[bucket(n,d+2)];
                    if (left<255) ++left;
                    if (right<255) ++right;
                }
            }
        }
        auto result=std::make_unique<Votes>();
        for (const auto& hit:hits) {
            const auto [n,d]=hit.position;
            if (n==expected || totals[bucket(n,d)]>=std::min(floor,255u))
                result->add(hit.position,hit.pair);
        }
        result->finish();
        *output=result.release();
        return 0;
    } catch (...) {return 2;}
}
