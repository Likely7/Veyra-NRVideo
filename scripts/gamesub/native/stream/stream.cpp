// Incremental bounded-lookahead fingerprints, immutable indexes and C ABI.
#include "rolling_votes.hpp"
#include <array>
#include <complex>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <memory>
#include <queue>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#define GS_API extern "C" __declspec(dllexport)
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#define GS_API extern "C" __attribute__((visibility("default")))
#endif

namespace gs_stream {
constexpr uint32_t rate = 11025, fft_size = 512, hop = 256;
constexpr uint32_t peak_count = 2, min_pair = 2, max_pair = 6, fanout = 2;
constexpr double pi = 3.1415926535897932384626433832795;
struct Fingerprint { uint32_t hash; int64_t anchor, end; };
struct Peak { uint16_t frequency; double power; };
struct Frame { int64_t number; std::vector<Peak> peaks; };

class Extractor {
    std::array<float,fft_size> pcm_{};
    std::array<double,fft_size> hann_{};
    std::deque<Frame> frames_;
    int64_t seen_ = 0, next_ = 0;
    static void fft(std::array<std::complex<double>,fft_size>& a) {
        for(size_t i=1,j=0;i<fft_size;++i) {
            size_t bit=fft_size>>1;
            for(;j&bit;bit>>=1)j^=bit;
            j^=bit;if(i<j)std::swap(a[i],a[j]);
        }
        for(size_t len=2;len<=fft_size;len<<=1) {
            const std::complex<double> step=std::polar(1.,-2*pi/len);
            for(size_t first=0;first<fft_size;first+=len) {
                std::complex<double> w=1.;
                for(size_t j=0;j<len/2;++j) {
                    auto u=a[first+j],v=a[first+j+len/2]*w;
                    a[first+j]=u+v;a[first+j+len/2]=u-v;w*=step;
                }
            }
        }
    }
    Frame frame() const {
        std::array<std::complex<double>,fft_size> a;
        for(size_t i=0;i<fft_size;++i)a[i]=double(pcm_[(next_+i)%fft_size])*hann_[i];
        fft(a);
        std::array<double,fft_size/2+1> power{};
        double largest=0.;
        for(unsigned f=8;f<=185;++f)largest=std::max(largest,power[f]=std::norm(a[f]));
        std::vector<Peak> choices;
        if(largest>1e-14)for(unsigned f=9;f<185;++f)
            if(power[f]>=power[f-1] && power[f]>power[f+1] && power[f]>=largest*.015)
                choices.push_back({uint16_t(f),power[f]});
        std::sort(choices.begin(),choices.end(),[](Peak a,Peak b){
            return a.power!=b.power?a.power>b.power:a.frequency<b.frequency;
        });
        Frame result{next_/hop,{}};
        for(auto p:choices) {
            bool close=false;
            for(auto q:result.peaks)if(std::abs(int(p.frequency)-int(q.frequency))<4)close=true;
            if(!close)result.peaks.push_back(p);
            if(result.peaks.size()==peak_count)break;
        }
        return result;
    }
    void emit(const std::function<void(Fingerprint)>& sink) {
        // A short pair is final as soon as its local target band has arrived.
        // The later, disjoint band supplies a second key with better separation.
        // Neither waits for a scheduler window nor revises a published pair.
        auto emit_band = [&](unsigned lo,unsigned hi) {
            if(frames_.size()<=hi)return;
            auto start=frames_.size()-hi-1;
            const auto& first=frames_[start];
            Peak best{};int64_t target=-1;
            for(unsigned dt=lo;dt<=hi;++dt)for(auto b:frames_[start+dt].peaks) {
                auto time=frames_[start+dt].number;
                if(b.power>best.power || (b.power==best.power && target>=0 &&
                    std::tie(time,b.frequency)<std::tie(target,best.frequency))) {
                    best=b;target=time;
                }
            }
            if(target>=0)for(auto a:first.peaks)
                sink({(uint32_t(a.frequency)<<16)|(uint32_t(best.frequency)<<8)|uint32_t(target-first.number),first.number,target});
        };
        emit_band(min_pair,3);
        emit_band(4,max_pair);
        if(frames_.size()>max_pair)frames_.pop_front();
    }
public:
    Extractor() {for(size_t i=0;i<fft_size;++i)hann_[i]=.5-.5*std::cos(2*pi*(i+1)/(fft_size+1));}
    int64_t seen() const{return seen_;}
    void reset(){seen_=next_=0;frames_.clear();pcm_.fill(0);}
    void push(const float* samples,size_t count,const std::function<void(Fingerprint)>& sink) {
        for(size_t i=0;i<count;++i) {
            if(!std::isfinite(samples[i]))throw std::invalid_argument("PCM contains a nonfinite sample");
            pcm_[seen_%fft_size]=samples[i];++seen_;
            if(seen_==next_+fft_size) {
                frames_.push_back(frame());emit(sink);next_+=hop;
            }
        }
    }
};

struct Record {uint32_t hash,library,track;int32_t anchor;};
static_assert(sizeof(Record)==16);
struct Header {
    char magic[8];uint32_t version,sample_rate,fft,hop_size,peaks,pair_min,pair_max,pairs;
    uint32_t libraries,tracks;uint64_t records,records_offset;
};
static_assert(sizeof(Header)==64);
struct Track {uint32_t library;std::string id;uint64_t samples;};
static bool less_record(const Record& a,const Record& b) {
    return std::tie(a.hash,a.library,a.track,a.anchor)<std::tie(b.hash,b.library,b.track,b.anchor);
}
static bool same_record(const Record& a,const Record& b) {
    return a.hash==b.hash && a.library==b.library && a.track==b.track && a.anchor==b.anchor;
}
static std::string quoted(const std::string& s) {
    std::ostringstream out;out<<'"';
    for(unsigned char c:s) {
        if(c=='"'||c=='\\')out<<'\\'<<c;
        else if(c<32)out<<"\\u00"<<std::hex<<std::setw(2)<<std::setfill('0')<<int(c)<<std::dec;
        else out<<c;
    }
    out<<'"';return out.str();
}

class Mapping {
    void* data_=nullptr;size_t size_=0;
#ifdef _WIN32
    HANDLE file_=INVALID_HANDLE_VALUE,map_=nullptr;
#else
    int fd_=-1;
#endif
public:
    explicit Mapping(const std::filesystem::path& path) {
#ifdef _WIN32
        file_=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file_==INVALID_HANDLE_VALUE)throw std::runtime_error("cannot open stream index");
        LARGE_INTEGER n{};
        if(!GetFileSizeEx(file_,&n)||n.QuadPart<64){CloseHandle(file_);throw std::runtime_error("incomplete stream index");}
        size_=size_t(n.QuadPart);map_=CreateFileMappingW(file_,nullptr,PAGE_READONLY,0,0,nullptr);
        if(map_)data_=MapViewOfFile(map_,FILE_MAP_READ,0,0,0);
        if(!data_){if(map_)CloseHandle(map_);CloseHandle(file_);throw std::runtime_error("cannot map stream index");}
#else
        fd_=::open(path.c_str(),O_RDONLY);
        if(fd_<0)throw std::runtime_error("cannot open stream index");
        struct stat info{};
        if(fstat(fd_,&info)||info.st_size<64){::close(fd_);throw std::runtime_error("incomplete stream index");}
        size_=size_t(info.st_size);data_=mmap(nullptr,size_,PROT_READ,MAP_PRIVATE,fd_,0);
        if(data_==MAP_FAILED){::close(fd_);data_=nullptr;throw std::runtime_error("cannot map stream index");}
#endif
    }
    ~Mapping(){
#ifdef _WIN32
        if(data_)UnmapViewOfFile(data_);if(map_)CloseHandle(map_);if(file_!=INVALID_HANDLE_VALUE)CloseHandle(file_);
#else
        if(data_)munmap(data_,size_);if(fd_>=0)::close(fd_);
#endif
    }
    const char* data()const{return static_cast<const char*>(data_);}size_t size()const{return size_;}
};

#include "stream_index.hpp"

class Builder {
    std::filesystem::path output_,partial_;
    size_t chunk_limit_;std::vector<Record> chunk_;std::vector<std::filesystem::path> chunks_;
    std::unordered_map<std::string,uint32_t> lib_ids_,track_ids_;
    bool finished_=false,partial_owned_=false;
    std::string nonce_;
    void flush(){
        if(chunk_.empty())return;
        std::sort(chunk_.begin(),chunk_.end(),less_record);
        chunk_.erase(std::unique(chunk_.begin(),chunk_.end(),same_record),chunk_.end());
        auto path=output_;path+=std::string(".stream-chunk-")+nonce_+"-"+std::to_string(chunks_.size());
        std::ofstream f(path,std::ios::binary|std::ios::trunc);
        f.write(reinterpret_cast<const char*>(chunk_.data()),std::streamsize(chunk_.size()*sizeof(Record)));
        if(!f)throw std::runtime_error("cannot write sorted index chunk");
        chunks_.push_back(path);chunk_.clear();
    }
public:
    std::vector<std::string> libraries;std::vector<Track> tracks;
    Builder(std::filesystem::path output,uint32_t sr,size_t chunk_records):output_(std::move(output)),chunk_limit_(chunk_records) {
        if(sr!=rate||!chunk_limit_||chunk_limit_>16000000)throw std::invalid_argument("invalid stream sample rate or chunk limit");
        nonce_=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        partial_=output_;partial_+=std::string(".partial-")+nonce_;
        if(std::filesystem::exists(output_)||std::filesystem::exists(partial_))throw std::runtime_error("output or partial index already exists");
        chunk_.reserve(chunk_limit_);
    }
    ~Builder(){for(auto& p:chunks_){std::error_code ec;std::filesystem::remove(p,ec);}if(partial_owned_&&!finished_){std::error_code ec;std::filesystem::remove(partial_,ec);}}
    void add(const std::string& library,const std::string& id,const float* pcm,size_t count) {
        if(finished_||library.empty()||id.empty()||library.size()>16384||id.size()>16384)throw std::invalid_argument("invalid or finished track");
        const auto key=library+std::string(1,'\0')+id;
        if(track_ids_.count(key))throw std::invalid_argument("duplicate library/audio ID");
        for(size_t i=0;i<count;++i)if(!std::isfinite(pcm[i]))throw std::invalid_argument("nonfinite reference PCM");
        if(count>uint64_t(std::numeric_limits<int32_t>::max())*hop)throw std::invalid_argument("reference is too long");
        uint32_t lib;
        auto known=lib_ids_.find(library);
        if(known==lib_ids_.end()){if(libraries.size()==8)throw std::invalid_argument("too many libraries");lib=uint32_t(libraries.size());libraries.push_back(library);lib_ids_[library]=lib;}
        else lib=known->second;
        const auto track=uint32_t(tracks.size());
        if(track>=8000000)throw std::invalid_argument("too many reference tracks");
        track_ids_[key]=track;tracks.push_back({lib,id,uint64_t(count)});
        Extractor extractor;
        extractor.push(pcm,count,[&](Fingerprint fp){chunk_.push_back({fp.hash,lib,track,int32_t(fp.anchor)});if(chunk_.size()>=chunk_limit_)flush();});
    }
    void finish() {
        if(finished_||libraries.empty())throw std::invalid_argument("empty or finished index builder");flush();
        if(std::filesystem::exists(partial_))throw std::runtime_error("partial index destination appeared while building");
        std::ofstream out(partial_,std::ios::binary|std::ios::trunc);
        if(!out)throw std::runtime_error("cannot create partial stream index");
        partial_owned_=true;
        Header h{};std::memcpy(h.magic,"GSSTRM02",8);h.version=2;h.sample_rate=rate;h.fft=fft_size;h.hop_size=hop;
        h.peaks=peak_count;h.pair_min=min_pair;h.pair_max=max_pair;h.pairs=fanout;h.libraries=uint32_t(libraries.size());h.tracks=uint32_t(tracks.size());
        out.write(reinterpret_cast<const char*>(&h),sizeof(h));
        auto string=[&](const std::string& s){uint32_t n=uint32_t(s.size());out.write(reinterpret_cast<const char*>(&n),4);out.write(s.data(),n);};
        for(auto& s:libraries)string(s);
        for(auto& t:tracks){out.write(reinterpret_cast<const char*>(&t.library),4);out.write(reinterpret_cast<const char*>(&t.samples),8);string(t.id);}
        if(!out)throw std::runtime_error("cannot write stream catalog");
        while(out && uint64_t(out.tellp())%8)out.put('\0');
        if(!out)throw std::runtime_error("cannot pad stream index catalog");
        h.records_offset=uint64_t(out.tellp());
        struct Reader{std::ifstream file;Record row{};};std::vector<std::unique_ptr<Reader>> readers;
        struct Item{Record row;size_t reader;};
        auto later=[](const Item&a,const Item&b){return less_record(b.row,a.row);};
        std::priority_queue<Item,std::vector<Item>,decltype(later)> heap(later);
        for(auto& path:chunks_){auto r=std::make_unique<Reader>();r->file.open(path,std::ios::binary);if(!r->file.read(reinterpret_cast<char*>(&r->row),sizeof(Record)))throw std::runtime_error("cannot open/read sorted index chunk");heap.push({r->row,readers.size()});readers.push_back(std::move(r));}
        Record previous{};bool have=false;
        while(!heap.empty()) {
            auto item=heap.top();heap.pop();
            if(!have||!same_record(previous,item.row)){out.write(reinterpret_cast<const char*>(&item.row),sizeof(Record));previous=item.row;have=true;++h.records;}
            auto& r=*readers[item.reader];if(r.file.read(reinterpret_cast<char*>(&r.row),sizeof(Record)))heap.push({r.row,item.reader});
            else if(!r.file.eof() || r.file.gcount()!=0)throw std::runtime_error("cannot read sorted index chunk");
        }
        out.seekp(0);out.write(reinterpret_cast<const char*>(&h),sizeof(h));out.close();
        if(!out)throw std::runtime_error("cannot write final stream index");
        if(std::filesystem::exists(output_))throw std::runtime_error("index destination appeared while building");
        std::filesystem::rename(partial_,output_);finished_=true;
    }
};

class Session {
    std::shared_ptr<Index> index_;Extractor extractor_;std::vector<RollingVotes> votes_;
    unsigned floor_,limit_,cap_;uint64_t emitted_=0,hot_=0;std::vector<uint64_t> hot_by_library_;std::string result_;
    void match(Fingerprint f) {
        ++emitted_;
        int a=int((f.hash>>16)&255),b=int((f.hash>>8)&255),dt=int(f.hash&255);
        std::vector<std::unordered_set<uint64_t>> used(index_->libraries.size());
        // Frequency/time quantization neighbors are one query event, never extra evidence.
        for(int da=-1;da<=1;++da)for(int db=-1;db<=1;++db)for(int dd=-1;dd<=1;++dd) {
            if(std::abs(da)+std::abs(db)+std::abs(dd)>1)continue;
            if(a+da<0||a+da>255||b+db<0||b+db>255||dt+dd<1||dt+dd>255)continue;
            uint32_t hash=(uint32_t(a+da)<<16)|(uint32_t(b+db)<<8)|uint32_t(dt+dd);
            for(uint32_t lib=0;lib<index_->libraries.size();++lib) {
                const auto rows=index_->bucket(hash,lib);
                if(rows.size()>cap_){++hot_;++hot_by_library_[lib];continue;}
                for(size_t i=0;i<rows.size();++i) {
                    const auto row=rows[i];
                    if(row.track>=index_->tracks.size()||index_->tracks[row.track].library!=lib||row.anchor<0)throw std::runtime_error("invalid index posting");
                    const auto identity=(uint64_t(row.track)<<32)|uint32_t(row.anchor);
                    if(used[lib].insert(identity).second)votes_[lib].add(row.track,row.anchor,f.anchor,f.end,f.hash);
                }
            }
        }
    }
public:
    Session(std::shared_ptr<Index> index,uint32_t sr,double seconds,unsigned floor,unsigned limit,unsigned cap,size_t budget)
      :index_(std::move(index)),floor_(floor),limit_(limit),cap_(cap) {
        if(sr!=rate||seconds<=0||seconds>12||!floor||!limit||limit>256||!cap||cap>100000)throw std::invalid_argument("invalid stream session configuration");
        for(size_t i=0;i<index_->libraries.size();++i)votes_.emplace_back(int(std::ceil(seconds*rate/hop)),26,budget);
        hot_by_library_.resize(index_->libraries.size());
    }
    int64_t seen()const{return extractor_.seen();}
    uint64_t push(const float* pcm,size_t n,int64_t first) {
        if(first>=0&&first!=seen())throw std::invalid_argument("discontinuous input; reset the stream session");
        const auto previous=emitted_;
        extractor_.push(pcm,n,[&](Fingerprint f){for(auto& v:votes_)v.advance(extractor_.seen()/hop);match(f);});
        for(auto& v:votes_)v.advance(seen()/hop);
        return emitted_-previous;
    }
    void reset(){extractor_.reset();for(auto&v:votes_)v.reset();emitted_=hot_=0;std::fill(hot_by_library_.begin(),hot_by_library_.end(),0);}
    const char* query() {
        std::ostringstream out;out<<std::setprecision(12)<<'{';
        for(size_t lib=0;lib<index_->libraries.size();++lib) {
            if(lib)out<<',';out<<quoted(index_->libraries[lib])<<":[";
            bool first=true;unsigned kept=0;
            for(auto r:votes_[lib].top_if(seen()/hop,floor_,limit_,[&](uint32_t t,int64_t offset) {
                const auto sample=seen()+offset*hop;
                return sample>=0 && double(sample)<=index_->tracks[t].samples+.35*rate;
            })) {
                const auto& track=index_->tracks[r.track];double position=double(seen()+r.offset_frames*hop)/rate;
                if(position<0||position>double(track.samples)/rate+.35)continue;
                if(!first)out<<',';first=false;
                int64_t evidence_end=r.latest_end*hop+fft_size;
                out<<"{\"track\":"<<quoted(track.id)<<",\"audio_id\":"<<quoted(track.id)
                   <<",\"position_seconds\":"<<position<<",\"votes\":"<<r.votes<<",\"distinct_hashes\":"<<r.distinct_hashes
                   <<",\"support_span_seconds\":"<<double(r.last_anchor-r.first_anchor)*hop/rate<<",\"fresh_ends\":"<<r.fresh_ends
                   <<",\"offset_samples\":"<<r.offset_frames*hop<<",\"evidence_serial\":"<<r.latest_end+1
                   <<",\"evidence_end_sample\":"<<evidence_end<<",\"latest_support_age\":"<<std::max(0.,double(seen()-evidence_end)/rate)
                   <<",\"end_sample\":"<<seen()<<'}';
                if(++kept>=limit_)break;
            }
            out<<']';
        }
        out<<'}';result_=out.str();return result_.c_str();
    }
    const char* status(){
        bool complete=true;size_t links=0;for(auto&v:votes_){complete=complete&&v.complete();links+=v.size();}
        std::ostringstream out;out<<"{\"complete\":"<<(complete?"true":"false")<<",\"samples_seen\":"<<seen()<<",\"emitted_hashes\":"<<emitted_<<",\"hot_buckets_skipped\":"<<hot_<<",\"vote_links\":"<<links<<",\"lookahead_samples\":"<<fft_size+max_pair*hop<<",\"libraries\":{";
        for(size_t i=0;i<votes_.size();++i){if(i)out<<',';out<<quoted(index_->libraries[i])<<":{\"complete\":"<<(votes_[i].complete()?"true":"false")<<",\"vote_links\":"<<votes_[i].size()<<",\"hot_buckets_skipped\":"<<hot_by_library_[i]<<'}';}
        out<<"}}";result_=out.str();return result_.c_str();
    }
};

thread_local std::string error,result;
using IndexHandle=std::shared_ptr<Index>;
static std::filesystem::path utf8_path(const char* path){return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(path)));}
static void failed(){try{throw;}catch(const std::exception&e){error=e.what();}catch(...){error="unknown native stream error";}}
} // namespace gs_stream
using namespace gs_stream;
GS_API const char* gs_stream_error(){return error.c_str();}
GS_API void* gs_stream_index_open(const char* path){try{return new IndexHandle(std::make_shared<Index>(utf8_path(path)));}catch(...){failed();return nullptr;}}
GS_API void gs_stream_index_close(void* p){delete static_cast<IndexHandle*>(p);}
GS_API const char* gs_stream_catalog(void* p){try{auto& index=**static_cast<IndexHandle*>(p);std::ostringstream out;out<<'{';for(size_t l=0;l<index.libraries.size();++l){if(l)out<<',';out<<quoted(index.libraries[l])<<":[";bool first=true;for(auto&t:index.tracks)if(t.library==l){if(!first)out<<',';first=false;out<<quoted(t.id);}out<<']';}out<<'}';result=out.str();return result.c_str();}catch(...){failed();return nullptr;}}
GS_API void* gs_stream_session_new(void* p,uint32_t sr,double window,uint32_t floor,uint32_t limit,uint32_t cap,uint64_t budget){try{return new Session(*static_cast<IndexHandle*>(p),sr,window,floor,limit,cap,size_t(budget));}catch(...){failed();return nullptr;}}
GS_API void gs_stream_session_close(void* p){delete static_cast<Session*>(p);}
GS_API int64_t gs_stream_push(void* p,const float* data,uint64_t n,int64_t first){try{return int64_t(static_cast<Session*>(p)->push(data,size_t(n),first));}catch(...){failed();return -1;}}
GS_API int gs_stream_reset(void* p){try{static_cast<Session*>(p)->reset();return 0;}catch(...){failed();return -1;}}
GS_API const char* gs_stream_query(void* p){try{return static_cast<Session*>(p)->query();}catch(...){failed();return nullptr;}}
GS_API const char* gs_stream_status(void* p){try{return static_cast<Session*>(p)->status();}catch(...){failed();return nullptr;}}
GS_API void* gs_stream_builder_new(const char* path,uint32_t sr,uint64_t chunk){try{return new Builder(utf8_path(path),sr,size_t(chunk));}catch(...){failed();return nullptr;}}
GS_API int gs_stream_builder_add(void* p,const char* lib,const char* id,const float* pcm,uint64_t n){try{static_cast<Builder*>(p)->add(lib,id,pcm,size_t(n));return 0;}catch(...){failed();return -1;}}
GS_API int gs_stream_builder_finish(void* p){try{static_cast<Builder*>(p)->finish();return 0;}catch(...){failed();return -1;}}
GS_API void gs_stream_builder_close(void* p){delete static_cast<Builder*>(p);}
