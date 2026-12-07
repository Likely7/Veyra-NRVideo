#include "veyra/engine/Subtitles.h"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string_view>

namespace {
int runTimelineSuite(const std::filesystem::path& root){
    using namespace veyra::engine;
    int checks=0,failures=0;
    auto check=[&](bool ok,const char* label){
        ++checks;failures+=!ok;
        std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';
    };
    // 1. Embedded SRT inside a container with positive start_time (+5.0 s).
    {
        const auto tracks=loadEmbeddedSubtitleTracks((root/L"start_5s.mkv").wstring());
        check(tracks.size()==1&&tracks[0].embedded&&tracks[0].cues.size()==2,
              "start_5s.mkv embedded SRT decodes 2 cues");
        if(tracks.size()==1&&tracks[0].cues.size()==2){
            const auto& c=tracks[0].cues;
            check(c[0].text==L"HELLO_AT_0_5S"&&std::abs(c[0].begin-0.5)<0.05&&std::abs(c[0].end-3.5)<0.05,
                  "start_5s.mkv cue 0 normalized to 0.5..3.5s");
            check(c[1].text==L"SECOND_AT_4S"&&std::abs(c[1].begin-4.0)<0.05&&std::abs(c[1].end-7.0)<0.05,
                  "start_5s.mkv cue 1 normalized to 4.0..7.0s");
        }
    }
    // 2. Embedded ASS inside a container with positive start_time (+5.0 s):
    // both plain-text cues and libass SubtitleAssData::events must subtract start_time.
    {
        const auto tracks=loadEmbeddedSubtitleTracks((root/L"ass_5s.mkv").wstring());
        check(tracks.size()==1&&tracks[0].embedded&&tracks[0].cues.size()==2&&tracks[0].ass&&tracks[0].ass->events.size()==2,
              "ass_5s.mkv embedded ASS decodes 2 cues and 2 libass events");
        if(tracks.size()==1&&tracks[0].cues.size()==2&&tracks[0].ass&&tracks[0].ass->events.size()==2){
            const auto& c=tracks[0].cues;
            const auto& ev=tracks[0].ass->events;
            check(c[0].text==L"ASS_AT_0_5S"&&std::abs(c[0].begin-0.5)<0.05&&std::abs(c[0].end-3.5)<0.05,
                  "ass_5s.mkv cue 0 normalized to 0.5..3.5s");
            check(c[1].text==L"ASS_AT_4S"&&std::abs(c[1].begin-4.0)<0.05&&std::abs(c[1].end-7.0)<0.05,
                  "ass_5s.mkv cue 1 normalized to 4.0..7.0s");
            check(std::abs(double(ev[0].startMs)-500.0)<50.0&&std::abs(double(ev[0].durationMs)-3000.0)<50.0,
                  "ass_5s.mkv libass event 0 normalized to 500ms + 3000ms");
            check(std::abs(double(ev[1].startMs)-4000.0)<50.0&&std::abs(double(ev[1].durationMs)-3000.0)<50.0,
                  "ass_5s.mkv libass event 1 normalized to 4000ms + 3000ms");
        }
    }
    // 3. Standalone FFmpeg-demuxed subtitle files starting at t=10s must NOT subtract their first-cue start_time.
    {
        const auto ext=loadExternalSubtitleTracks((root/L"external_10s.mpl").wstring());
        check(ext.size()==1&&!ext[0].embedded&&ext[0].cues.size()==1&&
              std::abs(ext[0].cues[0].begin-10.0)<0.05&&std::abs(ext[0].cues[0].end-13.0)<0.05,
              "external demuxed subtitle starting at 10s preserves 10..13s");
        const auto direct=loadEmbeddedSubtitleTracks((root/L"sub_only_10s.mkv").wstring());
        check(direct.size()==1&&direct[0].cues.size()==1&&
              std::abs(direct[0].cues[0].begin-10.0)<0.05&&std::abs(direct[0].cues[0].end-13.0)<0.05,
              "subtitle-only file passed to loadEmbeddedSubtitleTracks preserves 10..13s");
    }
    // 4. alignSubtitleToAudio on a positive start_time (+5.0 s) container:
    // speech bursts at 2..4s & 6..8s, cues early by 1.0s at 1..3s & 5..7s -> total offset ~+1000ms (idempotent).
    {
        const auto media=(root/L"align_5s.mkv").wstring();
        auto tracks=loadEmbeddedSubtitleTracks(media);
        check(tracks.size()==1&&tracks[0].cues.size()==2,"align_5s.mkv embedded track loaded");
        if(tracks.size()==1&&tracks[0].cues.size()==2){
            const auto first=alignSubtitleToAudio(media,tracks[0],5);
            std::cout<<"align_first ok="<<first.ok<<" offsetMs="<<first.offsetMs<<" score="<<first.score<<'\n';
            check(first.ok&&std::abs(first.offsetMs-1000)<=120,
                  "alignSubtitleToAudio returns ~+1000ms on +5s start_time container");
            tracks[0].offsetMs=500;
            const auto second=alignSubtitleToAudio(media,tracks[0],5);
            std::cout<<"align_second ok="<<second.ok<<" offsetMs="<<second.offsetMs<<" score="<<second.score<<'\n';
            check(second.ok&&std::abs(second.offsetMs-1000)<=120,
                  "alignSubtitleToAudio returns total offset idempotently when track.offsetMs != 0");
        }
    }
    std::cout<<"timeline checks="<<checks<<" failures="<<failures<<'\n';
    return failures?1:0;
}
} // namespace

// Golden text is independent of parsing implementation. The MKV contains the
// same authored cues as the external files, decoded by the actual FFmpeg build.
int wmain(int argc,wchar_t** argv){
    if(argc==3&&std::wstring_view(argv[1])==L"--timeline")return runTimelineSuite(argv[2]);
    if(argc!=2)return 2;
    const std::filesystem::path root=argv[1];
    const std::vector<std::wstring> expected={
        L"It is over, Sauron.", L"Ka-Zar, I warn you!",
        L"Your reign of terror over\nthe Savage Land ends now!",
        L"I am Zaladane,\nHigh Priestess of\nthe Sun God, Garokk.",
        L"中文，第一行\nEnglish, second line\n第三行, 原样保留",
        L"A, B, C, D, E, F, G, H, I, J, K.",
    };
    bool all=true;
    auto check=[&](const veyra::engine::SubtitleTrack& t){
        bool ok=t.cues.size()==expected.size();
        for(size_t k=0;k<std::min(t.cues.size(),expected.size());++k){
            const auto& c=t.cues[k];
            const bool match=c.text==expected[k]&&std::abs(c.begin-k*3.)<.03&&std::abs(c.end-(k*3.+2.5))<.03;
            if(!match)std::cout<<"MISMATCH cue="<<k<<" textChars="<<c.text.size()<<" expected="<<expected[k].size()<<" times="<<c.begin<<".."<<c.end<<'\n';
            ok&=match;
        }
        std::cout<<(ok?"PASS":"FAIL")<<" embedded="<<t.embedded<<" cues="<<t.cues.size()<<'\n';all&=ok;
    };
    for(auto name:{L"golden.srt",L"golden.ass",L"golden.vtt"})check(veyra::engine::loadSubtitleFile((root/name).wstring()));
    auto tracks=veyra::engine::loadEmbeddedSubtitleTracks((root/L"golden.mkv").wstring());
    if(tracks.size()!=2)all=false;
    for(const auto& t:tracks)check(t);
    return all?0:1;
}
