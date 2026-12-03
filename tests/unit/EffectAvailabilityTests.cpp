#include "veyra/ui/EffectAvailability.h"
#include "veyra/pipeline/AmdNrProvider.h"
#include "veyra/pipeline/Rdna3NrProtocol.h"
#include <iostream>
using namespace veyra::ui;
int main() {
    unsigned checks=0, failures=0;
    const EffectGpu devices[] = {{0,false,false,false,false},{0x10DE,true,true,false,false},
        {0x10DE,true,false,true,false},{0x10DE,true,false,false,false},
        {0x10DE,false,false,false,false},{0x1002,false,false,false,true},
        {0x1002,false,false,false,false},{0x8086,false,false,false,false}};
    const bool expected[][7] = {{0,0,0,0,0,0,0},{1,1,1,1,0,0,1},{1,0,1,1,0,0,1},
        {1,0,1,0,0,0,1},{0,0,0,0,0,0,1},{0,0,0,0,1,1,1},{0,0,0,0,0,0,1},{0,0,0,0,0,0,1}};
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
    rdna4Win10.win11=true;
    verify(hardwareSupports(HardwareEffect::Fsr4,rdna4Win10));
    EffectGpu ampereGpu{};ampereGpu.vendor=0x10DE;ampereGpu.rtx=true;ampereGpu.ampere=true;
    verify(hardwareSupports(HardwareEffect::Vfg,ampereGpu));
    verify(!hardwareSupports(HardwareEffect::NvidiaNr50,ampereGpu));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,ampereGpu));
    ampereGpu.vendor=0x1002;verify(!hardwareSupports(HardwareEffect::Vfg,ampereGpu));
    verify(hardwareSupports(HardwareEffect::AmdVfg,ampereGpu));
    // STRICT SEPARATION: AMD VFG DirectML is AMD-only (0x1002), never NVIDIA (0x10DE) or Intel (0x8086).
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[0]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[1]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[2]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[3]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[4]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[5]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,devices[6]));
    verify(!hardwareSupports(HardwareEffect::AmdVfg,devices[7]));
    verify(hardwareSupports(HardwareEffect::AmdVfg,rdna3Gpu));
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
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures ? 1 : 0;
}
