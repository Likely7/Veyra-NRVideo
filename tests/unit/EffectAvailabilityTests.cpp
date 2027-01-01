#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "veyra/engine/FrameGenerationSelection.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/ui/EffectAvailability.h"
#include "veyra/pipeline/AmdNrProvider.h"
#include "veyra/pipeline/Rdna3NrProtocol.h"
#include <filesystem>
#include <iostream>
using namespace veyra::ui;
int main() {
    unsigned checks=0, failures=0;
    const EffectGpu devices[] = {{0,false,false,false,false},{0x10DE,true,true,false,false},
        {0x10DE,true,false,true,false},{0x10DE,true,false,false,false},
        {0x10DE,false,false,false,false},{0x1002,false,false,false,true},
        {0x1002,false,false,false,false},{0x8086,false,false,false,false}};
    const bool expected[][7] = {{0,0,0,0,0,0,0},{1,1,1,1,0,0,1},{1,0,1,1,0,0,1},
        {1,0,1,0,0,0,1},{0,0,0,0,0,0,1},{0,0,0,1,1,1,1},{0,0,0,1,0,0,1},{0,0,0,0,0,0,1}};
    for (unsigned device=0;device<8;++device) {
        for (int feature=0;feature<7;++feature) {
            ++checks;
            if (hardwareSupports(HardwareEffect(feature),devices[device])!=expected[device][feature]) ++failures;
        }
    }
    auto verify=[&](bool ok){++checks;if(!ok)++failures;};
    using namespace veyra::pipeline;
    verify(amdNrProvider(0x1002,L"AMD Radeon RX 7900 XTX")==AmdNrProvider::RedDukeRdna3);
    verify(amdNrProvider(0x1002,L"amd radeon rx7800 xt")==AmdNrProvider::RedDukeRdna3);
    verify(amdNrProvider(0x1002,L"AMD Radeon RX 7600M")==AmdNrProvider::RedDukeRdna3);
    verify(amdNrProvider(0x1002,L"AMD Radeon RX 9070 XT")==AmdNrProvider::LmxxfRdna4);
    verify(amdNrProvider(0x1002,L"AMD Radeon RX 9060")==AmdNrProvider::LmxxfRdna4);
    verify(amdNrProvider(0x1002,L"AMD Radeon RX 6800 XT")==AmdNrProvider::Unsupported);
    verify(amdNrProvider(0x1002,L"AMD Radeon 780M")==AmdNrProvider::Unsupported);
    verify(amdNrProvider(0x10de,L"RX 7900 XTX")==AmdNrProvider::Unsupported);
    // RDNA4 by device id: names without "RX 90" are recognized, the name rule
    // stays the fallback, and other vendors/ids are unaffected.
    verify(isAmdRdna4(0x1002,0x7550,L"AMD Radeon RX 9070 XT"));
    verify(isAmdRdna4(0x1002,0x7551,L"AMD Radeon AI PRO R9700"));
    verify(isAmdRdna4(0x1002,0x7590,L"AMD Radeon RX 9060 XT"));
    verify(isAmdRdna4(0x1002,0x0000,L"AMD Radeon RX 9070"));
    verify(!isAmdRdna4(0x1002,0x744C,L"AMD Radeon RX 7900 XTX"));
    verify(!isAmdRdna4(0x1002,0x164E,L"AMD Radeon(TM) Graphics"));
    verify(!isAmdRdna4(0x10DE,0x7550,L"NVIDIA GeForce RTX 5070"));
    verify(amdNrProvider(0x1002,0x744C,L"AMD Radeon RX 7900 XTX")==AmdNrProvider::RedDukeRdna3);
    verify(amdNrProvider(0x1002,0x7551,L"AMD Radeon AI PRO R9700")==AmdNrProvider::LmxxfRdna4);
    EffectGpu rdna3Gpu{};rdna3Gpu.vendor=0x1002;rdna3Gpu.rx7000=true;
    verify(hardwareSupports(HardwareEffect::AmdNr,rdna3Gpu));
    verify(!hardwareSupports(HardwareEffect::Fsr4,rdna3Gpu));
    verify(!hardwareSupports(HardwareEffect::NvidiaNrSf,rdna3Gpu));
    EffectGpu rdna4Win10{};rdna4Win10.vendor=0x1002;rdna4Win10.rx9000=true;rdna4Win10.win11=false;
    verify(hardwareSupports(HardwareEffect::AmdNr,rdna4Win10));
    verify(!hardwareSupports(HardwareEffect::Fsr4,rdna4Win10));
    // Opt-in Win10 FSR 4 ML unlock (#210): unlocks only AMD RX 9000 on Win10.
    rdna4Win10.fsr4Win10Unlocked=true;
    verify(hardwareSupports(HardwareEffect::Fsr4,rdna4Win10));
    rdna4Win10.fsr4Win10Unlocked=false;
    rdna4Win10.win11=true;
    verify(hardwareSupports(HardwareEffect::Fsr4,rdna4Win10));
    EffectGpu rdna3Win10{};rdna3Win10.vendor=0x1002;rdna3Win10.rx7000=true;rdna3Win10.win11=false;rdna3Win10.fsr4Win10Unlocked=true;
    verify(!hardwareSupports(HardwareEffect::Fsr4,rdna3Win10));
    EffectGpu nvidiaWin10{};nvidiaWin10.vendor=0x10DE;nvidiaWin10.rtx=true;nvidiaWin10.blackwell=true;nvidiaWin10.win11=false;nvidiaWin10.fsr4Win10Unlocked=true;
    verify(!hardwareSupports(HardwareEffect::Fsr4,nvidiaWin10));
    // PE export reader for Agility SDK D3D12Core.dll (#210).
    verify(!veyra::gfx::readD3D12SdkVersionFromPe(L"C:\\nonexistent_veyra_agility_dir\\D3D12Core.dll").has_value());
    verify(!veyra::gfx::readD3D12SdkVersionFromPe(L"").has_value());
    {
        std::error_code ec;
        const std::filesystem::path systemD3d12Core(L"C:\\Windows\\System32\\D3D12Core.dll");
        if (std::filesystem::is_regular_file(systemD3d12Core, ec)) {
            const auto sdkVersion = veyra::gfx::readD3D12SdkVersionFromPe(systemD3d12Core);
            verify(sdkVersion.has_value() && *sdkVersion > 0);
        }
        const std::filesystem::path systemKernel32(L"C:\\Windows\\System32\\kernel32.dll");
        if (std::filesystem::is_regular_file(systemKernel32, ec)) {
            verify(!veyra::gfx::readD3D12SdkVersionFromPe(systemKernel32).has_value());
        }
    }
    EffectGpu ampereGpu{};ampereGpu.vendor=0x10DE;ampereGpu.rtx=true;ampereGpu.ampere=true;
    verify(hardwareSupports(HardwareEffect::Vfg,ampereGpu));
    verify(!hardwareSupports(HardwareEffect::NvidiaNr50,ampereGpu));
    verify(hardwareSupports(HardwareEffect::AmdVfg,ampereGpu));
    ampereGpu.vendor=0x1002;verify(hardwareSupports(HardwareEffect::Vfg,ampereGpu));
    verify(hardwareSupports(HardwareEffect::AmdVfg,ampereGpu));
    // Unified VFG DirectML+HLSL ("性能优化版"): supported on AMD (0x1002) and NVIDIA RTX 30/40/50 (0x10DE), never Intel (0x8086) or pre-Ampere.
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[0]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[1]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[2]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[3]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[4]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[5]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[6]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[7]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,rdna3Gpu));
    // Turing (RTX 20 / SM 7.5): DirectML+HLSL VFG allowed; native CUDA Ampere+ effects stay gated.
    EffectGpu turingGpu{};turingGpu.vendor=0x10DE;turingGpu.rtx=true;turingGpu.turing=true;
    verify(hardwareSupports(HardwareEffect::Vfg,turingGpu));
    verify(hardwareSupports(HardwareEffect::AmdVfg,turingGpu));
    verify(!hardwareSupports(HardwareEffect::NvidiaAmpere,turingGpu));
    verify(!hardwareSupports(HardwareEffect::NvidiaNr50,turingGpu));
    // Both merge sides use Ampere: VFG compatibility and streaming Video SR.
    ampereGpu.vendor=0x10DE;
    verify(hardwareSupports(HardwareEffect::NvidiaAmpere,ampereGpu));
    verify(hardwareSupports(HardwareEffect::NvidiaAmpere,devices[1]));
    verify(hardwareSupports(HardwareEffect::NvidiaAmpere,devices[2]));
    verify(!hardwareSupports(HardwareEffect::NvidiaAmpere,devices[3]));
    verify(!hardwareSupports(HardwareEffect::NvidiaAmpere,devices[6]));
    verify(rdna3::validExtent(1920,1080)&&rdna3::validExtent(2560,800));
    verify(!rdna3::validExtent(3840,2160)&&!rdna3::validExtent(2560,1080)&&!rdna3::validExtent(0,1080));
    rdna3::Evaluate packet;verify(rdna3::validHeader(packet.h,rdna3::Op::Evaluate,sizeof(packet)));
    packet.h.version++;verify(!rdna3::validHeader(packet.h,rdna3::Op::Evaluate,sizeof(packet)));
    packet={};packet.h.bytes=UINT32_MAX;verify(!rdna3::validHeader(packet.h,rdna3::Op::Evaluate,sizeof(packet)));
    // Non-RTX NVIDIA SR fallback (#637): GTX adapters migrate default RTX VSR (2) to NVIDIA NIS (24).
    {
        using namespace veyra::engine;
        const VideoSrAvailability gtxNisOnly{false, false, true, false, false, false, false};
        const VideoSrAvailability gtxNisAndFsr{false, true, true, false, false, false, false};
        const VideoSrAvailability amdAll{false, true, true, true, false, false, false};
        const VideoSrAvailability none{};
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, false, gtxNisOnly, 0x10DEu, false) == kVideoSrNis);
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, false, gtxNisAndFsr, 0x10DEu, false) == kVideoSrNis);
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, true, {true, true, true, false, false, false, true}, 0x10DEu, true) == kDefaultVideoSrQuality);
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, false, amdAll, 0x1002u, false) == kVideoSrFsr);
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, false, gtxNisOnly, 0x1002u, false) == kVideoSrNis);
        verify(restoredVideoSrQuality(kDefaultVideoSrQuality, false, none, 0x10DEu, false) == kDefaultVideoSrQuality);
    }
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures ? 1 : 0;
}
