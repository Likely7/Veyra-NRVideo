// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <string_view>
namespace veyra::pipeline {
enum class AmdNrProvider { Unsupported, LmxxfRdna4, RedDukeRdna3 };
// Hardware routing only. Runtime/driver initialization is checked separately.
constexpr AmdNrProvider amdNrProvider(uint32_t vendor,std::wstring_view name){
    if(vendor!=0x1002)return AmdNrProvider::Unsupported;
    for(size_t i=0;i+2<name.size();++i){
        if((name[i]!=L'R'&&name[i]!=L'r')||(name[i+1]!=L'X'&&name[i+1]!=L'x'))continue;
        size_t n=i+2;while(n<name.size()&&(name[n]==L' '||name[n]==L'\t'))++n;
        if(n<name.size()&&name[n]==L'7')return AmdNrProvider::RedDukeRdna3;
        if(n+1<name.size()&&name[n]==L'9'&&name[n+1]==L'0')return AmdNrProvider::LmxxfRdna4;
    }
    return AmdNrProvider::Unsupported;
}
// RDNA4 by PCI device id: Navi 48 (RX 9070 / 9070 XT / 9070 GRE, Radeon AI PRO
// R9700) and Navi 44 (RX 9060 / 9060 XT). Catches cards whose marketing name
// lacks "RX 90" (workstation and AI PRO parts) and odd name spellings.
constexpr bool amdRdna4DeviceId(uint32_t deviceId){
    return (deviceId>=0x7550&&deviceId<=0x755F)||(deviceId>=0x7590&&deviceId<=0x759F);
}
// Device id first, name rule as fallback (unknown or future ids keep working).
constexpr AmdNrProvider amdNrProvider(uint32_t vendor,uint32_t deviceId,std::wstring_view name){
    if(vendor==0x1002&&amdRdna4DeviceId(deviceId))return AmdNrProvider::LmxxfRdna4;
    return amdNrProvider(vendor,name);
}
// The one RX 9000 / RDNA4 rule shared by the FSR 4 ML menu gate, first-run
// defaults and AMD NR routing.
constexpr bool isAmdRdna4(uint32_t vendor,uint32_t deviceId,std::wstring_view name){
    return amdNrProvider(vendor,deviceId,name)==AmdNrProvider::LmxxfRdna4;
}
}
