// Fixed audfprint pruning and pairing rules: no runtime compilation.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>
#ifdef _WIN32
#define GS_EXPORT extern "C" __declspec(dllexport)
#else
#define GS_EXPORT extern "C" __attribute__((visibility("default")))
#endif

GS_EXPORT int gs_peak_prune(uint32_t rows,uint32_t cols,const double* s,double* threshold,
    const double* gaussian,double decay,uint32_t limit,uint32_t backward,double* peaks) noexcept {
    if(!rows||!cols||!s||!threshold||!gaussian||!peaks||backward>1) return -1;
    try {
        // The tie break is descending frequency, as in the original tuple sort.
        std::vector<std::pair<double,uint32_t>> candidates;
        candidates.reserve(rows);
        for(uint32_t step=0;step<cols;++step){
            const uint32_t col=backward ? cols-1-step : step;
            candidates.clear();
            for(uint32_t f=0;f<rows;++f){
                const auto i=size_t(f)*cols+col;
                const double v=s[i];
                if(backward ? peaks[i]!=0 : ((f==0||v>=s[i-cols]) && (f+1==rows||s[i+cols]<v) && v>threshold[f]))
                    candidates.emplace_back(v,f);
            }
            auto used=backward ? candidates.size() : std::min(candidates.size(),size_t(limit));
            std::partial_sort(candidates.begin(),candidates.begin()+used,candidates.end(),std::greater<>{});
            for(size_t k=0;k<used;++k){
                const auto [v,f]=candidates[k];const auto i=size_t(f)*cols+col;
                if(!backward || v>=threshold[f]){
                    for(uint32_t j=0;j<rows;++j)
                        threshold[j]=std::max(threshold[j],v*gaussian[rows-f+j]);
                    if(!backward)peaks[i]=1.;
                    else if(col+1<cols)peaks[i+1]=0.;
                } else peaks[i]=0.;
            }
            for(uint32_t f=0;f<rows;++f)threshold[f]*=decay;
        }
        return 0;
    } catch(...) { return -1; }
}

GS_EXPORT int64_t gs_peak_pair(const int64_t* peaks,uint64_t n,uint32_t mindt,uint32_t targetdt,
    uint32_t targetdf,uint32_t fanout,int64_t* output,uint64_t capacity) noexcept {
    if((n&&!peaks)||(capacity&&!output)||!fanout||n>capacity/fanout) return -1;
    uint64_t kept=0;
    for(uint64_t i=0;i<n;++i){
        const auto col=peaks[2*i], f=peaks[2*i+1];uint32_t count=0;
        for(uint64_t j=i+1;j<n && count<fanout;++j){
            const auto col2=peaks[2*j],f2=peaks[2*j+1];
            const auto dt=col2-col,df=f2-f;
            if(dt>=int64_t(targetdt))break;
            if(dt>=int64_t(mindt)&&df>-int64_t(targetdf)&&df<int64_t(targetdf)){
                auto row=output+4*kept++;row[0]=col;row[1]=f;row[2]=f2;row[3]=dt;++count;
            }
        }
    }
    return int64_t(kept);
}

// Sliding, nearest-padded time median for the 21-frame whitening filter.
// Keep the sorted window across adjacent frames; only one value changes.
GS_EXPORT int gs_time_median21(uint32_t rows, uint32_t cols, const double* input,
                               double* output) noexcept {
    if (!rows || !cols || !input || !output) return -1;
    for (size_t r=0; r<rows; ++r) {
        const double* x=input+r*cols;
        double values[21];
        for (int i=0; i<21; ++i)
            values[i]=x[std::clamp<int64_t>(i-10,0,int64_t(cols)-1)];
        std::sort(values,values+21);
        output[r*cols]=values[10];
        for (size_t t=1; t<cols; ++t) {
            const double old=x[t>11 ? t-11 : 0], next=x[std::min<size_t>(cols-1,t+10)];
            if (old!=next) {
                int j=0;
                while (j<21 && values[j]!=old) ++j;
                if (j==21) return -1;
                while (j<20 && values[j+1]<next) {values[j]=values[j+1]; ++j;}
                while (j>0 && values[j-1]>next) {values[j]=values[j-1]; --j;}
                values[j]=next;
            }
            output[r*cols+t]=values[10];
        }
    }
    return 0;
}
