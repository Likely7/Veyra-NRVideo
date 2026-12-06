// Immutable inverted index: grouped keys/offsets and packed (track, frame).
// Extraction and rolling votes deliberately do not depend on this file format.
struct PackedLayout { uint32_t anchor_bits,buckets; uint64_t postings_offset; };
struct PackedBucket { uint32_t key,first; };
static_assert(sizeof(PackedLayout)==16 && sizeof(PackedBucket)==8);

struct PostingRange {
    const Record* legacy=nullptr;
    const uint32_t* packed=nullptr;
    size_t count=0;
    uint32_t hash=0,library=0,anchor_bits=0;
    size_t size()const { return count; }
    Record operator[](size_t n)const {
        if(legacy)return legacy[n];
        const auto p=packed[n];
        return {hash,library,p>>anchor_bits,int32_t(p&((uint32_t(1)<<anchor_bits)-1))};
    }
};

class Index {
    std::shared_ptr<Mapping> map_;
    const Record* records_=nullptr;
    const PackedBucket* buckets_=nullptr;
    const uint32_t* packed_=nullptr;
    PackedLayout layout_{};
public:
    Header header{};
    std::vector<std::string> libraries;
    std::vector<Track> tracks;
    explicit Index(const std::filesystem::path& path):map_(std::make_shared<Mapping>(path)) {
        std::memcpy(&header,map_->data(),sizeof(header));
        const bool old=!std::memcmp(header.magic,"GSSTRM02",8)&&header.version==2;
        const bool compact=!std::memcmp(header.magic,"GSSTRM03",8)&&header.version==3;
        if((!old&&!compact)||header.sample_rate!=rate||header.fft!=fft_size||
           header.hop_size!=hop||header.peaks!=peak_count||header.pair_min!=min_pair||
           header.pair_max!=max_pair||header.pairs!=fanout||!header.libraries||
           header.libraries>8||header.tracks>8000000||header.records_offset%8||
           header.records_offset>map_->size())throw std::runtime_error("stream index schema or length differs");
        size_t pos=sizeof(Header);
        if(compact) {
            if(map_->size()<sizeof(Header)+sizeof(layout_))throw std::runtime_error("truncated compact layout");
            std::memcpy(&layout_,map_->data()+pos,sizeof(layout_));pos+=sizeof(layout_);
            if(layout_.anchor_bits<1||layout_.anchor_bits>31||
               uint64_t(header.tracks)>(uint64_t(1)<<(32-layout_.anchor_bits))||
               header.records>UINT32_MAX||layout_.postings_offset%8||
               layout_.postings_offset>map_->size()||
               header.records>(map_->size()-layout_.postings_offset)/4||
               layout_.postings_offset+header.records*4!=map_->size()||
               layout_.postings_offset<header.records_offset||
               uint64_t(layout_.buckets)+1>(layout_.postings_offset-header.records_offset)/sizeof(PackedBucket)||
               header.records_offset+(uint64_t(layout_.buckets)+1)*sizeof(PackedBucket)!=layout_.postings_offset)
                throw std::runtime_error("invalid compact layout");
        } else if(header.records>(map_->size()-header.records_offset)/sizeof(Record)||
                  header.records_offset+header.records*sizeof(Record)!=map_->size())
            throw std::runtime_error("invalid legacy layout");
        if(header.records_offset<pos)throw std::runtime_error("truncated catalog");
        auto read=[&](void* dst,size_t n){if(n>header.records_offset-pos)throw std::runtime_error("truncated catalog");std::memcpy(dst,map_->data()+pos,n);pos+=n;};
        auto string=[&](){uint32_t n;read(&n,4);if(n>16384)throw std::runtime_error("invalid catalog string");std::string s(n,'\0');read(s.data(),n);return s;};
        for(uint32_t i=0;i<header.libraries;++i)libraries.push_back(string());
        for(uint32_t i=0;i<header.tracks;++i){Track t;read(&t.library,4);read(&t.samples,8);t.id=string();if(t.library>=libraries.size())throw std::runtime_error("invalid track library");tracks.push_back(std::move(t));}
        if(compact) {
            buckets_=reinterpret_cast<const PackedBucket*>(map_->data()+header.records_offset);
            packed_=reinterpret_cast<const uint32_t*>(map_->data()+layout_.postings_offset);
            if(buckets_[0].first!=0||buckets_[layout_.buckets].first!=header.records||
               buckets_[layout_.buckets].key!=UINT32_MAX)throw std::runtime_error("incomplete compact directory");
            for(size_t i=0;i<layout_.buckets;++i) {
                if(buckets_[i].key>=buckets_[i+1].key||buckets_[i].first>=buckets_[i+1].first||
                   buckets_[i+1].first>header.records||(buckets_[i].key&7)>=header.libraries||
                   (buckets_[i].key>>3)>=1u<<24)throw std::runtime_error("invalid compact bucket");
            }
            for(const auto& t:tracks)if(t.samples/hop>=(uint64_t(1)<<layout_.anchor_bits))
                throw std::runtime_error("compact frame range differs from catalog");
        } else records_=reinterpret_cast<const Record*>(map_->data()+header.records_offset);
    }
    PostingRange bucket(uint32_t hash,uint32_t library)const {
        if(!packed_) {
            const auto key=std::pair(hash,library);
            auto compare=[](const Record& a,const std::pair<uint32_t,uint32_t>& b){return std::pair(a.hash,a.library)<b;};
            auto a=std::lower_bound(records_,records_+header.records,key,compare);
            auto b=std::upper_bound(a,records_+header.records,key,[](const auto& k,const Record& r){return k<std::pair(r.hash,r.library);});
            return {a,nullptr,size_t(b-a),hash,library,0};
        }
        if(hash>=1u<<24||library>=header.libraries)return {};
        const auto key=(hash<<3)|library;
        auto a=std::lower_bound(buckets_,buckets_+layout_.buckets,key,
            [](const PackedBucket& b,uint32_t k){return b.key<k;});
        if(a==buckets_+layout_.buckets||a->key!=key)return {};
        return {nullptr,packed_+a->first,size_t(a[1].first-a->first),hash,library,layout_.anchor_bits};
    }
};
