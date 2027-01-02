// RTX Video SR model families (standard 1..4, high bitrate 16..19, streaming
// 21/23) with tiers, double SR and the supersample shrink across families, and
// persistence. Older readers reject the Video Effects values, so files that use
// them (as the base or the second SR) get a new version (settings presets) or a
// .video-ai sidecar (preset library, mode session); the older file stays as it was.
// Since 2026-11-08 double SR also takes DLSS SR and FSR in either pass; a DLSS SR /
// FSR second pass gets its own version again (v36, library v19 / session v14 in
// a .dual-sr-any sidecar).
#include "veyra/engine/BackendRecovery.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/PresetStore.h"
#include "veyra/engine/PresetLibrary.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
using namespace veyra::engine;
using veyra::pipeline::SrTarget;using veyra::pipeline::SrPrescale;using veyra::pipeline::SrOutput;
namespace {
unsigned checks=0,failures=0;
void check(bool ok,const char* why){++checks;if(!ok){++failures;std::cout<<"FAIL "<<why<<'\n';}}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {(std::istreambuf_iterator<char>(f)),{}};}
std::filesystem::path sidecar(const std::filesystem::path& p,const wchar_t* suffix=L".video-ai"){return std::filesystem::path(p).concat(suffix);}
// Every file of one library: the base name plus the sidecars older versions chained onto it.
std::map<std::wstring,std::string> files(const std::filesystem::path& base){
    std::map<std::wstring,std::string> out;
    for(const auto& e:std::filesystem::directory_iterator(base.parent_path()))
        if(e.path().filename().wstring().starts_with(base.filename().wstring()))out[e.path().filename().wstring()]=bytes(e.path());
    return out;
}
bool kept(const std::map<std::wstring,std::string>& before,const std::map<std::wstring,std::string>& after){
    return std::all_of(before.begin(),before.end(),[&](const auto& f){const auto it=after.find(f.first);return it!=after.end()&&it->second==f.second;});
}
veyra::pipeline::EnhanceGraphDesc describe(const EnhancementSettings& s,uint32_t width,uint32_t height,veyra::pipeline::ResolutionPlan* plan=nullptr,
                                           bool nvidia=true,bool still=false){
    StageRequest request;request.sr=s.sr;request.width=width;request.height=height;request.nvidiaAdapter=nvidia;request.stillImage=still;
    veyra::pipeline::EnhanceGraphDesc desc;const auto p=describeStages(request,s,desc);
    if(plan)*plan=p;
    return desc;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||!std::filesystem::path(argv[1]).is_absolute())return 2;
    const std::filesystem::path root=argv[1];if(!std::filesystem::create_directories(root))return 2;

    // Stored values: 0 DLSS, 5 FSR, and the four RTX Video SR families (standard 1..4, deblur 12..15, high bitrate 16..19, streaming 21/23).
    for(uint32_t q=0;q<40;++q){
        const bool rtx=(q>=1&&q<=4)||(q>=12&&q<=15)||(q>=16&&q<=19)||q==21||q==23;
        check(rtxVideoSr(q)==rtx,"RTX Video SR family values");
        check(validVideoSrQuality(q)==(rtx||q==0||q==kVideoSrFsr||q==24||q==25||q==26||q==kVideoSrXess||q==kVideoSrFsr4),"stored SR quality table");
        EnhancementSettings s;s.sr=true;s.videoSrQuality=q;
        check(s.validate().empty()==validVideoSrQuality(q),"validation accepts exactly the stored SR qualities");
        check(ngxVideoSr(q)==(q>=1&&q<=4)&&deblurVideoSr(q)==(q>=12&&q<=15)&&vfxVideoSr(q)==(rtx&&q>=16),"standard runs on NGX, deblur 12..15 on NGX 1.8.3, high bitrate/streaming >=16");
    }
    check(vfxVideoSrNeedsAmpere(21)&&vfxVideoSrNeedsAmpere(23)&&!vfxVideoSrNeedsAmpere(16)&&!vfxVideoSrNeedsAmpere(19)&&!vfxVideoSrNeedsAmpere(4),
          "only the streaming family needs Ampere");
    {
        EnhancementSettings s;
        s.sr=true;s.srTarget=SrTarget::Uhd4K;
        StageRequest request;
        request.width=1280;request.height=720;request.sr=true;
        veyra::pipeline::EnhanceGraphDesc desc;
        for(uint32_t quality:{kVideoSrNis,kVideoSrAmf10,kVideoSrAmf11}){
            s.videoSrQuality=quality;
            check(!temporalVideoSr(quality),"spatial SR never requests temporal guidance");
            for(const auto& [nvidia,amd]:{std::pair{true,false},{false,true},{false,false}}){
                request.nvidiaAdapter=nvidia;request.amdAdapter=amd;
                describeStages(request,s,desc);
                check(desc.enableSr==(quality==kVideoSrNis||amd),"spatial SR follows the selected adapter");
            }
        }
        auto restored=s;
        restored.videoSrQuality=kVideoSrAmf10;
        check(disableUnsupportedNvidiaEffects(restored,true)&&!restored.sr,
            "an AMD VideoSR preference is disabled after switching to NVIDIA");
        restored=s;
        restored.videoSrQuality=kVideoSrNis;
        disableUnsupportedNvidiaEffects(restored,false,true);
        check(restored.sr,"NIS survives non-NVIDIA settings normalization");
        s.videoSrQuality=kVideoSrAmf10;
        s.dualSrQuality=kVideoSrNis;s.dualSrEnabled=true;s.srPrescale=SrPrescale::P1080;
        check(dualSrRuns(s,false,false,true)&&!dualSrRuns(s,true),"mixed AMD VideoSR/NIS double SR needs the AMD adapter");
    }
    // Family + tier <-> stored value.
    for(uint32_t tier=1;tier<=4;++tier){
        check(videoSrQualityFor(VideoSrFamily::Standard,tier)==tier,"standard tiers are 1..4");
        check(videoSrQualityFor(VideoSrFamily::Deblur,tier)==11+tier,"deblur tiers are 12..15");
        check(videoSrQualityFor(VideoSrFamily::HighBitrate,tier)==15+tier,"high bitrate tiers are 16..19");
        check(videoSrQualityFor(VideoSrFamily::Streaming,tier)==(tier<=2?21u:23u),"streaming has medium and ultra only");
        for(auto family:{VideoSrFamily::Standard,VideoSrFamily::Deblur,VideoSrFamily::HighBitrate}){
            const auto q=videoSrQualityFor(family,tier);
            check(videoSrFamily(q)==family&&videoSrTier(q)==tier,"family and tier round trip");
        }
    }
    check(videoSrFamily(21)==VideoSrFamily::Streaming&&videoSrTier(21)==2&&videoSrFamily(23)==VideoSrFamily::Streaming&&videoSrTier(23)==4,
          "streaming values report medium and ultra");
    check(videoSrQualityFor(VideoSrFamily::HighBitrate,0)==16&&videoSrQualityFor(VideoSrFamily::HighBitrate,9)==19,"tiers clamp to 1..4");
    // Switching the algorithm keeps the tier (issue 729): `kept` is what the preferences hold.
    {
        constexpr VideoSrFamily families[]={VideoSrFamily::Standard,VideoSrFamily::HighBitrate,VideoSrFamily::Streaming,VideoSrFamily::Deblur};
        constexpr uint32_t others[]={0,kVideoSrFsr,kVideoSrNis,kVideoSrAmf10,kVideoSrXess,kVideoSrFsr4};
        const auto picked=[](uint32_t kept,uint32_t from,uint32_t to){return keepVideoSrTier(to,keptVideoSrTier(from,kept));};
        const auto tierAt=[&](uint32_t kept,uint32_t from,uint32_t to){return keptVideoSrTier(to,picked(kept,from,to));};
        for(auto family:families)for(uint32_t tier=1;tier<=4;++tier)for(uint32_t before=0;before<=4;++before){
            const auto q=videoSrQualityFor(family,tier);
            for(auto other:others)
                check(videoSrQualityFor(family,keptVideoSrTier(other,picked(before,q,other)))==q,"an RTX family comes back from another algorithm at its tier");
            for(auto next:families){
                const auto there=videoSrQualityFor(next,keptVideoSrTier(q,before));
                check(videoSrQualityFor(family,tierAt(before,q,there))==q,"a switch to another RTX family and back keeps the tier");
            }
        }
        check(tierAt(0,3,23)==3&&tierAt(0,1,21)==1&&tierAt(0,2,21)==2&&tierAt(0,4,23)==4,
              "streaming shows high as ultra and low as medium without losing them");
        const auto high=picked(0,3,23),low=picked(0,1,21);
        check(tierAt(high,23,21)==2&&tierAt(low,21,23)==4,"a tier picked on streaming replaces the kept one");
        check(tierAt(high,23,0)==3&&tierAt(picked(high,23,0),0,23)==3,"and is still kept after another algorithm");
        check(keptVideoSrTier(4,1)==4&&keptVideoSrTier(13,4)==2&&keptVideoSrTier(21,1)==2&&keptVideoSrTier(23,3)==4&&keptVideoSrTier(21,high)==2,
              "a quality set by a preset or a fallback counts over the kept tier");
        for(uint32_t q:{1u,2u,3u,4u,12u,19u,21u,23u})check(keptVideoSrTier(q,0)==videoSrTier(q),"without a kept tier the quality has the word");
        for(auto other:others)for(uint32_t kept:{0u,5u,kTierHidden,kTierHidden+5u,99u,~0u})
            check(keptVideoSrTier(other,kept)==kDefaultVideoSrQuality,"no kept tier, or an invalid one, is medium");
    }

    // Double SR and the supersample shrink accept every family, also mixed.
    {
        EnhancementSettings s;s.sr=true;s.videoSrQuality=19;s.dualSrEnabled=true;s.dualSrQuality=23;s.srPrescale=SrPrescale::P1080;
        check(s.validate().empty(),"high bitrate base with a streaming second pass");
        auto active=s.activeVideoSettings();
        check(active.dualSrEnabled&&active.dualSrQuality==23&&active.srPrescale==SrPrescale::P1080,"double SR stays active on high bitrate");
        for(uint32_t bad2:{6u,11u,20u,22u,29u}){auto bad=s;bad.dualSrQuality=bad2;check(!bad.validate().empty(),"second SR must be a stored SR value");}
        for(uint32_t good2:{0u,kVideoSrFsr,kVideoSrNis,kVideoSrAmf10,kVideoSrAmf11,kVideoSrXess,kVideoSrFsr4}){auto good=s;good.dualSrQuality=good2;check(good.validate().empty(),"temporal and spatial SR are valid second passes");}
        s.videoSrQuality=4;s.dualSrQuality=17;check(s.validate().empty()&&s.activeVideoSettings().dualSrEnabled,"standard base with a high bitrate second pass");
        s.videoSrQuality=0;check(s.activeVideoSettings().dualSrEnabled,"a DLSS SR base runs double SR");
        s.videoSrQuality=kVideoSrFsr;check(s.activeVideoSettings().dualSrEnabled,"an FSR base runs double SR");
        // The DLSS SR model belongs to every DLSS SR pass, the second one too.
        auto model=s;model.videoSrQuality=4;model.dualSrQuality=0;model.dlssSrModel=1;
        check(model.activeVideoSettings().dlssSrModel==1,"a DLSS SR second pass keeps the DLSS SR model");
        model.dualSrQuality=17;check(model.activeVideoSettings().dlssSrModel==0,"without a DLSS SR pass the model is inactive");
        // DLSS SR / FSR passes read the SR motion source, RTX Video SR passes do not.
        auto motion=s;motion.videoSrQuality=4;motion.dualSrQuality=kVideoSrFsr;
        auto spatial=motion;spatial.dualSrQuality=17;
        check(motion.temporalSr()&&!spatial.temporalSr(),"a temporal second pass needs the SR motion source");
        EnhancementSettings ss;ss.sr=true;ss.videoSrQuality=16;ss.srOutput=SrOutput::Source;
        check(ss.activeVideoSettings().srOutput==SrOutput::Source,"supersample shrink stays on high bitrate");
        ss.videoSrQuality=0;check(ss.activeVideoSettings().srOutput==SrOutput::Target,"DLSS SR drops the supersample shrink");
    }
    // The graph plan: two passes with each family's quality, supersample sizes, and no same-size restore for Video Effects.
    {
        EnhancementSettings s;s.sr=true;s.videoSrQuality=19;s.srTarget=SrTarget::Uhd4K;
        s.dualSrEnabled=true;s.dualSrQuality=23;s.dualSrTarget=SrTarget::Uhd4K;s.srPrescale=SrPrescale::P1080;
        const auto desc=describe(s,1280,720);
        check(desc.enableSr&&desc.dualSr&&desc.videoSrQuality==19&&desc.dualSrQuality==23,"double SR plan carries both families");
        check(desc.firstSrWidth==3840&&desc.firstSrHeight==2160&&desc.srInputWidth==1920&&desc.srInputHeight==1080&&
              desc.srOutputWidth==3840&&desc.srOutputHeight==2160&&desc.workWidth==3840,"double SR sizes: 720p -> 4K -> 1080p -> 4K");
        s.videoSrQuality=4;s.dualSrQuality=16;
        check(describe(s,1280,720).dualSr,"standard base with high bitrate second pass plans two passes");
        // DLSS SR and FSR in either pass (2026-11-08).
        s.videoSrQuality=0;s.dualSrQuality=0;
        const auto dlss=describe(s,1280,720);
        check(dlss.dualSr&&dlss.videoSrQuality==0&&dlss.dualSrQuality==0&&dlss.firstSrWidth==3840&&dlss.srInputWidth==1920&&dlss.workWidth==3840,
              "DLSS SR -> DLSS SR plans 720p -> 4K -> 1080p -> 4K");
        s.dualSrQuality=kVideoSrFsr;check(describe(s,1280,720).dualSr,"DLSS SR base with an FSR second pass");
        s.videoSrQuality=kVideoSrFsr;s.dualSrQuality=19;check(describe(s,1280,720).dualSr,"FSR base with a high bitrate second pass");
        s.videoSrQuality=17;s.dualSrQuality=0;check(describe(s,1280,720).dualSr,"high bitrate base with a DLSS SR second pass");
        // Adapters: FSR runs everywhere, the others on NVIDIA only.
        s.videoSrQuality=kVideoSrFsr;s.dualSrQuality=kVideoSrFsr;
        const auto amd=describe(s,1280,720,nullptr,false);
        check(amd.enableSr&&amd.dualSr&&amd.srInputWidth==1920,"FSR -> FSR double SR runs on a non-NVIDIA adapter");
        s.dualSrQuality=2;const auto amdSingle=describe(s,1280,720,nullptr,false);
        check(!amdSingle.dualSr&&amdSingle.enableSr,"a non-NVIDIA adapter keeps the single FSR pass when the second pass needs NVIDIA");
        // FSR skips still images, so a double SR with an FSR pass keeps one pass there.
        s.dualSrQuality=kVideoSrFsr;check(!describe(s,1280,720,nullptr,true,true).dualSr,"no double SR with FSR on a still image");
        s.videoSrQuality=0;s.dualSrQuality=0;check(describe(s,1280,720,nullptr,true,true).dualSr,"DLSS SR double SR on a still image");
        EnhancementSettings ss;ss.sr=true;ss.videoSrQuality=17;ss.srTarget=SrTarget::Uhd4K;ss.srOutput=SrOutput::Qhd;
        const auto sd=describe(ss,1280,720);
        check(sd.enableSr&&!sd.dualSr&&sd.srOutputWidth==3840&&sd.workWidth==2560&&sd.workHeight==1440,"high bitrate supersample: SR to 4K, shrink to 1440p");
        EnhancementSettings same;same.sr=true;same.srTarget=SrTarget::Uhd4K;same.videoSrQuality=19;
        check(!describe(same,3840,2160).enableSr,"Video Effects families do not run at the target size");
        same.videoSrQuality=4;check(!describe(same,3840,2160).enableSr,"standard family bypasses 1:1 without Smart SR (#357)");
        same.smartSr=true;check(describe(same,3840,2160).enableSr,"standard family runs at 1:1 when Smart SR is enabled");
        same.smartSr=false;same.videoSrQuality=13;check(describe(same,3840,2160).enableSr,"1:1 AI Deblur family runs at the target size");
    }

    check(previewDeblurFitsBudget(5.0,4.0,33.367,false),
          "a light UHD30 medium pass can leave real headroom for Ultra");
    check(!previewDeblurFitsBudget(10.5,8.9,33.367,false),
          "UHD30 does not attempt Ultra on a measured slow medium pass");
    check(!previewDeblurFitsBudget(25.0,4.0,33.367,false),
          "other active effects consume the same Ultra budget");
    check(!previewDeblurFitsBudget(5.0,4.0,16.667,false),
          "the same graph needs more headroom at UHD60");
    check(!previewDeblurFitsBudget(5.0,0.0,33.367,false),
          "unmeasured deblur does not qualify");
    check(previewDeblurFitsBudget(20.0,12.0,33.367,true)&&!previewDeblurFitsBudget(35.0,12.0,33.367,true),
          "active Ultra is judged by its actual completed workload");
    // UHD Deblur Ultra admission follows the executed pass and each adapter's
    // timing budget, including intermediate evaluation sizes.
    {
        using veyra::pipeline::EnhanceGraphDesc;
        constexpr uint32_t nvidia = 0x10de, rtx5070 = 0x2f04;
        constexpr auto ultra = videoSrQualityFor(VideoSrFamily::Deblur, 4);
        constexpr auto medium = videoSrQualityFor(VideoSrFamily::Deblur, 2);
        EnhancementSettings s;
        s.sr = true;
        s.videoSrQuality = s.dualSrQuality = ultra;
        s.srTarget = SrTarget::Uhd4K;
        StageRequest req;
        req.sr = true;
        req.width = 3840;
        req.height = 2160;
        req.liveSource = true;
        EnhanceGraphDesc desc;
        desc.hdrInput = desc.hdrOutput = true;
        describeStages(req, s, desc);

        const auto protectedCase = [&](uint32_t vendor, uint32_t device, bool budgetVerified = false) {
            auto effective = s;
            return applyPreviewDeblurFallback(req, desc, vendor, device, effective, budgetVerified);
        };
        check(protectedCase(nvidia, rtx5070), "RTX 5070 UHD HDR live 1:1 Deblur Ultra requires fallback");
        check(protectedCase(nvidia, rtx5070, true), "RTX 5070 UHD remains protected with budget headroom");
        for (uint32_t device : {0x2204u, 0x2786u, 0x2b85u, 0u}) {
            check(protectedCase(nvidia, device), "NVIDIA UHD Ultra waits for a measured budget on each adapter");
            check(!protectedCase(nvidia, device, true), "verified budget retains UHD Ultra on other NVIDIA adapters");
        }
        check(!protectedCase(0x1002, rtx5070) && !protectedCase(0x8086, rtx5070),
              "the native NVIDIA Ultra guard leaves other vendors alone");
        auto effective = s;
        check(applyPreviewDeblurFallback(req, desc, nvidia, rtx5070, effective) &&
              effective.videoSrQuality == medium && effective.dualSrQuality == ultra,
              "1:1 fallback changes only the active SR pass");
        check(!applyPreviewDeblurFallback(req, desc, nvidia, rtx5070, effective),
              "already safe settings do not request another change");
        describeStages(req, effective, desc);
        check(desc.enableSr && desc.finalSrQuality() == medium && desc.hdrWorking(),
              "reprojection retains native HDR deblur at Medium");

        describeStages(req, s, desc);
        req.stillImage = true;
        check(!protectedCase(nvidia, rtx5070), "still pictures keep the user's choice");
        req.stillImage = false;
        req.exportJob = true;
        check(!protectedCase(nvidia, rtx5070), "offline export keeps the user's choice");
        req.exportJob = false;
        auto disabled = req;
        disabled.sr = false;
        describeStages(disabled, s, desc);
        check(!protectedCase(nvidia, rtx5070), "disabled SR never changes its saved tier");

        req.width = 1920;
        req.height = 1080;
        req.liveSource = false;
        s.srTarget = SrTarget::Uhd4K;
        s.srOutput = SrOutput::Qhd;
        s.dualSrEnabled = true;
        s.srPrescale = SrPrescale::P720;
        describeStages(req, s, desc);
        check(desc.enableSr && !desc.dualSr && desc.srInputWidth == 1920 && desc.srInputHeight == 1080 &&
              desc.srOutputWidth == 1920 && desc.srOutputHeight == 1080 && desc.workWidth == 1920 &&
              !protectedCase(nvidia, rtx5070), "old 4K Deblur presets use the actual 1080p source");
        check(s.srTarget == SrTarget::Uhd4K && s.srOutput == SrOutput::Qhd && s.dualSrEnabled,
              "the native graph keeps saved preferences for other SR algorithms");

        req.exportJob = true;
        describeStages(req, s, desc);
        check(desc.enableSr && !desc.dualSr && desc.srInputWidth == 1920 && desc.srOutputWidth == 1920 &&
              desc.workWidth == 3840 && !protectedCase(nvidia, rtx5070),
              "export evaluates Deblur in 1080p before resizing to the selected 4K output");
        req.exportJob = false;
        req.width = 3840;
        req.height = 2160;
        req.liveSource = true;
        s.srTarget = SrTarget::Qhd;
        describeStages(req, s, desc);
        check(desc.enableSr && !desc.dualSr && desc.workWidth == 3840 && protectedCase(nvidia, rtx5070),
              "a 1440p preference does not bypass the native UHD capture guard");

        req.width = 1920;
        req.height = 1080;
        req.liveSource = false;
        s.videoSrQuality = 2;
        s.srTarget = SrTarget::Uhd4K;
        describeStages(req, s, desc);
        check(desc.enableSr && !desc.dualSr && desc.srInputWidth == 1920 && desc.srOutputWidth == 3840 &&
              !protectedCase(nvidia, rtx5070), "old secondary Deblur keeps the valid primary upscaling pass");
        s.dualSrQuality = 3;
        describeStages(req, s, desc);
        check(desc.enableSr && desc.dualSr, "switching to an upscaling family reuses the saved dual SR choices");
    }

    EnhancementSettings vsr;vsr.sr=true;vsr.videoSrQuality=23;vsr.srTarget=SrTarget::Qhd;
    EnhancementSettings second;second.sr=true;second.videoSrQuality=4;second.dualSrEnabled=true;second.dualSrQuality=18;second.srPrescale=SrPrescale::P900;
    EnhancementSettings both=vsr;both.videoSrQuality=19;both.dualSrEnabled=true;both.dualSrQuality=21;both.srPrescale=SrPrescale::P1080;
    // DLSS SR / FSR second passes (2026-11-08).
    EnhancementSettings dlssSecond;dlssSecond.sr=true;dlssSecond.videoSrQuality=4;dlssSecond.dualSrEnabled=true;dlssSecond.dualSrQuality=0;
    dlssSecond.dlssSrModel=1;dlssSecond.srPrescale=SrPrescale::P1080;
    EnhancementSettings fsrSecond;fsrSecond.sr=true;fsrSecond.videoSrQuality=0;fsrSecond.dualSrEnabled=true;fsrSecond.dualSrQuality=kVideoSrFsr;
    fsrSecond.srPrescale=SrPrescale::P900;fsrSecond.srTarget=SrTarget::Uhd8K;

    // The file, library and session keep their downgrade counterparts when
    // either pass selects XeSS. A live source never creates the SDK context.
    {
        EnhancementSettings xess;xess.sr=true;xess.videoSrQuality=kVideoSrXess;
        xess.srTarget=SrTarget::Uhd4K;
        StageRequest request;request.sr=true;request.width=1280;request.height=720;request.nvidiaAdapter=false;
        veyra::pipeline::EnhanceGraphDesc desc;
        check(describeStages(request,xess,desc).srApplied&&desc.enableSr,"XeSS runs on a non-NVIDIA video adapter");
        request.liveSource=true;
        check(!describeStages(request,xess,desc).srApplied&&!desc.enableSr&&desc.fixedExecutionPlanError.empty(),
            "live playback retains its source extent when the preset uses XeSS");
        request.liveSource=false;request.stillImage=true;
        check(!describeStages(request,xess,desc).srApplied&&!desc.enableSr&&desc.fixedExecutionPlanError.empty(),
            "a still image leaves the XeSS preset inactive");
        auto dual=xess;dual.videoSrQuality=kVideoSrNis;dual.dualSrQuality=kVideoSrXess;dual.dualSrEnabled=true;
        dual.srPrescale=SrPrescale::P1080;
        request.stillImage=false;
        check(describeStages(request,dual,desc).dualSrApplied&&desc.enableSr,"XeSS can run as the second video pass");
        request.liveSource=true;
        check(!describeStages(request,dual,desc).dualSrApplied&&desc.enableSr&&desc.videoSrQuality==kVideoSrNis,
            "the other live SR pass remains active when the second pass is XeSS");

        const auto flatPath=root/L"xess.txt";
        PresetStore flat(flatPath);
        check(flat.put(L"older",EnhancementSettings{}),"save a pre-XeSS flat preset");
        const auto flatOld=files(flatPath);
        check(flat.put(L"XeSS",xess)&&flat.put(L"XeSS second",dual)&&
            kept(flatOld,files(flatPath))&&bytes(sidecar(flatPath,L".xess-sr")).starts_with("VEYRA_PRESETS 40\n"),
            "XeSS flat presets are isolated in v40");
        PresetStore flatReader(flatPath);
        check(flatReader.load()&&flatReader.entries().size()==3&&flatReader.entries()[1].settings==xess&&
            flatReader.entries()[2].settings==dual,"XeSS flat presets round trip both passes");

        const auto sessionPath=root/L"xess.session";
        ChainSessionStore sessionWriter(sessionPath);
        auto oldSession=std::make_unique<ChainSession>(ChainSession::initial({}));
        check(sessionWriter.save(*oldSession),"save a pre-XeSS session");
        const auto sessionOld=files(sessionPath);
        auto xessSession=std::make_unique<ChainSession>(ChainSession::initial(xess));
        check(xessSession->select(ChainMode::Node),"initialize the XeSS node mode");
        auto editor=std::make_shared<NodeEditorDocument>();
        editor->nodes=xessSession->configurations[1].chain;editor->globals=ChainGlobalSettings::capture(dual);
        check(editor->layout.initialize(editor->nodes).accepted,"initialize the XeSS editor document");
        xessSession->configurations[1].editor=editor;
        check(sessionWriter.save(*xessSession)&&kept(sessionOld,files(sessionPath))&&
            bytes(sidecar(sessionPath,L".xess-sr")).starts_with("VEYRA_CHAIN_SESSION 22\n"),
            "XeSS mode state and editor use their own session schema");
        ChainSessionStore sessionReader(sessionPath);
        auto restored=std::make_unique<ChainSession>();
        check(sessionReader.load(*restored)&&*restored==*xessSession,"XeSS session restores list and editor values");

        const auto libraryPath=root/L"xess.library";
        PresetLibrary library(libraryPath);library.setIncludeBuiltins(false);
        auto entry=std::make_unique<PresetEntry>();entry->name=L"older";entry->chain=toChain(EnhancementSettings{});
        check(library.put(*entry),"save a pre-XeSS library");
        const auto libraryOld=files(libraryPath);
        entry->name=L"XeSS";entry->chain=toChain(xess);entry->globals=ChainGlobalSettings::capture(xess);
        auto draft=std::make_unique<PresetEntry>();draft->name=L"XeSS editor";draft->kind=ChainMode::Node;
        draft->nodeConfiguration=xessSession->configurations[1];draft->chain=draft->nodeConfiguration->chain;
        check(library.put(*entry)&&library.put(*draft)&&kept(libraryOld,files(libraryPath))&&
            bytes(sidecar(libraryPath,L".xess-sr")).starts_with("VEYRA_PRESET_LIBRARY 27\n"),
            "XeSS library entries are isolated from the older library");
        PresetLibrary libraryReader(libraryPath);libraryReader.setIncludeBuiltins(false);
        check(libraryReader.load()&&libraryReader.entries().size()==3&&
            libraryReader.entries()[1]==*entry&&libraryReader.entries()[2]==*draft,
            "XeSS library restores list and editor entries");
        const auto exported=root/L"xess.vpreset";
        check(library.exportEntry(2,exported)&&bytes(exported).starts_with("VEYRA_PRESET_LIBRARY 27\n"),
            "standalone XeSS export declares its version");
        PresetLibrary imported(root/L"xess-imported.library");imported.setIncludeBuiltins(false);
        std::wstring importedName;
        check(imported.importFile(exported,importedName)&&imported.entries().size()==1&&
            imported.entries()[0]==*draft,"standalone XeSS import restores the editor preset");
    }

    {
        EnhancementSettings defaults;defaults.sr=true;defaults.videoSrQuality=kVideoSrFsr;
        auto sharp=defaults;sharp.fsrSrSharpness=60;
        check(defaults.fsrSrSharpness==0&&!requiresGraphRebuild(defaults,sharp)&&
            !defaults.sameActiveVideoParameters(sharp),"RCAS is off by default and changes only a live SR parameter");
        const auto graph=describe(sharp,1280,720);
        check(graph.enableSr&&graph.fsrSrSharpness>0.59f&&graph.fsrSrSharpness<0.61f,"graph forwards the FSR sharpening percentage");
        auto invalid=sharp;invalid.fsrSrSharpness=101;
        check(!invalid.validate().empty(),"FSR sharpening is limited to 0 to 100 percent");
        auto inactive=sharp;inactive.videoSrQuality=kVideoSrNis;
        check(inactive.activeVideoSettings().fsrSrSharpness==0,"inactive RCAS does not change the other SR path");

        const auto flatPath=root/L"rcas.txt";
        PresetStore flat(flatPath);
        check(flat.put(L"neutral",defaults),"save the original-format neutral FSR preset");
        const auto flatOld=files(flatPath);
        check(flat.put(L"sharp",sharp)&&kept(flatOld,files(flatPath))&&
            bytes(sidecar(flatPath,L".fsr-rcas")).starts_with("VEYRA_PRESETS 41\n"),"RCAS flat presets have their own version and file");
        PresetStore flatReader(flatPath);
        check(flatReader.load()&&flatReader.entries().size()==2&&flatReader.entries()[0].settings.fsrSrSharpness==0&&
            flatReader.entries()[1].settings.fsrSrSharpness==60,"flat preset retains RCAS on and off values");

        const auto path=root/L"rcas.library";
        PresetLibrary library(path);library.setIncludeBuiltins(false);
        auto entry=std::make_unique<PresetEntry>();
        entry->name=L"neutral";entry->chain=toChain(defaults);entry->globals=ChainGlobalSettings::capture(defaults);
        check(library.put(*entry),"default RCAS uses the existing library format");
        const auto libraryOld=files(path);
        entry->name=L"sharp";entry->globals=ChainGlobalSettings::capture(sharp);
        check(library.put(*entry)&&kept(libraryOld,files(path))&&
            bytes(sidecar(path,L".fsr-rcas")).starts_with("VEYRA_PRESET_LIBRARY 28\n"),"RCAS library preserves the older file");
        const auto exported=root/L"sharp.vpreset";
        check(library.exportEntry(1,exported)&&bytes(exported).starts_with("VEYRA_PRESET_LIBRARY 28\n"),"standalone RCAS export is versioned");
        PresetLibrary imported(root/L"rcas-imported.library");imported.setIncludeBuiltins(false);
        std::wstring importedName;
        check(imported.importFile(exported,importedName)&&imported.entries().size()==1&&
            imported.entries()[0]==*entry,"standalone RCAS restores its stored value");

        const auto sessionPath=root/L"rcas.session";
        ChainSessionStore writer(sessionPath);
        auto session=std::make_unique<ChainSession>(ChainSession::initial(defaults));
        check(session->select(ChainMode::Node)&&writer.save(*session),"save the neutral list and node session");
        const auto sessionOld=files(sessionPath);
        session->configurations[0].fsrSrSharpness=60;
        auto editor=std::make_shared<NodeEditorDocument>();editor->nodes=session->configurations[1].chain;
        editor->globals=ChainGlobalSettings::capture(sharp);
        editor->globals->fsrSrSharpness=35;
        check(editor->layout.initialize(editor->nodes).accepted,"initialize the RCAS node editor");
        session->configurations[1].editor=editor;
        check(writer.save(*session)&&kept(sessionOld,files(sessionPath))&&
            bytes(sidecar(sessionPath,L".fsr-rcas")).starts_with("VEYRA_CHAIN_SESSION 23\n"),"RCAS session preserves the earlier file");
        ChainSessionStore reader(sessionPath);
        auto restored=std::make_unique<ChainSession>();
        check(reader.load(*restored)&&*restored==*session,"RCAS persists for both list and node editor sessions");
    }

    {
        EnhancementSettings xess;
        xess.sr=true;xess.videoSrQuality=kVideoSrXess;xess.dualSrEnabled=true;
        xess.dualSrQuality=kVideoSrFsr;xess.srPrescale=SrPrescale::P720;
        auto both=xess;both.fsrSrSharpness=55;
        const auto graph=describe(both,1280,720);
        check(graph.dualSr&&graph.videoSrQuality==kVideoSrXess&&graph.dualSrQuality==kVideoSrFsr&&
            graph.fsrSrSharpness>0.54f&&graph.fsrSrSharpness<0.56f,"XeSS to FSR preserves both stage parameters");

        const auto flatPath=root/L"combined.txt";
        PresetStore flat(flatPath);
        check(flat.put(L"neutral",EnhancementSettings{})&&flat.put(L"XeSS",xess),"flat presets can first select XeSS");
        const auto flatOld=files(flatPath);
        check(flat.put(L"both",both)&&kept(flatOld,files(flatPath))&&
            bytes(sidecar(flatPath,L".fsr-rcas")).starts_with("VEYRA_PRESETS 41\n"),"combined flat presets preserve the v40 file");
        PresetStore flatReader(flatPath);
        check(flatReader.load()&&flatReader.entries().size()==3&&flatReader.entries().back().settings==both,
            "combined flat preset restores XeSS plus RCAS");

        const auto libraryPath=root/L"combined.library";
        PresetLibrary library(libraryPath);library.setIncludeBuiltins(false);
        auto entry=std::make_unique<PresetEntry>();entry->name=L"XeSS";entry->chain=toChain(xess);
        entry->globals=ChainGlobalSettings::capture(xess);
        check(library.put(*entry),"write XeSS library before adding RCAS");
        const auto libraryOld=files(libraryPath);
        entry->name=L"both";entry->globals=ChainGlobalSettings::capture(both);
        check(library.put(*entry)&&kept(libraryOld,files(libraryPath))&&
            bytes(sidecar(libraryPath,L".fsr-rcas")).starts_with("VEYRA_PRESET_LIBRARY 28\n"),"combined library keeps its v27 counterpart");
        PresetLibrary libraryReader(libraryPath);libraryReader.setIncludeBuiltins(false);
        check(libraryReader.load()&&libraryReader.entries().size()==2&&libraryReader.entries().back()==*entry,
            "combined library reloads the XeSS to FSR preset");

        const auto sessionPath=root/L"combined.session";
        ChainSessionStore writer(sessionPath);
        auto session=std::make_unique<ChainSession>(ChainSession::initial(xess));
        check(writer.save(*session),"write the XeSS session before adding RCAS");
        const auto sessionOld=files(sessionPath);
        session->configurations[0].fsrSrSharpness=55;
        check(writer.save(*session)&&kept(sessionOld,files(sessionPath))&&
            bytes(sidecar(sessionPath,L".fsr-rcas")).starts_with("VEYRA_CHAIN_SESSION 23\n"),"combined session preserves v22 and stores both controls");
        ChainSessionStore reader(sessionPath);
        auto restored=std::make_unique<ChainSession>();
        check(reader.load(*restored)&&*restored==*session,"combined session restores both settings");
        session->configurations[0].fsrSrSharpness=0;
        session->configurations[0].srTarget=SrTarget::Qhd;
        check(writer.save(*session)&&kept(sessionOld,files(sessionPath)),"turning RCAS off preserves the older XeSS session");
        ChainSessionStore afterOff(sessionPath);
        check(afterOff.load(*restored)&&*restored==*session,"restarting after RCAS off restores the newest XeSS settings");
    }

    // Settings presets: v35 only when a Video Effects value is stored.
    {
        PresetStore plain(root/L"plain.txt");check(plain.load()&&plain.put(L"plain",EnhancementSettings{}),"plain settings preset");
        check(!bytes(root/L"plain.txt").starts_with("VEYRA_PRESETS 35"),"settings without new values keep the older version");
        EnhancementSettings stdDual;stdDual.sr=true;stdDual.dualSrEnabled=true;stdDual.dualSrQuality=2;stdDual.srPrescale=SrPrescale::P1080;
        PresetStore standardDual(root/L"standard-dual.txt");
        check(standardDual.load()&&standardDual.put(L"std",stdDual)&&bytes(root/L"standard-dual.txt").starts_with("VEYRA_PRESETS 34"),"standard double SR keeps v34");
        PresetStore store(root/L"video-ai.txt");
        check(store.load()&&store.put(L"vsr",vsr)&&store.put(L"second",second)&&store.put(L"both",both),"settings presets with new values");
        check(bytes(root/L"video-ai.txt").starts_with("VEYRA_PRESETS 35"),"a Video Effects value writes v35");
        PresetStore reader(root/L"video-ai.txt");check(reader.load()&&reader.entries().size()==3,"v35 reload");
        const auto find=[&](const wchar_t* name)->const EnhancementSettings*{
            for(const auto& e:reader.entries())if(e.name==name)return &e.settings;return nullptr;};
        const auto* a=find(L"vsr");const auto* b=find(L"second");const auto* c=find(L"both");
        check(a&&a->sr&&a->videoSrQuality==23&&a->srTarget==SrTarget::Qhd,"v35 restores the base family and tier");
        check(b&&b->videoSrQuality==4&&b->dualSrEnabled&&b->dualSrQuality==18&&b->srPrescale==SrPrescale::P900,"v35 restores a Video Effects second pass");
        check(c&&c->videoSrQuality==19&&c->dualSrQuality==21&&c->srPrescale==SrPrescale::P1080,"v35 restores both passes");
        // A DLSS SR / FSR second pass: v36, older (v35) readers reject the file whole.
        PresetStore anySr(root/L"any-sr.txt");
        check(anySr.load()&&anySr.put(L"dlss",dlssSecond)&&anySr.put(L"fsr",fsrSecond),"settings presets with DLSS SR / FSR second passes");
        check(bytes(root/L"any-sr.txt").starts_with("VEYRA_PRESETS 36"),"a DLSS SR / FSR second pass writes v36");
        PresetStore anyReader(root/L"any-sr.txt");check(anyReader.load()&&anyReader.entries().size()==2,"v36 reload");
        for(const auto& e:anyReader.entries()){
            const auto& want=e.name==L"dlss"?dlssSecond:fsrSecond;
            check(e.settings.videoSrQuality==want.videoSrQuality&&e.settings.dualSrEnabled&&e.settings.dualSrQuality==want.dualSrQuality&&
                  e.settings.srPrescale==want.srPrescale&&e.settings.dlssSrModel==want.dlssSrModel&&e.settings.srTarget==want.srTarget,"v36 restores both passes");
        }
        PresetStore mixed(root/L"video-ai.txt");check(mixed.load()&&mixed.put(L"dlss",dlssSecond)&&bytes(root/L"video-ai.txt").starts_with("VEYRA_PRESETS 36"),
              "adding a DLSS SR second pass upgrades a v35 store to v36");
        PresetStore mixedReader(root/L"video-ai.txt");check(mixedReader.load()&&mixedReader.entries().size()==4,"v36 keeps the Video Effects entries");
    }

    // Preset library: new entries go to a v18 .video-ai sidecar; the older files stay.
    {
        const auto path=root/L"library.preset";
        {
            PresetLibrary old(path);old.setIncludeBuiltins(false);
            auto e=std::make_unique<PresetEntry>();e->name=L"old";EnhancementSettings s;e->chain=toChain(s);e->globals=ChainGlobalSettings::capture(s);
            check(old.load()&&old.put(*e),"older library entry");
        }
        const auto before=files(path);
        check(before.size()==1&&!before.begin()->second.starts_with("VEYRA_PRESET_LIBRARY 18")&&!before.begin()->first.ends_with(L".video-ai"),
              "library without new values keeps an older version and file");
        std::vector<std::unique_ptr<PresetEntry>> saved;
        for(const auto& [name,settings]:{std::pair{L"vsr",&vsr},std::pair{L"second",&second},std::pair{L"both",&both}}){
            PresetLibrary library(path);library.setIncludeBuiltins(false);check(library.load(),"library reload before save");
            auto e=std::make_unique<PresetEntry>();e->name=name;e->chain=toChain(*settings);e->globals=ChainGlobalSettings::capture(*settings);
            check(library.put(*e),"save an entry with a Video Effects value");saved.push_back(std::move(e));
        }
        const auto after=files(path);
        check(kept(before,after),"older library file untouched");
        check(after.size()==before.size()+1&&std::any_of(after.begin(),after.end(),[&](const auto& f){
            return !before.contains(f.first)&&f.first.ends_with(L".video-ai")&&f.second.starts_with("VEYRA_PRESET_LIBRARY 18");}),
              "library writes v18 to one new .video-ai sidecar");
        PresetLibrary reloaded(path);reloaded.setIncludeBuiltins(false);
        check(reloaded.load()&&reloaded.entries().size()==4,"library reload reads the sidecar");
        for(const auto& e:saved){
            const auto it=std::find_if(reloaded.entries().begin(),reloaded.entries().end(),[&](const auto& r){return r.name==e->name;});
            check(it!=reloaded.entries().end()&&*it==*e,"library restores the full entry");
            if(it==reloaded.entries().end()||!e->globals)continue;
            EnhancementSettings applied;PresetLibrary::apply(*it,applied);
            check(applied.videoSrQuality==e->globals->videoSrQuality&&applied.dualSrQuality==e->globals->dualSrQuality&&
                  applied.dualSrEnabled==e->globals->dualSrEnabled,"applying restores both SR passes");
        }
        // Removing the new values keeps the newer build on the sidecar.
        PresetLibrary trimmed(path);trimmed.setIncludeBuiltins(false);check(trimmed.load(),"reload before removal");
        for(const auto* name:{L"vsr",L"second",L"both"}){
            const auto& list=trimmed.entries();
            const auto it=std::find_if(list.begin(),list.end(),[&](const auto& r){return r.name==name;});
            check(it!=list.end()&&trimmed.erase(size_t(it-list.begin())),"remove new entry");
        }
        const auto removed=files(path);
        check(kept(before,removed)&&removed.size()==before.size()+1,"removal writes the sidecar, not the older file");
    }

    // Preset library with DLSS SR / FSR second passes: v19 in a .dual-sr-any sidecar.
    {
        const auto path=root/L"any-sr.preset";
        {
            PresetLibrary old(path);old.setIncludeBuiltins(false);
            auto e=std::make_unique<PresetEntry>();e->name=L"old";e->chain=toChain(vsr);e->globals=ChainGlobalSettings::capture(vsr);
            check(old.load()&&old.put(*e),"library entry with a Video Effects value");
        }
        const auto before=files(path);
        check(before.size()==1&&before.begin()->first.ends_with(L".video-ai")&&before.begin()->second.starts_with("VEYRA_PRESET_LIBRARY 18"),
              "a Video Effects library stays v18 in its sidecar");
        std::vector<std::unique_ptr<PresetEntry>> saved;
        for(const auto& [name,settings]:{std::pair{L"dlss",&dlssSecond},std::pair{L"fsr",&fsrSecond}}){
            PresetLibrary library(path);library.setIncludeBuiltins(false);check(library.load(),"library reload before save");
            auto e=std::make_unique<PresetEntry>();e->name=name;e->chain=toChain(*settings);e->globals=ChainGlobalSettings::capture(*settings);
            check(library.put(*e),"save an entry with a DLSS SR / FSR second pass");saved.push_back(std::move(e));
        }
        const auto after=files(path);
        check(kept(before,after),"older library files untouched");
        check(after.size()==before.size()+1&&std::any_of(after.begin(),after.end(),[&](const auto& f){
            return !before.contains(f.first)&&f.first.ends_with(L".dual-sr-any")&&f.second.starts_with("VEYRA_PRESET_LIBRARY 19");}),
              "library writes v19 to one new .dual-sr-any sidecar");
        PresetLibrary reloaded(path);reloaded.setIncludeBuiltins(false);
        check(reloaded.load()&&reloaded.entries().size()==3,"library reload reads the newest sidecar");
        for(const auto& e:saved){
            const auto it=std::find_if(reloaded.entries().begin(),reloaded.entries().end(),[&](const auto& r){return r.name==e->name;});
            check(it!=reloaded.entries().end()&&*it==*e,"library restores the full DLSS SR / FSR entry");
            if(it==reloaded.entries().end()||!e->globals)continue;
            EnhancementSettings applied;PresetLibrary::apply(*it,applied);
            check(applied.dualSrEnabled&&applied.dualSrQuality==e->globals->dualSrQuality&&applied.videoSrQuality==e->globals->videoSrQuality&&
                  applied.validate().empty(),"applying restores a DLSS SR / FSR second pass");
        }
    }

    // Mode session (node mode, high bitrate base with a streaming second pass).
    {
        auto session=std::make_unique<ChainSession>(ChainSession::initial(both));check(session->select(ChainMode::Node),"node mode initializes");
        auto editor=std::make_shared<NodeEditorDocument>();editor->nodes=session->configurations[1].chain;
        editor->globals=ChainGlobalSettings::capture(both);check(editor->layout.initialize(editor->nodes).accepted,"node draft layout");
        session->configurations[1].editor=editor;check(session->valid(),"session valid");
        const auto path=root/L"modes.session";
        ChainSessionStore writer(path);check(writer.save(*session),"session save");
        check(!std::filesystem::exists(path)&&bytes(sidecar(path)).starts_with("VEYRA_CHAIN_SESSION 13"),"session writes v13 to the .video-ai sidecar only");
        auto restored=std::make_unique<ChainSession>();ChainSessionStore reader(path);
        check(reader.load(*restored)&&*session==*restored,"session restart restores both SR passes");
        auto plain=std::make_unique<ChainSession>(ChainSession::initial(EnhancementSettings{}));
        const auto plainPath=root/L"plain.session";ChainSessionStore plainWriter(plainPath);
        check(plainWriter.save(*plain)&&std::filesystem::exists(plainPath)&&!std::filesystem::exists(sidecar(plainPath)),"plain session keeps the older file");
        // A DLSS SR second pass: v14 in the .dual-sr-any sidecar, nothing else written.
        auto anySession=std::make_unique<ChainSession>(ChainSession::initial(dlssSecond));
        const auto anyPath=root/L"any-sr.session";ChainSessionStore anyWriter(anyPath);
        check(anyWriter.save(*anySession)&&!std::filesystem::exists(anyPath)&&!std::filesystem::exists(sidecar(anyPath))&&
              bytes(sidecar(anyPath,L".dual-sr-any")).starts_with("VEYRA_CHAIN_SESSION 14"),"session writes v14 to the .dual-sr-any sidecar only");
        auto anyRestored=std::make_unique<ChainSession>();ChainSessionStore anyReader(anyPath);
        check(anyReader.load(*anyRestored)&&*anySession==*anyRestored,"session restart restores the DLSS SR second pass");
    }

    {
        const auto path=root/L"exclusion-modes.session";
        EnhancementSettings settings;
        settings.exclusion.enabled=true;
        settings.exclusion.regions[0]={.1f,.2f,.3f,.4f};
        settings.exclusion.regions[1]={.4f,.2f,.6f,.4f,true};
        auto initial=std::make_unique<ChainSession>(ChainSession::initial(settings));
        ChainSessionStore writer(path);
        check(writer.save(*initial),"legacy exclusion session saved");
        const auto old=files(path);
        settings.exclusion.regions[0].content=ExclusionContent::FrameGeneration;
        settings.exclusion.regions[1].content=ExclusionContent::Hud;
        auto session=std::make_unique<ChainSession>(ChainSession::initial(settings));
        check(session->select(ChainMode::Node),"exclusion node session initializes");
        auto editor=std::make_shared<NodeEditorDocument>();
        editor->nodes=session->configurations[1].chain;
        check(editor->layout.initialize(editor->nodes).accepted,"exclusion editor layout");
        session->configurations[1].editor=editor;
        check(writer.save(*session),"mixed exclusion session saved");
        auto loaded=std::make_unique<ChainSession>();ChainSessionStore reader(path);
        check(kept(old,files(path))&&reader.load(*loaded)&&*loaded==*session,"modes persist through the session and editor while old data stays readable");

        const auto libraryPath=root/L"exclusion.preset";
        PresetLibrary library(libraryPath);library.setIncludeBuiltins(false);
        auto entry=std::make_unique<PresetEntry>();entry->name=L"Exclusion";entry->chain=toChain(settings);
        check(library.load()&&library.put(*entry),"mixed exclusion library saved");
        PresetLibrary restored(libraryPath);restored.setIncludeBuiltins(false);
        check(restored.load()&&restored.entries().size()==1&&restored.entries()[0].chain==entry->chain,
              "preset library restores both exclusion modes and both shapes");
    }

    // FSR SR provider generation (Auto / FSR 3.1 / FSR 4.x) and v45 persistence.
    {
        const EnhancementSettings fresh;
        check(fresh.fsrSrVersion==FsrSrVersion::Auto&&fresh.fsrSrSharpness==0u,
              "FSR SR defaults to the automatic provider with sharpening off");
        check(!fresh.usesFsrSr(),"FSR SR is not in use by default");
        EnhancementSettings base;base.sr=true;base.videoSrQuality=kVideoSrFsr;
        check(base.usesFsrSr(),"an FSR base pass uses FSR SR");
        EnhancementSettings secondFsr;secondFsr.sr=true;secondFsr.videoSrQuality=4;secondFsr.dualSrEnabled=true;secondFsr.dualSrQuality=kVideoSrFsr;
        check(secondFsr.usesFsrSr(),"an FSR second pass uses FSR SR");
        auto noSr=base;noSr.sr=false;check(!noSr.usesFsrSr(),"without SR there is no FSR SR pass");
        EnhancementSettings other;other.sr=true;other.videoSrQuality=19;check(!other.usesFsrSr(),"a Video Effects pass is not FSR SR");
        auto notDual=secondFsr;notDual.dualSrEnabled=false;check(!notDual.usesFsrSr(),"an FSR second pass only counts when double SR is enabled");
        auto bad=base;bad.fsrSrVersion=FsrSrVersion(kFsrSrVersionCount);check(!bad.validate().empty(),"an unknown FSR SR version is rejected");
        bad=base;bad.fsrSrVersion=FsrSrVersion(7);check(!bad.validate().empty(),"a value past the enum is rejected");
        bad=base;bad.fsrSrSharpness=101u;check(!bad.validate().empty(),"sharpening above 100 percent is rejected");
        for(auto mode:{FsrSrVersion::Auto,FsrSrVersion::Fsr31,FsrSrVersion::Fsr4}){
            for(uint32_t sharp:{0u,25u,100u}){auto good=base;good.fsrSrVersion=mode;good.fsrSrSharpness=sharp;
                check(good.validate().empty(),"every version and sharpening percentage in range is valid");}
        }
        auto idle=other;idle.fsrSrVersion=FsrSrVersion::Fsr4;idle.fsrSrSharpness=75u;
        const auto idleActive=idle.activeVideoSettings();
        check(idleActive.fsrSrVersion==FsrSrVersion::Auto&&idleActive.fsrSrSharpness==0u,"without an FSR SR pass the values are inactive");
        auto live=base;live.fsrSrVersion=FsrSrVersion::Fsr4;live.fsrSrSharpness=60u;
        const auto liveActive=live.activeVideoSettings();
        check(liveActive.fsrSrVersion==FsrSrVersion::Fsr4&&liveActive.fsrSrSharpness==60u,"with an FSR SR pass the values stay active");
        auto sharper=base;sharper.fsrSrVersion=FsrSrVersion::Fsr4;sharper.fsrSrSharpness=25u;
        auto sharper2=sharper;sharper2.fsrSrSharpness=90u;
        check(sharper.sameVideoConfiguration(sharper2),"a sharpening-only change keeps the graph configuration");
        check(!sharper.sameActiveVideoParameters(sharper2),"a sharpening-only change still reaches the running graph");
        auto newer=sharper;newer.fsrSrVersion=FsrSrVersion::Fsr31;
        check(!sharper.sameVideoConfiguration(newer),"a provider version change rebuilds the graph");
        check(!sharper.sameActiveVideoParameters(newer),"a provider version change reaches the running graph");
        // A failed FSR 4 keeps upscaling on FSR 3.1 instead of turning SR off.
        auto failed=base;failed.fsrSrVersion=FsrSrVersion::Fsr4;
        check(disableFailedBackend(failed,FailedBackend::Sr)&&failed.sr&&failed.fsrSrVersion==FsrSrVersion::Fsr31,
              "a failed FSR 4 downgrades to FSR 3.1 and keeps SR running");
        auto failed31=base;failed31.fsrSrVersion=FsrSrVersion::Fsr31;
        check(disableFailedBackend(failed31,FailedBackend::Sr)&&!failed31.sr,"a failed FSR 3.1 disables SR");
        auto failedAuto=base;
        check(disableFailedBackend(failedAuto,FailedBackend::Sr)&&!failedAuto.sr,"a failed automatic FSR SR disables SR");
        auto failedOther=other;failedOther.fsrSrVersion=FsrSrVersion::Fsr4;
        check(disableFailedBackend(failedOther,FailedBackend::Sr)&&!failedOther.sr,
              "without an FSR SR pass a failed SR is not downgraded to FSR 3.1");

        // PresetStore v45 sidecar (.fsr-sr-ver): preserves prior files and rejects invalid enums.
        auto fsrVersion=fsrSecond;fsrVersion.fsrSrVersion=FsrSrVersion::Fsr4;fsrVersion.fsrSrSharpness=50u;
        const auto flatPath=root/L"fsr-sr-ver.txt";
        PresetStore flat(flatPath);
        check(flat.load()&&flat.put(L"plain",EnhancementSettings{}),"settings preset without FSR SR version");
        const auto flatOld=files(flatPath);
        check(!bytes(flatPath).starts_with("VEYRA_PRESETS 45\n"),"default FSR SR version does not bump to v45");
        check(flat.put(L"fsr4",fsrVersion)&&kept(flatOld,files(flatPath))&&
              bytes(sidecar(flatPath,L".fsr-sr-ver")).starts_with("VEYRA_PRESETS 45\n"),
              "an explicit FSR SR version writes v45 to .fsr-sr-ver and keeps the older file intact");
        PresetStore flatReader(flatPath);
        check(flatReader.load()&&flatReader.entries().size()==2&&
              flatReader.entries()[1].settings.fsrSrVersion==FsrSrVersion::Fsr4&&
              flatReader.entries()[1].settings.fsrSrSharpness==50u,
              "v45 restores the provider version and sharpening percentage");
        const auto validV45=bytes(sidecar(flatPath,L".fsr-sr-ver"));
        const std::string tail=" 2\n";
        check(validV45.rfind(tail)!=std::string::npos,"v45 appends the provider version enum");
        auto tampered=validV45;tampered.replace(tampered.rfind(tail),tail.size()," 3\n");
        {std::ofstream out(root/L"fsr-bad-version.txt",std::ios::binary);out<<tampered;}
        PresetStore badVersion(root/L"fsr-bad-version.txt");
        check(!badVersion.load(),"an FSR SR version past the enum is rejected on load");
    }

    // Intel Arc FSR4 ML upscaling (kVideoSrFsr4 = 28): contract and v45/v33/v28 persistence.
    {
        check(kVideoSrFsr4==28u&&validVideoSrQuality(kVideoSrFsr4)&&lowResolutionMotionSr(kVideoSrFsr4)&&
              temporalVideoSr(kVideoSrFsr4)&&videoSrRunsOn(kVideoSrFsr4,false,false),
              "kVideoSrFsr4 = 28 is a valid temporal low-resolution-motion SR ID");
        EnhancementSettings fsr4;fsr4.sr=true;fsr4.videoSrQuality=kVideoSrFsr4;fsr4.srTarget=SrTarget::Uhd4K;
        StageRequest req;req.sr=true;req.width=1280;req.height=720;req.nvidiaAdapter=false;req.amdAdapter=false;
        veyra::pipeline::EnhanceGraphDesc desc;
        check(describeStages(req,fsr4,desc).srApplied&&desc.enableSr&&desc.videoSrQuality==kVideoSrFsr4,
              "single-pass FSR4 SR plans on an Intel adapter");
        auto dual=fsr4;dual.videoSrQuality=kVideoSrNis;dual.dualSrEnabled=true;dual.dualSrQuality=kVideoSrFsr4;
        dual.srPrescale=SrPrescale::P1080;
        check(describeStages(req,dual,desc).dualSrApplied&&desc.enableSr&&desc.dualSrQuality==kVideoSrFsr4,
              "FSR4 SR plans as the second pass of double SR");
        req.stillImage=true;
        check(!dualSrRuns(dual,false,true,false)&&!describeStages(req,dual,desc).dualSrApplied,
              "still images exclude FSR4 from double SR");

        const auto flatPath=root/L"fsr4-arc.txt";
        PresetStore flat(flatPath);
        check(flat.put(L"older",EnhancementSettings{}),"save a pre-FSR4 flat preset");
        const auto flatOld=files(flatPath);
        check(flat.put(L"FSR4",fsr4)&&flat.put(L"FSR4 dual",dual)&&kept(flatOld,files(flatPath))&&
              bytes(sidecar(flatPath,L".fsr-sr-ver")).starts_with("VEYRA_PRESETS 45\n"),
              "kVideoSrFsr4 flat presets upgrade to v45 .fsr-sr-ver while keeping prior files intact");
        PresetStore flatReader(flatPath);
        check(flatReader.load()&&flatReader.entries().size()==3&&flatReader.entries()[1].settings==fsr4&&
              flatReader.entries()[2].settings==dual,"kVideoSrFsr4 flat presets round-trip both passes");
        // A forged v44 header carrying kVideoSrFsr4 must be rejected on load.
        {
            const auto singlePath=root/L"fsr4-single.txt";
            PresetStore single(singlePath);
            check(single.put(L"FSR4",fsr4),"write single v45 FSR4 preset");
            auto forged=bytes(sidecar(singlePath,L".fsr-sr-ver"));
            const auto hdrPos=forged.find("VEYRA_PRESETS 45\n");
            const auto tailPos=forged.rfind(" 0\n");
            if(hdrPos==0&&tailPos!=std::string::npos){
                forged.replace(tailPos,3,"\n");
                forged.replace(0,17,"VEYRA_PRESETS 44\n");
            }
            {std::ofstream out(root/L"fsr4-forged-v44.txt",std::ios::binary);out<<forged;}
            PresetStore forgedReader(root/L"fsr4-forged-v44.txt");
            check(!forgedReader.load(),"a v44 preset carrying kVideoSrFsr4 = 28 is rejected");
        }

        const auto sessionPath=root/L"fsr4-arc.session";
        ChainSessionStore sessionWriter(sessionPath);
        auto oldSession=std::make_unique<ChainSession>(ChainSession::initial({}));
        check(sessionWriter.save(*oldSession),"save a pre-FSR4 session");
        const auto sessionOld=files(sessionPath);
        auto fsr4Session=std::make_unique<ChainSession>(ChainSession::initial(fsr4));
        check(fsr4Session->select(ChainMode::Node),"initialize FSR4 node mode");
        auto editor=std::make_shared<NodeEditorDocument>();
        editor->nodes=fsr4Session->configurations[1].chain;editor->globals=ChainGlobalSettings::capture(dual);
        check(editor->layout.initialize(editor->nodes).accepted,"initialize FSR4 editor document");
        fsr4Session->configurations[1].editor=editor;
        check(sessionWriter.save(*fsr4Session)&&kept(sessionOld,files(sessionPath))&&
              bytes(sidecar(sessionPath,L".fsr-sr-ver")).starts_with("VEYRA_CHAIN_SESSION 28\n"),
              "kVideoSrFsr4 session upgrades to v28 .fsr-sr-ver");
        ChainSessionStore sessionReader(sessionPath);
        auto restoredSession=std::make_unique<ChainSession>();
        check(sessionReader.load(*restoredSession)&&*restoredSession==*fsr4Session,
              "kVideoSrFsr4 session restores list and editor values");

        const auto libraryPath=root/L"fsr4-arc.library";
        PresetLibrary library(libraryPath);library.setIncludeBuiltins(false);
        auto entry=std::make_unique<PresetEntry>();entry->name=L"older";entry->chain=toChain(EnhancementSettings{});
        check(library.put(*entry),"save a pre-FSR4 library");
        const auto libraryOld=files(libraryPath);
        entry->name=L"FSR4";entry->chain=toChain(fsr4);entry->globals=ChainGlobalSettings::capture(fsr4);
        auto draft=std::make_unique<PresetEntry>();draft->name=L"FSR4 editor";draft->kind=ChainMode::Node;
        draft->nodeConfiguration=fsr4Session->configurations[1];draft->chain=draft->nodeConfiguration->chain;
        check(library.put(*entry)&&library.put(*draft)&&kept(libraryOld,files(libraryPath))&&
              bytes(sidecar(libraryPath,L".fsr-sr-ver")).starts_with("VEYRA_PRESET_LIBRARY 33\n"),
              "kVideoSrFsr4 library upgrades to v33 .fsr-sr-ver");
        PresetLibrary libraryReader(libraryPath);libraryReader.setIncludeBuiltins(false);
        check(libraryReader.load()&&libraryReader.entries().size()==3&&
              libraryReader.entries()[1]==*entry&&libraryReader.entries()[2]==*draft,
              "kVideoSrFsr4 library restores list and editor entries");
        const auto exported=root/L"fsr4-arc.vpreset";
        check(library.exportEntry(2,exported)&&bytes(exported).starts_with("VEYRA_PRESET_LIBRARY 33\n"),
              "standalone kVideoSrFsr4 export declares v33");
        PresetLibrary imported(root/L"fsr4-arc-imported.library");imported.setIncludeBuiltins(false);
        std::wstring importedName;
        check(imported.importFile(exported,importedName)&&imported.entries().size()==1&&
              imported.entries()[0]==*draft,"standalone kVideoSrFsr4 import restores the editor preset");
    }

    std::cout<<"Video AI settings "<<checks<<" checks, "<<failures<<" failures\n";return failures?1:0;
}
