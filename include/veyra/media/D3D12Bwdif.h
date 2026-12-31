#pragma once
#include <memory>
struct AVFrame;
namespace veyra::media {
// FFmpeg's bwdif filter (one picture per field, only interlaced pictures) as a
// D3D12 compute pass. The driver's video processor picks its own algorithm, which
// differs between cards (#722); this one gives the same picture everywhere.
// Takes and returns AV_PIX_FMT_D3D12 frames, nothing is read back.
class D3D12Bwdif {
public:
    D3D12Bwdif();
    ~D3D12Bwdif();
    // The first picture decides size, format and device. With nnedi, D3D12Nnedi takes the
    // brightness over; if that cannot start, the plain filter goes on (usesNnedi() tells).
    bool open(const AVFrame* picture,bool nnedi=false);
    bool usesNnedi()const;
    // Like av_buffersrc_add_frame: nullptr ends the stream. Results are FFmpeg codes.
    int push(const AVFrame* picture);
    // Like av_buffersink_get_frame. Timestamps are those of the source picture.
    int receive(AVFrame* output);
private:
    struct Impl;std::unique_ptr<Impl> impl_;
};
}
