#pragma once
#include <memory>
#include <optional>
#include <string>
struct AVFrame;
namespace veyra::media {
struct HardwareSurfaceView;
// Optional LGPL FFmpeg filter module. GPU surfaces stay on GPU; software
// decoded frames use bwdif. Sources own demux/decode/PTS and seek resets.
class FFmpegDeinterlacer {
public:
    static bool available();
    FFmpegDeinterlacer();
    ~FFmpegDeinterlacer();
    // topFieldFirst: the order of the first picture (see push).
    bool open(const AVFrame*,const HardwareSurfaceView*,int tbNum,int tbDen,int fpsNum,int fpsDen,std::optional<bool> topFieldFirst={});
    // topFieldFirst: deinterlace this picture in this order, whatever its flag says.
    int push(const AVFrame*,const HardwareSurfaceView* = nullptr,std::optional<bool> topFieldFirst={});
    int receive(const AVFrame**);
    int timeBaseNum()const;
    double observedPictureRate()const;
    int timeBaseDen()const;
    bool active()const;
    bool usesExtendedEdge() const;
    const std::string& path()const;
    void close();
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
