#pragma once

// Shared text and bitmap subtitle loading, including external SUP/VobSub and
// container tracks. Bitmap subtitles retain their authored canvas and palette.
#include <atomic>
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <array>
#include <cstdint>

namespace veyra::engine {

// Colors are 0xAARRGGBB. Sizes are in 96-DPI logical pixels; 0 means "follow
// the viewer's global subtitle size".
struct SubtitleStyle {
    std::wstring font;
    double size=0;
    uint32_t primary=0xFFFFFFFFu;
    uint32_t outline=0xC0000000u;
    uint32_t back=0x80000000u;
    double outlineWidth=0;
    double shadow=0;
    int alignment=2;              // numpad layout: 1..9, 2 = bottom centre
    double marginL=0,marginR=0,marginV=0;
    bool bold=false,italic=false,background=false;
};

struct SubtitleBitmap {
    int x=0,y=0,width=0,height=0;
    std::array<uint32_t,256> palette{}; // premultiplied ARGB
    std::vector<uint32_t> runs;        // upper 24 bits = count, low 8 = palette index
    std::vector<uint32_t> pixels()const{return {};}
};
struct SubtitleBitmapFrame {
    int width=0,height=0;             // authored display canvas
    std::vector<SubtitleBitmap> images;
};
struct SubtitleCue {
    double begin=0,end=0;
    std::wstring text;            // '\n' separated, override tags already removed
    int style=0;                  // index into SubtitleTrack::styles
    int alignOverride=0;          // 1..9 from {\anN}; 0 = keep the style value
    double posX=-1,posY=-1;       // {\pos(x,y)} in script pixels; -1 = unset
    std::shared_ptr<const SubtitleBitmapFrame> bitmap;
};

// Original ASS/SSA script for full-fidelity rendering (libass): animation,
// karaoke, \move/	/\clip/lur, drawings and container fonts. The parsed
// cues below stay as the plain-text fallback and for diagnostics.
struct SubtitleAssData {
    std::string script;                 // complete external .ass/.ssa (UTF-8)
    std::string header;                 // embedded track: codec private ASS header (UTF-8)
    struct Event { int64_t startMs=0,durationMs=0; std::string chunk; }; // "ReadOrder,Layer,Style,...,Text"
    std::vector<Event> events;          // embedded track: decoded in file order
    struct Font { std::string name; std::vector<char> data; };
    // Container attachments (Matroska fonts), shared by every ASS track of the
    // file and every published snapshot: one copy however many tracks there are.
    std::shared_ptr<const std::vector<Font>> fonts;
    std::wstring source;                // identity of the script source (path + stream)
};

struct SubtitleTrack {
    std::wstring name,language,codec,note;
    // Set for ASS/SSA tracks; snapshots are immutable once published.
    std::shared_ptr<const SubtitleAssData> ass;
    bool embedded=false;
    int streamIndex=-1;
    std::vector<SubtitleStyle> styles;
    std::vector<SubtitleCue> cues;
    std::vector<double> starts;   // parallel to cues; sorted, for binary search
    int offsetMs=0;               // viewer offset (per track, not persisted)
    double scriptWidth=1920,scriptHeight=1080; // ASS PlayRes, for \pos scaling
    bool usable() const {return !cues.empty();}
    void rebuildIndex(){}
};

inline SubtitleTrack loadSubtitleFile(const std::wstring&){return {};}
inline std::vector<SubtitleTrack> loadExternalSubtitleTracks(const std::wstring&,std::stop_token ={},
    const std::function<void(const std::vector<SubtitleTrack>&)>& ={}){return {};}
inline std::vector<SubtitleTrack> loadEmbeddedSubtitleTracks(const std::wstring&,std::stop_token ={},
    const std::function<void(const std::vector<SubtitleTrack>&)>& ={},const std::atomic<bool>* =nullptr){return {};}
inline bool subtitleServerFile(const std::wstring&){return false;}
inline uint64_t subtitleServerScanBytes(){return 0;}

class SubtitleLoader {
public:
    struct Result {uint64_t generation=0;bool complete=false;std::vector<SubtitleTrack> tracks;};
    void setReadGate(std::shared_ptr<const std::atomic<bool>>){}
    uint64_t request(std::wstring,std::wstring ={}){return 0;}
    uint64_t requestFile(std::wstring){return 0;}
    std::optional<Result> poll(){return std::nullopt;}
};

inline std::vector<const SubtitleCue*> cuesAt(const SubtitleTrack&,double,size_t =4){return {};}
inline std::wstring textAt(const SubtitleTrack&,double){return {};}
struct SubtitleAlignResult { bool ok=false; int offsetMs=0; double score=0; std::wstring detail; };
inline SubtitleAlignResult alignSubtitleToAudio(const std::wstring&,const SubtitleTrack&,int =30,std::stop_token ={}){return {};}
inline std::vector<SubtitleCue> loadSrt(const std::wstring&){return {};}
inline std::wstring subtitleAt(const std::vector<SubtitleCue>&,double){return {};}
inline bool isTextSubtitleCodec(const std::wstring&){return false;}
} // namespace veyra::engine
