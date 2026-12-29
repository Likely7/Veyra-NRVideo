#pragma once
#include <memory>
struct AVFrame;
namespace veyra::media {
class D3D12ChromaRows;
// FFmpeg's bwdif filter (one picture per field, only interlaced pictures) as a
// D3D12 compute pass. The driver's video processor picks its own algorithm, which
// differs between cards (#722); this one gives the same picture everywhere.
// Takes and returns AV_PIX_FMT_D3D12 frames, nothing is read back.
class D3D12Bwdif {
public:
    D3D12Bwdif();
    ~D3D12Bwdif();
    // The first picture decides size, format and device. followMotion adds the second
    // stage (D3D12MotionDeinterlace); without it the picture is that of FFmpeg's filter,
    // except for the colour of broadcasts that dropped every second line of it (D3D12ChromaRows).
    // chromaRows: what was learned about the colour lines, kept by the caller from one open
    // to the next of the same stream. Filled in here; belongs to one D3D12Bwdif at a time.
    bool open(const AVFrame* picture,bool followMotion=false,std::shared_ptr<D3D12ChromaRows>* chromaRows=nullptr);
    // Like av_buffersrc_add_frame: nullptr ends the stream. Results are FFmpeg codes.
    int push(const AVFrame* picture);
    // Like av_buffersink_get_frame. Timestamps are those of the source picture.
    int receive(AVFrame* output);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
