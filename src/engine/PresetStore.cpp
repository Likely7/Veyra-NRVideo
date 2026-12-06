#include "veyra/engine/PresetStore.h"
#include "veyra/engine/AmdVfgSettingsCodec.h"
#include "veyra/engine/NrCorrectionCodec.h"
#include "veyra/engine/NrEditingCodec.h"
#include "veyra/engine/ProtectionCodec.h"
#include <windows.h>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <limits>
namespace veyra::engine {
namespace {
// 64 presets may each contain six full-precision grades and UTF-8 LUT names.
// This is metadata only; retain a finite bound before allocating/parsing it.
constexpr size_t kMaxPresetBytes=2u*1024u*1024u;
std::string utf8(const std::wstring& s){int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);std::string r(n,0);if(n)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),r.data(),n,nullptr,nullptr);return r;}
std::wstring wide(const std::string& s){int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);std::wstring r(n,0);if(n)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),r.data(),n);return r;}
bool nameOk(const std::wstring& s){return !s.empty()&&s.size()<=48&&s.front()!=L' '&&s.back()!=L' '&&std::none_of(s.begin(),s.end(),[](wchar_t c){return c<32;});}
std::wstring trim(std::wstring s){auto a=s.find_first_not_of(L" \t\r\n");if(a==s.npos)return {};auto b=s.find_last_not_of(L" \t\r\n");return s.substr(a,b-a+1);}
std::filesystem::path fsrSrVerPathOf(const std::filesystem::path& amdVfgPath){
    auto s=amdVfgPath.wstring();
    constexpr std::wstring_view suffix=L".amd-vfg";
    if(s.ends_with(suffix))s.resize(s.size()-suffix.size());
    return std::filesystem::path(std::move(s)).concat(L".fsr-sr-ver");
}
}
std::string PresetStore::serialize()const{
    // Leave single-instance files readable by 1.4.4. A multi-grade preset
    // explicitly opts into v22; older readers reject rather than lose nodes.
    const bool stack=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.nrLayerCount!=0;});
    const bool multi=stack||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.additionalColorCount!=0;});
    // v24 appends the stage-5 output-stabiliser pair and the stage-6 per-layer
    // anti-flicker tier, and follows the same rule as v22/v23: write the LOWEST
    // version that still describes the store, so a store that never touched
    // either stays readable by older builds. The tier alone does not need v24:
    // its default (Flow) is exactly what `temporal=true` meant before the tiers
    // existed, so only a non-default tier forces the version up.
    const bool hold=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        if(p.settings.nrHoldStrength!=0.0f)return true;
        for(uint32_t i=0;i<p.settings.nrLayerCount&&i<kMaxNrInstances;++i)
            if(p.settings.nrLayer(i).antiFlicker!=NrAntiFlicker::Flow)return true;
        return p.settings.nrAntiFlicker!=NrAntiFlicker::Flow;});
    const bool fsr4=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.frameGenerationBackend==FrameGenerationBackend::Fsr4;});
    const bool higher=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.srTarget>pipeline::SrTarget::Uhd8K;});
    const bool rendering=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){const auto& s=p.settings;return s.hdrOutputMode!=HdrOutputMode::Hdr10||s.fgMotion!=MotionSource::Automatic||s.srMotion!=MotionSource::OpticalFlow||s.nrMotion!=MotionSource::OpticalFlow;});
    const bool vfg=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return (p.settings.frameGenerationBackend==FrameGenerationBackend::Vfg||p.settings.frameGenerationBackend==FrameGenerationBackend::AmdVfg||p.settings.frameGenerationBackend==FrameGenerationBackend::Anr||p.settings.frameGenerationBackend==FrameGenerationBackend::AmdFrc||p.settings.frameGenerationBackend==FrameGenerationBackend::Rife)||p.settings.vfgQuality!=1;});
    const bool correction=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        if(p.settings.residual.extendedSchema())return true;
        for(unsigned i=0;i<p.settings.nrLayerCount;++i)if(p.settings.nrLayers[i].residual.extendedSchema())return true;
        return false;});
    // v31 appends the DLSS SR model (DLSS 4.5 presets). Written only when an
    // entry uses a 4.5 model, and then every older optional block is written too.
    const bool dlss=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.dlssSrModel!=0;});
    const bool nrModel=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        if(!p.settings.model.performance)return true;
        for(unsigned i=0;i<p.settings.nrLayerCount;++i)if(!p.settings.nrLayers[i].model.performance)return true;
        return false;});
    // v33 appends the three-step SR prescale and output (2026-10-28).
    const bool srStage=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        return p.settings.srPrescale!=pipeline::SrPrescale::Off||p.settings.srOutput!=pipeline::SrOutput::Target;});
    // v35: RTX Video SR high bitrate / streaming values (16..23) as the base or
    // second SR quality; older readers reject them. The version implies every
    // earlier field, so it forces the v34 layout.
    // v36: DLSS SR or FSR as the second double SR pass (2026-11-08). Readers up to
    // v35 reject a second value outside RTX Video SR, so it gets its own version
    // (implying the v35 layout).
    // v37 carries the final mask and the shape bit for either kind of mask.
    // v38 appends the individual content modes to each v37 region block.
    // v39 accepts the original capture cadence and RIFE in existing fields.
    // v40 accepts XeSS SR in either existing quality field.
    const bool xessSr=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        return p.settings.videoSrQuality==kVideoSrXess||p.settings.dualSrQuality==kVideoSrXess;
    });
    // v42 appends Smart SR after the existing FSR sharpness field.
    // v44 accepts AMD-only DirectML VFG (FrameGenerationBackend::AmdVfg = 8) in the existing backend slot.
    // v45 appends explicit FSR SR provider version (fsrSrVersion) and accepts Intel Arc FSR4 SR (kVideoSrFsr4 = 28).
    const auto fsrSrVerPath = fsrSrVerPathOf(amdVfgPath_);
    const bool fsrSrVer = path_ == fsrSrVerPath || std::any_of(entries_.begin(), entries_.end(), [](const auto& p) {
        return p.settings.fsrSrVersion != FsrSrVersion::Auto ||
            p.settings.videoSrQuality == kVideoSrFsr4 || p.settings.dualSrQuality == kVideoSrFsr4;
    });
    const bool amdVfg = fsrSrVer || path_ == amdVfgPath_ || std::any_of(entries_.begin(), entries_.end(), [](const auto& p) {
        return p.settings.frameGenerationBackend == FrameGenerationBackend::AmdVfg ||
            p.settings.amdVfgFlowResolution != kDefaultVfgFlowResolution;
    });
    const bool nrEditing=amdVfg||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        const auto& s=p.settings;
        if(s.nvidiaFlowGrid!=kDefaultNvidiaFlowGrid||s.nrModelLab!=NrModelLabSettings{}||
           s.residual.fineTune!=NrFineTuneSettings{}||s.color.afterNr||
           deblurVideoSr(s.videoSrQuality)||deblurVideoSr(s.dualSrQuality)||
           std::any_of(s.additionalColors.begin(),s.additionalColors.begin()+s.additionalColorCount,
               [](const auto& grade){return grade.afterNr;}))return true;
        return std::any_of(s.nrLayers.begin(),s.nrLayers.begin()+s.nrLayerCount,
            [](const auto& n){return n.residualStack||n.stackStrength!=1||n.stackLimit!=0||n.stackDetail!=0||
                n.residual.fineTune!=NrFineTuneSettings{};});
    });
    const bool smart=nrEditing||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.smartSr;});
    const bool newFrameOptions=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        return p.settings.content==ContentRate::Capture60To30Original||
            p.settings.frameGenerationBackend==FrameGenerationBackend::Rife;
    });
    const bool rcas=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.fsrSrSharpness!=0;});
    const bool individualModes=smart||rcas||xessSr||newFrameOptions||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        return exclusionModes(p.settings.exclusion)!=0;
    });
    const bool exclusion=individualModes||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        return p.settings.exclusion!=ProtectionSettings{}||std::any_of(p.settings.protection.regions.begin(),
            p.settings.protection.regions.end(),[](const auto& region){return region.ellipse;});
    });
    const bool anySr=std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return !rtxVideoSr(p.settings.dualSrQuality);});
    const bool videoAi=anySr||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return vfxVideoSr(p.settings.videoSrQuality)||vfxVideoSr(p.settings.dualSrQuality);});
    const bool dual=videoAi||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){return p.settings.dualSrEnabled||p.settings.dualSrTarget!=pipeline::SrTarget::Uhd4K||p.settings.dualSrQuality!=kDefaultVideoSrQuality;});
    const bool fullSchema=smart||exclusion||fsr4||higher||rendering||vfg||correction||dlss||nrModel||srStage||dual;
    const bool correctionExtended=smart||exclusion||dual||srStage||nrModel||dlss||std::any_of(entries_.begin(),entries_.end(),[](const auto& p){
        if(p.settings.residual.correction.extendedControls())return true;
        for(unsigned i=0;i<p.settings.nrLayerCount;++i)if(p.settings.nrLayers[i].residual.correction.extendedControls())return true;
        return false;});
    // v26 introduces appended resolution IDs; old readers reject this schema.
    std::ostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(std::numeric_limits<float>::max_digits10)<<"VEYRA_PRESETS "<<(fsrSrVer?45:amdVfg?44:nrEditing?43:smart?42:rcas?41:xessSr?40:newFrameOptions?39:individualModes?38:exclusion?37:anySr?36:videoAi?35:dual?34:srStage?33:nrModel?32:dlss?31:correctionExtended?30:correction?29:vfg?28:rendering?27:higher?26:fsr4?25:hold?24:stack?23:multi?22:21)<<'\n'<<std::quoted(utf8(default_))<<' '<<entries_.size()<<'\n';
    for(auto& p:entries_){const auto& s=p.settings;const auto& m=s.model;const auto& r=s.residual;o<<std::quoted(utf8(p.name))<<' '<<m.intensity<<' '<<m.tone<<' '<<m.structure<<' '<<m.skin<<' '<<m.style<<' '<<m.autoMask<<' '<<m.uiCorrection<<' '<<r.total<<' '<<r.darken<<' '<<r.brighten<<' '<<r.color<<' '<<r.luminance<<' '<<s.nr<<' '<<s.sr<<' '<<s.multiplier<<' '<<int(s.nrPolicy)<<' '<<int(s.flow)<<' '<<int(s.content)<<' '<<s.protection.enabled<<' '<<s.protection.featherPixels;for(auto q:s.protection.regions){const auto box=protectionConstants(q);for(float coordinate:box)o<<' '<<coordinate;}o<<' '<<s.videoSrQuality<<' '<<int(s.frameGenerationBackend)<<' '<<int(s.srTarget)<<' '<<int(s.opticalFlowBackend)<<' '<<s.amdFlowHalfResolution<<' '<<int(s.audioSync)<<' '<<s.audioOffsetMs<<' '<<int(s.nrRuntime)<<' '<<s.captureCompatible<<' '<<s.lowLatency<<' '<<s.forceSdrPreview<<' '<<int(s.captureAudio)<<' '<<s.exportBitrateMbps<<' '<<s.captureFlipVertical<<' '<<int(s.captureBuffer)<<' ';
        writeColorSettings(o,s.color,utf8(s.color.lutNameString()),nrEditing);
        o<<' '<<s.videoHdr.enabled<<' '<<s.videoHdr.contrast<<' '<<s.videoHdr.saturation<<' '<<s.videoHdr.middleGray<<' '<<s.videoHdr.peakNits<<' '<<s.nrTemporal;
        if(multi||fullSchema){o<<' '<<s.additionalColorCount;for(unsigned i=0;i<s.additionalColorCount;++i){o<<' ';writeColorSettings(o,s.additionalColors[i],utf8(s.additionalColors[i].lutNameString()),nrEditing);}}
        if(stack||fullSchema){
            o<<' '<<s.nrLayerCount;
            for(unsigned i=0;i<s.nrLayerCount;++i){const auto& n=s.nrLayers[i];
                o<<' '<<n.model.intensity<<' '<<n.model.tone<<' '<<n.model.structure<<' '<<n.model.skin
                 <<' '<<n.model.style<<' '<<n.model.autoMask<<' '<<n.model.uiCorrection
                 <<' '<<n.residual.total<<' '<<n.residual.darken<<' '<<n.residual.brighten<<' '<<n.residual.color<<' '<<n.residual.luminance
                 <<' '<<int(n.runtime)<<' '<<n.temporal<<' '<<n.lowLatencyPairing<<' '<<n.enabled<<' '<<int(n.sizePolicy);
                // The tier is a v24 field: the reader only takes it at version>=24,
                // so writing it on a v23 line would misalign the rest of the row.
                if(hold||fullSchema)o<<' '<<int(n.antiFlicker);
            }
        }
        // v24: the hold flag is store-level, so every entry writes the pair once
        // any entry needs it. Otherwise entries in the same file would parse
        // differently.
        if(hold||fullSchema)o<<' '<<s.nrHoldStrength<<' '<<s.nrHoldTolerance;
        if(rendering||vfg||correction||dlss||nrModel||srStage||dual||exclusion||smart)o<<' '<<int(s.hdrOutputMode)<<' '<<int(s.fgMotion)<<' '<<int(s.srMotion)<<' '<<int(s.nrMotion);
        if(vfg||correction||dlss||nrModel||srStage||dual||exclusion||smart)o<<' '<<s.vfgQuality;
        if(correction||dlss||nrModel||srStage||dual||exclusion||smart){
            o<<' ';writeNrCorrection(o,s.residual.correction,correctionExtended);
            for(unsigned i=0;i<s.nrLayerCount;++i){o<<' ';writeNrCorrection(o,s.nrLayers[i].residual.correction,correctionExtended);}
        }
        if(dlss||nrModel||srStage||dual||exclusion||smart)o<<' '<<s.dlssSrModel;
        if(nrModel||srStage||dual||exclusion||smart){o<<' '<<s.model.performance;
            for(unsigned i=0;i<s.nrLayerCount;++i)o<<' '<<s.nrLayers[i].model.performance;}
        if(srStage||dual||exclusion)o<<' '<<uint32_t(s.srPrescale)<<' '<<uint32_t(s.srOutput);
        if(dual||exclusion)o<<' '<<s.dualSrEnabled<<' '<<uint32_t(s.dualSrTarget)<<' '<<s.dualSrQuality;
        if(exclusion){o<<' ';writeProtection(o,s.exclusion);}
        if(individualModes)o<<' '<<exclusionModes(s.exclusion);
        if(rcas||smart)o<<' '<<s.fsrSrSharpness;
        if(smart)o<<' '<<s.smartSr;
        if(nrEditing){
            writeNrFineTune(o,s.residual.fineTune);
            for(unsigned i=0;i<s.nrLayerCount;++i){
                const auto& n=s.nrLayers[i];
                writeNrFineTune(o,n.residual.fineTune);
                o<<' '<<n.residualStack<<' '<<n.stackStrength<<' '<<n.stackLimit<<' '<<n.stackDetail;
            }
            writeNrEditingGlobals(o,s.nrModelLab,s.nvidiaFlowGrid);
        }
        if (amdVfg) writeAmdVfgFlowResolution(o, s.amdVfgFlowResolution);
        if (fsrSrVer) o << ' ' << uint32_t(s.fsrSrVersion);
        o<<'\n';
    }return o.str();
}
bool PresetStore::parse(const std::string& data,std::vector<UserPreset>& out,std::wstring& def){
    if(data.size()>kMaxPresetBytes)return false;std::istringstream in(data);in.imbue(std::locale::classic());std::string magic,d;int version=0;size_t count=0;
    if(!(in>>magic>>version)||magic!="VEYRA_PRESETS"||(version<1||version>45)||!(in>>std::quoted(d)>>count)||count>64)return false;def=wide(d);if(!d.empty()&&def.empty())return false;
    for(size_t i=0;i<count;++i){UserPreset p;std::string n;int policy,flow,content,nr,sr;auto& s=p.settings;auto& m=s.model;auto& r=s.residual;
        if(!(in>>std::quoted(n)>>m.intensity>>m.tone>>m.structure>>m.skin>>m.style>>m.autoMask>>m.uiCorrection>>r.total>>r.darken>>r.brighten>>r.color>>r.luminance>>nr>>sr>>s.multiplier>>policy>>flow>>content))return false;
        if(version>=2){int enabled;if(!(in>>enabled>>s.protection.featherPixels)||enabled<0||enabled>1)return false;s.protection.enabled=enabled!=0;
            for(auto& q:s.protection.regions){
                if(!(in>>q.left>>q.top>>q.right>>q.bottom))return false;
                if(version>=37&&q.left>q.right){std::swap(q.left,q.right);q.ellipse=true;}
            }}
        if(version>=3&&!(in>>s.videoSrQuality))return false;
        // Retired local FSR4 mode: keep the preset, use RTX Video SR high.
        if(version==20&&s.videoSrQuality==6)s.videoSrQuality=3;
        if(version>=4){int backend;if(!(in>>backend)||backend<0||backend>(version>=44?8:version>=39?7:version>=28?6:version>=25?3:version>=13?2:(version>=6&&version<=7?2:1)))return false;
            // Before v8, 1 meant removed FRUC and 2 meant XeSS. New writes use v10.
            s.frameGenerationBackend=version<8
                ?(backend==2?FrameGenerationBackend::XeSS:FrameGenerationBackend::Dlss)
                :static_cast<FrameGenerationBackend>(backend);}
        if(version>=5){uint32_t target;if(!(in>>target))return false;s.srTarget=static_cast<pipeline::SrTarget>(target);}
        if(version>=6){int backend,half;if(!(in>>backend>>half)||half<0||half>1)return false;s.opticalFlowBackend=static_cast<OpticalFlowBackend>(backend);s.amdFlowHalfResolution=half!=0;}
        if(version>=7){int sync;if(!(in>>sync>>s.audioOffsetMs))return false;s.audioSync=static_cast<AudioSyncMode>(sync);}
        if(version>=9){int runtime;if(!(in>>runtime))return false;s.nrRuntime=currentNrRuntime(static_cast<NrRuntime>(runtime));}
        if(version>=10){int capture;if(!(in>>capture)||capture<0||capture>1)return false;s.captureCompatible=capture!=0;}
        if(version>=11){int low;if(!(in>>low)||low<0||low>1)return false;s.lowLatency=low!=0;}
        if(version>=12){int sdr;if(!(in>>sdr)||sdr<0||sdr>1)return false;s.forceSdrPreview=sdr!=0;}
        if(version>=14){int ingress;if(!(in>>ingress)||ingress<0||ingress>2)return false;s.captureAudio=static_cast<CaptureAudioIngress>(ingress);}
        // v15 appends the export bitrate to the line, so it must be read last.
        if(version>=15){if(!(in>>s.exportBitrateMbps))return false;}
        // v16 appends the manual capture vertical flip after the bitrate.
        if(version>=16){int flip;if(!(in>>flip)||flip<0||flip>1)return false;s.captureFlipVertical=flip!=0;}
        // v17 appends the capture video-pin buffer policy.
        if(version>=17){int buffer;if(!(in>>buffer)||buffer<0||buffer>2)return false;s.captureBuffer=static_cast<veyra::source::CaptureBufferMode>(buffer);}
        // v18 appends the full colour grade block (see ColorSettings.h).
        if(version>=18){std::string lut;if(!readColorSettings(in,s.color,lut,version,version>=43))return false;if(!lut.empty()&&!s.color.setLutName(wide(lut)))return false;}
        if(version>=20){int enabled;if(!(in>>enabled>>s.videoHdr.contrast>>s.videoHdr.saturation>>s.videoHdr.middleGray>>s.videoHdr.peakNits)||enabled<0||enabled>1)return false;s.videoHdr.enabled=enabled!=0;} if(version>=21){int temporal=0;if(!(in>>temporal)||temporal<0||temporal>1)return false;s.nrTemporal=temporal!=0;}
        if(version>=22){
            if(!(in>>s.additionalColorCount)||s.additionalColorCount>=kMaxColorInstances)return false;
            for(unsigned c=0;c<s.additionalColorCount;++c){std::string lut;
                if(!readColorSettings(in,s.additionalColors[c],lut,version,version>=43))return false;
                if(!lut.empty()&&!s.additionalColors[c].setLutName(wide(lut)))return false;
            }
        }
        if(version>=23){
            if(!(in>>s.nrLayerCount)||s.nrLayerCount>kMaxNrInstances)return false;
            for(unsigned j=0;j<s.nrLayerCount;++j){auto& layer=s.nrLayers[j];int runtime,temporal,low,enabled,size;
                auto& lm=layer.model;auto& lr=layer.residual;
                if(!(in>>lm.intensity>>lm.tone>>lm.structure>>lm.skin>>lm.style>>lm.autoMask>>lm.uiCorrection
                     >>lr.total>>lr.darken>>lr.brighten>>lr.color>>lr.luminance>>runtime>>temporal>>low>>enabled>>size)
                   ||temporal<0||temporal>1||low<0||low>1||enabled<0||enabled>1)return false;
                layer.runtime=currentNrRuntime(static_cast<NrRuntime>(runtime));layer.temporal=temporal!=0;
                layer.lowLatencyPairing=low!=0;layer.enabled=enabled!=0;
                layer.sizePolicy=static_cast<pipeline::NrSizePolicy>(size);
                // v24 appends the tier after the size policy. A v23 store has no
                // tier, and Flow is what its `temporal=true` meant, which is
                // exactly the field default.
                if(version>=24){int tier;if(!(in>>tier)||!validNrAntiFlicker(NrAntiFlicker(tier)))return false;layer.antiFlicker=static_cast<NrAntiFlicker>(tier);}
            }
        }
        // v24: the output-stabiliser pair. Bounds are the ones the pass accepts:
        // 0 disables, 1 is full hold, and the tolerance is a relative delta.
        if(version>=24){
            if(!(in>>s.nrHoldStrength>>s.nrHoldTolerance))return false;
            if(!std::isfinite(s.nrHoldStrength)||s.nrHoldStrength<0.0f||s.nrHoldStrength>1.0f)return false;
            if(!std::isfinite(s.nrHoldTolerance)||s.nrHoldTolerance<0.0f||s.nrHoldTolerance>1.0f)return false;
        }
        if(version>=27){int hdr,fg,sr,nr;if(!(in>>hdr>>fg>>sr>>nr))return false;s.hdrOutputMode=HdrOutputMode(hdr);s.fgMotion=MotionSource(fg);s.srMotion=MotionSource(sr);s.nrMotion=MotionSource(nr);}
        if(version>=28&&!(in>>s.vfgQuality))return false;
        if(version>=29){
            if(!readNrCorrection(in,s.residual.correction,version>=30))return false;
            for(unsigned j=0;j<s.nrLayerCount;++j)if(!readNrCorrection(in,s.nrLayers[j].residual.correction,version>=30))return false;
        }
        if(version>=31){unsigned model=0;if(!(in>>model)||model>=kDlssSrModelCount)return false;s.dlssSrModel=model;}
        if(version>=32){int performance=0;
            if(!(in>>performance)||performance<0||performance>1)return false;s.model.performance=performance!=0;
            for(unsigned j=0;j<s.nrLayerCount;++j){if(!(in>>performance)||performance<0||performance>1)return false;s.nrLayers[j].model.performance=performance!=0;}}
        if(version>=33){uint32_t prescale=0,output=0;if(!(in>>prescale>>output))return false;s.srPrescale=pipeline::SrPrescale(prescale);s.srOutput=pipeline::SrOutput(output);}
        if(version>=34){int enabled=0;uint32_t target=0;if(!(in>>enabled>>target>>s.dualSrQuality)||enabled<0||enabled>1)return false;s.dualSrEnabled=enabled!=0;s.dualSrTarget=pipeline::SrTarget(target);}
        p.name=wide(n);if(!nameOk(p.name)||std::any_of(out.begin(),out.end(),[&](auto& a){return a.name==p.name;})||nr<0||nr>1||sr<0||sr>1)return false;
        s.nr=nr;s.sr=sr;s.nrPolicy=static_cast<pipeline::NrSizePolicy>(policy);s.flow=static_cast<FlowQuality>(flow);s.content=static_cast<ContentRate>(content);
        if(version<39&&s.content==ContentRate::Capture60To30Original)return false;
        if(version>=37&&!readProtection(in,s.exclusion))return false;
        if(version>=38&&!readExclusionModes(in,s.exclusion))return false;
        if(version<40&&(s.videoSrQuality==kVideoSrXess||s.dualSrQuality==kVideoSrXess))return false;
        if(version<45&&(s.videoSrQuality==kVideoSrFsr4||s.dualSrQuality==kVideoSrFsr4))return false;
        if(version>=41&&!(in>>s.fsrSrSharpness))return false;
        if(version>=42){int smart=0;if(!(in>>smart)||smart<0||smart>1)return false;s.smartSr=smart!=0;}
        if(version>=43){
            if(!readNrFineTune(in,s.residual.fineTune))return false;
            for(unsigned j=0;j<s.nrLayerCount;++j){
                auto& n=s.nrLayers[j];
                int stack=0;
                if(!readNrFineTune(in,n.residual.fineTune)||!(in>>stack>>n.stackStrength>>n.stackLimit>>n.stackDetail)||
                   stack<0||stack>1||!validNrStack(n.stackStrength,n.stackLimit,n.stackDetail))return false;
                n.residualStack=stack!=0;
            }
            if(!readNrEditingGlobals(in,s.nrModelLab,s.nvidiaFlowGrid))return false;
        }
        if (version >= 44 && !readAmdVfgFlowResolution(in, s.amdVfgFlowResolution)) return false;
        if (version >= 45) {
            uint32_t ver = 0;
            if (!(in >> ver) || ver >= kFsrSrVersionCount) return false;
            s.fsrSrVersion = static_cast<FsrSrVersion>(ver);
        }
        if(!s.validate().empty())return false;out.push_back(std::move(p));
    }
    in>>std::ws;if(!in.eof())return false;
    return def.empty()||std::any_of(out.begin(),out.end(),[&](auto& a){return a.name==def;});
}
bool PresetStore::load(){
    const auto fsrSrVerPath = fsrSrVerPathOf(amdVfgPath_);
    if(std::filesystem::exists(fsrSrVerPath))path_=fsrSrVerPath;
    else if(std::filesystem::exists(amdVfgPath_))path_=amdVfgPath_;
    else if(std::filesystem::exists(nrEditingPath_))path_=nrEditingPath_;
    else if(std::filesystem::exists(smartSrPath_))path_=smartSrPath_;
    else if(std::filesystem::exists(fsrRcasPath_))path_=fsrRcasPath_;
    else if(std::filesystem::exists(xessSrPath_))path_=xessSrPath_;
    error_.clear();if(!std::filesystem::exists(path_))return true;if(std::filesystem::file_size(path_)>kMaxPresetBytes){corrupt_=true;error_=L"The preset file is larger than 2 MiB; the original file is kept";return false;}std::ifstream f(path_,std::ios::binary);std::string data((std::istreambuf_iterator<char>(f)),{});std::vector<UserPreset> loaded;std::wstring def;
    if(!f||!parse(data,loaded,def)){corrupt_=true;error_=L"The preset file is damaged or an unsupported version; the original file is kept and not overwritten. Using built-in settings for now.";return false;}
    entries_=std::move(loaded);default_=std::move(def);corrupt_=false;return true;
}
bool PresetStore::save(){
    if(corrupt_){error_=L"The damaged file is protected and no settings were written; back it up and move it away first";return false;}
    const auto data=serialize();std::vector<UserPreset> check;std::wstring def;if(!parse(data,check,def)){error_=L"Preset validation failed";return false;}
    const auto fsrSrVerPath = fsrSrVerPathOf(amdVfgPath_);
    auto destination=path_;
    if(data.starts_with("VEYRA_PRESETS 45\n"))destination=fsrSrVerPath;
    else if(destination!=fsrSrVerPath&&data.starts_with("VEYRA_PRESETS 44\n"))destination=amdVfgPath_;
    else if(destination!=fsrSrVerPath&&destination!=amdVfgPath_&&data.starts_with("VEYRA_PRESETS 43\n"))destination=nrEditingPath_;
    else if(destination!=fsrSrVerPath&&destination!=amdVfgPath_&&destination!=nrEditingPath_){
        if(data.starts_with("VEYRA_PRESETS 42\n"))destination=smartSrPath_;
        else if(destination!=smartSrPath_){
            if(data.starts_with("VEYRA_PRESETS 41\n"))destination=fsrRcasPath_;
            else if(destination!=fsrRcasPath_&&data.starts_with("VEYRA_PRESETS 40\n"))destination=xessSrPath_;
        }
    }
    std::error_code ec;std::filesystem::create_directories(destination.parent_path(),ec);if(ec){error_=L"Could not create the preset folder";return false;}
    auto tmp=destination;tmp+=L".tmp-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE){error_=L"Could not create the preset temporary file";return false;}
    DWORD written=0;bool ok=WriteFile(h,data.data(),DWORD(data.size()),&written,nullptr)&&written==data.size()&&FlushFileBuffers(h);CloseHandle(h);
    std::ifstream verify(tmp,std::ios::binary);std::string back((std::istreambuf_iterator<char>(verify)),{});verify.close();check.clear();ok=ok&&back==data&&parse(back,check,def);
    if(ok)ok=MoveFileExW(tmp.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok){error_=L"Atomic save of the preset failed; the original file was not replaced and the temporary file is kept";return false;}
    path_=std::move(destination);error_.clear();return true;
}
bool PresetStore::put(std::wstring name,EnhancementSettings s,bool replace){name=trim(name);if(!nameOk(name)||!s.validate().empty()){error_=L"Invalid preset name or settings (name up to 48 characters)";return false;}auto old=entries_;auto i=std::find_if(entries_.begin(),entries_.end(),[&](auto& p){return p.name==name;});if(i!=entries_.end()){if(!replace){error_=L"A preset with this name already exists";return false;}i->settings=s;}else{if(entries_.size()>=64){error_=L"At most 64 presets can be saved";return false;}entries_.push_back({name,s});}if(save())return true;entries_=old;return false;}
bool PresetStore::rename(size_t i,std::wstring name){name=trim(name);if(i>=entries_.size()||!nameOk(name)||std::any_of(entries_.begin(),entries_.end(),[&](auto& p){return p.name==name;})){error_=L"Name is invalid or already used";return false;}auto old=entries_;auto d=default_;if(default_==entries_[i].name)default_=name;entries_[i].name=name;if(save())return true;entries_=old;default_=d;return false;}
bool PresetStore::erase(size_t i){if(i>=entries_.size())return false;auto old=entries_;auto d=default_;if(default_==entries_[i].name)default_.clear();entries_.erase(entries_.begin()+i);if(save())return true;entries_=old;default_=d;return false;}
bool PresetStore::setDefault(size_t i){if(i>=entries_.size())return false;auto old=default_;default_=entries_[i].name;if(save())return true;default_=old;return false;}
EnhancementSettings PresetStore::defaultSettings()const{for(auto& p:entries_)if(p.name==default_)return p.settings;return {};}
}
