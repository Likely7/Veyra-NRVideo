#include "veyra/engine/EffectChain.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/PresetLibrary.h"
#include "veyra/engine/PresetStore.h"
#include "veyra/engine/ExportFeaturePolicy.h"
#include "veyra/base/WindowsArchitecture.h"
#if VEYRA_NATIVE_WINDOWS_ARM64
#include "veyra/engine/RecentGraphCache.h"
#include "veyra/ngx/NgxCoreCache.h"
#include "../fixtures/PeDllHeader.h"
#include <cstring>
#endif
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace veyra;
using namespace veyra::engine;
namespace {
int failures=0;
void check(bool ok,const char* text){std::cout<<(ok?"PASS ":"FAIL ")<<text<<std::endl;failures+=!ok;}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
#if VEYRA_NATIVE_WINDOWS_ARM64
// Only the D3D12 object's private-data store participates in NGX admission.
struct DeviceData final : ID3D12Object {
    std::optional<uint32_t> marker;
    bool canClear = true;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT* size, void* data) override {
        if (!marker) return DXGI_ERROR_NOT_FOUND;
        if (!data || *size != sizeof(*marker)) return E_INVALIDARG;
        std::memcpy(data, &*marker, *size);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT size, const void* data) override {
        if (!size && !data && canClear) { marker.reset(); return S_OK; }
        if (size != sizeof(uint32_t) || !data) return E_FAIL;
        std::memcpy(&marker.emplace(), data, size);
        return S_OK;
    }
};

void checkDeviceSessions() {
    using Cache = ngx::NgxCoreCache;
    using Owner = Cache::DeviceSession;
    DeviceData first, second;
    check(Cache::reserveDevice(&first, Owner::Core) && !Cache::reserveDevice(&first, Owner::NativeNr),
          "native NR cannot enter a device already held by the standard NGX core");
    check(Cache::reserveDevice(&second, Owner::NativeNr) && Cache::releaseDevice(&second, Owner::NativeNr),
          "independent D3D12 devices may open independent NGX sessions");
    check(Cache::releaseDevice(&first, Owner::Core) && Cache::reserveDevice(&first, Owner::NativeNr),
          "a released device may switch NGX providers");
    check(Cache::nativeNrActive(&first) && !Cache::reserveDevice(&first, Owner::NativeNr)
          && !Cache::reserveDevice(&first, Owner::Core) && !Cache::releaseDevice(&first, Owner::Core),
          "a retained native session excludes both initializers and refuses release by another provider");
    first.canClear = false;
    check(!Cache::releaseDevice(&first, Owner::NativeNr) && !Cache::reserveDevice(&first, Owner::Core),
          "an unconfirmed native release keeps the device reserved");
    first.canClear = true;
    check(Cache::releaseDevice(&first, Owner::NativeNr) && !Cache::nativeNrActive(&first)
          && Cache::reserveDevice(&first, Owner::Core) && Cache::releaseDevice(&first, Owner::Core),
          "confirmed native release lets another graph initialize NGX");
}

void checkNativeGraphKey(const std::filesystem::path& out) {
    namespace fs = std::filesystem;
    const auto root = fs::absolute(out) / L"cache-identity";
    const auto native = root / L"nr-arm64" / L"nvngx_dlssnr.dll";
    const auto legacy = root / L"nr-ampere" / native.filename();
    fs::create_directories(native.parent_path());
    fs::create_directories(legacy.parent_path());
    test::writePeHeader(native, IMAGE_FILE_MACHINE_ARM64);
    pipeline::EnhanceGraphDesc desc;
    desc.runtimeAbsPath = root.wstring();
    desc.nrRuntime = NrRuntime::Ampere;
    const auto key = [&] { return RecentGraphCache::key({}, {}, desc); };
    const auto initial = key();
    check(initial.nrFileBytes == fs::file_size(native), "NR cache identifies the native provider");
    test::writePeHeader(legacy, IMAGE_FILE_MACHINE_AMD64);
    std::ofstream(legacy, std::ios::binary | std::ios::app).put('x');
    check(initial == key(), "NR cache ignores a co-installed x64 provider");
    std::ofstream(native, std::ios::binary | std::ios::app).put('y');
    check(initial != key(), "NR cache invalidates after the native provider changes");
    fs::remove(native);
    check(key().nrFileBytes == 0, "x64 provider alone cannot be retained in the ARM64 NR cache");
    fs::remove(legacy);
    fs::remove(native.parent_path());
    fs::remove(legacy.parent_path());
    fs::remove(root);
}
#endif
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 2;
    const std::filesystem::path out=argv[1];std::filesystem::create_directories(out);
#if VEYRA_NATIVE_WINDOWS_ARM64
    checkNativeGraphKey(out);
    checkDeviceSessions();
#endif
    EnhancementSettings s;s.nr=true;
    check(s.nrRuntime==NrRuntime::Ampere&&s.model.performance&&nrRenderPreset(s.nrRuntime,s.model)==2,"fresh NVIDIA settings select SF preset B");
    auto a=s;a.model.performance=false;
    check(nrRenderPreset(a.nrRuntime,a.model)==1&&requiresGraphRebuild(s,a),"active SF model change rebuilds NR");
    for(auto runtime:{NrRuntime::NvidiaOriginal}){
        auto original=s;original.nrRuntime=runtime;auto edited=original;edited.model.performance=false;
        check(nrRenderPreset(runtime,edited.model)==0&&!requiresGraphRebuild(original,edited)&&
            original.sameActiveVideoParameters(edited),"NVIDIA original ignores the inactive performance option");
    }
    auto amd=s;amd.nrRuntime=NrRuntime::LmxxfAmd;
    auto amdOriginal=amd;amdOriginal.model.performance=false;
    check(nrRenderPreset(amd.nrRuntime,amd.model)==0&&requiresGraphRebuild(amd,amdOriginal)&&
        !amd.sameActiveVideoParameters(amdOriginal),"AMD model changes rebuild without setting an NGX preset");
    amd.nr=false;amdOriginal.nr=false;
    check(!requiresGraphRebuild(amd,amdOriginal)&&amd.sameActiveVideoParameters(amdOriginal),"disabled AMD edits preserve uninterrupted playback");
    auto off=s;off.nr=false;auto draft=off;draft.model.performance=false;
    check(!requiresGraphRebuild(off,draft)&&off.sameActiveVideoParameters(draft),"disabled NR model edit does not disturb playback");
    s.nrLayerCount=2;for(unsigned i=0;i<s.nrLayerCount;++i){s.nrLayers[i].enabled=true;s.nrLayers[i].runtime=s.nrRuntime;}
    a=s;a.nrLayers[1].model.performance=false;
    check(requiresGraphRebuild(s,a),"second active NR layer model change rebuilds");
    s.nrLayers[1].enabled=a.nrLayers[1].enabled=false;
    check(!requiresGraphRebuild(s,a)&&s.sameActiveVideoParameters(a),"bypassed layer model is saved without a rebuild");
    s.nrLayers[1].enabled=a.nrLayers[1].enabled=true;
    const auto frozen=freezeExportSettings(a);EnhancementSettings round=frozen;fromChain(toChain(frozen),round);
    check(round==frozen&&!round.nrLayers[1].model.performance,"export snapshot retains each layer's model");
    auto mixedAmd=a;mixedAmd.nrRuntime=NrRuntime::LmxxfAmd;
    for(auto& layer:mixedAmd.nrLayers)layer.runtime=NrRuntime::LmxxfAmd;
    EnhancementSettings amdRound;fromChain(toChain(freezeExportSettings(mixedAmd)),amdRound);
    check(amdRound.nrLayers[0].model.performance&&!amdRound.nrLayers[1].model.performance&&
        requiresGraphRebuild(mixedAmd,[&]{auto v=mixedAmd;v.nrLayers[1].model.performance=true;return v;}()),"AMD list/export preserves independent Small and Original layers");
    StageRequest request;request.width=1920;request.height=1080;request.nr=true;request.exportJob=true;
    pipeline::EnhanceGraphDesc desc;describeStages(request,frozen,desc);
    check(desc.nrLayersModel.size()==2&&desc.nrLayersModel[0].performance&&!desc.nrLayersModel[1].performance,"export graph receives both model choices");
    const auto storePath=out/L"legacy-store.v1";PresetStore legacy(storePath);
    check(legacy.load()&&legacy.put(L"mixed",a)&&legacy.setDefault(0),"legacy preset store accepts mixed models");
    PresetStore legacyRead(storePath);
    check(bytes(storePath).starts_with("VEYRA_PRESETS 32")&&legacyRead.load()&&legacyRead.defaultSettings()==a,"legacy schema 32 round-trips all layers");
    for(auto old:{NrRuntime::Original,NrRuntime::Community,NrRuntime::Ampere,NrRuntime::NvidiaOriginal,NrRuntime::LmxxfAmd}){
        EnhancementSettings oldSettings;oldSettings.nr=true;oldSettings.nrRuntime=old;
        PresetEntry entry;entry.name=L"legacy runtime";entry.chain=toChain(oldSettings);
        const auto path=out/(L"migration-"+std::to_wstring(int(old))+L".v1");
        PresetLibrary writer(path);writer.setIncludeBuiltins(false);
        const bool saved=writer.load()&&writer.put(entry);
        PresetLibrary reader(path);reader.setIncludeBuiltins(false);
        check(saved&&reader.load()&&reader.entries().size()==1&&
            reader.entries()[0].chain.firstOf(EffectType::NrEnhance)->nr.runtime==currentNrRuntime(old)&&
            reader.entries()[0].chain.firstOf(EffectType::NrEnhance)->nr.model.performance,"old runtime selection migrates without losing original or AMD");
    }
    const auto libraryPath=out/L"library.v1";PresetLibrary library(libraryPath);library.setIncludeBuiltins(false);
    PresetEntry entry;entry.name=L"NR models";entry.chain=toChain(s);
    check(library.load()&&library.put(entry),"save default B library");const auto rollback=bytes(libraryPath);
    entry.chain=toChain(a);
    check(library.put(entry,true)&&bytes(libraryPath)==rollback,"old-model opt-in preserves the earlier library file");
    PresetLibrary reloaded(libraryPath);reloaded.setIncludeBuiltins(false);
    check(reloaded.load()&&reloaded.entries().size()==1&&reloaded.entries()[0]==entry,"library schema 13 restores mixed A/B models");
    entry.chain=toChain(s);check(library.put(entry,true),"return to B in the selected sidecar");
    PresetLibrary again(libraryPath);again.setIncludeBuiltins(false);
    check(again.load()&&again.entries()[0]==entry,"return to B cannot resurrect a stale A choice");
    const auto sessionPath=out/L"session.v1";auto session=std::make_unique<ChainSession>(ChainSession::initial(s));
    check(session->select(ChainMode::Node),"initialize separate list and node configurations");ChainSessionStore sessions(sessionPath);
    check(sessions.save(*session),"save B session");const auto sessionRollback=bytes(sessionPath);
    auto& node=session->configurations[1];
    auto document=std::make_shared<NodeEditorDocument>();document->nodes=node.chain;
    check(document->layout.initialize(document->nodes).accepted,"initialize node editor layout");
    document->nodes.firstOf(EffectType::NrEnhance)->nr.model.performance=false;
    node.editor=document;
    check(sessions.save(*session)&&bytes(sessionPath)==sessionRollback,"detached editor model opts into session 8 and preserves old file");
    auto restored=std::make_unique<ChainSession>();ChainSessionStore reader(sessionPath);
    check(reader.load(*restored)&&*restored==*session,"session restores list, node and editor model choices independently");
    PresetLibrary amdLibrary(out/L"amd-library.v1");amdLibrary.setIncludeBuiltins(false);
    PresetEntry amdEntry;amdEntry.name=L"AMD Small + Original";amdEntry.chain=toChain(mixedAmd);
    const bool amdSaved=amdLibrary.load()&&amdLibrary.put(amdEntry);
    PresetLibrary amdReader(out/L"amd-library.v1");amdReader.setIncludeBuiltins(false);
    check(amdSaved&&amdReader.load()&&amdReader.entries().size()==1&&amdReader.entries()[0]==amdEntry,"AMD mixed models survive disk preset reload");
    auto amdSession=std::make_unique<ChainSession>(ChainSession::initial(mixedAmd));ChainSessionStore amdSessions(out/L"amd-session.v1");
    auto amdRestored=std::make_unique<ChainSession>();
    check(amdSessions.save(*amdSession)&&amdSessions.load(*amdRestored)&&*amdSession==*amdRestored,"AMD mixed models survive complete session restore");
    {
        using pipeline::Extent;using pipeline::NrSizePolicy;using pipeline::ResolutionPlan;
        check(int(NrSizePolicy::Auto)==6&&int(NrSizePolicy::Realtime)==0&&int(NrSizePolicy::Native)==1,"manual sizes preserve every existing preset ID");
        bool allSizes=true;
        for(unsigned percent=25;percent<=100;++percent){
            const auto policy=pipeline::nrSizePolicyForPercent(percent);
            const auto plan=ResolutionPlan::make({3840,2160},false,policy,false);
            const Extent expected{percent==100?3840u:(3840u*percent/100)&~1u,percent==100?2160u:(2160u*percent/100)&~1u};
            allSizes&=pipeline::validNrSizePolicy(policy)&&pipeline::nrSizePercent(policy)==percent&&plan.nr==expected&&plan.output==Extent{3840,2160};
            allSizes&=ResolutionPlan::make({3840,2160},false,policy,true).nr==Extent{3840,2160};
            allSizes&=ResolutionPlan::make({1,1},false,policy,false).nr==Extent{1,1};
        }
        check(allSizes,"all 76 percentages change NR dimensions only, keep full-resolution mode and never make zero textures");
        check(!pipeline::validNrSizePolicy(pipeline::nrSizePolicyForPercent(24))&&!pipeline::validNrSizePolicy(pipeline::nrSizePolicyForPercent(101))&&
              !pipeline::validNrSizePolicy(NrSizePolicy(7))&&!pipeline::validNrSizePolicy(NrSizePolicy(124))&&!pipeline::validNrSizePolicy(NrSizePolicy(201)),"invalid manual percentages and reserved policy IDs fail closed");
        check(ResolutionPlan::make({1080,1920},false,pipeline::nrSizePolicyForPercent(50),false).nr==Extent{540,960},"portrait manual scale applies to width and height");
        auto manual=s;manual.nrLayers[0].sizePolicy=pipeline::nrSizePolicyForPercent(50);manual.nrLayers[1].sizePolicy=pipeline::nrSizePolicyForPercent(75);
        EnhancementSettings mr=manual;fromChain(toChain(manual),mr);
        check(mr.nrLayers[0].sizePolicy==manual.nrLayers[0].sizePolicy&&mr.nrLayers[1].sizePolicy==manual.nrLayers[1].sizePolicy,"two manual layers retain independent settings through the shared chain");
        StageRequest preview;preview.width=3840;preview.height=2160;preview.nr=true;pipeline::EnhanceGraphDesc md;describeStages(preview,mr,md);
        check(md.nrLayersExtent==std::vector<Extent>{{1920,1080},{2880,1620}}&&md.workWidth==3840&&md.workHeight==2160&&md.validateFixedExecutionPlan().empty(),"compiled list graph runs independent percentages and retains full output");
        preview.sr=true;preview.width=1920;preview.height=1080;mr.lowLatency=true;
        for(auto& n:mr.nrLayers)n.lowLatencyPairing=true;
        describeStages(preview,mr,md);
        check(md.nrBeforeSr&&md.nrLayersExtent==std::vector<Extent>{{960,540},{1440,810}}&&md.workWidth==3840,"NR-before-SR percentages use the actual source-sized input");
        preview.sr=false;preview.width=3840;preview.height=2160;preview.amdNr=true;preview.nvidiaAdapter=false;mr.nrRuntime=NrRuntime::LmxxfAmd;
        for(auto& n:mr.nrLayers)n.runtime=NrRuntime::LmxxfAmd;
        describeStages(preview,mr,md);
        check(md.nrLayersExtent==std::vector<Extent>{{960,540},{1440,810}}&&md.validateFixedExecutionPlan().empty(),"AMD manual preview percentages stay within its existing model budget");
        preview.exportJob=true;describeStages(preview,mr,md);
        check(md.nrLayersExtent==std::vector<Extent>{{960,540},{1440,810}}&&md.workWidth==3840,"AMD video export retains both manual percentages within the model budget");
        mr.nrRuntime=NrRuntime::Ampere;for(auto& n:mr.nrLayers)n.runtime=mr.nrRuntime;preview.amdNr=false;preview.nvidiaAdapter=true;describeStages(preview,mr,md);
        check(md.nrLayersExtent==std::vector<Extent>{{1920,1080},{2880,1620}}&&md.flowWidth==3840&&md.flowHeight==2160,"NVIDIA video export honors per-layer manual percentages and keeps offline guidance");
        bool manualExports=true;
        for(unsigned percent=25;percent<=100;++percent){
            auto settings=manual;settings.nrLayerCount=1;settings.nrLayers[0].sizePolicy=pipeline::nrSizePolicyForPercent(percent);
            const auto frozenManual=freezeExportSettings(settings);
            manualExports&=frozenManual.nrLayer(0).sizePolicy==settings.nrLayers[0].sizePolicy&&settings.nrLayers[0].sizePolicy==pipeline::nrSizePolicyForPercent(percent);
            StageRequest job;job.nr=true;job.exportJob=true;job.width=7680;job.height=4320;
            describeStages(job,frozenManual,md);
            const Extent expected{uint32_t(7680*percent/100)&~1u,uint32_t(4320*percent/100)&~1u};
            manualExports&=md.nrLayersExtent==std::vector<Extent>{expected}&&md.workWidth==7680&&md.workHeight==4320&&md.flowWidth==7680&&md.flowHeight==4320&&md.validateFixedExecutionPlan().empty();
            settings.nrRuntime=NrRuntime::LmxxfAmd;settings.nrLayers[0].runtime=NrRuntime::LmxxfAmd;
            job.nvidiaAdapter=false;job.amdNr=true;describeStages(job,settings,md);
            const Extent bounded{uint32_t(1920*percent/100)&~1u,uint32_t(1080*percent/100)&~1u};
            // AMD NR is budgeted separately. With NR the only flow consumer the AMD flow
            // follows the NR budget (2.2.3: no 8K FidelityFX flow for an NR-only export).
            manualExports&=md.nrLayersExtent==std::vector<Extent>{bounded}&&md.flowWidth==1920&&md.flowHeight==1080&&md.workWidth==7680&&md.validateFixedExecutionPlan().empty();
        }
        check(manualExports,"all 76 export percentages retain AMD NR's input budget, with NR-only AMD flow at the 1080p budget at 8K");
        auto invalidManual=manual;invalidManual.nrLayers[0].runtime=NrRuntime::LmxxfAmd;invalidManual.nrLayers[0].sizePolicy=NrSizePolicy(124);
        check(exportNrSizePolicy(NrRuntime::LmxxfAmd,NrSizePolicy(124))==NrSizePolicy(124)&&
            !freezeExportSettings(invalidManual).validate().empty(),"invalid manual export policy cannot be normalized into an admitted AMD preset");
        PresetLibrary ml(out/L"manual-library.v1");ml.setIncludeBuiltins(false);PresetEntry me;me.name=L"manual percentages";me.chain=toChain(manual);
        const bool saved=ml.load()&&ml.put(me);PresetLibrary mlr(out/L"manual-library.v1");mlr.setIncludeBuiltins(false);
        check(saved&&mlr.load()&&mlr.entries().size()==1&&mlr.entries()[0]==me,"manual percentages survive an actual disk preset reload");
        PresetStore ms(out/L"manual-flat.v1");const bool flatSaved=ms.load()&&ms.put(L"manual",manual)&&ms.setDefault(0);PresetStore msr(out/L"manual-flat.v1");
        check(flatSaved&&msr.load()&&msr.defaultSettings()==manual,"legacy flat store retains each manual layer without a POD schema change");
        auto session=std::make_unique<ChainSession>(ChainSession::initial(manual));session->select(ChainMode::Node);
        auto& config=session->configurations[1];auto doc=std::make_shared<NodeEditorDocument>();doc->nodes=config.chain;
        check(doc->layout.initialize(doc->nodes).accepted,"manual node document initializes");doc->nodes.firstOf(EffectType::NrEnhance)->nr.sizePolicy=pipeline::nrSizePolicyForPercent(37);config.editor=doc;
        ChainSessionStore sc(out/L"manual-session.v1");auto reload=std::make_unique<ChainSession>();
        check(sc.save(*session)&&sc.load(*reload)&&*reload==*session,"List, Nodes and detached node drafts retain independent percentages across disk session restore");
    }
    {
        using ngx::NrWeightModel;
        auto recipe=a;
        auto hidden=recipe;
        hidden.nrModelLab.set(152,.91f,1);
        check(!requiresGraphRebuild(recipe,hidden)&&recipe.sameActiveVideoParameters(hidden),
            "a saved disabled recipe does not touch native NR");
        hidden.nrModelLab.setEnabled(NrWeightModel::A,true);
        auto bOnly=hidden;bOnly.nrLayers[1].enabled=false;
        auto inactive=bOnly;inactive.nrModelLab.set(152,1.1f,1);
        check(!requiresGraphRebuild(bOnly,inactive)&&bOnly.sameActiveVideoParameters(inactive),
            "editing an unselected model leaves B inference untouched");
        recipe.nrModelLab=hidden.nrModelLab;
        recipe.nrModelLab.set(445,1.12f,1);
        recipe.nrModelLab.setEnabled(NrWeightModel::B,true);
        check(requiresGraphRebuild(a,recipe)&&!a.sameVideoConfiguration(recipe)&&recipe.nrModelLab.enabledModels==3,
            "active A and B recipes require fresh native features");
        auto fine=recipe;fine.nrLayers[0].residual.fineTune={true,.3f,.4f};
        check(!requiresGraphRebuild(recipe,fine)&&recipe.sameVideoConfiguration(fine)&&!recipe.sameActiveVideoParameters(fine),
            "fine tune reaches a live graph without rebuilding the weights");
        recipe=fine;recipe.color.enabled=true;recipe.color.exposure=.25f;
        recipe.additionalColorCount=1;recipe.additionalColors[0].enabled=true;
        recipe.additionalColors[0].exposure=-.1f;recipe.additionalColors[0].afterNr=true;
        const auto exported=freezeExportSettings(recipe);
        pipeline::EnhanceGraphDesc graph;StageRequest stage;stage.width=1920;stage.height=1080;stage.nr=true;stage.exportJob=true;
        describeStages(stage,exported,graph);
        check(graph.validateFixedExecutionPlan().empty()&&graph.nrModelLab==recipe.nrModelLab&&
            graph.nrLayersResidual[0].fineTune.maxBrighten==.3f&&!graph.nodeColor(0)&&graph.tailColor(1),
            "the export plan places pre/post grades on either side of the real NR stack");
        auto position=recipe;position.additionalColors[0].afterNr=false;
        check(requiresGraphRebuild(recipe,position)&&!recipe.sameVideoConfiguration(position),"moving an enabled grade rebuilds its binding");
        recipe.nrModelLab.setEnabled(NrWeightModel::B,false);
        check(recipe.nrModelLab.stored(NrWeightModel::B).size()==1&&recipe.nrModelLab.active(NrWeightModel::B).empty(),
            "disabling only B retains its saved value");

        const auto flatPath=out/L"nr-edit-flat.v1";
        PresetStore writer(flatPath),flatReader(flatPath);
        const bool flatSaved=writer.load()&&writer.put(L"baseline",a)&&writer.setDefault(0);
        const auto oldFlat=bytes(flatPath);
        check(flatSaved&&writer.put(L"Lab",recipe)&&writer.setDefault(1)&&bytes(flatPath)==oldFlat&&
            flatReader.load()&&flatReader.defaultSettings()==recipe,"version 43 keeps the legacy preset and round-trips weights, grades and per-layer tuning");

        const auto path=out/L"nr-edit-library.v1";
        PresetLibrary library(path),libraryReader(path);library.setIncludeBuiltins(false);libraryReader.setIncludeBuiltins(false);
        PresetEntry saved;saved.name=L"Native Lab";saved.chain=toChain(recipe);saved.color=recipe.color;saved.globals=ChainGlobalSettings::capture(recipe);
        check(library.load()&&library.put(saved)&&libraryReader.load()&&libraryReader.entries().size()==1&&
            libraryReader.entries().front()==saved,"version 31 preserves independent A/B settings and grade placement in the preset library");

        auto storedSession=std::make_unique<ChainSession>(ChainSession::initial(recipe));
        const bool nodeSelected=storedSession->select(ChainMode::Node);
        auto& config=storedSession->configurations[1];
        auto draft=std::make_shared<NodeEditorDocument>();draft->nodes=config.chain;
        const bool initialized=draft->layout.initialize(draft->nodes).accepted;
        draft->globals=ChainGlobalSettings::capture(recipe);
        draft->globals->nrModelLab.set(152,.98f,1);
        config.editor=draft;
        ChainSessionStore store(out/L"nr-edit-session.v1");auto reread=std::make_unique<ChainSession>();
        check(nodeSelected&&initialized&&store.save(*storedSession)&&store.load(*reread)&&*reread==*storedSession,
            "version 26 restores List, Nodes and detached model recipes");
        auto broken=recipe;broken.nrModelLab.axes[1].id=broken.nrModelLab.axes[0].id;
        check(!broken.validate().empty(),"duplicate weight axes are rejected before setting admission");
    }
    std::cout<<"NR model settings failures="<<failures<<std::endl;return failures?1:0;
}
