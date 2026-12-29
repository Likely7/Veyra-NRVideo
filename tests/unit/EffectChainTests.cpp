// EffectChain: conversion fidelity and the ordering rules that both editing
// modes must obey. These are the guards for the multi-NR and node-mode work.
#include "veyra/engine/EffectChain.h"
#include "veyra/engine/GraphDescription.h"
#include "veyra/engine/BackendRecovery.h"
#include "veyra/pipeline/SmartSrFile.h"
#include <type_traits>
#include <algorithm>
#include <random>
#include <memory>
#include <limits>

#include <cstdio>
#include <string>

using namespace veyra::engine;

namespace {
int failures = 0;
void check(bool ok, const char* label) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
    if (!ok) ++failures;
}

EnhancementSettings populated() {
    EnhancementSettings s;
    s.revision = 7;
    s.nr = true; s.sr = true; s.lowLatency = true;
    s.model = NrSettings{0.8f, 0.7f, 0.6f, 0.2f, 1, 1, 0};
    s.residual = ResidualSettings{1.4f, 0.8f, 1.1f, 0.9f, 1.2f};
    s.nrRuntime = NrRuntime::Ampere;
    s.nrTemporal = true;
    s.protection.enabled = true;
    s.protection.featherPixels = 12;
    s.protection.regions[1] = {0.1f, 0.2f, 0.3f, 0.4f};
    s.color.enabled = true;
    s.color.exposure = 0.25f;
    s.color.setLutName(L"Kodak.cube");
    s.videoHdr.enabled = true;
    s.videoHdr.peakNits = 1200;
    s.multiplier = 4;
    s.frameGenerationBackend = FrameGenerationBackend::Dlss;
    s.videoSrQuality = 3;
    s.srTarget = veyra::pipeline::SrTarget::Uhd4K;
    // Fields that are not stages: the chain must not disturb them.
    s.audioOffsetMs = 40;
    s.audioSync = AudioSyncMode::Manual;
    s.captureCompatible = true;
    s.exportBitrateMbps = 90;
    s.flow = FlowQuality::Quality;
    return s;
}
} // namespace

__declspec(noinline) void testNodeEditorGraph() {
    auto document = std::make_unique<EffectChain>();
    document->mode = ChainMode::Node; document->nodeCount = 4;
    document->nodes[0].type = EffectType::NrEnhance; document->nodes[0].enabled = true;
    document->nodes[0].nr.model.intensity = 0.73f;
    document->nodes[0].nr.sizePolicy = veyra::pipeline::NrSizePolicy::Native;
    document->nodes[1].type = EffectType::Color; document->nodes[1].enabled = true;
    document->nodes[1].color.exposure = 0.63f;
    document->nodes[1].color.curves[0].points[1].y = 0.8f;
    document->nodes[1].color.setLutName(L"unchanged-reference.cube");
    document->nodes[2].type = EffectType::SuperResolution;
    document->nodes[3].type = EffectType::FrameGeneration;
    NodeGraphLayout graph;
    check(graph.initialize(*document).accepted, "editor: migrate clean legacy linear chain");
    auto output = std::make_unique<EffectChain>();
    check(graph.project(*document, *output).accepted && *output == *document,
          "editor: migration retains exact runtime payload and order");
    const uint32_t nr = graph.ids[0], color = graph.ids[1], sr = graph.ids[2], fg = graph.ids[3];
    auto previous = std::make_unique<EffectChain>(*output);
    uint32_t copy = 999;
    check(graph.duplicate(*document, nr, copy).accepted && copy != nr && copy != 999,
          "editor: duplicate uses new independent ID");
    const int ci = graph.indexOf(*document, copy);
    check(ci >= 0 && document->nodes[ci].enabled &&
          document->nodes[ci].nr == document->nodes[0].nr && graph.next[ci] == 0,
          "editor: NR duplicate keeps all parameters, size and enabled state while detached");
    check(graph.project(*document, *output).accepted && *output == *previous,
          "editor: enabled detached duplicate cannot enter runtime chain");
    document->nodes[ci].nr.model.intensity = 0.17f;
    check(document->nodes[0].nr.model.intensity == 0.73f, "editor: cloned NR parameters are independent");
    check(graph.insertAfter(*document, copy, nr).accepted && graph.project(*document, *output).accepted &&
          output->nodeCount == 5 && output->nodes[1].nr.model.intensity == 0.17f,
          "editor: explicit insertion alone routes detached node into execution");
    check(graph.remove(*document, copy).accepted && graph.project(*document, *output).accepted &&
          *output == *previous && graph.ids[0] == nr && graph.ids[1] == color,
          "editor: deleting active copy bypasses it and preserves original IDs and payload");
    uint32_t nextCopy = 0;
    check(graph.duplicate(*document, color, nextCopy).accepted && nextCopy > copy,
          "editor: removed IDs are never recycled");
    const int cc = graph.indexOf(*document, nextCopy);
    check(document->nodes[cc].color == document->nodes[1].color,
          "editor: Color clone copies complete curve HSL wheel and LUT payload");
    document->nodes[cc].color.exposure = -0.5f;
    check(document->nodes[1].color.exposure == 0.63f, "editor: cloned color is independent");
    const auto beforeGraph = graph;
    auto beforeDocument = std::make_unique<EffectChain>(*document);
    uint32_t untouched = 123;
    check(!graph.duplicate(*document, sr, untouched).accepted && untouched == 123 && graph == beforeGraph &&
          *document == *beforeDocument, "editor: disabled singleton duplication rejected atomically");
    check(!graph.duplicate(*document, fg, untouched).accepted &&
          !graph.duplicate(*document, NodeGraphLayout::Input, untouched).accepted &&
          !graph.remove(*document, NodeGraphLayout::Output).accepted, "editor: singleton and fixed endpoints cannot clone");
    check(!graph.connect(*document, nextCopy, nr).accepted && graph == beforeGraph,
          "editor: competing incoming edge rejected without mutations");
    check(!graph.connect(*document, nextCopy, nextCopy).accepted && graph == beforeGraph,
          "editor: detached self cycle rejected without mutations");
    check(!graph.connect(*document, nextCopy, 123456).accepted && graph == beforeGraph &&
          !graph.connect(*document, NodeGraphLayout::Output, nr).accepted &&
          !graph.connect(*document, nr, NodeGraphLayout::Input).accepted, "editor: invalid endpoint directions rejected");
    check(!graph.insertAfter(*document, nextCopy, fg).accepted && graph == beforeGraph,
          "editor: cannot insert behind even disabled FG");
    check(graph.disconnect(*document, nr).accepted && graph.validate(*document).accepted,
          "editor: partial wire edit remains a valid document");
    check(!graph.project(*document, *output).accepted && *output == *previous,
          "editor: incomplete path retains last runtime output unchanged");
    check(graph.connect(*document, nr, color).accepted && graph.project(*document, *output).accepted,
          "editor: reconnect restores valid runtime chain");
    auto corrupt = graph; corrupt.ids[1] = corrupt.ids[0];
    check(!corrupt.validate(*document).accepted, "editor: persisted duplicate IDs rejected");
    corrupt = graph; corrupt.next[cc] = 99999;
    check(!corrupt.validate(*document).accepted, "editor: persisted dangling edges rejected");
    corrupt = graph; corrupt.nextId = 2;
    check(!corrupt.validate(*document).accepted, "editor: persisted regressed ID allocator rejected");
    check(graph.remove(*document, nextCopy).accepted && graph.project(*document, *output).accepted &&
          *output == *previous, "editor: deleting detached node leaves runtime unchanged");
    for (int i = 0; i < 3; ++i) check(graph.duplicate(*document, nr, copy).accepted, "editor: NR detached copies within limit");
    check(!graph.duplicate(*document, nr, copy).accepted && document->countOf(EffectType::NrEnhance) == 4,
          "editor: all detached and disabled nodes count towards capacity");
    check(graph.project(*document, *output).accepted && *output == *previous,
          "editor: maximum detached copies still consume no runtime slots");
}

void testExistingChainContracts() {
    // 1. Round trip through the chain preserves every stage field.
    {
        const auto before = populated();
        auto after = before;
        fromChain(toChain(before), after);
        check(after.nr == before.nr && after.sr == before.sr, "round trip keeps the stage switches");
        check(after.model == before.model, "round trip keeps the NR model parameters");
        check(after.residual == before.residual, "round trip keeps the residual parameters");
        check(after.nrRuntime == before.nrRuntime, "round trip keeps the NR runtime");
        check(after.nrTemporal == before.nrTemporal, "round trip keeps temporal anti-flicker");
        check(after.lowLatency == before.lowLatency, "round trip keeps the NR-first order");
        check(after.protection.enabled && after.protection.featherPixels == 12 &&
              after.protection.regions[1].right == 0.3f && after.protection.regions[1].bottom == 0.4f, "round trip keeps the protection regions");
        check(after.color.enabled && after.color.lutNameString() == before.color.lutNameString() &&
              after.color.exposure == before.color.exposure, "round trip keeps the colour grade");
        check(after.videoHdr.enabled && after.videoHdr.peakNits == 1200, "round trip keeps Video HDR");
        check(after.multiplier == 4, "round trip keeps the frame-generation multiplier");
        check(after.videoSrQuality == 3, "round trip keeps the SR quality");
        // Non-stage fields are the caller's: fromChain must leave them alone.
        check(after.audioOffsetMs == 40 && after.audioSync == AudioSyncMode::Manual,
              "round trip does not touch audio settings");
        check(after.captureCompatible && after.exportBitrateMbps == 90,
              "round trip does not touch capture or export settings");
        check(after.flow == FlowQuality::Quality, "round trip does not touch the flow quality");
    }

    // 2. A disabled stage stays disabled through the round trip.
    {
        auto before = populated();
        before.nr = false; before.sr = false; before.multiplier = 1;
        before.videoHdr.enabled = false; before.protection.enabled = false;
        auto after = before;
        fromChain(toChain(before), after);
        check(!after.nr && !after.sr && after.multiplier == 1 && !after.videoHdr.enabled &&
              !after.protection.enabled, "round trip keeps disabled stages disabled");
    }

    // 3. List order is the product order and NR defaults to exactly one layer.
    {
        const auto chain = toChain(populated());
        check(chain.nodeCount == 6, "list chain has one node per stage");
        check(chain.nodes[0].type == EffectType::Color &&
              chain.nodes[1].type == EffectType::SuperResolution &&
              chain.nodes[2].type == EffectType::NrEnhance &&
              chain.nodes[3].type == EffectType::Protection &&
              chain.nodes[4].type == EffectType::VideoHdr &&
              chain.nodes[5].type == EffectType::FrameGeneration,
              "list chain is colour, SR, NR, protection, HDR, frame generation");
        check(chain.countOf(EffectType::NrEnhance) == 1, "list chain has a single NR layer");
    }

    // 4. Frame generation must be last. This is what stops the UI from moving it.
    {
        EffectChain chain;
        chain.nodeCount = 2;
        chain.nodes[0] = ChainNode{}; chain.nodes[0].type = EffectType::FrameGeneration; chain.nodes[0].enabled = true;
        chain.nodes[1] = ChainNode{}; chain.nodes[1].type = EffectType::NrEnhance; chain.nodes[1].enabled = true;
        const auto verdict = validateChain(chain);
        check(!verdict.accepted && std::string(verdict.message).find("补帧") != std::string::npos,
              "frame generation before another enabled stage is rejected");

        EffectChain ok;
        ok.nodeCount = 2;
        ok.nodes[0] = ChainNode{}; ok.nodes[0].type = EffectType::NrEnhance; ok.nodes[0].enabled = true;
        ok.nodes[1] = ChainNode{}; ok.nodes[1].type = EffectType::FrameGeneration; ok.nodes[1].enabled = true;
        check(validateChain(ok).accepted, "frame generation last is accepted");

        // A disabled trailing node does not push FG out of last place.
        EffectChain trailing;
        trailing.nodeCount = 3;
        trailing.nodes[0] = ChainNode{}; trailing.nodes[0].type = EffectType::NrEnhance; trailing.nodes[0].enabled = true;
        trailing.nodes[1] = ChainNode{}; trailing.nodes[1].type = EffectType::FrameGeneration; trailing.nodes[1].enabled = true;
        trailing.nodes[2] = ChainNode{}; trailing.nodes[2].type = EffectType::VideoHdr; trailing.nodes[2].enabled = false;
        check(validateChain(trailing).accepted, "a disabled node after frame generation is allowed");
    }

    // 5. Video HDR may only be followed by frame generation.
    {
        EffectChain chain;
        chain.nodeCount = 2;
        chain.nodes[0] = ChainNode{}; chain.nodes[0].type = EffectType::VideoHdr; chain.nodes[0].enabled = true;
        chain.nodes[1] = ChainNode{}; chain.nodes[1].type = EffectType::NrEnhance; chain.nodes[1].enabled = true;
        const auto verdict = validateChain(chain);
        check(!verdict.accepted && std::string(verdict.message).find("HDR") != std::string::npos,
              "a stage after Video HDR is rejected");

        EffectChain ok;
        ok.nodeCount = 3;
        ok.nodes[0] = ChainNode{}; ok.nodes[0].type = EffectType::VideoHdr; ok.nodes[0].enabled = true;
        ok.nodes[1] = ChainNode{}; ok.nodes[1].type = EffectType::FrameGeneration; ok.nodes[1].enabled = true;
        ok.nodes[2] = ChainNode{}; ok.nodes[2].type = EffectType::NrEnhance; ok.nodes[2].enabled = false;
        check(validateChain(ok).accepted, "a disabled stage after Video HDR is allowed");

        // Video HDR is pinned in front of frame generation: an enabled stage
        // between them would have to consume HDR, which only FG can do.
        EffectChain between;
        between.nodeCount = 3;
        between.nodes[0] = ChainNode{}; between.nodes[0].type = EffectType::VideoHdr; between.nodes[0].enabled = true;
        between.nodes[1] = ChainNode{}; between.nodes[1].type = EffectType::Color; between.nodes[1].enabled = true;
        between.nodes[2] = ChainNode{}; between.nodes[2].type = EffectType::FrameGeneration; between.nodes[2].enabled = true;
        check(!validateChain(between).accepted, "an enabled stage between Video HDR and frame generation is rejected");

        // Video HDR after frame generation is also refused.
        EffectChain afterFg;
        afterFg.nodeCount = 2;
        afterFg.nodes[0] = ChainNode{}; afterFg.nodes[0].type = EffectType::FrameGeneration; afterFg.nodes[0].enabled = true;
        afterFg.nodes[1] = ChainNode{}; afterFg.nodes[1].type = EffectType::VideoHdr; afterFg.nodes[1].enabled = true;
        check(!validateChain(afterFg).accepted, "Video HDR after frame generation is rejected");
    }

    // 6. Instance limits come from the catalog.
    {
        EffectChain chain;
        chain.nodeCount = kMaxNrInstances + 1;
        for (uint32_t i = 0; i < chain.nodeCount; ++i) {
            chain.nodes[i] = ChainNode{};
            chain.nodes[i].type = EffectType::NrEnhance;
            chain.nodes[i].enabled = true;
        }
        check(!validateChain(chain).accepted, "more NR layers than the catalog allows is rejected");
        chain.nodeCount = kMaxNrInstances;
        check(validateChain(chain).accepted, "the NR layer ceiling itself is allowed");
        check(effectInfo(EffectType::NrEnhance).repeatable &&
              effectInfo(EffectType::NrEnhance).maxInstances == kMaxNrInstances,
              "the catalog marks NR as repeatable up to the ceiling");
        check(effectInfo(EffectType::FrameGeneration).mustBeLast, "the catalog marks frame generation as last");
        check(effectInfo(EffectType::VideoHdr).justBeforeLast && !effectInfo(EffectType::VideoHdr).mustBeLast,
              "the catalog pins Video HDR in front of frame generation");
        check(!effectInfo(EffectType::NrEnhance).mustBeLast && !effectInfo(EffectType::NrEnhance).justBeforeLast,
              "NR is not pinned to a fixed position");
    }

    // 7. Rebuild rules: shape changes rebuild, live parameters do not.
    {
        const auto base = populated();
        { auto next = base; next.model.intensity = 0.42f;
          check(!requiresGraphRebuild(base, next), "an NR slider does not rebuild"); }
        { auto next = base; next.color.exposure = -0.5f; next.color.saturation = 30;
          check(!requiresGraphRebuild(base, next), "colour values do not rebuild"); }
        { auto next = base; next.protection.regions[0] = {0.2f, 0.2f, 0.5f, 0.5f};
          check(!requiresGraphRebuild(base, next), "protection rectangles do not rebuild"); }
        { auto next = base; next.audioOffsetMs = -30; next.exportBitrateMbps = 12;
          check(!requiresGraphRebuild(base, next), "audio and export fields do not rebuild"); }
        { auto next = base; next.nr = false;
          check(requiresGraphRebuild(base, next), "turning NR off rebuilds"); }
        { auto next = base; next.multiplier = 2;
          check(requiresGraphRebuild(base, next), "changing the multiplier rebuilds"); }
        {
            EnhancementSettings off;
            EnhancementSettings on = off;
            on.dynamicHud = true;
            check(!off.dynamicHud && on.dynamicHud && !on.hudLock, "dynamic HUD is opt-in and independent");
            check(!requiresGraphRebuild(off, on) && on.sameVideoConfiguration(off),
                  "saving dynamic HUD with frame generation off leaves the graph alone");
            off.multiplier = on.multiplier = 2;
            off.frameGenerationBackend = on.frameGenerationBackend = FrameGenerationBackend::Vfg;
            check(requiresGraphRebuild(off, on) && requiresGraphRebuild(on, off) &&
                  !off.sameVideoConfiguration(on), "both dynamic HUD transitions rebuild active VFG");
            off.frameGenerationBackend = on.frameGenerationBackend = FrameGenerationBackend::XeSS;
            check(!requiresGraphRebuild(off, on) && on.sameVideoConfiguration(off),
                  "XeSS holds the choice without using or rebuilding the graph HUD pass");
        }
        { auto next = base; next.nrTemporal = false;
          check(requiresGraphRebuild(base, next), "toggling temporal anti-flicker rebuilds"); }
        { auto next = base; next.videoHdr.enabled = false;
          check(requiresGraphRebuild(base, next), "toggling Video HDR rebuilds"); }
        { auto next = base; next.lowLatency = false;
          check(requiresGraphRebuild(base, next), "changing the NR/SR order rebuilds"); }
        { auto next = base; next.color.setLutName(L"Other.cube");
          check(requiresGraphRebuild(base, next), "switching the LUT rebuilds"); }
        { auto next = base; next.nrPolicy = veyra::pipeline::NrSizePolicy::Native;
          check(requiresGraphRebuild(base, next), "changing the NR size policy rebuilds"); }
    }

    {
        static_assert(std::is_trivially_copyable_v<EnhancementSettings>);
        auto settings=populated();settings.additionalColorCount=kMaxColorInstances-1;
        for(unsigned i=0;i<settings.additionalColorCount;++i){
            auto& c=settings.additionalColors[i];c.enabled=i!=2;c.exposure=float(i)*0.2f;
            c.setLutName(L"grade-"+std::to_wstring(i)+L".cube");
        }
        auto chain=toChain(settings);auto roundTrip=settings;fromChain(chain,roundTrip);
        check(validateChain(chain).accepted&&roundTrip==settings,"six color settings round-trip independently including disabled nodes");
        auto edited=settings;edited.additionalColors[3].exposure+=0.2f;
        check(!requiresGraphRebuild(settings,edited)&&settings.sameVideoConfiguration(edited),"extra color uniforms remain live");
        edited.additionalColors[3].setLutName(L"replacement.cube");
        check(requiresGraphRebuild(settings,edited)&&!settings.sameVideoConfiguration(edited),"extra LUT changes require a rebuild");
        edited=settings;edited.additionalColors[2].enabled=true;
        check(requiresGraphRebuild(settings,edited)&&!settings.sameVideoConfiguration(edited),"extra color bypass changes require a rebuild");
        edited=settings;edited.additionalColorCount=6;
        check(!edited.validate().empty(),"a seventh color instance is rejected");
    }
    // P2 regression: the QML list uses this exact chain -> settings -> chain
    // boundary. A disabled first layer must not erase it or its successors.
    {
        EffectChain chain; chain.nodeCount=4;
        for(uint32_t i=0;i<chain.nodeCount;++i){
            auto& n=chain.nodes[i]; n.type=EffectType::NrEnhance; n.enabled=i!=0;
            n.nr.model.intensity=0.2f+0.2f*i; n.nr.residual.total=0.5f+0.2f*i;
            n.nr.temporal=(i%2)!=0;
        }
        EnhancementSettings settings; fromChain(chain,settings);
        settings.protection.enabled=true;settings.protection.regions[0]={0,0,0.3f,0.3f};
        veyra::pipeline::EnhanceGraphDesc desc;
        StageRequest request;request.nr=true;request.width=1920;request.height=1080;
        describeStages(request,settings,desc);
        check(desc.enableNr&&desc.nrLayersModel.size()==3&&desc.nrLayersModel[0]==chain.nodes[1].nr.model&&
              desc.nrLayersModel[2]==chain.nodes[3].nr.model,"only enabled NR layers reach graph creation in list order");
        check(desc.nrLayersTemporal==std::vector<bool>({true,false,true}),"each NR temporal flag reaches the graph");
        check(!desc.nrLayersProtection[0].enabled&&!desc.nrLayersProtection[1].enabled&&
              desc.nrLayersProtection[2]==settings.protection,"list protection belongs to the final NR output");
        auto restored=toChain(settings);
        check(restored.countOf(EffectType::NrEnhance)==4,"four NR list layers survive the settings boundary");
        uint32_t index=0;
        for(uint32_t i=0;i<restored.nodeCount;++i)if(restored.nodes[i].type==EffectType::NrEnhance){
            check(index<4&&restored.nodes[i].nr==chain.nodes[index].nr&&
                  restored.nodes[i].enabled==chain.nodes[index].enabled,"NR payload and bypass survive independently");
            ++index;
        }
        auto editedChain=chain; editedChain.nodes[2].nr.model.tone=0.25f;
        auto edited=settings; fromChain(editedChain,edited);
        check(edited!=settings,"editing a downstream NR layer reaches settings");
        check(!requiresGraphRebuild(settings,edited),"downstream NR uniforms stay live");
        editedChain=chain; editedChain.nodes[2].enabled=false; fromChain(editedChain,edited);
        check(requiresGraphRebuild(settings,edited),"bypassing an NR layer changes the graph shape");
        editedChain=chain; editedChain.nodes[2].nr.temporal=true; fromChain(editedChain,edited);
        check(requiresGraphRebuild(settings,edited),"a downstream temporal toggle rebuilds its resources");
        editedChain=chain; editedChain.nodes[2].nr.runtime=NrRuntime::Community;
        check(!validateChain(editedChain).accepted,"mixed active runtimes cannot silently share one adapter");
        editedChain=chain; editedChain.nodes[2].nr.lowLatencyPairing=true;
        check(!validateChain(editedChain).accepted,"mixed active NR/SR orders cannot be silently flattened");
        for(uint32_t i=0;i<chain.nodeCount;++i)chain.nodes[i].enabled=false;
        fromChain(chain,settings); restored=toChain(settings);
        check(!settings.nr&&restored.countOf(EffectType::NrEnhance)==4,"all-bypassed list retains four editable layers");
        describeStages(request,settings,desc);
        check(!desc.enableNr&&desc.nrLayersModel.empty(),"all-bypassed list clears the reused descriptor");
        settings.nrLayerCount=kMaxNrInstances+1;
        check(!settings.validate().empty(),"oversized settings are rejected before allocation");
    }
    {
        using namespace veyra::pipeline;
        check(ChainNrParams{}.sizePolicy==NrSizePolicy::Realtime,"new NR instances default to 1080p");
        const NrSizePolicy policies[]={NrSizePolicy::Realtime,NrSizePolicy::Native,NrSizePolicy::P480,
            NrSizePolicy::P720,NrSizePolicy::P900,NrSizePolicy::P1440,NrSizePolicy::Auto};
        const unsigned heights[]={1080,2160,480,720,900,1440,1080};
        // Video export follows the fixed preset; Auto is fixed at 1440p offline.
        const unsigned exportHeights[]={1080,2160,480,720,900,1440,1440};
        for(unsigned i=0;i<7;++i){
            EnhancementSettings s;s.nr=true;s.nrPolicy=policies[i];
            auto c=toChain(s);EnhancementSettings restored;fromChain(c,restored);
            check(restored.nrPolicy==policies[i],"legacy flat policy survives chain conversion");
            StageRequest request;request.nr=true;request.width=3840;request.height=2160;
            EnhanceGraphDesc d;describeStages(request,restored,d);
            check(d.nrLayersExtent.size()==1&&d.nrLayersExtent[0].height==heights[i]&&
                  d.workWidth==3840&&d.workHeight==2160,"fixed and Auto fallback policies preserve full output extent");
            request.exportJob=true;describeStages(request,restored,d);
            check(d.nrLayersExtent[0].height==exportHeights[i]&&d.workWidth==3840&&d.workHeight==2160&&
                  d.validateFixedExecutionPlan().empty()&&!d.nrAutoPoolLayer,"export follows the NR size preset at full output extent without the Auto pool");
            request.exportJob=false;request.stillImage=true;describeStages(request,restored,d);
            check(d.nrLayersExtent[0]==Extent{3840,2160}&&!d.nrAutoPoolLayer,"image ignores preview policies and Auto pool");
        }
        {
            // 8K export with a 1080p preset: NR runs at 1920x1080, output stays 7680x4320.
            struct Case{Extent source;NrSizePolicy policy;Extent nr;};
            const Case cases[]={{{7680,4320},NrSizePolicy::Realtime,{1920,1080}},{{7680,4320},NrSizePolicy::P1440,{2560,1440}},
                {{7680,4320},NrSizePolicy::Auto,{2560,1440}},{{7680,4320},NrSizePolicy::Native,{7680,4320}},
                {{3840,1600},NrSizePolicy::Realtime,{1920,800}},{{1280,720},NrSizePolicy::P1440,{1280,720}}};
            for(const auto& k:cases){
                EnhancementSettings e;e.nr=true;e.nrPolicy=k.policy;
                StageRequest r;r.nr=true;r.exportJob=true;r.width=k.source.width;r.height=k.source.height;
                EnhanceGraphDesc d;describeStages(r,e,d);
                check(d.enableNr&&d.nrLayersExtent==std::vector<Extent>{k.nr}&&d.workWidth==k.source.width&&d.workHeight==k.source.height&&
                      d.flowWidth==k.source.width&&d.flowHeight==k.source.height&&
                      d.validateFixedExecutionPlan().empty()&&e.nrPolicy==k.policy,"video export NR preset extent, output size and saved preset");
            }
            EnhancementSettings amd;amd.nr=true;amd.nrRuntime=NrRuntime::LmxxfAmd;amd.nrPolicy=NrSizePolicy::P720;
            check(freezeExportSettings(amd).nrPolicy==NrSizePolicy::P720,"AMD export keeps presets within its 1080p budget");
            amd.nrPolicy=NrSizePolicy::Auto;
            check(freezeExportSettings(amd).nrPolicy==NrSizePolicy::Realtime,"AMD export bounds Auto at 1080p");
        }
        EffectChain c;c.nodeCount=4;
        for(unsigned i=0;i<4;++i){c.nodes[i].type=EffectType::NrEnhance;c.nodes[i].enabled=true;
            c.nodes[i].nr.sizePolicy=policies[i+2];}
        EnhancementSettings s;fromChain(c,s);
        StageRequest request;request.nr=true;request.sr=true;request.width=1920;request.height=1080;
        EnhanceGraphDesc d;describeStages(request,s,d);
        check(d.nrLayersExtent==std::vector<Extent>({{852,480},{1280,720},{1600,900},{2560,1440}}),
              "four post-SR instances have distinct internal sizes");
        auto changed=s;changed.nrLayers[3].sizePolicy=NrSizePolicy::Native;
        check(requiresGraphRebuild(s,changed),"downstream resolution change rebuilds resources");
        for(auto& node:c.nodes)node.nr.lowLatencyPairing=true;fromChain(c,s);describeStages(request,s,d);
        check(d.nrLayersExtent.back()==Extent{1920,1080},"NR-first policy never enlarges source input");
        request.exportJob=true;describeStages(request,s,d);
        check(d.nrLayersExtent==std::vector<Extent>({{852,480},{1280,720},{1600,900},{2560,1440}})&&
              d.workWidth==3840&&d.workHeight==2160&&!d.nrBeforeSr&&d.validateFixedExecutionPlan().empty(),
              "export keeps each instance's preset size after SR at full output extent");
        request.exportJob=false;request.stillImage=true;describeStages(request,s,d);
        check(d.nrLayersExtent.front()==Extent{3840,2160},"still images preserve full processing extent");
        c.nodes[1].nr.sizePolicy=static_cast<NrSizePolicy>(99);c.nodes[1].enabled=false;
        check(!validateChain(c).accepted,"even bypassed layers reject invalid resolution policies");
    }
    {
        auto s = populated();
        auto session = ChainSession::initial(s);
        check(session.valid(), "initial editor session is valid");
        const auto list = session.configurations[0];
        check(session.select(ChainMode::Node), "first node activation clones the list");
        auto& node = session.configurations[1];
        node.videoSrQuality = 3;
        node.chain.firstOf(EffectType::NrEnhance)->nr.model.tone = .123f;
        node.chain.firstOf(EffectType::Color)->color.exposure = 1.25f;
        node.chain.nodes[0].viewX = 321;
        const auto edited = node;
        bool restored = true;
        for (int i = 0; i < 50; ++i) {
            restored = restored && session.select(ChainMode::List) && session.configurations[0] == list;
            restored = restored && session.select(ChainMode::Node) && session.configurations[1] == edited;
        }
        check(restored, "50 mode switches preserve independent chain parameters and layout");
        EnhancementSettings live;
        live.captureCompatible = true; live.captureFlipVertical = true;
        live.audioOffsetMs = 73; live.exportBitrateMbps = 81; live.forceSdrPreview = true;
        edited.apply(live);
        check(live.videoSrQuality == 3 && live.model.tone == .123f && live.color.exposure == 1.25f,
              "configuration restores chain and non-payload SR parameters");
        check(live.captureCompatible && live.captureFlipVertical && live.audioOffsetMs == 73 &&
              live.exportBitrateMbps == 81 && live.forceSdrPreview, "mode change preserves global settings");
        const auto before = session;
        check(!session.select(ChainMode(2)) && session == before, "invalid mode leaves session untouched");
        node.selectedNr = 999;
        check(!session.valid(), "invalid instance selection is rejected");
    }
}

void testExecutionPlans() {
    // Ordered execution planning is a preflight contract, not a GPU test.
    {
        const ChainExecutionRequest request{{1280, 720}, veyra::pipeline::SrTarget::Uhd4K};
        auto s = populated(); s.lowLatency = false;
        const auto fixed = toChain(s);
        ChainExecutionPlan plan;
        check(compileChainExecutionPlan(fixed, request, plan).accepted, "compile default fixed list plan");
        check(plan.stepCount == 6 && plan.steps[0].type == EffectType::Color &&
              plan.steps[1].type == EffectType::SuperResolution &&
              plan.steps[2].type == EffectType::NrEnhance &&
              plan.steps[3].type == EffectType::Protection &&
              plan.steps[4].type == EffectType::VideoHdr &&
              plan.steps[5].type == EffectType::FrameGeneration, "default list order stays Color SR NR Protection HDR FG");
        auto first = fixed; first.firstOf(EffectType::NrEnhance)->nr.lowLatencyPairing = true;
        check(compileChainExecutionPlan(first, request, plan).accepted &&
              plan.steps[1].type == EffectType::NrEnhance && plan.steps[2].type == EffectType::Protection &&
              plan.steps[3].type == EffectType::SuperResolution &&
              plan.steps[1].input == request.source, "preview NR-first list puts NR and protection before SR");
        auto offline = request; offline.exportJob = true;
        check(compileChainExecutionPlan(first, offline, plan).accepted &&
              plan.steps[1].type == EffectType::SuperResolution &&
              plan.steps[2].output == plan.steps[2].input &&
              plan.steps[2].processing == veyra::pipeline::ResolutionPlan::make(plan.steps[2].input, false,
                  exportNrSizePolicy(first.firstOf(EffectType::NrEnhance)->nr.runtime, first.firstOf(EffectType::NrEnhance)->nr.sizePolicy),
                  false).nr, "offline list stays SR-first with preset-sized NR");
        auto still = request; still.stillImage = true;
        check(compileChainExecutionPlan(first, still, plan).accepted &&
              plan.steps[1].type == EffectType::SuperResolution &&
              plan.steps[2].processing == plan.steps[2].input, "still image list preserves existing native SR-first contract");

        auto node = fixed; node.mode = ChainMode::Node;
        removeLegacyNodeProtection(node);
        std::swap(node.nodes[0], node.nodes[2]); // NR -> SR -> Color
        node.nodes[0].nr.sizePolicy = veyra::pipeline::NrSizePolicy::Native;
        check(compileChainExecutionPlan(node, request, plan).accepted &&
              plan.steps[0].type == EffectType::NrEnhance && plan.steps[0].processing == request.source &&
              plan.steps[2].type == EffectType::Color && plan.steps[2].input.width == 3840,
              "node plan preserves NR before SR and Color after SR");
        auto bypass = request; bypass.source = {3840, 2160};
        check(compileChainExecutionPlan(node, bypass, plan).accepted &&
              plan.resourceCounts[size_t(EffectType::SuperResolution)] == 0 && plan.stepCount == 4,
              "identity SR requests no execution step or resource slot");
        auto layout = node; layout.nodes[0].viewX = 731; layout.nodes[2].viewY = -300;
        ChainExecutionPlan moved;
        compileChainExecutionPlan(node, request, plan);
        check(compileChainExecutionPlan(layout, request, moved).accepted && moved == plan,
              "layout-only edits produce an identical execution plan");
        const auto before = plan;
        auto illegal = node; std::swap(illegal.nodes[0], illegal.nodes[illegal.nodeCount - 1]);
        check(!compileChainExecutionPlan(illegal, request, plan).accepted && plan == before,
              "illegal FG placement rejects without changing the accepted plan");
        auto badSize = request; badSize.source.width = 0;
        check(!compileChainExecutionPlan(node, badSize, plan).accepted && plan == before,
              "invalid source extent rejects atomically");
        node.mode = ChainMode(2);
        check(!compileChainExecutionPlan(node, request, plan).accepted && plan == before,
              "invalid chain mode rejects atomically");
    }
}

void testGeneratedExecutionPlans() {
    {
        // Deterministic varied legal chains: disabled instances, six NR sizes,
        // SR on either side of NR/Color, and optional HDR/FG tails. Verify each
        // step independently rather than merely asking validateChain() twice.
        std::mt19937 rng(0x5032026u);
        bool all = true;
        uint32_t beforeSr = 0, afterSr = 0, disabled = 0, mixedNr = 0;
        for (uint32_t sample = 0; sample < 200; ++sample) {
            EffectChain chain; chain.mode = ChainMode::Node;
            const auto add = [&](EffectType type, bool enabled) -> ChainNode& {
                auto& n = chain.nodes[chain.nodeCount++]; n.type = type; n.enabled = enabled; return n;
            };
            const auto colors = 1u + rng() % kMaxColorInstances;
            const auto nrs = 1u + rng() % kMaxNrInstances;
            for (uint32_t i = 0; i < colors; ++i) add(EffectType::Color, rng() % 4 != 0);
            for (uint32_t i = 0; i < nrs; ++i)
                add(EffectType::NrEnhance, rng() % 4 != 0).nr.sizePolicy = veyra::pipeline::NrSizePolicy(rng() % 6);
            add(EffectType::SuperResolution, sample % 3 != 0);
            std::shuffle(chain.nodes.begin(), chain.nodes.begin() + chain.nodeCount, rng);
            if (sample % 3) add(EffectType::VideoHdr, true);
            if (sample % 4) add(EffectType::FrameGeneration, true);
            const ChainExecutionRequest request{{1280, 720}, veyra::pipeline::SrTarget::Uhd4K};
            ChainExecutionPlan plan;
            bool ok = compileChainExecutionPlan(chain, request, plan).accepted;
            auto extent = request.source;
            std::array<uint32_t, effectTypeCount> parameter{}, resource{};
            uint32_t step = 0, nrBefore = 0, nrAfter = 0; bool scaled = false;
            for (uint32_t i = 0; i < chain.nodeCount; ++i) {
                const auto& n = chain.nodes[i]; const auto type = size_t(n.type);
                const auto ordinal = parameter[type]++;
                if (!n.enabled) { ++disabled; continue; }
                if (step >= plan.stepCount) { ok = false; break; }
                const auto& p = plan.steps[step++];
                ok = ok && p.nodeIndex == i && p.type == n.type && p.parameterIndex == ordinal &&
                    p.resourceIndex == resource[type]++ && p.input == extent;
                if (n.type == EffectType::SuperResolution) { extent = {3840, 2160}; scaled = true; }
                if (n.type == EffectType::NrEnhance) {
                    if (scaled) { ++afterSr; ++nrAfter; } else { ++beforeSr; ++nrBefore; }
                    const auto limit = veyra::pipeline::nrHeightLimit(n.nr.sizePolicy);
                    const auto expectedH = limit ? std::min(limit, extent.height) : extent.height;
                    ok = ok && p.processing.height == expectedH && p.processing.width == ((expectedH * 16 / 9) & ~1u);
                } else ok = ok && p.processing == extent;
                ok = ok && p.output == extent;
            }
            if (nrBefore && nrAfter) ++mixedNr;
            ok = ok && step == plan.stepCount && resource == plan.resourceCounts && plan.output == extent;
            all = all && ok;
            if (!ok) std::printf("FAIL generated chain seed=0x5032026 sample=%u\n", sample);
        }
        std::printf("plan properties: 200 chains; NR before SR=%u after SR=%u mixed=%u disabled=%u\n",
                    beforeSr, afterSr, mixedNr, disabled);
        check(all && beforeSr && afterSr && mixedNr && disabled,
              "200 fixed-seed plans preserve order, instance identity and per-stage extents (CPU only)");
    }
}

void testLegacyPlanDimensions() {
    bool all = true; uint32_t cases = 0;
    const std::array<veyra::pipeline::Extent, 4> sources{{{1280, 720}, {3440, 1440}, {1080, 1920}, {3840, 2160}}};
    for (const auto source : sources)
    for (uint32_t sr = 0; sr < 2; ++sr)
    for (uint32_t first = 0; first < 2; ++first)
    for (uint32_t context = 0; context < 3; ++context)
    for (uint32_t policy = 0; policy < 7; ++policy)
    for (uint32_t target = 0; target < 3; ++target) {
        auto s = populated();
        s.sr = sr != 0; s.lowLatency = first != 0;
        s.nrPolicy = veyra::pipeline::NrSizePolicy(policy);
        s.srTarget = veyra::pipeline::SrTarget(target);
        const auto chain = toChain(s);
        ChainExecutionPlan plan;
        const ChainExecutionRequest request{source, s.srTarget, context == 1, context == 2};
        bool ok = compileChainExecutionPlan(chain, request, plan).accepted;
        StageRequest legacyRequest;
        legacyRequest.width = source.width; legacyRequest.height = source.height;
        legacyRequest.nr = s.nr; legacyRequest.sr = s.sr; legacyRequest.fg = true;
        legacyRequest.stillImage = request.stillImage; legacyRequest.exportJob = request.exportJob;
        veyra::pipeline::EnhanceGraphDesc legacy;
        describeStages(legacyRequest, s, legacy);
        // Independent sizing formula. Video SR can also restore at 1:1:
        // source-size restoration has no resize resource but keeps NR/SR order.
        const auto oldPlan=veyra::pipeline::ResolutionPlan::make(source,s.sr,
            request.exportJob?exportNrSizePolicy(s.nrRuntime,s.nrPolicy):s.nrPolicy,
            request.stillImage,s.revision,s.srTarget,
            !request.exportJob&&s.lowLatency&&s.nr);
        const bool nativeVideoSr=false;
        const bool oldNrFirst=!request.stillImage&&!request.exportJob&&s.lowLatency&&s.nr&&(oldPlan.srApplied||nativeVideoSr);
        ok = ok && legacy.fixedExecutionPlan.has_value() && legacy.validateFixedExecutionPlan().empty() &&
             plan.output == oldPlan.base && plan.output == veyra::pipeline::Extent{legacy.workWidth, legacy.workHeight} &&
             legacy.nrBeforeSr==oldNrFirst && legacy.nrWidth==oldPlan.nr.width && legacy.nrHeight==oldPlan.nr.height &&
             plan.resourceCounts[size_t(EffectType::SuperResolution)] == uint32_t(oldPlan.srApplied);
        bool checkedNr = false;
        for (uint32_t i = 0; i < plan.stepCount; ++i) {
            const auto& step = plan.steps[i];
            if (step.type != EffectType::NrEnhance) continue;
            const auto expectedInput = oldNrFirst ? source : oldPlan.base;
            ok = ok && step.input == expectedInput && step.output == expectedInput &&
                 step.processing==oldPlan.nr && !legacy.nrLayersExtent.empty() && step.processing == legacy.nrLayersExtent.front();
            checkedNr = true;
        }
        all = all && ok && checkedNr; ++cases;
        if (!ok || !checkedNr) std::printf("FAIL legacy plan dimensions case=%u source=%ux%u sr=%u nrFirst=%u context=%u policy=%u target=%u\n",
            cases, source.width, source.height, sr, first, context, policy, target);
    }
    std::printf("legacy dimension parity: %u cases (CPU descriptions only)\n", cases);
    check(all && cases == 1008, "production fixed plans match independent legacy formulas across 1008 dimension/context combinations");
}

void testProductionFixedPlanDescription() {
    using namespace veyra::pipeline;
    EnhancementSettings s;s.nr=true;s.sr=true;s.nrLayerCount=3;
    s.nrLayers[0].enabled=false;
    s.nrLayers[1].enabled=true;s.nrLayers[1].sizePolicy=NrSizePolicy::Native;
    s.nrLayers[2].enabled=true;s.nrLayers[2].sizePolicy=NrSizePolicy::Realtime;
    StageRequest request;request.width=1280;request.height=720;request.nr=true;request.sr=true;
    EnhanceGraphDesc desc;describeStages(request,s,desc);
    check(desc.fixedExecutionPlan.has_value()&&desc.validateFixedExecutionPlan().empty(),
        "production builder supplies a validated fixed execution plan");
    std::vector<ChainExecutionStep> nr;
    if(desc.fixedExecutionPlan)for(uint32_t i=0;i<desc.fixedExecutionPlan->stepCount;++i)
        if(desc.fixedExecutionPlan->steps[i].type==EffectType::NrEnhance)nr.push_back(desc.fixedExecutionPlan->steps[i]);
    check(nr.size()==2&&nr[0].parameterIndex==1&&nr[0].resourceIndex==0&&
          nr[1].parameterIndex==2&&nr[1].resourceIndex==1,
        "production plan keeps disabled parameter slots distinct from active resources");
    check(desc.nrLayersExtent==std::vector<Extent>{{3840,2160},{1920,1080}},
        "production NR allocation extents come from each compiled active layer");
    auto manual=s;
    manual.nrLayers[1].sizePolicy=nrSizePolicyForPercent(100);
    EnhanceGraphDesc manualDesc;
    describeStages(request,manual,manualDesc);
    const bool samePlan=sameFixedNrAllocation(desc,manualDesc);
    check(samePlan&&!requiresGraphRebuild(s,manual,samePlan),
        "switching a full-size NR layer to manual 100 percent keeps the live graph");
    manual.nrLayers[2].sizePolicy=nrSizePolicyForPercent(75);
    describeStages(request,manual,manualDesc);
    const bool sameAfterScale=sameFixedNrAllocation(desc,manualDesc);
    check(!sameAfterScale&&requiresGraphRebuild(s,manual,sameAfterScale),
        "resizing only the downstream NR layer still rebuilds");
    auto autoDesc=desc;
    autoDesc.nrLayersSizePolicy[0]=NrSizePolicy::Auto;
    check(!sameFixedNrAllocation(desc,autoDesc),
        "Auto still requires reevaluation at the same current extent");
    desc.nrLayersExtent[0]={640,360};
    check(!desc.validateFixedExecutionPlan().empty(),
        "resource dimensions tampering is rejected before GPU allocation");
    s.lowLatency=true;for(auto& n:s.nrLayers)n.lowLatencyPairing=true;
    describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.nrBeforeSr&&
          desc.nrLayersExtent==std::vector<Extent>{{1280,720},{1280,720}},
        "NR-first fixed plan uses source-space input for all active layers");
    request.exportJob=true;describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.nrBeforeSr&&
          desc.nrLayersExtent==std::vector<Extent>{{3840,2160},{1920,1080}},
        "offline description keeps per-layer NR presets and default order");
    request.exportJob=false;request.nvidiaAdapter=false;describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.enableNr&&!desc.enableSr&&
          desc.fixedExecutionPlan&&desc.fixedExecutionPlan->resourceCounts[size_t(EffectType::NrEnhance)]==0&&
          desc.fixedExecutionPlan->output==Extent{3840,2160},
        "non-NVIDIA fallback retains ordinary resize extent without NR resources");
    // As the engine sends it after AMD normalization: DLSS SR removed, NR kept.
    request.amdNr=true;request.sr=false;describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.enableNr&&!desc.enableSr&&desc.fixedExecutionPlan&&
          desc.fixedExecutionPlan->resourceCounts[size_t(EffectType::NrEnhance)]==2,
        "AMD adapter description keeps NR layers for the lmxxf runtime");
    {
        EnhancementSettings flow;
        flow.nrPolicy=NrSizePolicy::Realtime;
        StageRequest capture;
        capture.width=3840;capture.height=2160;capture.nvidiaAdapter=false;capture.amdNr=true;
        capture.nr=false;flow.opticalFlowBackend=OpticalFlowBackend::AmdFidelityFx;
        const auto fullFlow=[&]{
            const auto plan=describeStages(capture,flow,desc);
            return plan.flow==Extent{3840,2160}&&desc.flowWidth==3840&&desc.flowHeight==2160;
        };
        check(fullFlow(),"AMD flow with NR disabled uses the source extent");
        capture.nr=true;flow.nr=true;
        {
            const auto nrOnly=describeStages(capture,flow,desc);
            check(nrOnly.flow==Extent{1920,1080}&&desc.flowWidth==1920&&desc.flowHeight==1080&&desc.nrWidth==1920&&desc.nrHeight==1080,
                "AMD flow with NR-only follows NR layer 1 extent (2.1.9 perf parity)");
        }
        flow.amdFlowHalfResolution=true;
        {
            const auto nrOnlyHalf=describeStages(capture,flow,desc);
            check(nrOnlyHalf.flow==Extent{1920,1080}&&desc.amdFlowHalfResolution,
                "half resolution is applied once in the AMD graph for NR-only");
        }
        flow.amdFlowHalfResolution=false;
        capture.fg=true;flow.multiplier=2;flow.frameGenerationBackend=FrameGenerationBackend::Fsr;flow.fgMotion=MotionSource::OpticalFlow;
        check(fullFlow(),"AMD flow with NR + flow-consuming FG uses full source extent");
        capture.fg=false;flow.multiplier=1;
        capture.sr=true;flow.sr=true;flow.videoSrQuality=kVideoSrFsr;flow.srTarget=SrTarget::Uhd8K;flow.srMotion=MotionSource::OpticalFlow;
        check(fullFlow(),"AMD flow with NR + flow-consuming FSR SR uses full source extent");
        capture.sr=false;flow.sr=false;flow.srTarget=SrTarget::Uhd4K;
        capture.nvidiaAdapter=true;capture.amdNr=false;flow.opticalFlowBackend=OpticalFlowBackend::Nvidia;
        const auto withNr=describeStages(capture,flow,desc);
        check(withNr.flow==Extent{1920,1080},"NVOF with realtime NR keeps the existing guidance budget");
        capture.nr=false;
        check(fullFlow(),"NVOF without NR retains the source extent");
    }
    request.amdNr=false;request.sr=true;
    request.nvidiaAdapter=true;request.nr=false;describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.enableNr&&desc.fixedExecutionPlan&&
          desc.fixedExecutionPlan->resourceCounts[size_t(EffectType::NrEnhance)]==0,
        "request bypass clears active plan resources on a reused descriptor");
    s.nrLayerCount=0;s.nr=false;request.nr=true;request.sr=false;describeStages(request,s,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.enableNr&&desc.fixedExecutionPlan&&
          desc.fixedExecutionPlan->resourceCounts[size_t(EffectType::NrEnhance)]==1,
        "flat caller request override is preserved rather than silently dropping NR");
    s.nrLayerCount=kMaxNrInstances+1;describeStages(request,s,desc);
    check(!desc.fixedExecutionPlan&&!desc.validateFixedExecutionPlan().empty(),
        "oversized runtime input fails instead of truncating into an apparently valid plan");
    s.nrLayerCount=0;request.width=0;describeStages(request,s,desc);
    check(!desc.fixedExecutionPlan&&!desc.validateFixedExecutionPlan().empty(),
        "invalid source dimensions leave an explicit construction error");
    request.width=1280;describeStages(request,s,desc);
    check(desc.fixedExecutionPlan&&desc.validateFixedExecutionPlan().empty(),
        "valid rebuild clears the preceding plan error");
    s.nr=true;s.color.enabled=true;s.sr=false;s.lowLatency=false;
    describeStages(request,s,desc);
    auto chain=toChain(s);chain.mode=ChainMode::Node;
    removeLegacyNodeProtection(chain);
    std::swap(chain.nodes[0],chain.nodes[2]);
    ChainExecutionPlan ordered;
    check(compileChainExecutionPlan(chain,{{1280,720},s.srTarget,false,false},ordered).accepted,
        "NR-before-color is a legal requested node plan");
    desc.fixedExecutionPlan=ordered;
    check(!desc.validateFixedExecutionPlan().empty(),
        "fixed dispatcher refuses legal but unsupported node order instead of pretending to execute it");
}

void testRuntimeOrderTransport() {
    namespace pipeline = veyra::pipeline;
    EnhancementSettings settings;
    settings.nr=true;settings.sr=true;settings.srTarget=pipeline::SrTarget::Qhd;
    settings.color.enabled=true;settings.nrLayerCount=2;
    settings.nrLayers[0].enabled=false;settings.nrLayers[0].model.intensity=.17f;
    settings.nrLayers[1].enabled=true;settings.nrLayers[1].model.intensity=.73f;
    settings.nrLayers[1].sizePolicy=pipeline::NrSizePolicy::P480;
    auto chain=toChain(settings);
    check(!runtimeOrder(chain),"legacy list keeps the original runtime request contract");
    chain.mode=ChainMode::Node;
    removeLegacyNodeProtection(chain);
    std::rotate(chain.nodes.begin()+1,chain.nodes.begin()+2,chain.nodes.begin()+4);
    fromChain(chain,settings);
    const auto order=runtimeOrder(chain);
    chain.nodes[0].viewX=519;chain.nodes[2].viewY=87;
    check(order==runtimeOrder(chain),"layout is excluded from runtime topology and cannot trigger a rebuild");
    EffectChain restored;
    check(order&&restoreRuntimeOrder(settings,*order,restored).accepted&&
          restored.mode==ChainMode::Node&&restored.nodes[1].type==EffectType::NrEnhance&&
          !restored.nodes[1].enabled&&restored.nodes[1].nr.model.intensity==.17f&&
          restored.nodes[2].enabled&&restored.nodes[2].nr.model.intensity==.73f&&
          restored.nodes[3].type==EffectType::SuperResolution,
          "runtime envelope restores actual order and disabled per-instance parameter slots");
    StageRequest request;request.width=640;request.height=360;request.nr=true;request.sr=true;
    request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(desc.runtimeNodeOrder&&desc.fixedExecutionPlan&&desc.validateFixedExecutionPlan().empty()&&
          desc.nrBeforeSr&&desc.fixedExecutionPlan->steps[1].type==EffectType::NrEnhance&&
          desc.fixedExecutionPlan->steps[1].parameterIndex==1&&
          desc.fixedExecutionPlan->steps[1].resourceIndex==0&&
          desc.fixedExecutionPlan->steps[1].input==pipeline::Extent{640,360},
          "production builder consumes requested node order instead of flattening to SR-first");
    const auto preserved=restored;
    auto broken=*order;broken.types[0]=EffectType::Count;
    check(!restoreRuntimeOrder(settings,broken,restored).accepted&&restored==preserved,
          "invalid runtime order leaves previously accepted chain untouched");
    broken=*order;broken.nodeCount=kMaxChainNodes+1;
    check(!restoreRuntimeOrder(settings,broken,restored).accepted&&restored==preserved,
          "oversized runtime order fails atomically");
    broken=*order;broken.nodeCount=0;
    check(!restoreRuntimeOrder(settings,broken,restored).accepted&&restored==preserved,
          "runtime order cannot silently omit enabled stages or disabled parameter slots");
    std::swap(chain.nodes[0],chain.nodes[2]);fromChain(chain,settings);
    const auto interleaved=runtimeOrder(chain);request.nodeOrder=&*interleaved;
    describeStages(request,settings,desc);
    check(desc.fixedExecutionPlan&&desc.fixedExecutionPlan->steps[0].type==EffectType::NrEnhance&&
          desc.preSrColor(0)&&desc.validateFixedExecutionPlan().empty(),
          "NR -> Color -> SR reaches admission intact and consumes the new pre-SR boundary");
    EffectChain empty;empty.mode=ChainMode::Node;settings={};fromChain(empty,settings);
    check(restoreRuntimeOrder(settings,*runtimeOrder(empty),restored).accepted&&restored.nodeCount==0,
          "empty node configuration does not resurrect synthetic list stages");
}

void testNodeTailColorDescription() {
    using namespace veyra;
    using namespace veyra::engine;
    EffectChain chain;chain.mode=ChainMode::Node;chain.nodeCount=4;
    chain.nodes[0].type=EffectType::Color;chain.nodes[0].enabled=true;chain.nodes[0].color.enabled=true;
    chain.nodes[1].type=EffectType::SuperResolution;chain.nodes[1].enabled=true;
    chain.nodes[2].type=EffectType::NrEnhance;chain.nodes[2].enabled=true;
    chain.nodes[3].type=EffectType::Color;chain.nodes[3].enabled=true;chain.nodes[3].color.enabled=true;
    EnhancementSettings settings;fromChain(chain,settings);
    auto order=runtimeOrder(chain);
    StageRequest request;request.width=640;request.height=360;request.sr=true;request.nr=true;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.tailColor(0)&&desc.tailColor(1),
          "node Color -> SR -> NR -> Color admits an independently bound tail grade");
    chain.nodes[0].enabled=false;fromChain(chain,settings);order=runtimeOrder(chain);request.nodeOrder=&*order;
    describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.tailColor(0)&&desc.tailColor(1)&&
          desc.fixedExecutionPlan->steps[2].parameterIndex==1&&desc.fixedExecutionPlan->steps[2].resourceIndex==0,
          "disabled ingress Color retains the tail parameter identity without a GPU slot");
    auto broken=desc;broken.fixedExecutionPlan->steps[2].parameterIndex=engine::kMaxColorInstances;
    check(!broken.validateFixedExecutionPlan().empty(),
          "out-of-range tail Color parameter is rejected before GPU allocation");
    std::swap(chain.nodes[2],chain.nodes[3]);fromChain(chain,settings);order=runtimeOrder(chain);request.nodeOrder=&*order;
    describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.preNrColor(1)&&!desc.tailColor(1)&&!desc.nodeColor(0),
          "SR -> Color -> NR uses a distinct pre-NR grade without flattening to ingress or tail");
    chain.nodes[1].type=EffectType::NrEnhance;fromChain(chain,settings);order=runtimeOrder(chain);
    request.sr=false;request.nodeOrder=&*order;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.nodeColor(1)&&
          desc.interNrColorTarget(1)==1&&!desc.preNrColor(1)&&!desc.tailColor(1),
          "NR -> Color -> NR binds the grade to the next compact NR resource, not ingress or tail");
    chain.nodeCount=5;chain.nodes[4]=chain.nodes[3];chain.nodes[3]=chain.nodes[2];
    fromChain(chain,settings);order=runtimeOrder(chain);request.nodeOrder=&*order;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.interNrColorTarget(1)==1&&desc.interNrColorTarget(2)==1,
          "consecutive grades between NR layers keep distinct parameter slots with one downstream target");
    chain.nodeCount=6;chain.nodes[5].type=EffectType::SuperResolution;chain.nodes[5].enabled=true;
    fromChain(chain,settings);order=runtimeOrder(chain);request.sr=true;request.nodeOrder=&*order;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.nrBeforeSr&&desc.interNrColorTarget(1)==1&&
          desc.fixedExecutionPlan->steps[1].output==pipeline::Extent{640,360},
          "NR -> Color -> Color -> NR -> SR keeps inter-NR grades at source extent");
    std::swap(chain.nodes[4],chain.nodes[5]);fromChain(chain,settings);order=runtimeOrder(chain);
    request.nodeOrder=&*order;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.splitNrAcrossSr()&&desc.preSrColor(1)&&desc.preSrColor(2),
          "NR -> Color -> Color -> SR -> NR uses the split NR boundary, not the inter-NR boundary");
}

void testNodePreSrColorDescription() {
    using namespace veyra;
    using namespace veyra::engine;
    EffectChain chain;chain.mode=ChainMode::Node;chain.nodeCount=6;
    chain.nodes[0].type=EffectType::Color;chain.nodes[0].enabled=false;chain.nodes[0].color.enabled=true;
    chain.nodes[1].type=EffectType::NrEnhance;chain.nodes[1].enabled=true;
    chain.nodes[2].type=EffectType::Color;chain.nodes[2].enabled=true;chain.nodes[2].color.enabled=true;
    chain.nodes[3]=chain.nodes[2];
    chain.nodes[4].type=EffectType::SuperResolution;chain.nodes[4].enabled=true;
    chain.nodes[5]=chain.nodes[2];
    EnhancementSettings settings;fromChain(chain,settings);
    auto order=runtimeOrder(chain);
    StageRequest request;request.width=640;request.height=360;request.sr=true;request.nr=true;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.nrBeforeSr&&desc.preSrColor(1)&&desc.preSrColor(2)&&
          !desc.preSrColor(0)&&!desc.preSrColor(3)&&desc.tailColor(3)&&
          desc.fixedExecutionPlan->steps[1].output==pipeline::Extent{640,360}&&
          desc.fixedExecutionPlan->steps[1].parameterIndex==1&&desc.fixedExecutionPlan->steps[1].resourceIndex==0,
          "NR -> Color -> Color -> SR -> Color preserves source-size pre-SR grades and disabled parameter slots");
    check(!desc.preNrColor(1)&&desc.interNrColorTarget(1)==kMaxNrInstances,
          "pre-SR grade is not mistaken for pre-NR or inter-NR");
    chain.nodeCount=7;chain.nodes[6]=chain.nodes[5];chain.nodes[5]=chain.nodes[4];
    chain.nodes[4]=chain.nodes[3];chain.nodes[3]=chain.nodes[2];
    chain.nodes[2].type=EffectType::Protection;chain.nodes[2].enabled=true;
    check(removeLegacyNodeProtection(chain)==1, "legacy pre-SR protection migrates before execution");
    fromChain(chain,settings);order=runtimeOrder(chain);request.nodeOrder=&*order;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.preSrColor(1)&&desc.preSrColor(2),
          "NR -> Color -> Color -> SR retains its grades after protection migration");
    auto fixed=desc;fixed.runtimeNodeOrder=false;
    check(!fixed.preSrColor(1)&&!fixed.validateFixedExecutionPlan().empty(),
          "pre-SR node admission does not change fixed-list execution");
    request.stillImage=true;describeStages(request,settings,desc);
    check(!desc.validateFixedExecutionPlan().empty(),
          "pre-SR support retains the offline NR-before-SR boundary");
}

void testNodeSplitNrDescription() {
    using namespace veyra;using namespace veyra::engine;
    EffectChain chain;chain.mode=ChainMode::Node;chain.nodeCount=7;
    const EffectType types[]={EffectType::NrEnhance,EffectType::NrEnhance,EffectType::Color,
        EffectType::SuperResolution,EffectType::Color,EffectType::NrEnhance,EffectType::Color};
    for(uint32_t i=0;i<chain.nodeCount;++i){
        chain.nodes[i].type=types[i];chain.nodes[i].enabled=i!=0;
        chain.nodes[i].nr.sizePolicy=pipeline::NrSizePolicy::Native;
        chain.nodes[i].color.enabled=true;
    }
    EnhancementSettings settings;fromChain(chain,settings);settings.srTarget=pipeline::SrTarget::Qhd;
    auto order=runtimeOrder(chain);StageRequest request;
    request.width=640;request.height=360;request.sr=true;request.nr=true;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.splitNrAcrossSr()&&desc.nrBeforeSrLayerCount()==1&&
          desc.nrBeforeSr&&desc.finalNrAfterSr(),
          "split NR has a source-side prefix and a work-side final output");
    check(desc.nrFullExtent(0)==pipeline::Extent{640,360}&&desc.nrFullExtent(1)==pipeline::Extent{2560,1440}&&
          desc.nrLayersExtent==std::vector<pipeline::Extent>{{640,360},{2560,1440}},
          "each native NR allocates the declared input extent on its own side of SR");
    check(desc.preSrColor(0)&&desc.preNrColor(1)&&desc.tailColor(2)&&
          desc.fixedExecutionPlan->steps[0].parameterIndex==1&&desc.fixedExecutionPlan->steps[4].parameterIndex==2,
          "disabled NR preserves parameter identity; boundary grades are neither ingress nor duplicated");
    auto broken=desc;broken.nrLayersExtent[1]={640,360};
    check(!broken.validateFixedExecutionPlan().empty(),
          "a downstream NR cannot reuse the source-side allocation");
    broken=desc;broken.protection.enabled=true;
    check(!broken.validateFixedExecutionPlan().empty(),
          "split protection stays explicitly incomplete until an original-reference stage is supplied");
    broken=desc;broken.noNgx=true;
    check(!broken.validateFixedExecutionPlan().empty(),
          "split graph cannot read unallocated NR intermediates with NGX disabled");
    broken=desc;broken.noFeatures=true;
    check(!broken.validateFixedExecutionPlan().empty(),
          "split graph cannot claim successful execution with all features bypassed");
    // Same-size DLSS folds away; RTX Video SR intentionally also restores
    // native-size video. This contract must name DLSS rather than rely on the
    // fresh-session model default.
    settings.videoSrQuality=0;
    request.width=2560;request.height=1440;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&!desc.splitNrAcrossSr()&&!desc.enableSr&&
          desc.nrLayersExtent.size()==2&&desc.nrFullExtent(0)==desc.nrFullExtent(1),
          "same-size DLSS SR folds away while both NR stages remain at the same declared extent");
    request.stillImage=true;describeStages(request,settings,desc);
    check(!desc.validateFixedExecutionPlan().empty(),
          "split preview does not bypass offline NR-before-SR guard");
}

static void testNodePreSrProtectionDescription(){
    using namespace veyra;using namespace veyra::engine;
    EffectChain chain;chain.mode=ChainMode::Node;chain.nodeCount=7;
    const EffectType types[]={EffectType::NrEnhance,EffectType::NrEnhance,EffectType::Protection,
        EffectType::Color,EffectType::SuperResolution,EffectType::NrEnhance,EffectType::NrEnhance};
    for(uint32_t i=0;i<chain.nodeCount;++i){
        chain.nodes[i].type=types[i];chain.nodes[i].enabled=true;
        chain.nodes[i].nr.sizePolicy=pipeline::NrSizePolicy::Native;
        chain.nodes[i].color.enabled=true;
    }
    chain.nodes[2].protection.enabled=true;
    chain.nodes[2].protection.regions[0]={.1f,.2f,.4f,.6f};
    check(validateChain(chain).accepted, "node Protection is supported at its pre-SR boundary");
    EnhancementSettings settings;fromChain(chain,settings);settings.srTarget=pipeline::SrTarget::Qhd;
    auto order=runtimeOrder(chain);StageRequest request;
    request.width=640;request.height=360;request.sr=true;request.nr=true;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.protectionBeforeSr()&&desc.protection.enabled&&
          desc.nrBeforeSrLayerCount()==2&&desc.preSrColor(0),
          "split chain retains its independent pre-SR protection and Color");
    check(desc.fixedExecutionPlan->steps[3].input==pipeline::Extent{640,360}&&
          desc.nrFullExtent(2)==pipeline::Extent{2560,1440},
          "Color and post-SR NR retain their declared extents");
    auto disabled=chain;disabled.nodes[2].enabled=false;
    check(validateChain(disabled).accepted&&disabled.countOf(EffectType::Protection)==1,
          "disabled protection remains an editable independent node");
}

static void testNodeInterNrProtectionDescription(){
    using namespace veyra;using namespace veyra::engine;
    const auto nr=EffectType::NrEnhance,sr=EffectType::SuperResolution;
    const auto mask=EffectType::Protection,color=EffectType::Color;
    for(const auto& types:std::vector<std::vector<EffectType>>{
            {nr,mask,nr},{sr,nr,mask,color,nr},{nr,mask,color,nr,sr,nr},
            {nr,nr,mask,color,nr,sr,nr}}){
        EffectChain chain;chain.mode=ChainMode::Node;chain.nodeCount=uint32_t(types.size());
        uint32_t maskIndex=0,nrPrefix=0;
        for(uint32_t i=0;i<chain.nodeCount;++i){
            chain.nodes[i].type=types[i];chain.nodes[i].enabled=true;
            chain.nodes[i].nr.sizePolicy=pipeline::NrSizePolicy::Native;
            chain.nodes[i].color.enabled=true;
            if(types[i]==mask)maskIndex=i;
            if(types[i]==nr&&!maskIndex)++nrPrefix;
        }
        chain.nodes[maskIndex].protection.enabled=true;
        chain.nodes[maskIndex].protection.regions[0]={.1f,.2f,.4f,.6f};
        check(validateChain(chain).accepted,"independent inter-NR Protection is retained");
        EnhancementSettings settings;fromChain(chain,settings);settings.srTarget=pipeline::SrTarget::Qhd;
        auto order=runtimeOrder(chain);StageRequest request;
        request.width=640;request.height=360;request.nr=true;
        request.sr=std::find(types.begin(),types.end(),sr)!=types.end();request.nodeOrder=&*order;
        pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
        check(desc.validateFixedExecutionPlan().empty()&&desc.protection.enabled&&
              desc.interNrProtectionTarget()==nrPrefix,
              "inter-NR protection restores the original before the next layer");
        if(std::find(types.begin(),types.end(),color)!=types.end())
            check(desc.interNrColorTarget(0)==nrPrefix,
                  "inter-NR Color still feeds the next NR");
        check(desc.nrFullExtent(nrPrefix)==desc.fixedExecutionPlan->steps[maskIndex].output,
              "downstream consumer retains its extent");
        auto disabled=chain;disabled.nodes[maskIndex].enabled=false;
        check(validateChain(disabled).accepted&&disabled.countOf(mask)==1,
              "disabled inter-NR protection keeps its stored regions");
    }
    EffectChain split;split.mode=ChainMode::Node;split.nodeCount=5;
    const EffectType unsafe[]={nr,sr,nr,mask,nr};
    for(uint32_t i=0;i<split.nodeCount;++i){split.nodes[i].type=unsafe[i];split.nodes[i].enabled=true;}
    EnhancementSettings settings;fromChain(split,settings);auto order=runtimeOrder(split);
    StageRequest request;request.width=640;request.height=360;request.nr=request.sr=true;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,settings,desc);
    check(!desc.validateFixedExecutionPlan().empty()&&settings.protection.enabled,
          "unsupported cross-SR protection is rejected instead of silently deleted");
}

static void testOutputControlNodes(){
    using namespace veyra;using namespace veyra::engine;
    EnhancementSettings s;s.nr=true;s.sr=true;s.multiplier=3;
    s.nrHoldStrength=.63f;s.nrHoldTolerance=.04f;
    s.exclusion.enabled=true;s.exclusion.featherPixels=17;
    s.exclusion.regions[0]={.1f,.2f,.5f,.7f,true};
    auto chain=toChain(s);chain.mode=ChainMode::Node;
    check(validateChain(chain).accepted&&chain.countOf(EffectType::NrStabilizer)==1&&
          chain.countOf(EffectType::Exclusion)==1,"output controls have independent node types");
    EnhancementSettings restored;fromChain(chain,restored);
    check(restored.exclusion==s.exclusion&&restored.nrHoldStrength==s.nrHoldStrength&&
          restored.nrHoldTolerance==s.nrHoldTolerance,"mask and stabilizer retain independent payloads");
    const auto order=runtimeOrder(chain);
    StageRequest request;request.width=640;request.height=360;request.nr=request.sr=request.fg=true;request.fgMultiplier=3;request.nodeOrder=&*order;
    pipeline::EnhanceGraphDesc desc;describeStages(request,restored,desc);
    check(desc.validateFixedExecutionPlan().empty()&&desc.exclusion==s.exclusion,
          "mask and stabilizer compile alongside NR SR and frame generation");
    auto changed=s;changed.exclusion.featherPixels=18;
    check(!requiresGraphRebuild(s,changed),"mask geometry and feather edit live");
    changed.exclusion.enabled=false;
    check(requiresGraphRebuild(s,changed),"mask allocation is rebuilt on enable transitions");
    changed=s;
    changed.exclusion.regions[0].content=ExclusionContent::FrameGeneration;
    check(!requiresGraphRebuild(s,changed),"only-FG mode is a live composition parameter");
    changed.exclusion.regions[0].content=ExclusionContent::Hud;
    check(requiresGraphRebuild(s,changed)&&hudProtectRegions(HudProtectMode::Off,changed.exclusion)[1].ellipse,
          "HUD regions activate independently and rebuild bounded GPU history");
    changed=s;changed.hudProtect=HudProtectMode::Center;
    check(requiresGraphRebuild(s,changed)&&
          !hudProtectRegions(changed.hudProtect,changed.exclusion)[0].empty(),
          "automatic centre selection rebuilds FG history");
    changed.hudProtect=HudProtectMode::Regions;changed.exclusion.enabled=false;
    check(!hudProtectRegions(changed.hudProtect,changed.exclusion)[1].empty(),
          "manual HUD protection can use saved geometry with whole-box exclusion off");
    for(uint32_t i=0;i<chain.nodeCount;++i)
        if(chain.nodes[i].type==EffectType::NrStabilizer||chain.nodes[i].type==EffectType::Exclusion){
            chain.nodes[i].enabled=false;chain.nodes[i].protection={};
        }
    fromChain(chain,restored);EffectChain reopened;
    check(restoreRuntimeOrder(restored,*order,reopened).accepted&&
          reopened.countOf(EffectType::NrStabilizer)==1&&reopened.countOf(EffectType::Exclusion)==1,
          "disabled untouched output controls survive runtime order reconstruction");
    auto invalid=chain;
    invalid.firstOf(EffectType::NrStabilizer)->holdStrength=std::numeric_limits<float>::quiet_NaN();
    check(!validateChain(invalid).accepted,"invalid stabilizer payload is rejected even when disabled");
}

__declspec(noinline) static void testReticleRegionMigration() {
    EnhancementSettings previous;
    previous.multiplier = 2;
    previous.exclusion.enabled = true;
    previous.exclusion.featherPixels = 7;
    previous.exclusion.regions[0] = {.40f,.42f,.51f,.54f,true,ExclusionContent::FrameGeneration};
    auto chain = std::make_unique<EffectChain>(toChain(previous));
    chain->mode = ChainMode::Node;
    NodeGraphLayout layout;
    check(layout.initialize(*chain).accepted, "legacy exclusion graph loads");
    const auto fgId = layout.ids[chain->firstOf(EffectType::FrameGeneration)-chain->nodes.data()];
    check(moveLegacyExclusionToFrameGeneration(*chain, &layout) &&
          !chain->firstOf(EffectType::Exclusion) && layout.indexOf(*chain, fgId) >= 0,
          "removing the legacy node reconnects the existing FG card");
    auto projected = std::make_unique<EffectChain>();
    check(layout.project(*chain, *projected).accepted, "migrated editor still projects");
    EnhancementSettings next;
    next.hudProtect = HudProtectMode::Regions;
    fromChain(*projected, next);
    auto outline = previous.exclusion.regions[0];
    outline.content = ExclusionContent::All;
    const auto regions = hudProtectRegions(next.hudProtect, next.exclusion);
    check(next.multiplier==2&&!next.exclusion.enabled&&next.exclusion.featherPixels==7&&regions[1]==outline,
          "old geometry and feather move into FG without restoring raw pixels");
    auto moved = next;
    moved.exclusion.regions[0].left += .01f;
    check(requiresGraphRebuild(next,moved)&&!next.sameActiveVideoParameters(moved),
          "changing a manual HUD region takes effect during playback");
    next.hudProtect = moved.hudProtect = HudProtectMode::Center;
    check(next.sameActiveVideoParameters(moved), "stored manual geometry does not affect Auto");
}

void testNrCorrectionDescription(){
    EnhancementSettings s;s.nr=true;s.nrMotion=MotionSource::Zero;
    veyra::pipeline::EnhanceGraphDesc d;StageRequest request;request.nr=true;request.width=1280;request.height=720;
    describeStages(request,s,d);
    check(!d.nrTemporal&&!d.enableNvofStandalone,"NR correction off retains zero-motion/no-history topology");
    auto corrected=s;corrected.residual.correction.enabled=true;
    check(requiresGraphRebuild(s,corrected),"NR correction switch rebuilds history topology");
    describeStages(request,corrected,d);
    check(d.nrTemporal&&d.enableNvofStandalone,"NR auto requests real flow even with zero model motion");
    auto noAmount=corrected;noAmount.residual.correction.autoAmount=0;
    check(requiresGraphRebuild(corrected,noAmount),"zero automatic amount releases corrected history");
    describeStages(request,noAmount,d);
    check(!d.nrTemporal&&!d.enableNvofStandalone,"zero automatic amount has no correction history");
    auto halfAmount=corrected;halfAmount.residual.correction.autoAmount=.5f;
    check(!requiresGraphRebuild(corrected,halfAmount),"nonzero automatic amount changes live without new history");
    for(int style:{0,1,2}){
        NrCorrectionSettings automatic;automatic.enabled=true;automatic.autoAmount=.6f;
        const auto a=automatic.constants(false,style);automatic.useAutomaticValues(style);const auto b=automatic.constants(false,style);
        bool same=true;for(unsigned i=0;i<a.size();++i)if(i!=6)same&=a[i]==b[i];
        check(same&&!automatic.automatic,"copy automatic profile into manual preserves effective values");
    }
    auto manual=corrected;manual.residual.correction.automatic=false;manual.residual.correction.stability=.5f;
    check(!requiresGraphRebuild(corrected,manual),"NR manual/auto with history is a live parameter update");
    manual.residual.correction.stability=0;
    check(requiresGraphRebuild(corrected,manual),"NR stability zero releases history via rebuild");
    describeStages(request,manual,d);
    check(!d.nrTemporal&&!d.enableNvofStandalone,"NR manual stability zero needs no history or flow");
    manual.nrTemporal=true;describeStages(request,manual,d);
    check(!d.nrTemporal,"manual correction owns temporal setting while enabled");
    manual.residual.correction.enabled=false;describeStages(request,manual,d);
    check(d.nrTemporal,"switch off restores saved legacy temporal option");
    manual.nrLayerCount=2;manual.nrLayers[0].enabled=true;manual.nrLayers[1].enabled=true;
    manual.nrLayers[1].residual.correction.enabled=true;
    describeStages(request,manual,d);
    check(d.nrLayersTemporal.size()==2&&!d.nrLayersTemporal[0]&&d.nrLayersTemporal[1],
          "controlled history is allocated per active layer");
}
void testPerLayerAntiFlickerSnapshot(){
    using namespace veyra::engine;
    EnhancementSettings flat;flat.nr=true;flat.nrTemporal=true;
    auto texture=flat;texture.nrAntiFlicker=NrAntiFlicker::LowFrequency;
    check(requiresGraphRebuild(flat,texture)&&requiresGraphRebuild(texture,flat),
          "switching an active flat NR tier in either direction rebuilds the temporal pass");
    flat.nrTemporal=texture.nrTemporal=false;
    check(!requiresGraphRebuild(flat,texture),"remembering an inactive tier leaves the live graph alone");
    for(uint32_t count:{1u,2u}){
        EnhancementSettings settings;settings.nr=true;settings.nrLayerCount=count;
        settings.nrTemporal=false;settings.nrAntiFlicker=NrAntiFlicker::Flow;
        for(uint32_t i=0;i<count;++i){settings.nrLayers[i].enabled=true;settings.nrLayers[i].temporal=true;
            settings.nrLayers[i].antiFlicker=i?NrAntiFlicker::Static:NrAntiFlicker::FlowPlus;}
        const auto chain=toChain(settings);auto restored=settings;fromChain(chain,restored);
        check(restored.nrLayer(0).usesTemporal()&&restored.nrLayer(0).antiFlicker==NrAntiFlicker::FlowPlus,
              "single and stacked snapshots retain first layer anti-flicker tier");
        if(count==2)check(restored.nrLayer(1).antiFlicker==NrAntiFlicker::Static,
                         "stacked snapshot retains independent second layer anti-flicker tier");
        veyra::pipeline::EnhanceGraphDesc desc;
        describeNrLayers(restored,desc);
        auto effective=[&](size_t i){return i<desc.nrLayersAntiFlicker.size()?desc.nrLayersAntiFlicker[i]:desc.nrAntiFlicker;};
        check(effective(0)==NrAntiFlicker::FlowPlus&&(count==1||effective(1)==NrAntiFlicker::Static),
              "the GPU description uses each active NR layer's selected tier");
        auto changed=restored;
        changed.nrLayers[count-1].antiFlicker=NrAntiFlicker::LowFrequency;
        if(count==1)changed.nrAntiFlicker=NrAntiFlicker::LowFrequency;
        check(requiresGraphRebuild(restored,changed)&&requiresGraphRebuild(changed,restored),
              "live tier switch rebuilds even when only the second NR pass changes");
        changed.residual.correction.enabled=restored.residual.correction.enabled=true;
        changed.nrLayers[count-1].residual.correction.enabled=restored.nrLayers[count-1].residual.correction.enabled=true;
        check(!requiresGraphRebuild(restored,changed),"a tier hidden by correction does not rebuild the graph");
        if(count==2){
            restored.nrLayers[1].residual.correction.enabled=false;
            restored.nrLayers[0].residual.correction.enabled=true;
            describeNrLayers(restored,desc);
            check(effective(0)==NrAntiFlicker::Flow&&effective(1)==NrAntiFlicker::Static,
                  "correction overrides the tier of its own layer only");
        }
    }
}
__declspec(noinline) void testInactiveEffectEdits(){
    auto off=populated();off.nr=off.sr=off.color.enabled=off.videoHdr.enabled=off.protection.enabled=false;off.multiplier=1;
    off.nrLayerCount=2;off.nrLayers={};off.additionalColorCount=2;
    auto edited=off;
    edited.model.style=2;edited.nrRuntime=NrRuntime::NvidiaOriginal;edited.nrTemporal=false;
    edited.nrPolicy=veyra::pipeline::NrSizePolicy::P480;edited.nrMotion=MotionSource::Zero;
    edited.nrLayers[0].temporal=true;edited.nrLayers[0].runtime=NrRuntime::LmxxfAmd;edited.nrLayers[0].sizePolicy=veyra::pipeline::NrSizePolicy::Native;
    edited.nrLayers[1].residual.correction.enabled=true;
    edited.videoSrQuality=5;edited.srTarget=veyra::pipeline::SrTarget::Qhd;edited.srMotion=MotionSource::Zero;
    edited.frameGenerationBackend=FrameGenerationBackend::Vfg;edited.vfgQuality=2;edited.fgMotion=MotionSource::Zero;edited.fgStrictAdmission=true;
    edited.color.setLutName(L"missing-disabled.cube");edited.color.exposure=.7f;
    edited.additionalColors[0].setLutName(L"missing-second.cube");edited.additionalColors[1].exposure=-.8f;
    edited.videoHdr.peakNits=700;edited.protection.featherPixels=40;edited.nrHoldTolerance=.25f;
    edited.hdrCurve.midGrayNits=400;edited.hdrMetadata.maxCllNits=2000;
    edited.flow=FlowQuality::Performance;edited.opticalFlowBackend=OpticalFlowBackend::GpuDis;edited.amdFlowHalfResolution=true;
    edited.fgMotionRefine=false;
    check(edited.validate().empty()&&off!=edited,"inactive edits remain valid distinct persistent settings");
    check(off.sameActiveVideoParameters(edited)&&edited.sameActiveVideoParameters(off)&&off.sameVideoConfiguration(edited),"all bypassed effect parameters are absent from active GPU identity");
    check(!requiresGraphRebuild(off,edited)&&!requiresGraphRebuild(edited,off),"bypassed topology/LUT/backend edits do not rebuild in either direction");
    auto restored=edited;fromChain(toChain(edited),restored);
    check(restored.model==edited.nrLayers[0].model&&restored.nrLayers==edited.nrLayers&&restored.color==edited.color&&restored.videoHdr==edited.videoHdr,"chain conversion retains disabled values independently of comparison");
    for(unsigned effect=0;effect<7;++effect){
        auto active=edited;
        switch(effect){
        case 0:active.nr=true;active.nrLayers[1].enabled=true;active.nrRuntime=active.nrLayers[1].runtime;break;
        case 1:active.sr=true;break;
        case 2:active.multiplier=2;break;
        case 3:active.color.enabled=true;break;
        case 4:active.videoHdr.enabled=true;break;
        case 5:active.hdrCurve.enabled=true;break;
        case 6:active.multiplier=3;break;  // metadata no longer changes identity
        }
        check(!active.sameVideoConfiguration(edited)&&!active.sameActiveVideoParameters(edited),"enabling an edited effect changes active identity");
    }
    for(auto backend:{FrameGenerationBackend::Dlss,FrameGenerationBackend::XeSS,FrameGenerationBackend::Fsr,FrameGenerationBackend::Anr,FrameGenerationBackend::Vfg}){
        auto active=off;active.multiplier=2;active.frameGenerationBackend=backend;active.fgMotion=MotionSource::OpticalFlow;
        active.fgBorderGuard=false;
        auto next=active;next.flow=FlowQuality::Performance;
        check(active.sameVideoConfiguration(next)==(backend==FrameGenerationBackend::Vfg),"shared flow stays active for every external-flow FG consumer");
        if(backend==FrameGenerationBackend::Vfg){
            auto withBorder=active;withBorder.fgBorderGuard=true;
            auto withBorderNext=withBorder;withBorderNext.flow=FlowQuality::Performance;
            check(!withBorder.sameVideoConfiguration(withBorderNext),"border guard activates shared flow for VFG");
        }
        next=active;next.nrPolicy=veyra::pipeline::NrSizePolicy::Native;next.nrRuntime=NrRuntime::LmxxfAmd;
        check(active.sameVideoConfiguration(next),"active FG does not activate stored NR parameters");
        // 边缘神盾 (fgMotionRefine) shapes every FG motion taken from optical flow (2026-11-13):
        // DLSS/FSR/ANR, and XeSS with the optical-flow source; VFG estimates its own.
        next=active;next.fgMotionRefine=false;
        const bool refines=backend!=FrameGenerationBackend::Vfg;
        check(active.sameVideoConfiguration(next)!=refines&&requiresGraphRebuild(active,next)==refines,"edge aegis rebuilds every optical-flow FG motion, not VFG");
        auto automatic=active;automatic.fgMotion=MotionSource::Automatic;next=automatic;next.fgMotionRefine=false;
        const bool automaticFlow=backend!=FrameGenerationBackend::Vfg&&backend!=FrameGenerationBackend::XeSS;
        check(requiresGraphRebuild(automatic,next)==automaticFlow,"edge aegis follows automatic motion: flow for DLSS/FSR/ANR, none for XeSS");
        auto zero=active;zero.fgMotion=MotionSource::Zero;next=zero;next.fgMotionRefine=false;
        check(!requiresGraphRebuild(zero,next),"edge aegis is inactive with zero FG motion");
    }
    auto stack=populated();stack.nrLayerCount=2;stack.nrLayers[0].enabled=false;stack.nrLayers[1].enabled=true;
    stack.nrLayers[1].runtime=stack.nrRuntime;stack.nrLayers[1].lowLatencyPairing=stack.lowLatency;
    auto next=stack;next.nrLayers[0].runtime=NrRuntime::LmxxfAmd;next.nrLayers[0].sizePolicy=veyra::pipeline::NrSizePolicy::Native;next.nrLayers[0].temporal=true;
    check(stack.sameActiveVideoParameters(next)&&!requiresGraphRebuild(stack,next),"a bypassed first NR layer does not change an active second layer");
    next.nrLayers[1].sizePolicy=veyra::pipeline::NrSizePolicy::P720;
    check(!stack.sameVideoConfiguration(next)&&requiresGraphRebuild(stack,next),"active layer size still rebuilds after bypassed edits");
    auto live=populated();live.sr=false;live.multiplier=1;
    next=live;next.videoSrQuality=5;next.frameGenerationBackend=FrameGenerationBackend::XeSS;next.color.exposure+=.1f;
    check(live.sameVideoConfiguration(next)&&!live.sameActiveVideoParameters(next)&&!requiresGraphRebuild(live,next),"mixed live colour and inactive backend edits need uniform upload without a reset");
    // HDR10 static metadata was removed, so it can no longer pull the display peak
    // into the resolved curve. Normalisation forces it off; only the pixel curve
    // makes the display peak matter now.
    auto metadata=off;metadata.hdrMetadata.enabled=true;metadata.hdrMetadata.maxCllNits=1000;
    const auto active=metadata.activeVideoSettings();
    check(active.hdrMetadata==HdrMetadataSettings{},"metadata is normalised away");
    metadata.hdrCurve.enabled=true;metadata.hdrCurve.displayPeakNits=600;
    HdrCurveSettings curve;HdrMetadataSettings resolved;
    resolveHdrTuning(metadata.hdrCurve,metadata.hdrMetadata,curve,resolved);
    check(curve.displayPeakNits==600,"the pixel curve still carries the display peak");
}
// 2.0.7 runs RTX Video SR at native size to repair compression artifacts. Raw capture has
// none, so a raw source already at the target skips SR as 2.0.6 did (5090 field log 57).
static void testNativeVideoSrPolicy(){
    EnhancementSettings s;s.nr=false;s.sr=true;s.multiplier=1;s.videoSrQuality=4;s.srTarget=veyra::pipeline::SrTarget::Uhd4K;
    StageRequest request;request.sr=true;request.width=3840;request.height=2160;
    veyra::pipeline::EnhanceGraphDesc d;
    describeStages(request,s,d);
    check(!d.enableSr,"1:1 4K compressed source bypasses RTX Video SR by default (#357)");
    request.uncompressedSource=true;describeStages(request,s,d);
    check(!d.enableSr,"raw 4K capture at a 4K target skips SR as in 2.0.6");
    request.width=1920;request.height=1080;describeStages(request,s,d);
    check(d.enableSr,"raw 1080p capture still upscales to the 4K target");
    request.uncompressedSource=false;request.width=3840;request.height=2160;s.videoSrQuality=0;describeStages(request,s,d);
    check(!d.enableSr,"DLSS SR keeps skipping a source already at the target");
}

// E0 (2026-10-18): anti-aliasing / beauty effect types, chains past 16 nodes and
// the same-size insertion slots shared with Color.
__declspec(noinline) void testAntiAliasSettingsChain() {
    using namespace veyra;
    using namespace veyra::engine;
    const EnhancementSettings plain;
    auto chain = std::make_unique<EffectChain>(toChain(plain));
    check(chain->countOf(EffectType::AntiAliasing) == 0 && chain->countOf(EffectType::Beauty) == 0 && !chain->overflow,
          "E0: untouched settings add no anti-aliasing or beauty node");
    check(effectInfo(EffectType::AntiAliasing).hidden != pipeline::EnhanceGraphDesc::antiAliasExecutor &&
          effectInfo(EffectType::Beauty).hidden != pipeline::EnhanceGraphDesc::beautyExecutor,
          "E0: the catalog shows exactly the effects whose executor is built");
    chain->overflow = true;
    check(!validateChain(*chain).accepted, "E0: an overflowing chain is refused instead of losing its last node");

    auto s = std::make_unique<EnhancementSettings>(populated());
    s->antiAlias.enabled = true; s->antiAlias.method = AntiAliasMethod::Fxaa; s->antiAlias.quality = 1;
    s->additionalAntiAliasCount = 1;
    auto& second = s->additionalAntiAlias[0];
    second.enabled = false; second.method = AntiAliasMethod::Mlaa; second.quality = 0;
    second.mlaaThreshold = 0.12f; second.mlaaStrength = 0.6f;
    check(s->validate().empty(), "E0: two anti-aliasing instances validate");
    *chain = toChain(*s);
    uint32_t lastColor = 0, firstAa = chain->nodeCount, sr = chain->nodeCount;
    for (uint32_t i = 0; i < chain->nodeCount; ++i) {
        const auto type = chain->nodes[i].type;
        if (type == EffectType::Color) lastColor = i;
        if (type == EffectType::AntiAliasing && firstAa == chain->nodeCount) firstAa = i;
        if (type == EffectType::SuperResolution) sr = i;
    }
    check(chain->countOf(EffectType::AntiAliasing) == 2 && lastColor < firstAa && firstAa + 2 == sr &&
          chain->nodes[firstAa].enabled && !chain->nodes[firstAa + 1].enabled && validateChain(*chain).accepted,
          "E0: the list chain keeps both instances between the grades and SR");
    auto back = std::make_unique<EnhancementSettings>();
    fromChain(*chain, *back);
    check(back->antiAlias == s->antiAlias && back->additionalAntiAliasCount == 1 && back->additionalAntiAlias[0] == second,
          "E0: anti-aliasing instances round-trip through the chain");

    auto bad = std::make_unique<EnhancementSettings>(*s);
    bad->antiAlias.quality = 3;
    check(!bad->validate().empty(), "E0: an FXAA tier past ultra is rejected");
    *bad = *s; bad->antiAlias.temporal = AntiAliasTemporal::T2x;
    check(!bad->validate().empty(), "E0: temporal accumulation requires SMAA");
    *bad = *s; bad->additionalAntiAliasCount = kMaxAntiAliasInstances;
    check(!bad->validate().empty(), "E0: a third anti-aliasing instance is rejected");
    *bad = *s; bad->additionalAntiAlias[0].mlaaThreshold = 0.5f;
    check(!bad->validate().empty(), "E0: an MLAA threshold out of range is rejected even while switched off");

    EnhancementSettings a; a.antiAlias.enabled = true; a.antiAlias.method = AntiAliasMethod::Mlaa; a.antiAlias.quality = 0;
    auto b = a; b.antiAlias.mlaaThreshold = 0.2f; b.antiAlias.mlaaStrength = 0.5f;
    check(!requiresGraphRebuild(a, b) && a.sameVideoConfiguration(b), "E0: MLAA threshold and strength are live uniforms");
    b = a; b.antiAlias.method = AntiAliasMethod::Smaa; b.antiAlias.quality = 1;
    check(requiresGraphRebuild(a, b) && !a.sameVideoConfiguration(b), "E0: changing the anti-aliasing method rebuilds");
    b = a; b.antiAlias.enabled = false;
    check(requiresGraphRebuild(a, b), "E0: switching anti-aliasing off rebuilds");
    b = a; b.additionalAntiAliasCount = 1;
    check(requiresGraphRebuild(a, b), "E0: adding an anti-aliasing instance rebuilds");
    auto off = a; off.antiAlias.enabled = false; b = off; b.antiAlias.method = AntiAliasMethod::Fxaa;
    check(!requiresGraphRebuild(off, b), "E0: edits of a switched-off instance do not rebuild");

    // List mode: the instance reaches the description. With NR it runs behind the NR
    // group (NR redraws the edges it smoothed in front); without NR at source size.
    auto listSettings = std::make_unique<EnhancementSettings>();
    listSettings->nr = true; listSettings->sr = true; listSettings->antiAlias = a.antiAlias;
    StageRequest request; request.width = 1280; request.height = 720; request.nr = true; request.sr = true;
    auto desc = std::make_unique<pipeline::EnhanceGraphDesc>();
    const auto stepOf = [&](EffectType type) {
        uint32_t found = kMaxChainNodes;
        if (desc->fixedExecutionPlan)
            for (uint32_t i = 0; i < desc->fixedExecutionPlan->stepCount; ++i)
                if (desc->fixedExecutionPlan->steps[i].type == type) found = i;
        return found;
    };
    using Slot = pipeline::EnhanceGraphDesc::PassSlot;
    auto noNr = std::make_unique<EnhancementSettings>(*listSettings); noNr->nr = false;
    StageRequest noNrRequest = request; noNrRequest.nr = false;
    describeStages(noNrRequest, *noNr, *desc);
    uint32_t aaStep = stepOf(EffectType::AntiAliasing);
    check(aaStep < kMaxChainNodes && aaStep < stepOf(EffectType::SuperResolution) &&
          desc->fixedExecutionPlan->steps[aaStep].output == pipeline::Extent{1280, 720} &&
          desc->slotOfStep(aaStep) == Slot::SourcePost && desc->sourcePostActive(),
          "E0: without NR, list anti-aliasing runs at source size right after the input conversion");
    auto nrFirst = std::make_unique<EnhancementSettings>(*listSettings); nrFirst->lowLatency = true;
    describeStages(request, *nrFirst, *desc);
    aaStep = stepOf(EffectType::AntiAliasing);
    check(desc->nrBeforeSr && aaStep < kMaxChainNodes && stepOf(EffectType::NrEnhance) < aaStep &&
          aaStep < stepOf(EffectType::SuperResolution) && desc->fixedExecutionPlan->steps[aaStep].output == pipeline::Extent{1280, 720} &&
          desc->slotOfStep(aaStep) == Slot::PreSr && !desc->sourcePostActive(),
          "E0: NR first, list anti-aliasing follows NR at source size, in front of SR");
    describeStages(request, *listSettings, *desc);
    check(desc->fixedExecutionPlanError.empty() && desc->fixedExecutionPlan && desc->antiAlias[0] == a.antiAlias &&
          desc->antiAlias[1] == AntiAliasSettings{} && desc->antiAliasActive(), "E0: describeStages carries the anti-aliasing instance");
    aaStep = stepOf(EffectType::AntiAliasing);
    check(aaStep < kMaxChainNodes && stepOf(EffectType::SuperResolution) < aaStep && stepOf(EffectType::NrEnhance) < aaStep &&
          desc->fixedExecutionPlan->steps[aaStep].output == desc->fixedExecutionPlan->output &&
          desc->slotOfStep(aaStep) == Slot::Tail && !desc->sourcePostActive(),
          "E0: SR first, list anti-aliasing follows NR at the output size");
    const auto error = desc->validateFixedExecutionPlan();
    check(pipeline::EnhanceGraphDesc::antiAliasExecutor ? error.empty() : error == "anti-aliasing is not available in this build",
          "E0: an enabled instance is refused until its executor is built");
    auto inactive = std::make_unique<EnhancementSettings>(*listSettings); inactive->antiAlias.enabled = false;
    describeStages(request, *inactive, *desc);
    check(desc->validateFixedExecutionPlan().empty() && !desc->antiAliasActive(),
          "E0: a switched-off instance adds no step and no refusal");
}

__declspec(noinline) void testSameSizeSlots() {
    using namespace veyra;
    using namespace veyra::engine;
    using Slot = pipeline::EnhanceGraphDesc::PassSlot;
    const auto describe = [](const std::vector<EffectType>& types, bool sr, pipeline::EnhanceGraphDesc& desc) {
        auto chain = std::make_unique<EffectChain>(); chain->mode = ChainMode::Node;
        for (const auto type : types) {
            auto& node = chain->nodes[chain->nodeCount++]; node.type = type; node.enabled = true;
            if (type == EffectType::Color) node.color.enabled = true;
            if (type == EffectType::AntiAliasing) { node.aa.enabled = true; node.aa.method = AntiAliasMethod::Smaa; node.aa.quality = 1; }
            if (type == EffectType::Beauty) { node.beauty.enabled = true; node.beauty.smooth = true; }
        }
        auto settings = std::make_unique<EnhancementSettings>(); fromChain(*chain, *settings);
        const auto order = runtimeOrder(*chain);
        StageRequest request; request.width = 640; request.height = 360; request.sr = sr; request.nodeOrder = &*order;
        request.nr = std::find(types.begin(), types.end(), EffectType::NrEnhance) != types.end();
        describeStages(request, *settings, desc);
    };
    const auto step = [](const pipeline::EnhanceGraphDesc& desc, EffectType type, uint32_t parameter) {
        return desc.planStepOf(type, parameter);
    };
    const auto refusedOrValid = [](const pipeline::EnhanceGraphDesc& desc) {
        const auto error = desc.validateFixedExecutionPlan();
        return pipeline::EnhanceGraphDesc::antiAliasExecutor ? error.empty() : error == "anti-aliasing is not available in this build";
    };
    auto desc = std::make_unique<pipeline::EnhanceGraphDesc>();
    describe({EffectType::AntiAliasing, EffectType::SuperResolution, EffectType::NrEnhance}, true, *desc);
    check(desc->fixedExecutionPlanError.empty() && desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::SourcePost &&
          refusedOrValid(*desc), "E0 slots: AA -> SR -> NR runs anti-aliasing at source size");
    describe({EffectType::SuperResolution, EffectType::AntiAliasing, EffectType::NrEnhance}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::PreNr && refusedOrValid(*desc),
          "E0 slots: SR -> AA -> NR uses the pre-NR slot");
    describe({EffectType::NrEnhance, EffectType::AntiAliasing, EffectType::SuperResolution}, true, *desc);
    check(desc->nrBeforeSr && desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::PreSr && refusedOrValid(*desc),
          "E0 slots: NR -> AA -> SR uses the pre-SR slot");
    describe({EffectType::SuperResolution, EffectType::NrEnhance, EffectType::AntiAliasing}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::Tail && refusedOrValid(*desc),
          "E0 slots: SR -> NR -> AA uses the tail slot");
    describe({EffectType::NrEnhance, EffectType::AntiAliasing, EffectType::NrEnhance}, false, *desc);
    uint32_t target = kMaxNrInstances;
    check(desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0), &target) == Slot::InterNr && target == 1 && refusedOrValid(*desc),
          "E0 slots: NR -> AA -> NR binds to the next NR resource");
    describe({EffectType::Color, EffectType::AntiAliasing, EffectType::SuperResolution, EffectType::NrEnhance}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::Color, 0)) == Slot::Ingress && !desc->nodeColor(0) &&
          desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::SourcePost,
          "E0 slots: a leading grade stays fused; the following anti-aliasing runs at source size");
    describe({EffectType::AntiAliasing, EffectType::Color, EffectType::SuperResolution, EffectType::NrEnhance}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::Color, 0)) == Slot::SourcePost && desc->sourcePostColor(0) && desc->nodeColor(0),
          "E0 slots: a grade behind anti-aliasing cannot be fused and runs as a source-size pass");
    describe({EffectType::SuperResolution, EffectType::AntiAliasing, EffectType::Color, EffectType::AntiAliasing}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 0)) == Slot::Tail && desc->slotOfStep(step(*desc, EffectType::Color, 0)) == Slot::Tail &&
          desc->slotOfStep(step(*desc, EffectType::AntiAliasing, 1)) == Slot::Tail && desc->antiAlias[1].enabled,
          "E0 slots: mixed same-size passes after SR share the tail slot in order");
    describe({EffectType::SuperResolution, EffectType::NrEnhance, EffectType::Beauty}, true, *desc);
    check(desc->fixedExecutionPlanError.empty() && desc->slotOfStep(step(*desc, EffectType::Beauty, 0)) == Slot::Tail &&
          desc->validateFixedExecutionPlan().empty() && desc->beautyActive(), "beauty: SR -> NR -> beauty runs in the tail slot");
    describe({EffectType::Beauty, EffectType::SuperResolution, EffectType::NrEnhance}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::Beauty, 0)) == Slot::SourcePost && desc->validateFixedExecutionPlan().empty(),
          "beauty: a leading beauty node runs at source size");
    describe({EffectType::SuperResolution, EffectType::Beauty, EffectType::NrEnhance}, true, *desc);
    check(desc->slotOfStep(step(*desc, EffectType::Beauty, 0)) == Slot::PreNr && desc->validateFixedExecutionPlan().empty(),
          "beauty: SR -> beauty -> NR uses the pre-NR slot");
    describe({EffectType::NrEnhance, EffectType::Beauty, EffectType::SuperResolution}, true, *desc);
    check(desc->nrBeforeSr && desc->slotOfStep(step(*desc, EffectType::Beauty, 0)) == Slot::PreSr && desc->validateFixedExecutionPlan().empty(),
          "beauty: NR -> beauty -> SR uses the pre-SR slot");
    // Color-only chains keep their existing slots (also covered byte-for-byte by the slot regression).
    describe({EffectType::NrEnhance, EffectType::Color, EffectType::SuperResolution, EffectType::Color}, true, *desc);
    check(desc->validateFixedExecutionPlan().empty() && desc->preSrColor(0) && desc->tailColor(1) && !desc->sourcePostActive(),
          "E0 slots: Color-only node chains keep the pre-SR and tail grades");
}

__declspec(noinline) void testBeautySettingsChain() {
    using namespace veyra;
    using namespace veyra::engine;
    using Slot = pipeline::EnhanceGraphDesc::PassSlot;
    BeautySettings b;
    check(b.validate().empty() && !b.configured() && !b.effective(), "beauty: defaults validate and do nothing");
    const auto refused = [](auto edit) { BeautySettings v; v.enabled = true; edit(v); return !v.validate().empty(); };
    check(refused([](BeautySettings& v) { v.radius = 13.0f; }) && refused([](BeautySettings& v) { v.satMin = 0.9f; }) &&
          refused([](BeautySettings& v) { v.minConfidence = 0.2f; }) && refused([](BeautySettings& v) { v.regionExpand = 0.5f; }) &&
          refused([](BeautySettings& v) { v.restoreStrength = std::nanf(""); }),
          "beauty: out-of-range values are refused");
    BeautyDetection d;
    check(d.validate().empty() && d.inputLongSide() == 512, "beauty: balanced detection by default");
    d.maxFaces = 0; check(!d.validate().empty(), "beauty: a detector needs at least one face");
    // Sub-functions are independent: strength 0 skips only the smoothing.
    b.enabled = true; b.restore = true; b.smooth = true; b.strength = 0.0f;
    check(b.restoreActive() && !b.smoothActive() && b.effective(), "beauty: smoothing strength 0 keeps the face restore");
    b.strength = 1.0f; b.restoreStrength = 0.0f;
    check(!b.restoreActive() && b.smoothActive(), "beauty: restore strength 0 keeps the smoothing");

    // Two list layers and shared detection survive the chain round trip, after protection.
    auto s = std::make_unique<EnhancementSettings>();
    s->nr = true; s->sr = true; s->protection.enabled = true;
    s->beauty.enabled = true; s->beauty.restore = true; s->beauty.restoreStrength = 0.75f; s->beauty.feather = 0.12f;
    s->additionalBeautyCount = 1;
    auto& second = s->additionalBeauty[0];
    second.enabled = false; second.smooth = true; second.smoothAmount = 0.5f; second.radius = 3.5f; second.scope = BeautyScope::AllSkin;
    s->beautyDetection.quality = 2; s->beautyDetection.maxFaces = 2; s->beautyDetection.stability = 0.8f;
    check(s->validate().empty(), "beauty: two list layers validate");
    auto chain = std::make_unique<EffectChain>(toChain(*s));
    uint32_t protection = chain->nodeCount, first = chain->nodeCount, hdr = chain->nodeCount;
    for (uint32_t i = 0; i < chain->nodeCount; ++i) {
        if (chain->nodes[i].type == EffectType::Protection) protection = i;
        if (chain->nodes[i].type == EffectType::Beauty && first == chain->nodeCount) first = i;
        if (chain->nodes[i].type == EffectType::VideoHdr) hdr = i;
    }
    check(chain->countOf(EffectType::Beauty) == 2 && protection < first && first < hdr && chain->beautyDetection == s->beautyDetection,
          "beauty: the list group follows NR protection and precedes RTX Video HDR");
    auto back = std::make_unique<EnhancementSettings>();
    fromChain(*chain, *back);
    check(back->beauty == s->beauty && back->additionalBeautyCount == 1 && back->additionalBeauty[0] == second &&
          back->beautyDetection == s->beautyDetection, "beauty: fromChain restores both layers and the detection values");

    // Plan: default order puts the group in the tail; NR-first preview right after NR.
    StageRequest request; request.width = 1280; request.height = 720; request.nr = true; request.sr = true;
    auto desc = std::make_unique<pipeline::EnhanceGraphDesc>();
    describeStages(request, *s, *desc);
    const auto beautyStep = desc->planStepOf(EffectType::Beauty, 0);
    check(desc->fixedExecutionPlanError.empty() && desc->slotOfStep(beautyStep) == Slot::Tail && desc->beauty[0] == s->beauty &&
          desc->beautyDetection == s->beautyDetection && desc->validateFixedExecutionPlan().empty(),
          "beauty: list mode runs the group in the tail slot");
    auto nrFirst = std::make_unique<EnhancementSettings>(*s); nrFirst->lowLatency = true;
    for (auto& layer : nrFirst->nrLayers) layer.lowLatencyPairing = true;
    describeStages(request, *nrFirst, *desc);
    check(desc->nrBeforeSr && desc->slotOfStep(desc->planStepOf(EffectType::Beauty, 0)) == Slot::PreSr && desc->validateFixedExecutionPlan().empty(),
          "beauty: NR-first preview runs the group between NR and SR");
    StageRequest still = request; still.stillImage = true; still.sr = false;
    describeStages(still, *s, *desc);
    check(!desc->beautyRequireDetector, "beauty: a picture runs without requiring the detector");
    StageRequest exportJob = request; exportJob.exportJob = true;
    auto masked = std::make_unique<EnhancementSettings>(*s); masked->beauty.showMask = true;
    describeStages(exportJob, *masked, *desc);
    check(desc->beautyRequireDetector && !desc->beauty[0].showMask,
          "beauty: export needs the detector and never writes the mask view");

    // Only the master switch (and the instance count) rebuilds; every value is live.
    auto live = std::make_unique<EnhancementSettings>(*s);
    live->beauty.restoreStrength = 0.3f; live->beauty.smooth = true; live->beauty.radius = 6.0f; live->beautyDetection.quality = 0;
    check(s->sameVideoConfiguration(*live) && !requiresGraphRebuild(*s, *live), "beauty: tuning an enabled node is live");
    auto toggled = std::make_unique<EnhancementSettings>(*s); toggled->beauty.enabled = false;
    check(!s->sameVideoConfiguration(*toggled) && requiresGraphRebuild(*s, *toggled), "beauty: switching a node rebuilds");
    auto counted = std::make_unique<EnhancementSettings>(*s); counted->additionalBeautyCount = 0;
    check(requiresGraphRebuild(*s, *counted), "beauty: removing a layer rebuilds");
    auto disabled = std::make_unique<EnhancementSettings>(*toggled); disabled->beauty.radius = 7.0f;
    check(toggled->sameVideoConfiguration(*disabled), "beauty: editing a disabled node changes nothing");

    // Node mode: two beauty nodes keep their order and parameters.
    auto node = std::make_unique<EffectChain>(); node->mode = ChainMode::Node;
    const auto add = [&](EffectType type) -> ChainNode& { auto& n = node->nodes[node->nodeCount++]; n = ChainNode{}; n.type = type; n.enabled = true; return n; };
    add(EffectType::Beauty).beauty.smooth = true;
    add(EffectType::SuperResolution);
    auto& tail = add(EffectType::Beauty); tail.beauty.restore = true; tail.beauty.minConfidence = 0.8f;
    auto nodeSettings = std::make_unique<EnhancementSettings>(); fromChain(*node, *nodeSettings);
    const auto order = runtimeOrder(*node);
    auto restored = std::make_unique<EffectChain>();
    const auto verdict = restoreRuntimeOrder(*nodeSettings, *order, *restored);
    check(verdict.accepted && restored->nodes[2].beauty.minConfidence == 0.8f && restored->nodes[0].beauty.smooth,
          "beauty: node order restores both instances");
    StageRequest nodeRequest; nodeRequest.width = 640; nodeRequest.height = 360; nodeRequest.sr = true; nodeRequest.nodeOrder = &*order;
    describeStages(nodeRequest, *nodeSettings, *desc);
    check(desc->slotOfStep(desc->planStepOf(EffectType::Beauty, 0)) == Slot::SourcePost &&
          desc->slotOfStep(desc->planStepOf(EffectType::Beauty, 1)) == Slot::Tail && desc->validateFixedExecutionPlan().empty(),
          "beauty: node mode runs one instance at source size and one in the tail");
    // A node just added (beauty arrives switched off) or switched off at its defaults
    // has no settings instance; the node order still restores it, for AA too.
    auto fresh = std::make_unique<EffectChain>(); fresh->mode = ChainMode::Node;
    const auto addFresh = [&](EffectType type, bool enabled) { auto& n = fresh->nodes[fresh->nodeCount++]; n = ChainNode{}; n.type = type; n.enabled = enabled; };
    addFresh(EffectType::AntiAliasing, false); addFresh(EffectType::SuperResolution, true); addFresh(EffectType::Beauty, false);
    auto freshSettings = std::make_unique<EnhancementSettings>(); fromChain(*fresh, *freshSettings);
    check(!freshSettings->beauty.configured() && !freshSettings->antiAlias.configured(), "untouched nodes: no settings instance");
    const auto freshOrder = runtimeOrder(*fresh);
    auto freshRestored = std::make_unique<EffectChain>();
    check(restoreRuntimeOrder(*freshSettings, *freshOrder, *freshRestored).accepted && freshRestored->nodeCount == 3 &&
          freshRestored->nodes[0] == fresh->nodes[0] && freshRestored->nodes[2] == fresh->nodes[2],
          "untouched nodes: a switched-off default AA and beauty node keep their places in the node order");
    auto twice = *freshOrder; twice.types[twice.nodeCount++] = EffectType::AntiAliasing;
    check(!restoreRuntimeOrder(*freshSettings, twice, *freshRestored).accepted,
          "untouched nodes: an order asking for a second untouched instance is still refused");
    addFresh(EffectType::Beauty, false);
    fromChain(*fresh, *freshSettings);
    check(restoreRuntimeOrder(*freshSettings, *runtimeOrder(*fresh), *freshRestored).accepted &&
          freshRestored->countOf(EffectType::Beauty) == 2, "untouched nodes: two beauty nodes carry their own instances");

    for (int i = 0; i < 6; ++i) add(EffectType::Beauty);
    check(!validateChain(*node).accepted, "beauty: more than six beauty nodes are refused");
}

__declspec(noinline) void testWideChains() {
    using namespace veyra::engine;
    auto chain = std::make_unique<EffectChain>(); chain->mode = ChainMode::Node;
    const auto add = [&](EffectType type, uint32_t count) {
        for (uint32_t i = 0; i < count; ++i) {
            auto& node = chain->nodes[chain->nodeCount++]; node = ChainNode{}; node.type = type; node.enabled = true;
            if (type == EffectType::Color) node.color.enabled = true;
        }
    };
    add(EffectType::Color, kMaxColorInstances); add(EffectType::AntiAliasing, kMaxAntiAliasInstances);
    add(EffectType::SuperResolution, 1); add(EffectType::NrEnhance, kMaxNrInstances); add(EffectType::Beauty, kMaxBeautyInstances);
    add(EffectType::VideoHdr, 1); add(EffectType::FrameGeneration, 1);
    check(chain->nodeCount == 21 && validateChain(*chain).accepted, "E0: the widest node chain (21 nodes) validates");
    auto plan = std::make_unique<ChainExecutionPlan>();
    check(compileChainExecutionPlan(*chain, {{640, 360}, EnhancementSettings{}.srTarget, false, false, false}, *plan).accepted &&
          plan->stepCount >= 20 && plan->stepCount <= kMaxChainNodes, "E0: a 21-node chain compiles every step");
    auto extra = std::make_unique<EffectChain>(*chain);
    extra->nodes[extra->nodeCount++].type = EffectType::Beauty;
    check(!validateChain(*extra).accepted, "E0: a seventh beauty node is refused");
    const auto order = runtimeOrder(*chain);
    check(order && order->nodeCount == 21 && order->types[20] == EffectType::FrameGeneration,
          "E0: the runtime order transports every node of a wide chain");
}

// Three-step SR (2026-10-28): shrink, RTX Video SR, fit. Off/Target must stay the
// single-step sizes; the plan, the chain step and the graph description agree.
static void testThreeStepSr(){
    using namespace veyra;using pipeline::Extent;using pipeline::SrPrescale;using pipeline::SrOutput;using pipeline::SrTarget;
    bool same=true;unsigned cases=0;
    const std::array<Extent,7> sources{{{640,360},{1280,720},{1920,1080},{2560,1440},{3840,2160},{3840,1600},{1080,1920}}};
    for(const auto source:sources)for(uint32_t target=0;target<=uint32_t(SrTarget::Uhd7K);++target){
        const auto box=pipeline::srTargetExtent(SrTarget(target));
        const double scale=std::min(double(box.width)/source.width,double(box.height)/source.height);
        const Extent expected=scale>1.0?Extent{std::max(2u,uint32_t(source.width*scale+1e-6)&~1u),std::max(2u,uint32_t(source.height*scale+1e-6)&~1u)}:source;
        const auto stage=pipeline::srStageExtents(source,SrTarget(target));
        const auto plan=pipeline::ResolutionPlan::make(source,true,pipeline::NrSizePolicy::Native,false,0,SrTarget(target));
        same=same&&stage.input==source&&stage.evaluated==expected&&stage.output==expected&&!stage.prescaleIneffective&&!stage.outputIneffective&&
            plan.base==expected&&plan.srInput==source&&plan.srOutput==expected&&plan.srApplied==(expected!=source);
        ++cases;
    }
    check(same&&cases==42,"three-step SR: off/target keeps the single-step sizes for every source and target");
    struct Case{Extent source;SrPrescale prescale;SrTarget target;SrOutput fit;Extent input,evaluated,output;bool prescaleOff,outputOff;const char* label;};
    const Case table[]={
        {{3840,2160},SrPrescale::P1080,SrTarget::Uhd4K,SrOutput::Target,{1920,1080},{3840,2160},{3840,2160},false,false,"three-step SR: blurry 4K -> 1080p -> 4K"},
        {{3840,2160},SrPrescale::P1440,SrTarget::Uhd4K,SrOutput::Target,{2560,1440},{3840,2160},{3840,2160},false,false,"three-step SR: 4K -> 1440p -> 4K"},
        {{2560,1440},SrPrescale::Off,SrTarget::Uhd8K,SrOutput::Uhd4K,{2560,1440},{7680,4320},{3840,2160},false,false,"three-step SR: native 2K -> 8K -> fit 4K"},
        {{2560,1440},SrPrescale::P1080,SrTarget::Uhd4K,SrOutput::Target,{1920,1080},{3840,2160},{3840,2160},false,false,"three-step SR: native 2K -> 1080p -> 4K"},
        {{3840,2160},SrPrescale::P1080,SrTarget::Uhd8K,SrOutput::Uhd4K,{1920,1080},{7680,4320},{3840,2160},false,false,"three-step SR: 4K -> 1080p -> 8K -> fit 4K"},
        {{3840,1600},SrPrescale::P1080,SrTarget::Uhd4K,SrOutput::Target,{1920,800},{3840,1600},{3840,1600},false,false,"three-step SR: 21:9 keeps its aspect"},
        {{3840,2160},pipeline::srPrescaleForPercent(75),SrTarget::Uhd4K,SrOutput::Target,{2880,1620},{3840,2160},{3840,2160},false,false,"three-step SR: manual 75 %"},
        {{2560,1440},SrPrescale::Off,SrTarget::Uhd8K,SrOutput::Source,{2560,1440},{7680,4320},{2560,1440},false,false,"three-step SR: fit back to the exact source size"},
        {{1920,1080},SrPrescale::Off,SrTarget::Uhd4K,SrOutput::Qhd,{1920,1080},{3840,2160},{2560,1440},false,false,"three-step SR: 1080p -> 4K -> fit 2K"},
        {{1920,1080},SrPrescale::P1080,SrTarget::Uhd4K,SrOutput::Target,{1920,1080},{3840,2160},{3840,2160},true,false,"three-step SR: a source already at the prescale size is reported, not shrunk"},
        {{3840,2160},SrPrescale::P1440,SrTarget::Qhd,SrOutput::Target,{3840,2160},{3840,2160},{3840,2160},true,false,"three-step SR: a prescale nothing can enlarge again is not applied"},
        {{3840,2160},pipeline::srPrescaleForPercent(90),SrTarget::Qhd,SrOutput::Target,{3840,2160},{3840,2160},{3840,2160},true,false,"three-step SR: manual 90 % of 4K with a 2K target is not applied"},
        {{3840,2160},SrPrescale::Off,SrTarget::Uhd4K,SrOutput::Qhd,{3840,2160},{3840,2160},{3840,2160},false,true,"three-step SR: the output fit needs an enlarging SR"},
        {{1920,1080},SrPrescale::Off,SrTarget::Uhd4K,SrOutput::Uhd5K,{1920,1080},{3840,2160},{3840,2160},false,true,"three-step SR: an output box larger than the SR result is reported"},
    };
    for(const auto& c:table){
        const auto s=pipeline::srStageExtents(c.source,c.target,c.prescale,c.fit);
        const bool ok=s.input==c.input&&s.evaluated==c.evaluated&&s.output==c.output&&s.prescaleIneffective==c.prescaleOff&&s.outputIneffective==c.outputOff;
        if(!ok)std::printf("  got %ux%u -> %ux%u -> %ux%u flags %d %d\n",s.input.width,s.input.height,s.evaluated.width,s.evaluated.height,
            s.output.width,s.output.height,int(s.prescaleIneffective),int(s.outputIneffective));
        check(ok,c.label);
    }
    {
        const auto plan=pipeline::ResolutionPlan::make({3840,2160},true,pipeline::NrSizePolicy::Realtime,false,0,SrTarget::Uhd4K,false,0,SrPrescale::P1080);
        const auto single=pipeline::ResolutionPlan::make({3840,2160},true,pipeline::NrSizePolicy::Realtime,false,0,SrTarget::Uhd4K);
        check(plan.srApplied&&!single.srApplied&&plan.srInput==Extent{1920,1080}&&plan.srOutput==Extent{3840,2160}&&
              plan.base==single.base&&plan.nr==single.nr&&plan.flow==single.flow&&plan.output==single.output,
              "three-step SR: a 4K prescale changes only what SR reads; NR, flow and output sizes stay");
    }
    // The chain step: present even when the source already has the target size.
    EnhancementSettings s;s.nr=false;s.sr=true;s.videoSrQuality=3;s.srPrescale=SrPrescale::P1080;s.dualSrEnabled=true;
    {
        const auto chain=toChain(s);
        ChainExecutionPlan plan;ChainExecutionRequest request{{3840,2160},SrTarget::Uhd4K,false,false,false,SrPrescale::P1080,SrOutput::Target};
        bool ok=compileChainExecutionPlan(chain,request,plan).accepted&&plan.resourceCounts[size_t(EffectType::SuperResolution)]==1;
        for(uint32_t i=0;i<plan.stepCount;++i)if(plan.steps[i].type==EffectType::SuperResolution)
            ok=ok&&plan.steps[i].input==Extent{3840,2160}&&plan.steps[i].processing==Extent{3840,2160}&&plan.steps[i].output==Extent{3840,2160};
        check(ok,"three-step SR: 4K -> 1080p -> 4K keeps an SR step");
        request.srPrescale=SrPrescale::Off;
        check(compileChainExecutionPlan(chain,request,plan).accepted&&plan.resourceCounts[size_t(EffectType::SuperResolution)]==0,
              "three-step SR: without it a 4K source at a 4K target still has no SR step");
        ChainExecutionRequest fit{{2560,1440},SrTarget::Uhd8K,false,false,false,SrPrescale::Off,SrOutput::Uhd4K};
        ok=compileChainExecutionPlan(chain,fit,plan).accepted&&plan.output==Extent{3840,2160};
        for(uint32_t i=0;i<plan.stepCount;++i)if(plan.steps[i].type==EffectType::SuperResolution)
            ok=ok&&plan.steps[i].processing==Extent{7680,4320}&&plan.steps[i].output==Extent{3840,2160};
        check(ok,"three-step SR: the SR step evaluates 8K and outputs the 4K fit");
        fit.srPrescale=SrPrescale(5);
        check(!compileChainExecutionPlan(chain,fit,plan).accepted,"three-step SR: an invalid prescale fails the plan");
    }
    // The graph description: RTX Video SR on NVIDIA only.
    {
        StageRequest request;request.width=3840;request.height=2160;request.sr=true;request.nvidiaAdapter=true;
        pipeline::EnhanceGraphDesc desc;describeStages(request,s,desc);
        check(desc.enableSr&&desc.srInputWidth==1920&&desc.srInputHeight==1080&&desc.srOutputWidth==3840&&desc.srOutputHeight==2160&&
              desc.workWidth==3840&&desc.workHeight==2160&&desc.validateFixedExecutionPlan().empty(),
              "three-step SR: the graph description carries the shrunk SR input");
        request.uncompressedSource=true;describeStages(request,s,desc);
        check(desc.enableSr&&desc.srInputWidth==1920,"three-step SR: an explicit prescale also runs on raw capture");
        request.uncompressedSource=false;request.exportJob=true;describeStages(request,s,desc);
        check(desc.enableSr&&desc.srInputWidth==1920&&desc.validateFixedExecutionPlan().empty(),"three-step SR: exports use the same sizes");
        request.exportJob=false;request.stillImage=true;describeStages(request,s,desc);
        check(desc.enableSr&&desc.srInputWidth==1920&&desc.validateFixedExecutionPlan().empty(),"three-step SR: still images run it too");
        request.stillImage=false;
        // Since 2026-11-08 a DLSS SR or FSR base runs double SR as well.
        for(const unsigned backend:{0u,kVideoSrFsr}){
            auto other=s;other.videoSrQuality=backend;describeStages(request,other,desc);
            check(desc.enableSr&&desc.dualSr&&desc.srInputWidth==1920&&desc.srOutputWidth==3840&&desc.validateFixedExecutionPlan().empty(),
                  "double SR: DLSS SR and FSR bases run both steps");
        }
        request.nvidiaAdapter=false;describeStages(request,s,desc);
        check(desc.srInputWidth==3840&&desc.srOutputWidth==desc.workWidth,"three-step SR: other adapters keep the single step");
        auto fsrPair=s;fsrPair.videoSrQuality=kVideoSrFsr;fsrPair.dualSrQuality=kVideoSrFsr;describeStages(request,fsrPair,desc);
        check(desc.enableSr&&desc.dualSr&&desc.srInputWidth==1920,"double SR: FSR -> FSR runs on other adapters");
        request.nvidiaAdapter=true;request.width=2560;request.height=1440;
        auto fit=s;fit.srPrescale=SrPrescale::P1080;fit.srTarget=SrTarget::Uhd8K;fit.srOutput=SrOutput::Uhd4K;describeStages(request,fit,desc);
        check(desc.enableSr&&desc.dualSr&&desc.firstSrWidth==7680&&desc.srInputWidth==1920&&desc.srOutputWidth==3840&&desc.srOutputHeight==2160&&desc.workWidth==3840&&
              desc.workHeight==2160&&desc.validateFixedExecutionPlan().empty(),"three-step SR: 2K -> 8K -> 4K works at 4K after SR");
    }
    // Settings: validation, inactive normalization, rebuilds and chain globals.
    {
        auto bad=s;
        for(const uint32_t value:{5u,149u,191u}){bad.srPrescale=SrPrescale(value);check(!bad.validate().empty(),"three-step SR: an invalid prescale is rejected");}
        for(const uint32_t value:{150u,190u}){bad.srPrescale=SrPrescale(value);check(bad.validate().empty(),"three-step SR: manual 50 % and 90 % are valid");}
        bad=s;bad.srOutput=SrOutput(7);check(!bad.validate().empty(),"three-step SR: an invalid output is rejected");
        check(s.activeVideoSettings().srPrescale==SrPrescale::P1080,"three-step SR: RTX Video SR keeps the prescale");
        auto off=s;off.sr=false;auto dlss=s;dlss.videoSrQuality=0;
        check(off.activeVideoSettings().srPrescale==SrPrescale::Off&&dlss.activeVideoSettings().srPrescale==SrPrescale::P1080,
              "three-step SR: SR off normalizes the fields, a DLSS SR base keeps the double SR reduction");
        auto before=s;before.srPrescale=SrPrescale::Off;auto output=s;output.srOutput=SrOutput::Qhd;
        check(requiresGraphRebuild(before,s)&&!requiresGraphRebuild(s,output),"double SR: reduction rebuilds, the kept shrink is inactive under double SR");
        auto single=s;single.dualSrEnabled=false;auto shrunk=single;shrunk.srOutput=SrOutput::Uhd4K;
        check(requiresGraphRebuild(single,shrunk)&&shrunk.activeVideoSettings().srOutput==SrOutput::Uhd4K&&
              output.activeVideoSettings().srOutput==SrOutput::Target,"supersample: the shrink rebuilds a single RTX Video SR pass only");
        auto dlssBefore=before;dlssBefore.videoSrQuality=0;
        check(requiresGraphRebuild(dlssBefore,dlss),"double SR: a DLSS SR base's reduction rebuilds the graph too");
        auto idle=dlssBefore;idle.dualSrEnabled=false;auto idleEdit=idle;idleEdit.srPrescale=SrPrescale::P1080;
        check(!requiresGraphRebuild(idle,idleEdit),"three-step SR: inactive edits do not rebuild the graph");
        EnhancementSettings restored;ChainGlobalSettings::capture(output).apply(restored);
        check(restored.srPrescale==SrPrescale::P1080&&restored.srOutput==SrOutput::Qhd,"three-step SR: chain globals carry both fields");
        auto a=ChainConfiguration::capture(toChain(s),s,-1,-1);auto b=a;b.srOutput=SrOutput::Qhd;
        check(!(a==b),"three-step SR: configuration equality sees the output fit");
    }
}

// Supersampling (2026-10-28): one RTX Video SR pass evaluates at its target and is
// shrunk before every later effect, so NR and FG never run at the larger size.
static void testSupersampleSr(){
    using namespace veyra;using pipeline::Extent;using pipeline::SrOutput;using pipeline::SrTarget;
    EnhancementSettings s;s.sr=true;s.nr=true;s.lowLatency=false;s.nrPolicy=pipeline::NrSizePolicy::Native;
    s.videoSrQuality=4;s.srTarget=SrTarget::Uhd8K;s.srOutput=SrOutput::Uhd4K;s.multiplier=2;
    StageRequest r;r.width=1920;r.height=1080;r.sr=true;r.nr=true;r.fg=true;r.nvidiaAdapter=true;
    pipeline::EnhanceGraphDesc d;auto p=describeStages(r,s,d);
    check(d.enableSr&&!d.dualSr&&d.srInputWidth==1920&&d.srOutputWidth==7680&&d.srOutputHeight==4320&&d.workWidth==3840&&d.workHeight==2160&&
          d.validateFixedExecutionPlan().empty(),"supersample: 1080p evaluates 8K and the chain continues at 4K");
    bool layers=!d.nrLayersExtent.empty();for(const auto e:d.nrLayersExtent)layers=layers&&e==Extent{3840,2160};
    check(d.enableNr&&d.nrWidth==3840&&d.nrHeight==2160&&layers&&p.fg==Extent{3840,2160}&&p.output==Extent{3840,2160},
          "supersample: NR and FG run at the shrunk 4K, never at 8K");
    for(const bool exporting:{true,false}){
        auto q=r;q.exportJob=exporting;q.stillImage=!exporting;q.fg=false;describeStages(q,s,d);
        check(d.srOutputWidth==7680&&d.workWidth==3840&&d.validateFixedExecutionPlan().empty(),
              exporting?"supersample: exports use the same sizes":"supersample: still images use the same sizes");
    }
    {
        auto source=s;source.srOutput=SrOutput::Source;auto q=r;q.width=2560;q.height=1440;p=describeStages(q,source,d);
        check(d.srOutputWidth==7680&&d.workWidth==2560&&d.workHeight==1440,"supersample: 2K -> 8K -> back to the exact source size");
        auto qhd=s;qhd.srTarget=SrTarget::Uhd4K;qhd.srOutput=SrOutput::Qhd;describeStages(r,qhd,d);
        check(d.srOutputWidth==3840&&d.workWidth==2560&&d.workHeight==1440&&d.validateFixedExecutionPlan().empty(),
              "supersample: 1080p -> 4K -> a non-integer 2K shrink");
        auto none=s;none.srTarget=SrTarget::Uhd4K;none.srOutput=SrOutput::Qhd;auto q4k=r;q4k.width=3840;q4k.height=2160;
        p=describeStages(q4k,none,d);
        check(p.srOutputIneffective&&d.workWidth==3840&&d.srOutputWidth==3840,"supersample: no enlargement leaves the shrink unapplied and reported");
    }
    {
        auto dual=s;dual.dualSrEnabled=true;dual.srPrescale=pipeline::SrPrescale::P1080;dual.dualSrTarget=SrTarget::Uhd4K;describeStages(r,dual,d);
        check(d.dualSr&&d.firstSrWidth==7680&&d.srOutputWidth==3840&&d.workWidth==3840,"supersample: double SR keeps its own second target and ignores the shrink");
        for(const unsigned backend:{0u,kVideoSrFsr}){
            auto other=s;other.videoSrQuality=backend;describeStages(r,other,d);
            check(d.workWidth==7680&&d.srOutputWidth==7680&&other.activeVideoSettings().srOutput==SrOutput::Target,
                  "supersample: DLSS SR and FSR keep their single step");
        }
        auto amd=r;amd.nvidiaAdapter=false;describeStages(amd,s,d);
        check(d.srOutputWidth==d.workWidth,"supersample: other adapters keep the single step");
    }
}

// Smart SR on video files: the stated resolution, and the one the detail reaches up to.
static void testSmartSrFile(){
    using namespace veyra;using pipeline::Extent;using pipeline::smartSrFileExtent;using pipeline::smartSrFileClass;
    check(smartSrFileExtent({3840,2160},1080)==Extent{1920,1080}&&smartSrFileExtent({3840,2160},720)==Extent{1280,720}&&smartSrFileExtent({3840,2160},900)==Extent{1600,900},
          "smart SR file: a 16:9 file at the stated height");
    check(smartSrFileClass({3840,1608})==2160&&smartSrFileExtent({3840,1608},1080)==Extent{1920,804}&&smartSrFileExtent({2880,2160},1080)==Extent{1440,1080}&&
          smartSrFileExtent({2160,3840},720)==Extent{720,1280}&&smartSrFileExtent({1920,800},720)==Extent{1280,528},
          "smart SR file: 1080p is what people call it, for a wide film, 4:3 and an upright video too");
    check(smartSrFileClass({1920,720})==1080&&smartSrFileClass({3840,1440})==2160&&smartSrFileClass({1280,480})==720&&smartSrFileClass({1920,1200})==1200&&smartSrFileClass({1920,1088})==1088&&
          smartSrFileClass({2560,1080})==1080&&smartSrFileClass({3440,1440})==1440&&smartSrFileClass({3840,1080})==1080&&smartSrFileClass({4096,2160})==2160&&smartSrFileClass({854,480})==480,
          "smart SR file: a very wide film is still a 1080 or 2160 one, a wide screen goes by its lines");
    {
        // One dispatch per phase: shapes without a size of few phases may not cost hundreds.
        uint32_t most=0;
        for(const Extent s:{Extent{4096,2160},{4096,1716},{3840,1600},{3840,1606},{3840,1608},{3440,1440},{2560,1080},{2048,858},{2048,1080},{1920,800},{1920,804},{1920,816},{1920,1088},{1280,528},{1280,534},{1440,1080},{1080,1920}})
            for(const uint32_t h:pipeline::kSmartSrFileHeights)if(const Extent e=smartSrFileExtent(s,h);e.valid())
                most=std::max(most,pipeline::smartSrPhases(s.width,e.width)+pipeline::smartSrPhases(s.height,e.height));
        std::printf("  smart SR file: at most %u dispatches for the usual shapes\n",most);
        check(most<=100,"smart SR file: usual shapes take less than a hundred dispatches");
    }
    {
        bool inverse=true,close=true;double worst=0,worst8k=0;
        for(const Extent s:{Extent{3840,2160},{4096,2160},{3840,1600},{3840,1604},{3840,1606},{3840,1608},{3840,1634},{3840,1920},{3840,2076},{2880,2160},{2160,3840},{4096,1716},{3996,2160},{7680,4320}})
            for(const uint32_t h:{540u,720u,900u,1080u,1440u}){
                const Extent e=smartSrFileExtent(s,h);const double k=double(h)/smartSrFileClass(s);
                close=close&&!(e.width&1)&&!(e.height&1)&&std::abs(e.width/(s.width*k)-1)<=.0175&&std::abs(e.height/(s.height*k)-1)<=.0175;
                for(const auto& [from,to]:{std::pair{s.width,e.width},std::pair{s.height,e.height}}){
                    const auto axis=pipeline::smartSrInverseAxis(from,to,pipeline::SmartSrScaler::Bilinear,to);
                    inverse=inverse&&axis.q&&axis.taps.size()==axis.q&&axis.q<=to;
                    // Taking a bilinear upscale back gives the line line again, in every phase.
                    std::vector<double> line(to),drawn(from);
                    for(uint32_t i=0;i<to;++i)line[i]=.5+.4*std::sin(i*1.7)*std::cos(i*.31);
                    for(uint32_t j=0;j<from;++j){int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,from,to,i0,w0,i1,w1);drawn[j]=w0*line[size_t(i0)]+w1*line[size_t(i1)];}
                    for(uint32_t i=to/4;i<to*3/4;++i){
                        double v=0;const int base=int(pipeline::smartSrCentre(i,axis.p,axis.q))-pipeline::kSmartSrTapOrigin;
                        for(uint32_t t=0;t<pipeline::kSmartSrTaps;++t)v+=axis.taps[i%axis.q][t]*drawn[size_t(std::clamp(base+int(t),0,int(from)-1))];
                        double& most=s.width>4096?worst8k:worst;most=std::max(most,std::abs(v-line[i]));
                    }
                }
            }
        std::printf("  smart SR file: largest error of the inverse %.4f, from 8K %.4f\n",worst,worst8k);
        check(close,"smart SR file: the size used is within 1.75 % of the stated one, rounding included");
        check(inverse&&worst<.005&&worst8k<.04,  // 28 taps reach less far at 1:8
              "smart SR file: every usual shape and height is taken back by the inverse");
    }
    check(!smartSrFileExtent({3840,2160},2160).valid()&&!smartSrFileExtent({1920,1080},1080).valid()&&!smartSrFileExtent({1920,1080},1440).valid()&&!smartSrFileExtent({3840,2160},0).valid(),
          "smart SR file: only a reduction");
    {
        bool refused=true,taken=true;
        for(const auto& [s,h]:{std::pair{Extent{1920,1088},1080u},{Extent{720,576},540u},{Extent{1024,576},540u},{Extent{2048,858},1080u},{Extent{1920,1200},1080u},{Extent{2560,1600},1440u},{Extent{1280,800},720u}})
            refused=refused&&!pipeline::smartSrFileBelow(s,h)&&!smartSrFileExtent(s,h).valid()&&!smartSrFileExtent(s,h,{3840,2160}).valid();
        for(const auto& [s,h]:{std::pair{Extent{1920,1080},900u},{Extent{720,576},480u},{Extent{1920,1200},900u},{Extent{2560,1440},1080u},{Extent{1920,720},720u}})
            taken=taken&&pipeline::smartSrFileBelow(s,h)&&smartSrFileExtent(s,h).valid()&&smartSrFileExtent(s,h,{3840,2160}).valid();
        check(refused&&taken&&!pipeline::smartSrFileBelow({},360)&&!pipeline::smartSrFileBelow({1920,1080},0),"smart SR file: no height closer than 5/6 of the file's own");
        bool all=pipeline::smartSrFileManual(pipeline::kSmartSrFileHeights.back());
        for(const uint32_t h:pipeline::kSmartSrFileHeights)all=all&&pipeline::smartSrFileManual(h)&&pipeline::validSmartSrFile(h);
        check(all&&!pipeline::smartSrFileManual(pipeline::kSmartSrFileAuto)&&!pipeline::smartSrFileManual(pipeline::kSmartSrFileOff)&&pipeline::validSmartSrFile(pipeline::kSmartSrFileOff),"smart SR file: the heights that can be stated");
    }
    {
        using pipeline::SmartSrScaler;
        const auto scaler=[](double knee,pipeline::SmartSrTarget inUse={},SmartSrScaler s=SmartSrScaler::Lanczos2,bool spatial=true){
            pipeline::SmartSrVerdict v;v.height=v.fit=720;v.knee=knee;v.notch=2;v.spatial=spatial;v.scaler=s;const auto r=pipeline::smartSrFileVerdict(v,inUse);
            return r.height==720&&r.knee==knee&&r.spatial==spatial?r.scaler:SmartSrScaler::Aligned2x;};
        check(scaler(4.1)==SmartSrScaler::Bilinear&&scaler(12)==SmartSrScaler::Lanczos2&&scaler(4.1,{},SmartSrScaler::Bilinear)==SmartSrScaler::Bilinear&&
              scaler(4.1,{},SmartSrScaler::Lanczos2,false)==SmartSrScaler::Lanczos2,
              "smart SR file: a weak fit of the sharp scaler is taken for the bilinear one");
        check(scaler(5,{720,SmartSrScaler::Lanczos2})==SmartSrScaler::Lanczos2&&scaler(7,{720,SmartSrScaler::Bilinear})==SmartSrScaler::Bilinear&&
              scaler(9,{720,SmartSrScaler::Bilinear})==SmartSrScaler::Lanczos2&&scaler(5,{1080,SmartSrScaler::Lanczos2})==SmartSrScaler::Bilinear,
              "smart SR file: the scaler in use does not change back and forth");
    }
    check(pipeline::smartSrFileReaches({1280,720},{3840,2160})&&pipeline::smartSrFileReaches({960,540},{3840,2160})&&!pipeline::smartSrFileReaches({1280,720},{7680,4320}),
          "smart SR file: RTX Video SR enlarges up to 4x");
    check(smartSrFileExtent({1920,1080},360,{1920,1080})==Extent{640,360}&&smartSrFileExtent({1920,1080},360,{2560,1440})==Extent{640,360}&&
          smartSrFileExtent({1920,1080},360,{3840,2160})==Extent{640,360}&&smartSrFileExtent({1920,1080},360,{5120,2880})==Extent{640,360}&&
          smartSrFileExtent({1280,720},240,{3840,2160})==Extent{480,270}&&smartSrFileExtent({1280,720},240,{5120,2880})==Extent{480,270}&&
          smartSrFileExtent({1920,1080},360,{7680,4320})==Extent{640,360}&&!smartSrFileExtent({426,240},200,{7680,4320}).valid()&&
          !smartSrFileExtent({1920,1080},1080,{3840,2160}).valid(),
          "smart SR file: where two passes fall short of the target the lowest height that reaches it is used, none close to the file's own");
    check(!pipeline::smartSrFileTwice({960,540},{3840,2160})&&pipeline::smartSrFileTwice({640,360},{3840,2160})&&pipeline::smartSrFileTwice({960,540},{5120,2880})&&
          !pipeline::smartSrFileTwice({640,360},{1920,1080})&&!pipeline::smartSrFileTwice({},{3840,2160})&&pipeline::smartSrFileFirst({3840,2160})==Extent{1920,1080}&&
          pipeline::smartSrFileFirst({5120,2144})==Extent{1920,804}&&pipeline::smartSrFileFirst({1620,2880})==Extent{810,1440}&&
          pipeline::smartSrFileFirst({7680,4320})==Extent{1920,1080}&&pipeline::smartSrFileFirst({2560,1440})==Extent{1280,720},
          "smart SR file: two passes only where one falls short");
    {
        bool reaches=true;
        for(const Extent s:{Extent{1920,1080},{1920,800},{1920,804},{1440,1080},{1080,1920},{1280,720},{1280,534},{854,480},{720,576},{2560,1440},{3840,1608},{3840,2160}})
            for(const uint32_t to:{1440u,2160u,2880u,3456u,4320u})for(const uint32_t h:{360u,480u,540u,720u,900u}){
                const double k=std::min(to*16.0/9/s.width,double(to)/s.height);const Extent work{uint32_t(s.width*k)&~1u,uint32_t(s.height*k)&~1u},e=smartSrFileExtent(s,h,work);
                reaches=reaches&&(!e.valid()||(pipeline::smartSrFileReaches(e,pipeline::smartSrFileFirst(work))&&pipeline::smartSrFileReaches(pipeline::smartSrFileFirst(work),work)&&e.width<s.width&&e.height<s.height&&!(e.width&1)&&!(e.height&1)));
            }
        check(reaches,"smart SR file: and it does reach it for every usual shape");
    }
    check(pipeline::smartSrFileEstimates({3840,2160})&&pipeline::smartSrFileEstimates({3840,1608})&&pipeline::smartSrFileEstimates({2560,1440})&&pipeline::smartSrFileEstimates({1920,1080})&&
          pipeline::smartSrFileEstimates({1920,800})&&pipeline::smartSrFileEstimates({1280,720})&&pipeline::smartSrFileEstimates({854,480})&&!pipeline::smartSrFileEstimates({426,240}),
          "smart SR file: files of every size are estimated, tiny ones have too little to go by");
    {
        EnhancementSettings s;s.nr=false;s.sr=true;s.multiplier=1;s.videoSrQuality=4;s.srTarget=pipeline::SrTarget::Uhd4K;s.smartSr=true;
        auto stated=s;stated.smartSrFile=1080;auto wrong=s;wrong.smartSrFile=1000;auto off=stated;off.smartSr=false;auto plain=s;plain.smartSr=false;
        check(s.smartSrFile==pipeline::kSmartSrFileAuto&&stated.validate().empty()&&!wrong.validate().empty()&&!requiresGraphRebuild(s,stated)&&s.sameVideoConfiguration(stated)&&
              !(s==stated)&&stated.activeVideoSettings().smartSrFile==1080&&off.activeVideoSettings()==plain.activeVideoSettings(),
              "smart SR file: estimates by default, changes in the running graph and means nothing without smart SR");
        StageRequest r;r.sr=true;r.width=3840;r.height=2160;r.nvidiaAdapter=true;auto d=std::make_unique<pipeline::EnhanceGraphDesc>();
        check(d->smartSrFile==pipeline::kSmartSrFileOff,"smart SR file: a graph nobody described leaves files alone");
        describeStages(r,stated,*d);check(d->smartSr&&d->smartSrNativeCopy&&d->smartSrFile==1080&&!d->liveSource,"smart SR file: the graph gets the stated height");
        r.liveSource=true;describeStages(r,stated,*d);check(d->smartSr&&d->liveSource,"smart SR file: a live source is marked, the graph ignores the height there");
        r.liveSource=false;r.exportJob=true;describeStages(r,stated,*d);check(!d->smartSr,"smart SR file: not in an export");
        r.exportJob=false;r.stillImage=true;describeStages(r,stated,*d);check(!d->smartSr,"smart SR file: not on a picture");
    }
    {
        // Probe lines stay in the picture and move with every probe, below 480 lines (one line in three is
        // read) at the latest with the second; windows never leave the line.
        bool inside=true,moves=true;
        for(const Extent s:{Extent{3840,2160},Extent{4096,2160},Extent{3840,1606},Extent{7680,4320},Extent{1920,1080},Extent{1280,720},Extent{854,480},Extent{640,322}})for(uint32_t shift=0;shift<200;shift+=5){
            for(const uint32_t across:{s.width,s.height})for(uint32_t l=0;l<pipeline::kSmartSrDetailLines;++l){
                const uint32_t at=pipeline::smartSrDetailLine(l,across,shift);inside=inside&&at>=across/20&&at<across-across/20;}
            for(const uint32_t along:{s.width,s.height}){const uint32_t n=pipeline::smartSrDetailWindows(along);
                inside=inside&&pipeline::smartSrDetailStart(n-1,along,shift)+pipeline::kSmartSrDetailSamples<along;}
            const uint32_t first=pipeline::smartSrDetailLine(0,s.height,shift);
            moves=moves&&(first!=pipeline::smartSrDetailLine(0,s.height,shift+5)||(s.height<480&&first!=pipeline::smartSrDetailLine(0,s.height,shift+10)));
        }
        check(inside&&moves&&pipeline::smartSrDetailGroups({3840,2160})==96*(59+33)&&pipeline::smartSrDetailGroups({16384,16384})<65536,"smart SR file: probed lines and windows");
    }
    {
        // A picture of edges: drawn at its own size, and smoothed as one from 720 lines would be; both with the noise a codec leaves.
        using pipeline::SmartSrDetail;constexpr Extent uhd{3840,2160};
        const auto measure=[&](double blur,double noise,bool bars,bool caption){
            const uint32_t rows=pipeline::smartSrDetailWindows(uhd.width),columns=pipeline::smartSrDetailWindows(uhd.height);
            std::vector<float> all;all.reserve(size_t(pipeline::smartSrDetailGroups(uhd))*pipeline::kSmartSrDetailValues);uint32_t seed=1;
            const auto random=[&]{seed=seed*1664525u+1013904223u;return double(seed>>8)/double(1u<<24)-.5;};
            for(const uint32_t per:{rows,columns})for(uint32_t l=0;l<pipeline::kSmartSrDetailLines;++l)for(uint32_t w=0;w<per;++w){
                std::array<float,pipeline::kSmartSrDetailSamples+2*pipeline::kSmartSrDetailMargin> line{};
                const bool bar=bars&&per==columns&&(w<4||w>=per-4),edgeOfBar=bars&&per==columns&&(w==4||w==per-5),sharp=caption&&w%2;
                const double at=40+random()*30,step=.2+.4*(random()+.5),width=sharp||edgeOfBar?.01:blur;
                for(size_t x=0;x<line.size();++x)
                    line[x]=float(bar?0.0:.2+step*(.5+.5*std::erf((double(x)-at)/(width*1.4142)))+noise*random());
                const auto v=pipeline::smartSrDetailWindow(line.data());all.insert(all.end(),v.begin(),v.end());
            }
            return pipeline::smartSrDetailOf(all.data(),uhd);
        };
        const auto real=measure(.3,.02,false,false),low=measure(3.0,.02,false,false),noisy=measure(3.0,.035,false,false),wide=measure(3.0,.02,true,false),title=measure(3.0,.02,false,true);
        const auto judge=[&](const SmartSrDetail& d){return pipeline::smartSrFileJudge(d,uhd);};
        check(real.edges>pipeline::kSmartSrDetailLeast&&real.share[0]>.3&&judge(real).evidence&&!judge(real).height,"smart SR file: a picture with 4K edges stays as it is");
        check(judge(low).evidence&&judge(low).height==720&&judge(noisy).height==720,"smart SR file: smoothed edges have nothing above 720 lines, noise does not count as detail");
        check(judge(wide).height==720,"smart SR file: the hard edges of black bars do not count");
        check(judge(title).evidence&&!judge(title).height,"smart SR file: a caption drawn in 4K leaves the file as it is");
        check(!judge({}).evidence&&!pipeline::smartSrFileJudge(low,{426,240}).evidence&&pipeline::smartSrFileJudge(low,{1920,1080}).height==360&&pipeline::smartSrFileJudge(low,{7680,4320}).height==1440,"smart SR file: flat pictures and tiny files give no answer, every size counts in its own lines");
        auto edge=low;edge.share={.017,.02,.017,.01};
        check(!judge(edge).height&&pipeline::smartSrFileJudge(edge,uhd,720).height==720&&!pipeline::smartSrFileJudge(real,uhd,720).height,"smart SR file: the height in use has wider limits");
    }
    {
        using pipeline::SmartSrFileVotes;using V=pipeline::SmartSrFileVerdict;
        SmartSrFileVotes v;bool early=false;
        for(uint32_t i=0;i+1<pipeline::kSmartSrFileStart;++i)early=early||v.add({true,i%2?720u:1080u});
        check(!early&&!v.height&&v.add({true,720})&&v.height==1080,"smart SR file: starts after equal evidence, at the highest height seen");
        for(int i=0;i<200;++i)v.add({true,720});
        check(v.height==1080,"smart SR file: a softer scene does not lower it");
        for(int i=0;i<200;++i)v.add({});
        check(v.height==1080,"smart SR file: dark, flat and blurred frames change nothing");
        v.add({true,0});for(int i=0;i<3;++i){v.add({true,1080});v.add({true,0});}
        check(v.height==1080,"smart SR file: one frame with finer detail changes nothing");
        check(v.add({true,0})&&!v.height&&v.returns==1,"smart SR file: finer detail twice in a row lets the file through as it is");
        uint32_t needed=0;while(!v.height&&needed<100){v.add({true,1080});++needed;}
        check(v.height==1080&&needed==2*pipeline::kSmartSrFileStart,"smart SR file: and it takes twice the evidence to come back");
        v.add({true,1440});check(v.add({true,1440})&&v.height==1440&&v.returns==1,"smart SR file: goes up to a higher height");
        SmartSrFileVotes n;n.add({true,0});check(!n.settled,"smart SR file: one frame is no answer");
        n.add({true,0});check(n.settled&&!n.height,"smart SR file: a sharp file is settled as it is");
        for(int i=0;i<3;++i){for(uint32_t k=0;k+1<2*pipeline::kSmartSrFileStart;++k)n.add({true,1080});n.add({true,0});n.add({true,0});}
        check(!n.height&&n.returns==1,"smart SR file: a few soft shots in a sharp film are no enlargement");
        for(uint32_t k=0;k<2*pipeline::kSmartSrFileStart;++k)n.add({true,1080});
        check(n.height==1080,"smart SR file: an enlarged film behind a sharp title still gets there");
        V none{};check(!none.evidence&&!none.height,"smart SR file: no evidence by default");
    }
}
// Smart SR (2026-11-22): render extent math, the detection verdict, settings
// normalization and the graph description.
// Smart SR reads the source's own scaled picture: what may run ahead of SR.
__declspec(noinline) static void testSmartSrStages(){
    using namespace veyra;using Slot=pipeline::EnhanceGraphDesc::PassSlot;using pipeline::Extent;
    auto list=std::make_unique<EnhancementSettings>();
    list->nr=false;list->sr=true;list->multiplier=1;list->videoSrQuality=4;list->srTarget=pipeline::SrTarget::Uhd4K;list->smartSr=true;
    list->antiAlias.enabled=true;list->antiAlias.method=AntiAliasMethod::Dlaa;
    StageRequest r;r.sr=true;r.width=3840;r.height=2160;r.nvidiaAdapter=true;r.uncompressedSource=true;
    auto d=std::make_unique<pipeline::EnhanceGraphDesc>();
    const auto slot=[&](EffectType type){return d->slotOfStep(d->planStepOf(type,0));};
    const auto stepOf=[&](EffectType type){return d->planStepOf(type,0);};
    describeStages(r,*list,*d);
    check(d->smartSr&&!d->smartSrBlocked&&d->smartSrNativeCopy&&stepOf(EffectType::SuperResolution)<stepOf(EffectType::AntiAliasing)&&
          slot(EffectType::AntiAliasing)==Slot::Tail&&!d->sourcePostActive()&&!d->nrBeforeSr&&d->validateFixedExecutionPlan().empty(),
          "smart SR: list anti-aliasing runs behind SR, also at the same size");
    r.width=1920;r.height=1080;describeStages(r,*list,*d);
    check(d->smartSr&&slot(EffectType::AntiAliasing)==Slot::Tail&&d->validateFixedExecutionPlan().empty()&&
          d->fixedExecutionPlan->steps[stepOf(EffectType::AntiAliasing)].output==Extent{3840,2160},
          "smart SR: behind an enlarging SR that is the output size");
    r.width=3840;r.height=2160;
    auto other=std::make_unique<EnhancementSettings>(*list);other->smartSr=false;describeStages(r,*other,*d);
    check(!d->smartSr&&!d->smartSrBlocked&&slot(EffectType::AntiAliasing)==Slot::SourcePost&&d->sourcePostActive()&&
          stepOf(EffectType::SuperResolution)==kMaxChainNodes,
          "smart SR off: list anti-aliasing stays at source size and a same-size SR has no step");
    *other=*list;other->videoDenoiseEnabled=true;describeStages(r,*other,*d);
    check(!d->smartSr&&d->smartSrBlocked&&!d->enableSr&&slot(EffectType::AntiAliasing)==Slot::SourcePost&&d->validateFixedExecutionPlan().empty(),
          "smart SR: a denoise ahead of SR blocks it and the order stays the ordinary one");
    *other=*list;other->nr=true;r.nr=true;describeStages(r,*other,*d);
    check(d->smartSr&&!d->smartSrBlocked&&!d->nrBeforeSr&&slot(EffectType::AntiAliasing)==Slot::Tail&&d->validateFixedExecutionPlan().empty(),
          "smart SR: NR behind SR does not block it");
    other->lowLatency=true;describeStages(r,*other,*d);
    check(!d->smartSr&&d->smartSrBlocked&&d->validateFixedExecutionPlan().empty(),"smart SR: NR ahead of SR blocks it");
    r.nr=false;describeStages(r,*other,*d);
    check(d->smartSr&&!d->smartSrBlocked,"smart SR: an NR-first setting without NR does not block it");
    *other=*list;other->smartSr=false;other->videoDenoiseEnabled=true;describeStages(r,*other,*d);
    check(!d->smartSrBlocked,"smart SR off: never blocked");

    const auto node=[&](const std::vector<EffectType>& types,bool enabled=true){
        auto chain=std::make_unique<EffectChain>();chain->mode=ChainMode::Node;
        for(const auto type:types){
            auto& n=chain->nodes[chain->nodeCount++];n.type=type;n.enabled=type==EffectType::SuperResolution||enabled;
            if(type==EffectType::AntiAliasing){n.aa.enabled=n.enabled;n.aa.method=AntiAliasMethod::Smaa;n.aa.quality=1;}
            if(type==EffectType::Beauty){n.beauty.enabled=n.enabled;n.beauty.smooth=true;}
        }
        auto s=std::make_unique<EnhancementSettings>(*list);s->antiAlias={};fromChain(*chain,*s);s->smartSr=true;s->videoSrQuality=4;
        const auto order=runtimeOrder(*chain);StageRequest n=r;n.nodeOrder=&*order;
        n.nr=std::find(types.begin(),types.end(),EffectType::NrEnhance)!=types.end();
        describeStages(n,*s,*d);
    };
    node({EffectType::SuperResolution,EffectType::AntiAliasing});
    check(d->smartSr&&!d->smartSrBlocked&&slot(EffectType::AntiAliasing)==Slot::Tail&&!d->sourcePostActive()&&d->validateFixedExecutionPlan().empty(),
          "smart SR: node anti-aliasing behind a same-size SR runs behind it");
    node({EffectType::AntiAliasing,EffectType::SuperResolution});
    check(!d->smartSr&&d->smartSrBlocked&&slot(EffectType::AntiAliasing)==Slot::SourcePost,"smart SR: node anti-aliasing ahead of SR blocks it");
    node({EffectType::AntiAliasing,EffectType::SuperResolution},false);
    check(d->smartSr&&!d->smartSrBlocked,"smart SR: a bypassed node ahead of SR does not block it");
    node({EffectType::Beauty,EffectType::SuperResolution});
    check(!d->smartSr&&d->smartSrBlocked,"smart SR: a beauty node ahead of SR blocks it");
    node({EffectType::NrEnhance,EffectType::SuperResolution});
    check(!d->smartSr&&d->smartSrBlocked,"smart SR: an NR node ahead of SR blocks it");
    node({EffectType::SuperResolution,EffectType::NrEnhance});
    check(d->smartSr&&!d->smartSrBlocked&&!d->nrBeforeSr&&d->validateFixedExecutionPlan().empty(),"smart SR: an NR node behind SR does not block it");
    node({EffectType::Color,EffectType::SuperResolution});
    check(d->smartSr&&!d->smartSrBlocked&&!d->sourcePostActive(),"smart SR: a colour node ahead of SR is part of the input conversion");
}

static void testSmartSr(){
    using namespace veyra;using pipeline::Extent;using pipeline::SrOutput;using pipeline::SrTarget;
    {
        check(pipeline::smartSrRenderExtent({3840,2160},1080)==Extent{1920,1080}&&pipeline::smartSrRenderExtent({1920,1080},721)==Extent{1280,720}&&
              !pipeline::smartSrRenderExtent({3840,2160},2160).valid()&&!pipeline::smartSrRenderExtent({1920,1080},1440).valid(),
              "smart SR: a render extent keeps the aspect, is even and only reduces");
        const auto x2=pipeline::smartSrInverseAxis(3840,1920),x15=pipeline::smartSrInverseAxis(3840,2560);
        check(x2.p==2&&x2.q==1&&x2.taps.size()==1&&x15.p==3&&x15.q==2&&x15.taps.size()==2&&pipeline::smartSrInverseAxis(1080,1080).taps.empty(),
              "smart SR: one tap row per phase of the scale ratio");
        check(pipeline::smartSrSelfCheck(x2)<1e-3&&pipeline::smartSrSelfCheck(x15)<1e-3,"smart SR: the inverse recovers a 2x and a 1.5x bilinear upscale");
        bool phases=true;double worst=0.0,gain=0.0;
        for(const uint32_t h:pipeline::kSmartSrCandidates){
            const auto e=pipeline::smartSrRenderExtent({3840,2160},h);
            const auto ax=pipeline::smartSrInverseAxis(3840,e.width),ay=pipeline::smartSrInverseAxis(2160,e.height);
            phases=phases&&e.width*9==e.height*16&&ax.q&&ax.q<=pipeline::kSmartSrMaxPhases&&ay.q==ax.q;
            worst=std::max({worst,pipeline::smartSrSelfCheck(ax),pipeline::smartSrSelfCheck(ay)});
            for(const auto* axis:{&ax,&ay})for(const auto& taps:axis->taps){
                double sum=0.0;for(const float t:taps)sum+=t;
                gain=std::max(gain,std::abs(sum-1.0));
            }
        }
        check(gain<1e-6,"smart SR: every tap row sums to one, a flat picture is left as it is");
        check(phases,"smart SR: every 4K candidate is exact 16:9 within the phase limit");
        std::printf("smart SR: largest candidate inverse error %.3e\n",worst);
        check(worst<2e-2,"smart SR: every 4K candidate inverts its bilinear upscale");
        using pipeline::SmartSrScaler;
        const auto wide=pipeline::smartSrInverseAxis(3840,1920,SmartSrScaler::Aligned2x),tall=pipeline::smartSrInverseAxis(2160,1080,SmartSrScaler::Aligned2x);
        check(wide.p==2&&wide.q==1&&wide.taps.size()==1&&wide.lowLength==1920&&wide.scaler==SmartSrScaler::Aligned2x&&tall.taps==wide.taps&&
              pipeline::smartSrInverseAxis(3840,2560,SmartSrScaler::Aligned2x).taps.empty()&&pipeline::smartSrInverseAxis(2161,1080,SmartSrScaler::Aligned2x).taps.empty(),
              "smart SR: the aligned scaler is inverted at exactly 2x only");
        double alignedSum=0.0,alignedNoise=0.0;for(const float t:wide.taps[0]){alignedSum+=t;alignedNoise+=double(t)*t;}
        std::printf("smart SR: aligned inverse error %.3e, noise gain %.3f\n",pipeline::smartSrSelfCheck(wide),std::sqrt(alignedNoise));
        check(pipeline::smartSrSelfCheck(wide)<1e-3&&pipeline::smartSrSelfCheck(tall)<1e-3&&std::abs(alignedSum-1.0)<1e-6&&alignedNoise<1.5,
              "smart SR: the aligned inverse recovers its 2x upscale, keeps a flat picture and hardly amplifies noise");
        double even=0.0,odd=0.0;for(int i=80;i<=120;++i){even+=pipeline::smartSrAlignedWeight(200,i);odd+=pipeline::smartSrAlignedWeight(201,i);}
        check(std::abs(even-1.0)<1e-12&&std::abs(odd-1.0)<1e-12&&pipeline::smartSrAlignedWeight(200,97)==pipeline::smartSrAlignedWeight(200,103)&&
              pipeline::smartSrAlignedWeight(201,100)==pipeline::smartSrAlignedWeight(201,101),"smart SR: both aligned phases are symmetric and sum to one");
        double sharpWorst=0.0,sharpGain=0.0,sharpNoise=0.0;bool sharpPhases=true;
        const auto noiseOf=[](const pipeline::SmartSrAxis& axis){double worst=0.0;for(const auto& taps:axis.taps){double square=0.0;for(const float t:taps)square+=double(t)*t;worst=std::max(worst,std::sqrt(square));}return worst;};
        for(size_t c=0;c<pipeline::kSmartSrCandidates.size();++c){
            const auto e=pipeline::smartSrRenderExtent({3840,2160},pipeline::kSmartSrCandidates[c]);
            for(const auto& axis:{pipeline::smartSrInverseAxis(3840,e.width,SmartSrScaler::Lanczos2),pipeline::smartSrInverseAxis(2160,e.height,SmartSrScaler::Lanczos2)}){
                sharpPhases=sharpPhases&&axis.q&&axis.q<=pipeline::kSmartSrMaxPhases&&axis.taps.size()==axis.q&&axis.scaler==SmartSrScaler::Lanczos2;
                sharpWorst=std::max(sharpWorst,pipeline::smartSrSelfCheck(axis));
                for(const auto& taps:axis.taps){double sum=0.0;for(const float t:taps)sum+=t;sharpGain=std::max(sharpGain,std::abs(sum-1.0));}
                sharpNoise=std::max(sharpNoise,noiseOf(axis)/noiseOf(pipeline::smartSrInverseAxis(axis.highLength,axis.lowLength)));
            }
        }
        std::printf("smart SR: largest Lanczos-2 inverse error %.3e, noise against the bilinear inverse x%.3f at most\n",sharpWorst,sharpNoise);
        check(sharpPhases&&sharpWorst<1e-2&&sharpGain<1e-6&&sharpNoise<1.0,"smart SR: every sharp candidate inverts its Lanczos-2 upscale, keeps a flat picture and amplifies noise less than the bilinear inverse");
        check(pipeline::smartSrProbeOf(1080,SmartSrScaler::Aligned2x)==pipeline::kSmartSrAlignedProbe&&pipeline::smartSrProbeOf(540,SmartSrScaler::Bilinear)==0&&
              pipeline::smartSrProbeOf(540,SmartSrScaler::Lanczos2)==pipeline::kSmartSrSharpProbe&&pipeline::smartSrProbeOf(2016,SmartSrScaler::Lanczos2)==pipeline::kSmartSrProbes-1&&
              pipeline::smartSrProbeOf(1000,SmartSrScaler::Lanczos2)==pipeline::kSmartSrProbes&&pipeline::smartSrProbeOf(1000,SmartSrScaler::Bilinear)==pipeline::kSmartSrProbes,
              "smart SR: every height and scaler has its own probe");
    }
    {
        // The HDR10 proxy's white: the 98th percentile of the brightest channel over 0.9,
        // kept between the HOME-page white and 1000 nits, and stepped half way per probe.
        const auto code=[](double nits){
            const double y=std::pow(nits/10000.0,2610.0/16384);
            return std::pow((3424.0/4096+2413.0/128*y)/(1+2392.0/128*y),2523.0/32);
        };
        const auto picture=[&](std::initializer_list<std::pair<double,uint32_t>> levels){
            std::array<uint32_t,pipeline::kSmartSrWhiteBins> bins{};
            for(const auto& [nits,count]:levels)bins[std::min<size_t>(size_t(code(nits)*bins.size()),bins.size()-1)]+=count;
            return pipeline::smartSrHdrWhiteTarget(bins.data(),bins.size());
        };
        const std::array<uint32_t,pipeline::kSmartSrWhiteBins> none{};
        const float home=picture({{40.0,300},{211.0,1900},{231.0,104}}),bright=picture({{60.0,400},{420.0,1864},{2000.0,40}});
        check(pipeline::smartSrHdrWhiteTarget(none.data(),none.size())==pipeline::kSmartSrHdrWhite&&home==pipeline::kSmartSrHdrWhite&&
              bright>420.0f/0.9f*0.95f&&bright<420.0f/0.9f*1.05f&&picture({{5000.0,2304}})==pipeline::kSmartSrHdrWhiteMax,
              "smart SR: the HDR10 white covers the page and leaves sparse highlights out, between 280 and 1000 nits");
        check(pipeline::smartSrHdrWhiteStep(0.0f,400.0f)==400.0f&&pipeline::smartSrHdrWhiteStep(500.0f,510.0f)==500.0f&&
              std::abs(pipeline::smartSrHdrWhiteStep(280.0f,1000.0f)-529.15f)<0.1f&&pipeline::smartSrHdrWhiteStep(900.0f,280.0f)<900.0f,
              "smart SR: the HDR10 white steps half way and holds within 5 %");
    }
    {
        // The probe of one row (SmartSrProbeReduce / Residual) on almost flat pictures.
        const auto probe=[](const std::vector<float>& row){
            constexpr size_t n=pipeline::kSmartSrCandidates.size();
            std::array<double,n> errors{};
            const uint32_t w=uint32_t(row.size());
            double s1=0.0,s2=0.0;for(const float v:row){s1+=v;s2+=double(v)*v;}
            const double energy=s2-s1*s1/w;
            for(size_t c=0;c<n;++c){
                const auto axis=pipeline::smartSrInverseAxis(w,pipeline::smartSrRenderExtent({3840,2160},pipeline::kSmartSrCandidates[c]).width);
                std::vector<float> low(axis.lowLength);
                for(uint32_t i=0;i<axis.lowLength;++i){
                    const int base=int(pipeline::smartSrCentre(i,axis.p,axis.q))-pipeline::kSmartSrTapOrigin;
                    float v=0.f;for(uint32_t t=0;t<pipeline::kSmartSrTaps;++t)v+=axis.taps[i%axis.q][t]*row[size_t(std::clamp(base+int(t),0,int(w)-1))];
                    low[i]=v;
                }
                double residual=0.0;
                for(uint32_t j=0;j<w;++j){
                    int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,w,axis.lowLength,i0,w0,i1,w1);
                    const double d=row[j]-(w0*low[size_t(i0)]+w1*low[size_t(i1)]);residual+=d*d;
                }
                errors[c]=residual/energy;
            }
            return errors;
        };
        // The aligned 2x probe of the same row.
        const auto probeAligned=[](const std::vector<float>& row){
            const uint32_t w=uint32_t(row.size());
            double s1=0.0,s2=0.0;for(const float v:row){s1+=v;s2+=double(v)*v;}
            const auto axis=pipeline::smartSrInverseAxis(w,w/2,pipeline::SmartSrScaler::Aligned2x);
            std::vector<float> low(axis.lowLength);
            for(uint32_t i=0;i<axis.lowLength;++i){
                const int base=int(pipeline::smartSrCentre(i,axis.p,axis.q))-pipeline::kSmartSrTapOrigin;
                float v=0.f;for(uint32_t t=0;t<pipeline::kSmartSrTaps;++t)v+=axis.taps[0][t]*row[size_t(std::clamp(base+int(t),0,int(w)-1))];
                low[i]=v;
            }
            double residual=0.0;
            for(uint32_t j=0;j<w;++j){
                float back=0.f;
                for(int i=int(j/2)-3;i<=int(j/2)+4;++i)back+=float(pipeline::smartSrAlignedWeight(j,i))*low[size_t(std::clamp(i,0,int(axis.lowLength)-1))];
                residual+=(double(row[j])-back)*(double(row[j])-back);
            }
            return residual/(s2-s1*s1/w);
        };
        // The Lanczos-2 probes of the same row.
        const auto probeSharp=[](const std::vector<float>& row){
            auto errors=pipeline::smartSrNoErrors();
            const uint32_t w=uint32_t(row.size());
            double s1=0.0,s2=0.0;for(const float v:row){s1+=v;s2+=double(v)*v;}
            for(size_t c=0;c<errors.size();++c){
                const auto axis=pipeline::smartSrInverseAxis(w,pipeline::smartSrRenderExtent({3840,2160},pipeline::kSmartSrCandidates[c]).width,pipeline::SmartSrScaler::Lanczos2);
                std::vector<float> low(axis.lowLength);
                for(uint32_t i=0;i<axis.lowLength;++i){
                    const int base=int(pipeline::smartSrCentre(i,axis.p,axis.q))-pipeline::kSmartSrTapOrigin;
                    float v=0.f;for(uint32_t t=0;t<pipeline::kSmartSrTaps;++t)v+=axis.taps[i%axis.q][t]*row[size_t(std::clamp(base+int(t),0,int(w)-1))];
                    low[i]=v;
                }
                double residual=0.0;
                for(uint32_t j=0;j<w;++j){
                    int first;std::array<double,4> k;pipeline::smartSrLanczos(j,w,axis.lowLength,first,k);
                    double back=0.0;for(int i=0;i<4;++i)back+=k[size_t(i)]*low[size_t(std::clamp(first+i,0,int(axis.lowLength)-1))];
                    residual+=(row[j]-back)*(row[j]-back);
                }
                errors[c]=residual/(s2-s1*s1/w);
            }
            return errors;
        };
        bool quiet=true;
        for(const double level:{0.1,0.5,0.9})for(const double steps:{0.0,1023.0,255.0})for(const double swing:{0.04,0.2}){
            std::vector<float> row(3840);
            for(size_t j=0;j<row.size();++j){
                double v=level+swing*(double(j)/double(row.size()-1)-0.5);
                if(steps>0.0)v=std::round(v*steps)/steps;
                row[j]=float(v);
            }
            quiet=quiet&&!pipeline::smartSrDecide(probe(row),probeAligned(row),1080,probeSharp(row)).spatial;
        }
        check(quiet,"smart SR: an almost flat picture is no render height (live 2026-11-24: 1152)");
        std::vector<float> render(1920),row(3840);
        for(size_t i=0;i<render.size();++i)render[i]=float(0.5+0.2*std::sin(double(i)*1.7)+0.2*std::sin(double(i)*0.37)*std::cos(double(i)*2.9));
        for(uint32_t j=0;j<row.size();++j){
            int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,3840,1920,i0,w0,i1,w1);
            row[j]=float(std::round((w0*render[size_t(i0)]+w1*render[size_t(i1)])*255.0)/255.0);
        }
        auto v=pipeline::smartSrDecide(probe(row),probeAligned(row),1080,probeSharp(row));
        check(v.height==1080&&v.spatial&&v.fit==1080&&v.scaler==pipeline::SmartSrScaler::Bilinear,"smart SR: the same probe finds a detailed 8-bit 1080p upscale");
        for(const double steps:{255.0,1023.0}){
            for(uint32_t j=0;j<row.size();++j){
                double y=0.0;
                for(int i=int(j/2)-3;i<=int(j/2)+4;++i)y+=pipeline::smartSrAlignedWeight(j,i)*render[size_t(std::clamp(i,0,1919))];
                row[j]=float(std::round(y*steps)/steps);
            }
            check(!pipeline::smartSrDecide(probe(row)).spatial,"smart SR: bilinear candidates alone do not find an aligned 2x upscale (live 2026-11-26)");
            v=pipeline::smartSrDecide(probe(row),probeAligned(row),1080,probeSharp(row));
            check(v.height==1080&&v.spatial&&v.scaler==pipeline::SmartSrScaler::Aligned2x&&v.knee>10.0&&v.notch>10.0,
                  "smart SR: the aligned probe finds an aligned 2x upscale of 1080p");
        }
        for(size_t j=0;j<row.size();++j)row[j]=float(0.5+0.2*std::sin(double(j)*2.3)+0.2*std::sin(double(j)*0.41)*std::cos(double(j)*1.1));
        check(!pipeline::smartSrDecide(probe(row),probeAligned(row),1080,probeSharp(row)).spatial,"smart SR: native detail is no aligned or sharp upscale");
        // Lanczos-2, with the halos cut off at black as a console does (live 2026-12-20: 720p).
        for(const auto& [height,sharp]:{std::pair{720u,true},std::pair{900u,true},std::pair{1080u,false},std::pair{1260u,true},std::pair{1440u,true},std::pair{1728u,true},
                                       std::pair{720u,false},std::pair{1440u,false}}){
            const uint32_t low=height*16/9;const bool lanczos=sharp||height==1080;std::vector<float> cut(row.size());
            // Irregular detail: a single tone also fits some higher bilinear candidate.
            const auto sample=[&](int i){const uint32_t x=uint32_t(std::clamp(i,0,int(low)-1));const uint32_t mixed=(x*2654435761u)^(x*x*40503u);
                return std::max(0.0,0.3+0.3*std::sin(x*0.031)+0.3*(double((mixed>>16)&1023u)/1023.0-0.5));};
            for(uint32_t j=0;j<cut.size();++j){
                double y=0.0;
                if(lanczos){
                    int first;std::array<double,4> k;pipeline::smartSrLanczos(j,3840,low,first,k);
                    for(int i=0;i<4;++i)y+=k[size_t(i)]*sample(first+i);
                }else{
                    int i0,i1;double w0,w1;pipeline::smartSrBilinear(j,3840,low,i0,w0,i1,w1);y=w0*sample(i0)+w1*sample(i1);
                }
                cut[j]=float(std::round(std::max(y,0.0)*1023.0)/1023.0);
            }
            v=pipeline::smartSrDecide(probe(cut),probeAligned(cut),1080,probeSharp(cut));
            check(v.height==height&&v.spatial&&v.scaler==(sharp?pipeline::SmartSrScaler::Lanczos2:pipeline::SmartSrScaler::Bilinear),
                  ("smart SR: a "+std::string(lanczos?"Lanczos-2":"bilinear")+" upscale of "+std::to_string(height)+" lines is found (knee "+std::to_string(v.knee)+
                   " notch "+std::to_string(v.notch)+", scaler "+std::to_string(unsigned(v.scaler))+")").c_str());
        }
        // SmartSrKnots of the same row, and render heights that are no candidate.
        const auto knotsOf=[](const std::vector<float>& r){
            const size_t w=r.size();std::vector<double> s(w,0.0);std::vector<float> bins(w/2+1);
            for(size_t j=1;j+1<w;++j){const double d=double(r[j-1])-2.0*r[j]+r[j+1];s[j]=d*d;}
            for(size_t b=0;b<bins.size();++b){
                double sum=0.0;for(size_t j=0;j<w;++j)sum+=s[j]*std::cos(double(((2*j+1)*b)%(2*w))*3.14159265358979/double(w));
                bins[b]=float(sum);
            }
            return pipeline::smartSrFindKnots(bins.data(),{3840,2160});
        };
        const auto nativeKnots=knotsOf(row);
        check(nativeKnots.strength<0.3&&!pipeline::smartSrNearest(nativeKnots,probe(row)).height,"smart SR: native detail has no knots");
        struct Low{uint32_t width,height,expected;};
        for(const Low low:{Low{640,360,540},Low{896,504,540},Low{960,540,540},Low{1067,600,576},Low{1216,684,720},Low{1280,720,0},Low{1664,936,900},
                           Low{2133,1200,1152},Low{2631,1480,1512},Low{3022,1700,1728}}){
            const auto sample=[&](int i){const double x=double(std::clamp(i,0,int(low.width)-1));return 0.5+0.2*std::sin(x*1.7)+0.2*std::sin(x*0.37)*std::cos(x*2.9);};
            for(uint32_t j=0;j<row.size();++j){
                const double x=(j+0.5)*low.width/3840.0-0.5,f=std::floor(x);
                row[j]=float(std::round(((1.0-(x-f))*sample(int(f))+(x-f)*sample(int(f)+1))*1023.0)/1023.0);
            }
            const auto errors=probe(row);const auto knots=knotsOf(row);const auto verdict=pipeline::smartSrDecide(errors,probeAligned(row),1080);
            auto loose=errors;for(double& e:loose)e=std::min(e,0.01);  // this row is all fine detail; pictures stay under 2 %
            const auto nearest=pipeline::smartSrNearest(knots,loose);
            const uint32_t vote=pipeline::smartSrVote(verdict,{},{},false,nearest).height;
            check(std::abs(knots.height-low.height)<1.0&&knots.strength>pipeline::smartSrKnotsStart(knots.ratio)&&nearest.height==low.expected&&
                  vote==(low.expected?low.expected:low.height),
                  ("smart SR: a render of "+std::to_string(low.height)+" lines takes the nearest candidate (found "+std::to_string(knots.height)+" at "+
                   std::to_string(knots.strength)+", votes "+std::to_string(vote)+")").c_str());
        }
    }
    {
        constexpr size_t n=pipeline::kSmartSrCandidates.size();
        const auto at=[](uint32_t h){return size_t(std::find(pipeline::kSmartSrCandidates.begin(),pipeline::kSmartSrCandidates.end(),h)-pipeline::kSmartSrCandidates.begin());};
        std::array<double,n> upscaled{};
        for(size_t i=0;i<n;++i)upscaled[i]=i<at(1080)?0.1:1e-4*(1.0+double(i-at(1080)));
        upscaled[at(1152)]=6e-4;
        auto v=pipeline::smartSrDecide(upscaled);
        // A height without a probe just below (4096x2160: 1584) does not hide the one above it.
        auto gap=upscaled;gap[at(1080)-1]=std::numeric_limits<double>::quiet_NaN();
        check(pipeline::smartSrDecide(gap).spatial&&pipeline::smartSrDecide(gap).height==1080,"smart SR: an unmeasured height below the render's does not hide it");
        check(v.height==1080&&v.spatial&&v.knee>100&&v.notch>2,"smart SR: a bilinear 1080p upscale settles at 1080");
        std::array<double,n> native{};
        for(size_t i=0;i<n;++i)native[i]=0.05*std::pow(0.85,double(i));
        v=pipeline::smartSrDecide(native);
        check(!v.height&&!v.spatial,"smart SR: a smooth error curve (native 4K) gives no render height");
        std::array<double,n> fhd{};
        const double nan=std::numeric_limits<double>::quiet_NaN();
        for(size_t i=0;i<n;++i)fhd[i]=pipeline::kSmartSrCandidates[i]>=1080?nan:i<at(720)?0.08:2e-4*(1.0+double(i-at(720)));
        fhd[at(810)]=1.2e-3;
        v=pipeline::smartSrDecide(fhd);
        check(v.height==720&&v.spatial,"smart SR: unmeasured heights of a 1080p source are skipped (720p render)");
        for(size_t i=0;i<n;++i)fhd[i]=pipeline::kSmartSrCandidates[i]>=1080?nan:i<at(1008)?0.08:1e-4;
        v=pipeline::smartSrDecide(fhd);
        check(v.height==1008&&v.notch==1.0&&v.spatial,"smart SR: the top measured height needs no notch past the source");
        {
            // Aligned 2x: only a clear gain over the bilinear fits of its own and of the next height.
            using pipeline::SmartSrScaler;
            auto errors=native;errors[at(1080)]=6e-4;errors[at(1152)]=6.5e-4;
            auto a=pipeline::smartSrDecide(errors,1e-5,1080);
            check(a.height==1080&&a.spatial&&a.scaler==SmartSrScaler::Aligned2x&&a.knee>50&&a.notch>50,"smart SR: a clear aligned fit settles at half the source height");
            a=pipeline::smartSrDecide(errors,5e-4,1080);
            check(!a.spatial&&a.scaler==SmartSrScaler::Bilinear,"smart SR: an aligned fit like the bilinear ones is no aligned upscale");
            a=pipeline::smartSrDecide(errors,6e-4/2.7,1080);
            check(!a.spatial&&!a.height&&a.scaler==SmartSrScaler::Aligned2x&&a.fit==1080,"smart SR: a weak aligned fit only counts where it is in use");
            check(pipeline::smartSrDecide(upscaled,2e-5,1080).scaler==SmartSrScaler::Aligned2x&&
                  pipeline::smartSrDecide(upscaled,8e-4,1080).scaler==SmartSrScaler::Bilinear,"smart SR: the better scaler of the same height wins");
            a=pipeline::smartSrDecide(upscaled,nan,1080);
            check(a.height==1080&&a.scaler==SmartSrScaler::Bilinear,"smart SR: an unmeasured aligned probe changes nothing");
            check(pipeline::smartSrDecide(errors,1e-5,1000).scaler==SmartSrScaler::Bilinear&&pipeline::smartSrDecide(errors,0.5,1080).scaler==SmartSrScaler::Bilinear,
                  "smart SR: the aligned probe needs a measured height and a fit under 2 %");
        }
        {
            // Lanczos-2: the curves of the 720p title screen (live 2026-12-20, rms in ten-bit codes).
            using pipeline::SmartSrScaler;
            const std::array<double,n> codes{6.41,6.09,4.96,2.93,3.40,3.04,2.84,2.39,1.86,1.87,1.56,1.51,1.41,1.10,1.08,.96,.91,.77,.74,.52,.41,.28};
            std::array<double,n> title{};for(size_t i=0;i<n;++i)title[i]=codes[i]*codes[i]/32400.0;
            const std::array<double,n> sharpCodes{5.97,5.50,4.46,1.75,3.03,2.74,2.50,2.09,1.89,1.67,1.43,1.35,1.29,.82,.99,.89,.85,.74,.70,.52,.42,.28};
            std::array<double,n> sharp{};for(size_t i=0;i<n;++i)sharp[i]=sharpCodes[i]*sharpCodes[i]/32400.0;
            check(!pipeline::smartSrDecide(title).spatial,"smart SR: bilinear candidates alone do not find a Lanczos-2 720p upscale (live 2026-12-20)");
            auto s=pipeline::smartSrDecide(title,nan,1080,sharp);
            check(s.height==720&&s.spatial&&s.scaler==SmartSrScaler::Lanczos2&&s.knee>6.0&&s.notch>2.9,"smart SR: the sharp candidates find it");
            auto clear=upscaled;for(double& e:clear)e*=0.1;
            check(pipeline::smartSrDecide(clear,nan,1080,sharp).height==1080&&pipeline::smartSrDecide(title,nan,720,sharp).scaler==SmartSrScaler::Bilinear,
                  "smart SR: a better bilinear fit wins, and exactly 2x stays bilinear");
            auto both=title;both[at(648)]*=2.0;both[at(810)]*=2.0;  // the bilinear curve passes the start rules as well
            check(pipeline::smartSrDecide(both).spatial&&pipeline::smartSrDecide(both,nan,1080,sharp).scaler==SmartSrScaler::Lanczos2,
                  "smart SR: where both curves show the same height the better fit names the scaler");
            auto worse=sharp;for(double& e:worse)e*=4.0;
            check(pipeline::smartSrDecide(title,nan,1080,worse).scaler==SmartSrScaler::Bilinear,"smart SR: a sharp fit worse than the bilinear one of its height is none");
            auto weak=sharp;weak[at(720)]*=2.2;weak[at(810)]*=0.9;
            s=pipeline::smartSrDecide(title,nan,1080,weak);
            check(!s.spatial&&s.fit==720&&s.scaler==SmartSrScaler::Lanczos2&&!pipeline::smartSrVote(s,{}).height&&
                  pipeline::smartSrVote(s,{720,SmartSrScaler::Lanczos2})==pipeline::SmartSrTarget{720,SmartSrScaler::Lanczos2},
                  "smart SR: a weak sharp fit only holds the sharp scaler in use");
            // A soft 1728-line picture enlarged with Lanczos-2 (simulated): the aligned 2x filter gains x3 there as well.
            const std::array<double,n> softBilinear{3.19e-3,2.56e-3,1.51e-3,1.2e-3,5.0e-4,3.19e-4,3.01e-4,1.75e-4,5.38e-5,9.5e-5,5.93e-5,3.44e-5,4.01e-5,2.8e-5,2.46e-5,1.22e-5,1.1e-5,2.28e-6,4.23e-6,2.92e-6,3.37e-6,1.14e-6};
            const std::array<double,n> softSharp{2.66e-3,1.96e-3,1.04e-3,5.55e-4,2.63e-4,1.57e-4,1.35e-4,6.98e-5,5.31e-5,3.68e-5,2.64e-5,2.06e-5,1.9e-5,1.15e-5,7.88e-6,7.92e-6,6.94e-6,2.04e-6,4.09e-6,3.0e-6,3.26e-6,1.16e-6};
            s=pipeline::smartSrDecide(softBilinear,1.78e-5,1080,softSharp);
            check(pipeline::smartSrDecide(softBilinear,1.78e-5,1080).scaler==SmartSrScaler::Aligned2x&&s.spatial&&s.height==1728&&s.scaler==SmartSrScaler::Lanczos2,
                  "smart SR: a sharp fit above 1080 that is better than the aligned one wins");
        }
        std::array<double,n> flat{};flat.fill(1.0);
        check(!pipeline::smartSrDecide(flat).height,"smart SR: no fit under 2 % gives no render height");
        std::array<double,n> smooth{};
        for(size_t i=0;i<n;++i)smooth[i]=i<at(1152)?1e-4:1e-7*(1.0+0.1*double(i-at(1152)));
        v=pipeline::smartSrDecide(smooth);
        check(v.fit==1152&&v.knee>900&&v.notch<1.2&&!v.spatial,"smart SR: a large knee alone (everything above fits alike) is no upscale");
    }
    {
        using pipeline::SmartSrVerdict;using pipeline::SmartSrTarget;using pipeline::SmartSrScaler;
        const auto smartSrVote=[](const SmartSrVerdict& v,uint32_t current){return pipeline::smartSrVote(v,{current}).height;};
        const auto smartSrVotesNeeded=[](uint32_t vote,uint32_t current){return pipeline::smartSrVotesNeeded({vote},{current});};
        const SmartSrVerdict spatial1080{1080,1000.0,6.0,true,1080},dark1440{0,2.9,1.8,false,1440},native{0,1.6,1.0,false,2016};
        const SmartSrVerdict weak1440{1440,3.1,1.9,false,1440},reconstructed1080{1080,8.0,1.2,false,1080};
        check(smartSrVote(spatial1080,0)==1080&&smartSrVote(dark1440,0)==0&&smartSrVote(weak1440,0)==0,
              "smart SR: without a height in use only a spatial upscale votes for one");
        check(smartSrVote(dark1440,1440)==1440&&smartSrVote(weak1440,1440)==1440,"smart SR: a weak fit at the height in use counts for it");
        check(smartSrVote(dark1440,1152)==0&&smartSrVote(weak1440,1152)==0,"smart SR: a weak fit elsewhere does not hold a wrong height");
        check(smartSrVote(native,1440)==0,"smart SR: a smooth (native) picture turns it off");
        const SmartSrVerdict menu720{0,2.4,1.2,false,720},blurred720{0,1.9,1.0,false,720};
        check(pipeline::smartSrVote(menu720,{},{720})==SmartSrTarget{720}&&pipeline::smartSrVote(menu720,{720},{720})==SmartSrTarget{720}&&
              !pipeline::smartSrVote(menu720,{},{}).height&&!pipeline::smartSrVote(menu720,{},{1080}).height&&
              !pipeline::smartSrVote(blurred720,{},{720}).height&&!pipeline::smartSrVote(native,{},{720}).height&&
              pipeline::smartSrVote(spatial1080,{},{720})==SmartSrTarget{1080},
              "smart SR: a weak fit at the height last settled on brings it back; nothing else does");
        check(pipeline::smartSrVote(native,{720},{720},true)==SmartSrTarget{720}&&!pipeline::smartSrVote(native,{},{720},true).height&&
              pipeline::smartSrVote(spatial1080,{720},{720},true)==SmartSrTarget{1080},
              "smart SR: a picture with nothing above the height in use holds it, and only holds");
        std::vector<float> rows(pipeline::kSmartSrProbeRows*4,0.0f);
        const auto energy=[](double codes){return float(codes*codes/(1023.0*1023.0)*3840.0);};
        for(size_t r=0;r<pipeline::kSmartSrProbeRows;++r)rows[r*4]=energy(0.8);
        const bool menu=pipeline::smartSrQuiet(rows.data(),3840);
        rows[50*4]=energy(4.9);
        check(menu&&!pipeline::smartSrQuiet(rows.data(),3840),"smart SR: one row of native detail is enough to count against the height in use");
        {
            using pipeline::smartSrNearest;
            const auto off=[](uint32_t h){return SmartSrTarget{h,SmartSrScaler::Bilinear,true};};
            std::array<double,pipeline::kSmartSrCandidates.size()> fits{};fits.fill(0.005);
            auto unfit=fits;unfit.fill(0.05);
            check(smartSrNearest({612.0,0.8},fits)==off(648)&&smartSrNearest({612.0,0.8},fits,0,{576})==off(576)&&
                  smartSrNearest({640.0,0.8},fits,0,{576})==off(648),"smart SR: between two candidates the one in use stays, otherwise the higher one");
            check(!smartSrNearest({600.0,0.4},fits).height&&smartSrNearest({600.0,0.4},fits,0,{576})==off(576)&&
                  !smartSrNearest({600.0,0.2},fits,0,{576}).height&&!smartSrNearest({600.0,0.4},fits,0,{720}).height,"smart SR: weak knots only keep the height in use");
            check(!smartSrNearest({600.0,0.8},unfit).height&&!smartSrNearest({810.0,0.8},fits).height&&smartSrNearest({540.0,0.8},fits)==SmartSrTarget{540}&&
                  smartSrNearest({600.0,0.8},fits,1080)==off(1080),"smart SR: the nearest candidate has to fit, and RTX Video SR has to reach the output");
            check(!smartSrNearest({1700.0,0.15,0.787},fits).height&&smartSrNearest({1700.0,0.3,0.787},fits)==off(1728)&&
                  !smartSrNearest({600.0,0.3,0.278},fits).height,"smart SR: the knots of a higher render are weaker, native pictures stay below them");
            {
                // Dynamic resolution. Each probe adds a vote; none is native or unclear.
                const auto play=[](std::initializer_list<uint32_t> heights,uint32_t inUse){
                    pipeline::SmartSrMovingVotes votes;
                    for(const uint32_t h:heights)votes.add({h},{inUse});
                    return votes.height().height;
                };
                check(!play({720,720,720,720},720)&&!play({720,720,720,1080,1080},720)&&!play({720,720,1080,720,720,720},720),
                      "smart SR: a new scene or one wrong vote is no moving render height");
                check(play({900,1008,1152,1080},0)==1152&&play({1152,900,1008,900,900},1152)==1008&&play({900,900,1008,1008,1152,1152,1260},900)==1260,
                      "smart SR: a moving render height takes the highest of the last three votes");
                pipeline::SmartSrMovingVotes mixed,console;
                for(const uint32_t h:{900u,1080u,1008u,1080u,1152u})mixed.add({h,h==1080?pipeline::SmartSrScaler::Aligned2x:pipeline::SmartSrScaler::Bilinear},{});
                for(const uint32_t h:{1080u,720u,1080u,1008u,1080u})console.add({h,h==1080?pipeline::SmartSrScaler::Aligned2x:pipeline::SmartSrScaler::Bilinear},{});
                check(mixed.height().height==1152&&mixed.height().scaler==pipeline::SmartSrScaler::Bilinear&&!console.height().height,
                      "smart SR: an aligned vote counts as its height, mostly aligned ones do not move");
                check(!play({900,0,1008,0,1152,0,1080},0)&&play({900,1008,0,1152,1080},900)==1152,
                      "smart SR: scattered votes start nothing, unclear frames do not end a moving one");
            }
            const SmartSrVerdict triple{1620,48.0,25.0,true,1620};
            check(pipeline::smartSrVote(triple,{},{},false,{540})==SmartSrTarget{540}&&pipeline::smartSrVote(triple,{},{}).height==1620&&
                  pipeline::smartSrVote(spatial1080,{},{},false,{900})==SmartSrTarget{1080}&&pipeline::smartSrVote(native,{},{},false,{576})==SmartSrTarget{576},
                  "smart SR: the knots settle a render height against its own multiple only");
            // 720 lines for an 8K output: RTX Video SR starts at 1080 there.
            const SmartSrVerdict spatial720{720,770.0,20.0,true,720};
            check(pipeline::smartSrVote(spatial720,{},{},false,off(1080),1080)==off(1080)&&pipeline::smartSrVote(spatial720,{},{},false,off(1080),540)==SmartSrTarget{720}&&
                  pipeline::smartSrVote(spatial720,off(1080),{},false,off(1080),1080)==off(1080),"smart SR: a height too low for the output gives way to the nearest one that is not");
        }
        check(smartSrVote(reconstructed1080,1440)==0&&smartSrVote(spatial1080,1440)==1080,
              "smart SR: a fit at another height counts against the height in use");
        check(smartSrVotesNeeded(1080,0)==pipeline::kSmartSrProbeStreak&&smartSrVotesNeeded(1080,1440)==pipeline::kSmartSrProbeStreak&&
              smartSrVotesNeeded(0,0)==pipeline::kSmartSrProbeStreak&&smartSrVotesNeeded(0,1440)==pipeline::kSmartSrOffStreak&&
              pipeline::kSmartSrOffStreak>pipeline::kSmartSrProbeStreak,
              "smart SR: dropping a height for none takes more votes than finding one");
        const SmartSrTarget bilinear{1080},aligned{1080,SmartSrScaler::Aligned2x};
        const SmartSrVerdict clear{1080,60.0,60.0,true,1080,SmartSrScaler::Aligned2x},weak{0,2.7,2.6,false,1080,SmartSrScaler::Aligned2x};
        check(pipeline::smartSrVote(clear,{})==aligned&&pipeline::smartSrVote(clear,bilinear)==aligned&&pipeline::smartSrVote(clear,aligned)==aligned&&
              pipeline::smartSrVote(spatial1080,aligned)==bilinear,"smart SR: a vote names the height and its scaler");
        check(pipeline::smartSrVote(weak,aligned)==aligned&&!pipeline::smartSrVote(weak,bilinear).height&&!pipeline::smartSrVote(weak,{}).height,
              "smart SR: a weak aligned fit holds the aligned scaler only");
        check(pipeline::smartSrVotesNeeded(aligned,bilinear)==pipeline::kSmartSrProbeStreak,"smart SR: the scaler changes like a height does");
    }
    {
        // Probe after probe, as EnhanceGraph::collectSmartSrProbe does it.
        using pipeline::SmartSrTarget;using pipeline::SmartSrVerdict;using pipeline::SmartSrScaler;
        struct Play {
            SmartSrTarget current{},known{};pipeline::SmartSrVotes votes{};uint32_t limit=0,changes=0;
            void probe(const SmartSrVerdict& v,SmartSrTarget nearest={},uint32_t times=1){
                for(uint32_t i=0;i<times;++i){
                    const auto action=votes.add(pipeline::smartSrVote(v,current,known,false,nearest),current);
                    if(!action.act)continue;
                    const auto next=pipeline::smartSrWithin(action.target,limit);
                    changes+=next!=current;current=next;if(current.height)known=current;
                }
            }
        };
        const auto at=[](uint32_t h,SmartSrScaler scaler=SmartSrScaler::Bilinear){return SmartSrVerdict{h,40.0,20.0,true,h,scaler};};
        const SmartSrVerdict native{0,1.6,1.0,false,2016},dark{0,2.4,1.2,false,1080};
        const SmartSrTarget near1080{1080,SmartSrScaler::Bilinear,true},exact1080{1080},sharp1440{1440,SmartSrScaler::Lanczos2};
        Play settles;for(int i=0;i<4;++i){settles.probe(at(1080));settles.probe(at(1440,SmartSrScaler::Lanczos2));}
        const bool followed=settles.current==SmartSrTarget{1440,SmartSrScaler::Bilinear,true};
        settles.probe(at(1440,SmartSrScaler::Lanczos2),{},12);
        check(followed&&settles.current==sharp1440,"smart SR: a height that stops moving gets its own scaler, without the limit against ringing");
        Play exact;exact.probe(native,near1080,3);const bool limited=exact.current==near1080;exact.probe(at(1080),{},3);
        check(limited&&exact.current==exact1080,"smart SR: a render that reaches the candidate's height exactly loses the limit");
        exact.probe(dark,{},9);const bool held=exact.current==exact1080;exact.probe(native,near1080,3);exact.probe(dark,{},9);
        check(held&&exact.current==near1080,"smart SR: an unclear picture keeps the limit as it is");
        Play around;for(int i=0;i<20;++i){around.probe(at(1080));around.probe(native,near1080);}
        check(around.current==near1080&&around.changes==1,"smart SR: heights around a candidate are found, and do not switch the limit back and forth");
        Play stray;stray.probe(at(1080),{},3);for(int i=0;i<9;++i){stray.probe(native,near1080);stray.probe(at(1080),{},3);}
        check(stray.current==exact1080&&stray.changes==1,"smart SR: one near vote changes nothing");
        Play drops;drops.probe(at(1080),{},3);drops.probe(native,{},5);const bool kept=drops.current==exact1080;drops.probe(native,{},9);
        check(kept&&!drops.current.height&&drops.changes==2,"smart SR: a native picture turns it off after six votes, once");
        Play above;above.limit=1080;above.probe(at(1440),{},9);
        check(!above.current.height&&!above.changes&&above.votes.done==SmartSrTarget{1440},"smart SR: a height above the limit settles as found");
    }
    {
        using pipeline::SmartSrScaler;using pipeline::smartSrFits;using pipeline::smartSrProbeWidth;using pipeline::smartSrRenderExtent;using pipeline::Extent;
        uint32_t kept=0,cinema=0,most=0;bool wide=true;
        for(const uint32_t h:pipeline::kSmartSrCandidates){
            const Extent uhd{3840,2160},scope{3840,1608};
            const auto e=smartSrRenderExtent(uhd,h);kept+=smartSrFits(uhd,e)&&smartSrProbeWidth(3840,e.width)==e.width;
            cinema+=smartSrFits(scope,smartSrRenderExtent(scope,h));
            for(const Extent source:{Extent{4096,2160},Extent{3840,1600},Extent{3440,1440},Extent{2560,1080},Extent{1919,1079},Extent{1283,757}}){
                const auto r=smartSrRenderExtent(source,h);const uint32_t w=r.valid()?smartSrProbeWidth(source.width,r.width):0;
                // Every height a wide screen's descale can take has a width to probe.
                if(r.valid()&&smartSrFits(source,r))wide=wide&&w==r.width;
                for(const auto scaler:{SmartSrScaler::Bilinear,SmartSrScaler::Lanczos2})if(w)most=std::max(most,pipeline::smartSrInverseAxis(source.width,w,scaler).q);
            }
        }
        std::vector<float> art(3840),smooth(3840);
        for(uint32_t x=0;x<3840;++x){art[x]=x%3==2?1.0f+float(x%7):0.02f;smooth[x]=1.0f+float(x*37%11);}
        // Every second column alone says nothing: a dithered 1080-line render looks like it.
        std::vector<float> dithered(3840);for(uint32_t x=0;x<3840;++x)dithered[x]=x%2?1.0f:0.002f;
        check(!pipeline::smartSrPixelArt(dithered.data(),3840),"smart SR: a dithered 1080-line render is no pixel art");
        check(pipeline::smartSrPixelArt(art.data(),3840)&&!pipeline::smartSrPixelArt(smooth.data(),3840)&&!pipeline::smartSrPixelArt(std::vector<float>(3840).data(),3840),
              "smart SR: samples repeated three times are pixel art");
        check(kept==pipeline::kSmartSrCandidates.size()&&!cinema&&wide&&most>pipeline::kSmartSrMaxPhases&&most<=pipeline::kSmartSrProbePhases,"smart SR: every height of a 16:9 source fits, others are probed in few phases");
        check(pipeline::smartSrInverseAxis(1919,960,SmartSrScaler::Lanczos2).taps.empty()&&pipeline::smartSrInverseAxis(1283,914).taps.empty()&&
              pipeline::smartSrInverseAxis(1283,914,SmartSrScaler::Lanczos2).taps.empty(),"smart SR: a window with an odd width has no taps to a height it cannot use");
    }
    {
        using pipeline::SmartSrCoding;using pipeline::smartSrCoding;
        check(smartSrCoding(false,false,false,false)==SmartSrCoding::Srgb,"smart SR: SDR filters sRGB codes");
        check(smartSrCoding(true,true,true,false)==SmartSrCoding::Pq,"smart SR: HDR10 kept as HDR filters PQ codes");
        check(smartSrCoding(true,true,false,false)==SmartSrCoding::None,"smart SR: HLG keeps the ordinary path");
        check(smartSrCoding(true,false,true,false)==SmartSrCoding::None,"smart SR: HDR tone-mapped at ingest keeps the ordinary path");
        check(smartSrCoding(true,true,false,true)==SmartSrCoding::None,"smart SR: linear float (scRGB) sources keep the ordinary path");
    }
    EnhancementSettings s;s.nr=false;s.sr=true;s.multiplier=1;s.videoSrQuality=4;s.srTarget=SrTarget::Uhd4K;
    check(!s.smartSr&&s.validate().empty(),"smart SR: off by default");
    {
        using pipeline::SmartSrTarget;using pipeline::smartSrWithin;
        auto limited=s;limited.smartSr=true;limited.smartSrLimit=1440;auto wrong=limited;wrong.smartSrLimit=1500;
        auto standard=limited;standard.smartSrLimit=pipeline::kDefaultSmartSrLimit;
        check(s.smartSrLimit==1760&&limited.validate().empty()&&!wrong.validate().empty()&&limited.activeVideoSettings().smartSrLimit==1440&&
              !requiresGraphRebuild(standard,limited)&&standard.sameVideoConfiguration(limited)&&!(standard==limited),"smart SR limit: 1760 by default, changes in the running graph");
        check(smartSrWithin({1728,pipeline::SmartSrScaler::Bilinear,true},1760)==SmartSrTarget{1728,pipeline::SmartSrScaler::Bilinear,true}&&
              !smartSrWithin({1800},1760).height&&smartSrWithin({1440},1440)==SmartSrTarget{1440}&&smartSrWithin({2016},0)==SmartSrTarget{2016},
              "smart SR limit: nothing above it, any height without one");
    }
    auto on=s;on.smartSr=true;
    {
        check(on.validate().empty()&&on.activeVideoSettings().smartSr,"smart SR: standard RTX Video SR keeps the switch");
        for(const unsigned q:{16u,19u,21u,23u}){auto vfx=on;vfx.videoSrQuality=q;check(vfx.activeVideoSettings().smartSr,"smart SR: high bitrate and streaming keep the switch");}
        for(const unsigned q:{0u,kVideoSrFsr,13u}){auto other=on;other.videoSrQuality=q;check(!other.activeVideoSettings().smartSr,"smart SR: other SR families leave it inactive");}
        auto dual=on;dual.dualSrEnabled=true;dual.srPrescale=pipeline::SrPrescale::P1080;
        auto shrink=on;shrink.srTarget=SrTarget::Uhd8K;shrink.srOutput=SrOutput::Uhd4K;
        auto off=on;off.sr=false;
        check(!dual.activeVideoSettings().smartSr&&!shrink.activeVideoSettings().smartSr&&!off.activeVideoSettings().smartSr,
              "smart SR: double SR, the supersample shrink and SR off leave it inactive");
        check(requiresGraphRebuild(s,on),"smart SR: the switch rebuilds the graph");
        auto dlss=s;dlss.videoSrQuality=0;auto dlssOn=dlss;dlssOn.smartSr=true;
        check(!requiresGraphRebuild(dlss,dlssOn),"smart SR: an inactive switch does not rebuild");
        EnhancementSettings restored;ChainGlobalSettings::capture(on).apply(restored);
        check(restored.smartSr,"smart SR: chain globals carry the switch");
    }
    {
        StageRequest r;r.sr=true;r.width=3840;r.height=2160;r.nvidiaAdapter=true;r.uncompressedSource=true;
        pipeline::EnhanceGraphDesc d;describeStages(r,s,d);
        check(!d.enableSr&&!d.smartSr,"smart SR: off, raw 4K capture at a 4K target still skips SR");
        describeStages(r,on,d);
        check(d.enableSr&&d.smartSr&&d.smartSrNativeCopy&&d.srInputWidth==3840&&d.workWidth==3840&&d.validateFixedExecutionPlan().empty(),
              "smart SR: raw 4K capture keeps the SR stage and copies until a render extent is found");
        r.uncompressedSource=false;describeStages(r,on,d);
        check(d.enableSr&&d.smartSr&&d.smartSrNativeCopy,"smart SR: 4K compressed source copies pass-through until a lower render extent is detected");
        r.uncompressedSource=true;r.width=1920;r.height=1080;describeStages(r,on,d);
        check(d.enableSr&&d.smartSr&&!d.smartSrNativeCopy&&d.srInputWidth==1920&&d.workWidth==3840,"smart SR: raw 1080p capture keeps its upscale to 4K");
        r.width=3840;r.height=2160;
        auto q=r;q.stillImage=true;describeStages(q,on,d);check(!d.smartSr,"smart SR: still images do not detect");
        q=r;q.exportJob=true;describeStages(q,on,d);check(!d.smartSr,"smart SR: exports do not detect");
        q=r;q.nvidiaAdapter=false;describeStages(q,on,d);check(!d.smartSr,"smart SR: other adapters do not detect");
        auto dlss=on;dlss.videoSrQuality=0;describeStages(r,dlss,d);check(!d.enableSr&&!d.smartSr,"smart SR: DLSS SR is not changed by the switch");
        for(const unsigned q:{17u,23u}){auto vfx=on;vfx.videoSrQuality=q;describeStages(r,vfx,d);
            check(d.enableSr&&d.smartSr&&d.smartSrNativeCopy,"smart SR: high bitrate and streaming keep the SR stage at 1:1 and copy until a render extent is found");}
        auto dual=on;dual.dualSrEnabled=true;dual.srPrescale=pipeline::SrPrescale::P1080;describeStages(r,dual,d);
        check(d.dualSr&&!d.smartSr,"smart SR: double SR keeps its own reduction");
        auto shrink=on;shrink.srTarget=SrTarget::Uhd8K;shrink.srOutput=SrOutput::Uhd4K;describeStages(r,shrink,d);
        check(!d.smartSr&&d.srOutputWidth==7680,"smart SR: the supersample shrink keeps its own path");
    }
}

static void testNrResidualStackPlan() {
    EffectChain chain;
    chain.mode=ChainMode::Node;
    chain.nodeCount=5;
    for(uint32_t i=0;i<chain.nodeCount;++i){
        chain.nodes[i].enabled=true;
        chain.nodes[i].type=i==2?EffectType::Color:EffectType::NrEnhance;
    }
    chain.nodes[0].nr.sizePolicy=veyra::pipeline::NrSizePolicy::P480;
    chain.nodes[1].nr.residualStack=chain.nodes[4].nr.residualStack=true;
    chain.nodes[4].nr.stackStrength=.65f;
    chain.nodes[4].nr.stackLimit=.7f;
    chain.nodes[4].nr.stackDetail=.4f;
    chain.nodes[4].nr.residual.fineTune.enabled=true;
    chain.nodes[4].nr.residual.fineTune.maxBrighten=.25f;
    ChainExecutionRequest request;
    request.source={1920,1080};
    ChainExecutionPlan plan;
    check(compileChainExecutionPlan(chain,request,plan).accepted&&plan.stepCount==5&&
          plan.steps[0].processing!=request.source&&plan.steps[1].processing==request.source&&
          plan.steps[1].nrStackBase==plan.steps[0].resourceIndex&&
          plan.steps[4].nrStackBase==plan.steps[3].resourceIndex,
          "NR residual layers use the first real NR input in each segment at full resolution");

    auto orphan=chain;
    orphan.nodes[0].enabled=false;
    check(!validateChain(orphan).accepted,"NR residual layer requires an earlier enabled inference layer");
    auto separated=chain;
    separated.nodes[3].enabled=false;
    check(compileChainExecutionPlan(separated,request,plan).accepted&&plan.stepCount==4&&
          plan.steps[3].nrStackBase==plan.steps[3].resourceIndex,
          "NR residual layer separated by an enabled grade has a passthrough input");
    separated.nodes[2].enabled=false;
    check(compileChainExecutionPlan(separated,request,plan).accepted&&plan.stepCount==3&&
          plan.steps[2].nrStackBase==plan.steps[0].resourceIndex,
          "NR residual layer keeps the segment across a disabled grade");

    EnhancementSettings settings;
    fromChain(chain,settings);
    const auto recovered=toChain(settings);
    const auto& stack=settings.nrLayers[3];
    check(settings.validate().empty()&&stack.residualStack&&stack.stackStrength==.65f&&
          stack.stackLimit==.7f&&stack.stackDetail==.4f&&stack.residual.fineTune.maxBrighten==.25f&&
          recovered.nodes[5].nr==chain.nodes[4].nr,
          "NR residual layer controls survive the normal settings bridge");
    auto edited=settings;
    edited.nrLayers[3].stackStrength=.2f;
    check(settings.sameVideoConfiguration(edited)&&!requiresGraphRebuild(settings,edited),
          "NR residual layer strength is a live change");
    edited.nrLayers[3].residualStack=false;
    check(!settings.sameVideoConfiguration(edited)&&requiresGraphRebuild(settings,edited),
          "switching to a true NR layer requires new graph resources");
}

void testFsrSrVersionGlobals() {
    EnhancementSettings s;s.sr=true;s.videoSrQuality=kVideoSrFsr;
    s.fsrSrVersion=FsrSrVersion::Fsr4;s.fsrSrSharpness=50u;
    const auto g=ChainGlobalSettings::capture(s);
    check(g.fsrSrVersion==FsrSrVersion::Fsr4&&g.fsrSrSharpness==50u,
          "chain globals carry the FSR SR provider version and the RCAS sharpening");
    EnhancementSettings restored;g.apply(restored);
    check(restored.fsrSrVersion==FsrSrVersion::Fsr4&&restored.fsrSrSharpness==50u,
          "applying chain globals restores the FSR SR provider and sharpening");
    ChainConfiguration a{};a.fsrSrVersion=FsrSrVersion::Fsr4;a.fsrSrSharpness=50u;
    auto b=a;check(a==b,"equal FSR SR globals compare equal");
    b=a;b.fsrSrVersion=FsrSrVersion::Fsr31;check(!(a==b),"a different FSR SR provider compares unequal");
    b=a;b.fsrSrSharpness=25u;check(!(a==b),"a different FSR SR sharpening compares unequal");
    auto sharpOnly=s;sharpOnly.fsrSrSharpness=90u;
    check(!requiresGraphRebuild(s,sharpOnly),"FSR SR sharpening is a dispatch uniform and never rebuilds the SR feature");
    auto otherProvider=s;otherProvider.fsrSrVersion=FsrSrVersion::Fsr31;
    check(requiresGraphRebuild(s,otherProvider),"a different FSR SR provider generation rebuilds the SR feature");
    auto autoProvider=s;autoProvider.fsrSrVersion=FsrSrVersion::Auto;
    check(requiresGraphRebuild(s,autoProvider),"returning the FSR SR provider to automatic rebuilds as well");
    auto nonFsr=s;nonFsr.videoSrQuality=kVideoSrNis;
    auto nonFsrOther=nonFsr;nonFsrOther.fsrSrVersion=FsrSrVersion::Fsr31;
    check(!requiresGraphRebuild(nonFsr,nonFsrOther),"inactive FSR SR provider changes do not rebuild non-FSR SR");
    StageRequest req;req.sr=true;req.width=1280;req.height=720;req.amdAdapter=true;
    veyra::pipeline::EnhanceGraphDesc desc;
    describeStages(req,s,desc);
    check(desc.enableSr&&desc.fsrSrVersion==FsrSrVersion::Fsr4,"describeStages forwards fsrSrVersion into EnhanceGraphDesc");
    auto arcFsr4=s;arcFsr4.videoSrQuality=kVideoSrFsr4;
    check(arcFsr4.temporalSr()&&requiresGraphRebuild(s,arcFsr4),
          "kVideoSrFsr4 = 28 is temporal and switching to it rebuilds the graph");
}

int main() {
    testNrResidualStackPlan();
    testFsrSrVersionGlobals();
    {
        EnhancementSettings previous;
        auto next=previous;next.nvidiaFlowGrid=2;
        check(!requiresGraphRebuild(previous,next),"NVOF grid does not rebuild when there are no flow consumers");
        previous.nr=next.nr=true;
        check(requiresGraphRebuild(previous,next),"NVIDIA NR optical flow rebuilds at the requested grid");
        StageRequest request;request.width=1920;request.height=1080;request.nr=true;request.exportJob=true;
        veyra::pipeline::EnhanceGraphDesc desc;describeStages(request,next,desc);
        check(desc.nvidiaFlowGrid==2&&desc.enableNvofStandalone,"export graph keeps the frozen NVIDIA flow grid");
        previous.opticalFlowBackend=next.opticalFlowBackend=OpticalFlowBackend::GpuDis;
        check(!requiresGraphRebuild(previous,next),"NVIDIA grid does not affect the GPU DIS graph");
        previous.opticalFlowBackend=next.opticalFlowBackend=OpticalFlowBackend::AmdFidelityFx;
        check(!requiresGraphRebuild(previous,next),"NVIDIA grid does not affect the FidelityFX graph");
        next.nvidiaFlowGrid=3;
        check(!next.validate().empty(),"NVOF rejects a grid outside 1, 2 or 4");
    }
    {
        EnhancementSettings off;
        check(!toChain(off).firstOf(EffectType::VideoDenoise),"video denoise: old settings leave the stage absent");
        auto on=off;
        on.videoDenoiseEnabled=true;
        on.color.enabled=true;
        on.sr=true;
        on.srTarget=veyra::pipeline::SrTarget::Qhd;
        const auto chain=toChain(on);
        EnhancementSettings restored;
        fromChain(chain,restored);
        check(restored.videoDenoiseEnabled&&restored.videoDenoise==on.videoDenoise,
              "video denoise: settings and list chain round trip");
        StageRequest request;request.width=1920;request.height=1080;request.sr=true;
        veyra::pipeline::EnhanceGraphDesc desc;
        describeStages(request,on,desc);
        using Slot=veyra::pipeline::EnhanceGraphDesc::PassSlot;
        check(desc.fixedExecutionPlan&&desc.validateFixedExecutionPlan().empty()&&
              desc.fixedExecutionPlan->steps[0].type==EffectType::VideoDenoise&&
              desc.fixedExecutionPlan->steps[0].output==veyra::pipeline::Extent{1920,1080}&&
              desc.slotOfStep(0)==Slot::SourcePost&&desc.slotOfStep(1)==Slot::SourcePost,
              "video denoise: source-sized stage before the grade and SR");
        auto edit=on;edit.videoDenoise.luma=.37f;edit.videoDenoise.chroma=.85f;
        check(!requiresGraphRebuild(on,edit)&&on.sameVideoConfiguration(edit),
              "video denoise: strengths are live uniforms");
        edit.videoDenoiseEnabled=false;
        check(requiresGraphRebuild(on,edit),"video denoise: toggle adds/removes GPU resources");
        edit.videoDenoise.chroma=-.01f;
        check(!edit.validate().empty()&&!validateChain(toChain(edit)).accepted,
              "video denoise: range is enforced even while disabled");
        auto nodeChain=chain;
        nodeChain.mode=ChainMode::Node;
        request.nodeOrder=nullptr;
        auto* denoise=nodeChain.firstOf(EffectType::VideoDenoise);
        denoise->enabled=false;
        fromChain(nodeChain,restored);
        const auto order=runtimeOrder(nodeChain);
        EffectChain rebuilt;
        check(order&&restoreRuntimeOrder(restored,*order,rebuilt).accepted&&
              rebuilt.firstOf(EffectType::VideoDenoise)&&!rebuilt.firstOf(EffectType::VideoDenoise)->enabled,
              "video denoise: disabled default node stays in runtime order");
    }
    {
        EnhancementSettings before;before.nr=before.sr=false;
        before.antiAlias.enabled=true;before.antiAlias.method=AntiAliasMethod::Dlaa;before.antiAlias.quality=0;
        auto after=before;after.dlssSrModel=1;
        check(requiresGraphRebuild(before,after),"DLAA: model edits rebuild even when SR is disabled");
        after=before;after.flow=FlowQuality::Quality;
        check(!(before.activeVideoSettings()==after.activeVideoSettings()),"DLAA: flow tuning stays active with no other flow consumer");
        before.antiAlias.enabled=false;after=before;after.dlssSrModel=1;
        check(!requiresGraphRebuild(before,after),"DLAA: disabled instance does not activate the model");
        for(auto failure:{FailedBackend::Dlaa,FailedBackend::NgxCore,FailedBackend::OpticalFlow}){
            auto failed=before;
            failed.antiAlias.enabled=true;
            failed.additionalAntiAliasCount=1;failed.additionalAntiAlias[0].enabled=true;
            check(disableFailedBackend(failed,failure)&&!failed.usesDlaa()&&failed.additionalAntiAlias[0].enabled,
                  "DLAA: recovery removes the failed consumer and leaves spatial anti-aliasing enabled");
        }
    }
    {
        using namespace veyra;using namespace veyra::engine;
        EnhancementSettings original;original.nr=false;original.sr=true;original.videoSrQuality=0;
        check(original.dlssSrModel==0,"DLSS SR: original model remains the default");
        for(unsigned model=1;model<kDlssSrModelCount;++model){
            auto next=original;next.dlssSrModel=model;
            check(next.validate().empty()&&requiresGraphRebuild(original,next),"DLSS SR: active model switch rebuilds the feature");
            EnhancementSettings restored;ChainGlobalSettings::capture(next).apply(restored);
            check(restored.dlssSrModel==model,"DLSS SR: chain globals retain the selected model");
            StageRequest request;request.width=1920;request.height=1080;request.sr=true;request.nvidiaAdapter=true;
            pipeline::EnhanceGraphDesc desc;describeStages(request,next,desc);
            check(desc.enableSr&&desc.dlssSrModel==model&&desc.workWidth==3840&&desc.workHeight==2160,
                  "DLSS SR: preview graph gets the model at actual upscale dimensions");
            request.exportJob=true;describeStages(request,next,desc);
            check(desc.dlssSrModel==model,"DLSS SR: export uses the same model contract");
            for(unsigned backend:{0u,1u,kVideoSrFsr}){
                auto before=original;before.videoSrQuality=backend;before.sr=false;
                auto after=before;after.dlssSrModel=model;
                check(!requiresGraphRebuild(before,after),"DLSS SR: disabled model edits do not rebuild the graph");
                if(backend!=0){before.sr=after.sr=true;
                    check(!requiresGraphRebuild(before,after),"DLSS SR: RTX Video SR and FSR ignore inactive model edits");}
            }
        }
        auto invalid=original;invalid.dlssSrModel=kDlssSrModelCount;
        check(!invalid.validate().empty(),"DLSS SR: invalid model is rejected");
    }
    testInactiveEffectEdits();
    {
        using namespace veyra;using namespace veyra::engine;
        for(const auto source:{pipeline::Extent{3840,2160},pipeline::Extent{2560,1440},pipeline::Extent{3840,1600}}){
            EnhancementSettings s;s.nr=true;s.nrRuntime=NrRuntime::LmxxfAmd;s.nrLayerCount=2;
            for(auto& n:s.nrLayers){n.enabled=true;n.runtime=NrRuntime::LmxxfAmd;n.sizePolicy=pipeline::NrSizePolicy::Native;}
            s.nrLayers[0].model.style=1;s.nrLayers[1].model.style=2;s.nrLayers[1].residual.total=5;
            const auto frozen=freezeExportSettings(s);auto restored=frozen;fromChain(toChain(frozen),restored);
            check(restored==frozen&&frozen.nrLayers[1].residual.total==5,"AMD export freeze round-trip retains controls and worker contract");
            StageRequest r;r.nr=true;r.exportJob=true;r.nvidiaAdapter=false;r.amdNr=true;r.width=source.width;r.height=source.height;
            pipeline::EnhanceGraphDesc d;const auto plan=describeStages(r,frozen,d);
            check(d.enableNr&&plan.output==source&&d.workWidth==source.width&&d.workHeight==source.height,"high-resolution AMD export keeps native output and enabled NR");
            check(d.nrLayersExtent.size()==2&&std::all_of(d.nrLayersExtent.begin(),d.nrLayersExtent.end(),[](auto e){return e.height<=1080&&uint64_t(e.width)*e.height<=1920ull*1080;}),"every offline AMD model input fits the actual budget");
            check(d.validateFixedExecutionPlan().empty()&&d.nrLayersSizePolicy[0]==pipeline::NrSizePolicy::Realtime,"bounded AMD processing matches the fixed shared execution plan");
            s.nrRuntime=NrRuntime::NvidiaOriginal;for(auto& n:s.nrLayers)n.runtime=s.nrRuntime;
            r.nvidiaAdapter=true;r.amdNr=false;describeStages(r,s,d);
            check(d.nrLayersExtent[0]==source&&d.nrLayersExtent[1]==source,"NVIDIA export preserves native NR input dimensions");
        }
        for(auto backend:{FrameGenerationBackend::Dlss,FrameGenerationBackend::Vfg,FrameGenerationBackend::XeSS,FrameGenerationBackend::Fsr,FrameGenerationBackend::Fsr4}){
            EnhancementSettings s;s.nr=s.sr=false;s.frameGenerationBackend=backend;s.multiplier=2;
            StageRequest r;r.fg=true;r.fgMultiplier=2;r.exportJob=true;r.nvidiaAdapter=false;r.width=1920;r.height=1080;
            pipeline::EnhanceGraphDesc d;describeStages(r,s,d);
            check(d.frameGenerationBackend==backend&&d.fgMultiplier==2,"offline planning never substitutes DLSS or silently changes multiplier");
            check(d.enableFg==fsrFrameGeneration(backend),"cross-vendor export admits actual FSR textures, rejects NVIDIA-only and present-sink stages");
        }
        EnhancementSettings amdVfg;
        amdVfg.frameGenerationBackend = FrameGenerationBackend::AmdVfg;
        amdVfg.multiplier = 8;
        amdVfg.amdVfgFlowResolution = 384;
        amdVfg.vfgHighFlowResolution = 480;
        StageRequest request;
        request.width = 1920;
        request.height = 1080;
        request.fg = true;
        request.fgMultiplier = amdVfg.multiplier;
        pipeline::EnhanceGraphDesc graph;
        for (bool exporting : {false, true}) {
            request.exportJob = exporting;
            for (unsigned vendor : {0x1002u, 0x10deu, 0x8086u}) {
                request.amdAdapter = vendor == 0x1002;
                request.nvidiaAdapter = vendor == 0x10de;
                describeStages(request, amdVfg, graph);
                check(graph.enableFg == request.amdAdapter, "AMD VFG admits only the AMD adapter in preview and export");
                check(graph.frameGenerationBackend == FrameGenerationBackend::AmdVfg && graph.fgMultiplier == 8 &&
                    graph.vfgHighFlowResolution == 384,
                    "planning preserves the selected AMD VFG backend, multiplier and flow resolution");
            }
        }
        request.amdAdapter = true;
        request.fg = false;
        describeStages(request, amdVfg, graph);
        check(!graph.enableFg, "selecting AMD VFG does not turn a disabled stage on");
        auto nvidiaVfg = amdVfg;
        nvidiaVfg.frameGenerationBackend = FrameGenerationBackend::Vfg;
        request.fg = true;
        request.amdAdapter = false;
        request.nvidiaAdapter = true;
        describeStages(request, nvidiaVfg, graph);
        check(graph.enableFg && graph.vfgHighFlowResolution == 480 && graph.vfgPerfOptimized,
            "unified VFG defaults to Perf Optimized ON and retains its flow resolution on NVIDIA");
        nvidiaVfg.vfgPerfOptimized = false;
        describeStages(request, nvidiaVfg, graph);
        check(graph.enableFg && !graph.vfgPerfOptimized,
            "turning Perf Optimized OFF on NVIDIA routes back to original CUDA VFG");
        request.amdAdapter = true;
        request.nvidiaAdapter = false;
        nvidiaVfg.vfgQuality = 1;
        nvidiaVfg.vfgFlowResolution = 720;
        describeStages(request, nvidiaVfg, graph);
        check(graph.enableFg && graph.vfgPerfOptimized && graph.vfgQuality == 1u && graph.vfgFlowResolution == 720u,
            "unified VFG on AMD forces Perf Optimized ON and preserves Medium tier + flow resolution");
        nvidiaVfg.vfgQuality = 0;
        describeStages(request, nvidiaVfg, graph);
        check(graph.enableFg && graph.vfgPerfOptimized && graph.vfgQuality == 2u,
            "unified VFG on AMD clamps unsupported Low tier to High");
        nvidiaVfg.vfgQuality = 3;
        describeStages(request, nvidiaVfg, graph);
        check(graph.enableFg && graph.vfgPerfOptimized && graph.vfgQuality == 2u,
            "unified VFG on AMD clamps unsupported Mixed tier to High");
        request.amdAdapter = false;
        describeStages(request, nvidiaVfg, graph);
        check(!graph.enableFg, "unified VFG remains disabled on Intel adapters");
    }
    testPerLayerAntiFlickerSnapshot();
    testNrCorrectionDescription();
    std::setvbuf(stdout,nullptr,_IONBF,0);
    testNodeEditorGraph();
    testExistingChainContracts();
    testExecutionPlans();
    testGeneratedExecutionPlans();
    testLegacyPlanDimensions();
    testProductionFixedPlanDescription();
    testRuntimeOrderTransport();
    testNodeTailColorDescription();
    testNodePreSrColorDescription();
    testNodeSplitNrDescription();
    testNodePreSrProtectionDescription();
    testNodeInterNrProtectionDescription();
    testOutputControlNodes();
    testReticleRegionMigration();
    testNativeVideoSrPolicy();
    testAntiAliasSettingsChain();
    testSameSizeSlots();
    testBeautySettingsChain();
    testWideChains();
    testThreeStepSr();
    testSupersampleSr();
    testSmartSr();
    testSmartSrFile();
    testSmartSrStages();
    {
        using namespace veyra;using pipeline::SrTarget;using pipeline::SrPrescale;using pipeline::SrOutput;
        EnhancementSettings s;s.sr=true;s.nr=false;s.videoSrQuality=2;s.srTarget=SrTarget::Uhd8K;
        s.srPrescale=SrPrescale::P1080;s.srOutput=SrOutput::Uhd4K;
        StageRequest r;r.width=2560;r.height=1440;r.sr=true;
        pipeline::EnhanceGraphDesc d;auto p=describeStages(r,s,d);
        check(!d.dualSr&&d.srInputWidth==2560&&d.srOutputWidth==7680&&d.workWidth==3840&&d.validateFixedExecutionPlan().empty(),
              "dual off: the kept reduction is unused and the 4K shrink supersamples the 8K pass");
        {
            auto plain=s;plain.srOutput=SrOutput::Target;pipeline::EnhanceGraphDesc o;describeStages(r,plain,o);
            check(!o.dualSr&&o.workWidth==7680&&o.srOutputWidth==7680,"dual off without a shrink keeps ordinary 8K");
        }
        s.dualSrEnabled=true;s.dualSrTarget=SrTarget::Uhd4K;s.dualSrQuality=1;
        p=describeStages(r,s,d);
        check(d.dualSr&&d.firstSrWidth==7680&&d.srInputWidth==1920&&d.srOutputWidth==3840&&d.workWidth==3840&&d.dualSrQuality==1&&d.videoSrQuality==2&&d.validateFixedExecutionPlan().empty(),
              "dual SR describes first 8K, reduction 1080p and second 4K with separate qualities");
        check(p.dualSrApplied&&p.firstSrOutput==pipeline::Extent{7680,4320},"metrics preserve first-stage dimensions rather than labelling one AI pass as two");
        s.srTarget=SrTarget::Uhd4K;s.dualSrTarget=SrTarget::Uhd8K;p=describeStages(r,s,d);
        check(d.firstSrWidth==3840&&d.workWidth==7680&&s.dualSrTarget==SrTarget::Uhd8K,"second 8K selection remains 8K with no silent 4K fit");
        auto disabled=s;disabled.dualSrEnabled=false;auto edited=disabled;edited.dualSrTarget=SrTarget::Qhd;edited.dualSrQuality=3;
        check(!requiresGraphRebuild(disabled,edited),"editing stored second-stage settings while disabled does not rebuild base SR");
        check(requiresGraphRebuild(disabled,s),"enabling the second actual SR pass rebuilds");
        auto g=ChainGlobalSettings::capture(s);EnhancementSettings restored;g.apply(restored);
        check(restored.dualSrEnabled&&restored.dualSrTarget==s.dualSrTarget&&restored.dualSrQuality==s.dualSrQuality,"chain globals retain independent second-stage settings");
        auto invalid=s;invalid.dualSrQuality=6;check(!invalid.validate().empty(),"reject invalid second SR quality before any GPU work");
        invalid=s;invalid.dualSrTarget=SrTarget(99);check(!invalid.validate().empty(),"reject invalid second SR target");
        ChainExecutionRequest badRequest{{2560,1440},s.srTarget};badRequest.dualSrEnabled=true;badRequest.dualSrTarget=SrTarget(99);
        ChainExecutionPlan rejected;check(!compileChainExecutionPlan(toChain(s),badRequest,rejected).accepted,"invalid second target returns a rejected plan rather than throwing");
        // Every SR backend runs double SR since 2026-11-08 (FSR base, standard second pass here).
        s.videoSrQuality=kVideoSrFsr;describeStages(r,s,d);check(d.dualSr&&s.activeVideoSettings().dualSrEnabled&&d.videoSrQuality==kVideoSrFsr&&d.dualSrQuality==1,
            "an FSR base runs double SR with its own second pass");
    }
    {
        EnhancementSettings s;
        s.nr=true;s.nrLayerCount=3;s.nrHoldStrength=.8f;s.protection.enabled=true;
        s.nrReuse=NrReuseMode::Auto;
        for(unsigned i=0;i<s.nrLayerCount;++i){
            s.nrLayers[i].enabled=true;s.nrLayers[i].residualStack=i>0;
        }
        s.nrLayers[2].stackStrength=.5f;
        s.nrLayers[2].residual.color=.5f;s.nrLayers[2].residual.brighten=.75f;s.nrLayers[2].residual.darken=1.5f;
        s.nrLayers[2].stackLimit=.25f;s.nrLayers[2].stackDetail=.75f;
        auto list=toChain(s);
        EnhancementSettings restored=s;fromChain(list,restored);
        check(restored.nrLayers==s.nrLayers,"NR stack: settings and chain round-trip all layer options");
        auto adjusted=s;adjusted.nrLayers[2].stackStrength=.25f;adjusted.nrLayers[2].stackDetail=.5f;
        auto switched=s;switched.nrLayers[2].residualStack=false;
        check(!requiresGraphRebuild(s,adjusted)&&requiresGraphRebuild(s,switched),"NR stack: tuning is live and the layer type rebuilds");
        auto noBase=s;noBase.nrLayers[0].enabled=false;
        check(!validateChain(toChain(noBase)).accepted,"NR stack: an enabled list stack must have an original layer above it");
        StageRequest request;request.width=3840;request.height=2160;request.nr=true;request.nvidiaAdapter=true;
        veyra::pipeline::EnhanceGraphDesc desc;
        describeStages(request,s,desc);
        using Stack=veyra::pipeline::EnhanceGraphDesc::NrResidualStackControls;
        check(desc.validateFixedExecutionPlan().empty()&&desc.nrResidualStacks.size()==3&&!desc.nrResidualStacks[0]&&
            desc.nrResidualStacks[1]==Stack{1,0,0}&&desc.nrResidualStacks[2]==Stack{.5f,.25f,.75f}&&
            desc.nrLayersResidual[2].color==.5f&&desc.nrLayersResidual[2].darken==1.5f&&
            desc.nrLayersExtent==std::vector<veyra::pipeline::Extent>{{1920,1080},{3840,2160},{3840,2160}}&&
            desc.protection.enabled&&desc.nrHoldStrength==.8f&&desc.nrReuse==s.nrReuse,
            "NR stack: cumulative layers have full-size composites and retain global NR controls");
        auto node=list;node.mode=ChainMode::Node;
        const auto color=std::find_if(node.nodes.begin(),node.nodes.begin()+node.nodeCount,[](const auto& n){return n.type==EffectType::Color;});
        const auto original=std::find_if(node.nodes.begin(),node.nodes.begin()+node.nodeCount,[](const auto& n){return n.type==EffectType::NrEnhance;});
        auto separator=original+1;
        std::rotate(color,color+1,separator); --separator;
        separator->enabled=true;
        const auto order=*runtimeOrder(node);
        EnhancementSettings nodeSettings=s;fromChain(node,nodeSettings);
        request.nodeOrder=&order;
        describeStages(request,nodeSettings,desc);
        check(desc.validateFixedExecutionPlan().empty()&&desc.nrResidualStackBase(1)==1&&desc.nrResidualStackBase(2)==2,
            "NR stack: a color node bypasses both dependent layers and preserves protection placement");
        const auto originalAfterColor=separator+1;
        originalAfterColor->nr.residualStack=false;
        fromChain(node,nodeSettings);
        describeStages(request,nodeSettings,desc);
        const auto& plan=*desc.fixedExecutionPlan;
        const auto lastNr=std::find_if(plan.steps.begin(),plan.steps.begin()+plan.stepCount,[](const auto& step){
            return step.type==EffectType::NrEnhance&&step.resourceIndex==2;
        });
        check(desc.validateFixedExecutionPlan().empty()&&!desc.nrResidualStacks[0]&&!desc.nrResidualStacks[1]&&
            desc.nrResidualStacks[2]&&desc.nrResidualStacks[2]->strength==.5f&&
            lastNr!=plan.steps.begin()+plan.stepCount&&lastNr->nrStackBase==1,
            "NR stack: a new original NR after the separator starts a new reference");
    }
    {
        // BorderGuard rebuild contract + sole-consumer own-half optical flow sizing
        EnhancementSettings a;a.nr=false;a.sr=false;a.multiplier=2;a.frameGenerationBackend=FrameGenerationBackend::Vfg;
        a.fgBorderGuard=true;
        auto b=a;b.fgBorderGuard=false;
        check(requiresGraphRebuild(a,b),"BorderGuard: toggling fgBorderGuard triggers graph rebuild");
        StageRequest req;req.width=2560;req.height=1440;req.fg=true;req.fgMultiplier=2;req.nvidiaAdapter=true;
        veyra::pipeline::EnhanceGraphDesc d;
        const auto plan=describeStages(req,a,d);
        check(d.fgBorderGuard&&d.borderGuardOwnHalfFlow&&plan.flow==veyra::pipeline::Extent{960,540}&&d.flowWidth==960&&d.flowHeight==540,
            "BorderGuard: sole flow consumer (VFG without NR/SR) uses capped own-half flow extent (max 960x540)");
        req.nr=true;a.nr=true;a.nrPolicy=veyra::pipeline::NrSizePolicy::P1440;
        const auto sharedPlan=describeStages(req,a,d);
        check(d.fgBorderGuard&&!d.borderGuardOwnHalfFlow&&sharedPlan.flow==veyra::pipeline::Extent{2560,1440},
            "BorderGuard: shares NR optical flow when NR is enabled");
        // AMD Flow Pyramid rebuild contract (Issue #391)
        EnhancementSettings p0;p0.multiplier=2;p0.opticalFlowBackend=OpticalFlowBackend::AmdFidelityFx;p0.amdFlowPyramid=false;
        auto p1=p0;p1.amdFlowPyramid=true;
        check(requiresGraphRebuild(p0,p1),"AmdFlowPyramid: toggling amdFlowPyramid triggers graph rebuild");
        StageRequest amdReq;amdReq.width=1920;amdReq.height=1080;amdReq.fg=true;amdReq.fgMultiplier=2;amdReq.amdAdapter=true;
        veyra::pipeline::EnhanceGraphDesc amdDesc;
        describeStages(amdReq,p1,amdDesc);
        check(amdDesc.amdFlowPyramid,"AmdFlowPyramid: flows through describeStages into EnhanceGraphDesc");
        // FgAntiFlicker rebuild contract + zero extra optical flow requirement + XeSS canonicalization
        EnhancementSettings af0;af0.nr=false;af0.sr=false;af0.multiplier=2;af0.frameGenerationBackend=FrameGenerationBackend::Vfg;
        af0.fgBorderGuard=false;af0.fgAntiFlicker=false;
        auto af1=af0;af1.fgAntiFlicker=true;
        check(requiresGraphRebuild(af0,af1),"FgAntiFlicker: toggling fgAntiFlicker triggers graph rebuild");
        check(af1.activeVideoSettings().fgAntiFlicker,"FgAntiFlicker: active for in-graph VFG");
        auto afXess=af1;afXess.frameGenerationBackend=FrameGenerationBackend::XeSS;
        check(!afXess.activeVideoSettings().fgAntiFlicker,"FgAntiFlicker: inactive on present-sink XeSS");
        auto afOff=af1;afOff.multiplier=1;
        check(!afOff.activeVideoSettings().fgAntiFlicker,"FgAntiFlicker: inactive when FG multiplier is 1");
        StageRequest afReq;afReq.width=1920;afReq.height=1080;afReq.fg=true;afReq.fgMultiplier=2;afReq.nvidiaAdapter=true;
        veyra::pipeline::EnhanceGraphDesc afDesc;
        describeStages(afReq,af1,afDesc);
        check(afDesc.fgAntiFlicker&&!afDesc.borderGuardOwnHalfFlow,"FgAntiFlicker: propagates into EnhanceGraphDesc without forcing optical flow");
    }
    {
        EnhancementSettings s;
        s.nr=true;s.nrPolicy=veyra::pipeline::NrSizePolicy::Native;
        s.color.enabled=true;s.videoDenoiseEnabled=true;
        s.frameGenerationBackend=FrameGenerationBackend::Vfg;s.multiplier=2;
        StageRequest r;
        r.width=3840;r.height=2160;r.nr=true;r.fg=true;r.baseCap={2560,1440};
        veyra::pipeline::EnhanceGraphDesc d;
        auto plan=describeStages(r,s,d);
        check(d.previewDisplayReduced&&d.validateFixedExecutionPlan().empty()&&
              plan.source==veyra::pipeline::Extent{3840,2160}&&plan.nr==veyra::pipeline::Extent{2560,1440}&&
              plan.output==veyra::pipeline::Extent{2560,1440}&&d.nrLayersExtent.front()==plan.nr,
              "display cap reduces the working and NR extents while retaining the decoder extent");
        s.lowLatency=true;
        plan=describeStages(r,s,d);
        check(d.previewDisplayReduced&&!d.nrBeforeSr&&plan.nr==plan.output,
              "a saved NR-before-SR preference keeps the smaller NR extent while SR is off");
        s.lowLatency=false;
        auto node=toChain(s);node.mode=ChainMode::Node;
        const auto order=runtimeOrder(node);
        r.nodeOrder=&*order;
        plan=describeStages(r,s,d);
        check(d.previewDisplayReduced&&d.validateFixedExecutionPlan().empty()&&d.fixedExecutionPlan->output==plan.output,
              "display cap preserves the compiled node and frame-generation order");
        r.nodeOrder=nullptr;r.exportJob=true;
        plan=describeStages(r,s,d);
        check(!d.previewDisplayReduced&&d.validateFixedExecutionPlan().empty()&&plan.output==plan.source,
              "display cap does not affect native export resolution");
        r.exportJob=false;r.sr=true;s.sr=true;
        plan=describeStages(r,s,d);
        check(!d.previewDisplayReduced&&d.validateFixedExecutionPlan().empty()&&plan.output==plan.source,
              "display cap leaves an enabled SR target in control");
    }
    {
        EnhancementSettings stock;
        stock.frameGenerationBackend = FrameGenerationBackend::XeSS;
        stock.opticalFlowBackend = OpticalFlowBackend::AmdFidelityFx;
        stock.fgMotion = MotionSource::Zero;
        stock.multiplier = 2;

        StageRequest request;
        request.width = 1920;
        request.height = 1080;
        request.fg = true;
        request.fgMultiplier = 2;
        request.amdAdapter = true;
        veyra::pipeline::EnhanceGraphDesc desc;
        describeStages(request, stock, desc);
        check(!stock.amdFlowObject && !desc.amdFlowObject && !desc.fgUsesFlow(),
              "AMD object flow: defaults off and preserves XeSS zero motion");

        auto selected = stock;
        selected.amdFlowObject = true;
        describeStages(request, selected, desc);
        check(desc.amdFlowObject && desc.fgUsesFlow() && selected.fgMotion == MotionSource::Zero &&
                  !selected.amdFlowPyramid,
              "AMD object flow: selects optical flow without changing the saved motion or pyramid choices");
        check(requiresGraphRebuild(stock, selected) && requiresGraphRebuild(selected, stock),
              "AMD object flow: toggling the active mode rebuilds the graph");

        auto edit = selected;
        edit.fgMotion = MotionSource::OpticalFlow;
        check(!requiresGraphRebuild(selected, edit),
              "AMD object flow: equivalent effective motion avoids a rebuild");

        request.fg = false;
        describeStages(request, selected, desc);
        check(!desc.amdFlowObject && !desc.fgUsesFlow(),
              "AMD object flow: no effect when the graph does not enable frame generation");

        request.fg = true;
        auto unassisted = selected;
        unassisted.frameGenerationBackend = FrameGenerationBackend::AmdFrc;
        describeStages(request, unassisted, desc);
        check(!desc.amdFlowObject && !desc.fgUsesFlow(),
              "AMD object flow: leaves self-guided frame generation unchanged");

        auto inactive = selected;
        inactive.multiplier = 1;
        check(!inactive.activeVideoSettings().amdFlowObject,
              "AMD object flow: no active video setting when frame generation is disabled");

        auto otherFlow = selected;
        otherFlow.opticalFlowBackend = OpticalFlowBackend::Nvidia;
        request.nvidiaAdapter = true;
        describeStages(request, otherFlow, desc);
        check(!desc.amdFlowObject && !desc.fgUsesFlow(),
              "AMD object flow: leaves other optical-flow backends on the saved motion choice");
    }
    {
        // fgSmooth (live 2X VFG 3-slot smooth promotion) contracts.
        EnhancementSettings base;
        check(!base.fgSmooth, "fgSmooth: defaults to false");
        base.frameGenerationBackend = FrameGenerationBackend::Vfg;
        base.multiplier = 2;
        base.content = ContentRate::Capture60To30;
        auto smoothOn = base;
        smoothOn.fgSmooth = true;

        check(smoothOn.activeVideoSettings().fgSmooth && !base.activeVideoSettings().fgSmooth,
              "fgSmooth: activeVideoSettings preserves fgSmooth on 2X VFG with 60to30 compat dedup");
        check(requiresGraphRebuild(base, smoothOn) && requiresGraphRebuild(smoothOn, base),
              "fgSmooth: toggling fgSmooth on 2X VFG + 60to30 compat requires a graph rebuild");

        check(effectiveFgGraphMultiplier(smoothOn, false, true) == 3u &&
              effectiveFgGraphMultiplier(base, false, true) == 2u &&
              effectiveFgGraphMultiplier(smoothOn, true, true) == 2u &&
              effectiveFgGraphMultiplier(smoothOn, false, false) == 2u,
              "fgSmooth: effectiveFgGraphMultiplier returns 3 only for live non-image 2X VFG + 60to30 compat");

        for (const auto otherContent : {ContentRate::Transport, ContentRate::Auto, ContentRate::Capture60To30Original}) {
            auto wrongContent = base;
            wrongContent.content = otherContent;
            auto wrongContentSmooth = wrongContent;
            wrongContentSmooth.fgSmooth = true;
            check(!wrongContentSmooth.activeVideoSettings().fgSmooth &&
                  !requiresGraphRebuild(wrongContent, wrongContentSmooth) &&
                  effectiveFgGraphMultiplier(wrongContentSmooth, false, true) == 2u,
                  "fgSmooth: normalized inactive unless content is Capture60To30");
            check(requiresGraphRebuild(smoothOn, wrongContentSmooth) &&
                  requiresGraphRebuild(wrongContentSmooth, smoothOn),
                  "fgSmooth: switching content away from Capture60To30 rebuilds graph from 3X back to 2X");
        }

        auto mult3 = base; mult3.multiplier = 3;
        auto mult3Smooth = mult3; mult3Smooth.fgSmooth = true;
        check(!mult3Smooth.activeVideoSettings().fgSmooth && !requiresGraphRebuild(mult3, mult3Smooth) &&
              effectiveFgGraphMultiplier(mult3Smooth, false, true) == 3u,
              "fgSmooth: normalized inactive at 3X VFG with no spurious rebuild");

        auto mult1 = base; mult1.multiplier = 1;
        auto mult1Smooth = mult1; mult1Smooth.fgSmooth = true;
        check(!mult1Smooth.activeVideoSettings().fgSmooth && !requiresGraphRebuild(mult1, mult1Smooth) &&
              effectiveFgGraphMultiplier(mult1Smooth, false, true) == 1u,
              "fgSmooth: normalized inactive when FG is off (1X)");

        auto dlss = base; dlss.frameGenerationBackend = FrameGenerationBackend::Dlss;
        auto dlssSmooth = dlss; dlssSmooth.fgSmooth = true;
        check(!dlssSmooth.activeVideoSettings().fgSmooth && !requiresGraphRebuild(dlss, dlssSmooth) &&
              effectiveFgGraphMultiplier(dlssSmooth, false, true) == 2u,
              "fgSmooth: normalized inactive on non-VFG backend (DLSS)");

        auto amdVfg = base; amdVfg.frameGenerationBackend = FrameGenerationBackend::AmdVfg;
        auto amdVfgSmooth = amdVfg; amdVfgSmooth.fgSmooth = true;
        check(!amdVfgSmooth.activeVideoSettings().fgSmooth && !requiresGraphRebuild(amdVfg, amdVfgSmooth) &&
              effectiveFgGraphMultiplier(amdVfgSmooth, false, true) == 2u,
              "fgSmooth: normalized inactive on legacy AmdVfg backend");

        StageRequest req;
        req.width = 1920; req.height = 1080; req.fg = true; req.fgMultiplier = 2;
        req.nvidiaAdapter = true; req.liveSource = true;
        veyra::pipeline::EnhanceGraphDesc desc;
        describeStages(req, smoothOn, desc);
        check(desc.fgSmooth && desc.liveSource && desc.fgMultiplier == 3u,
              "fgSmooth: describeStages allocates 3X graph multiplier for live 2X VFG");

        describeStages(req, base, desc);
        check(!desc.fgSmooth && desc.fgMultiplier == 2u,
              "fgSmooth: describeStages keeps 2X graph multiplier when fgSmooth is off");

        auto smoothFixed = smoothOn;
        smoothFixed.content = ContentRate::Capture60To30Original;
        describeStages(req, smoothFixed, desc);
        check(!desc.fgSmooth && desc.fgMultiplier == 2u,
              "fgSmooth: describeStages keeps 2X graph multiplier when content is not Capture60To30");

        req.liveSource = false;
        describeStages(req, smoothOn, desc);
        check(desc.fgSmooth && !desc.liveSource && desc.fgMultiplier == 2u,
              "fgSmooth: describeStages keeps 2X graph multiplier for file playback");

        req.liveSource = true; req.exportJob = true;
        describeStages(req, smoothOn, desc);
        check(!desc.liveSource && desc.fgMultiplier == 2u,
              "fgSmooth: describeStages keeps 2X graph multiplier for export jobs");
    }
    std::printf(failures ? "effect chain: %d FAILURES\n" : "effect chain: all checks passed\n", failures);
    return failures ? 1 : 0;
}
