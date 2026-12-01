#pragma once
// 按 HMONITOR 取出该显示器的 EDID 原始字节。
//
// 路径：HMONITOR → DXGI output 的 DeviceName（\\.\DISPLAY1）
//              → EnumDisplayDevices 得到显示器设备实例 ID
//              → 读该实例 Device Parameters 下的 EDID 值
//
// 只负责"拿到字节"，解析在 EdidPeak.h 里，保持解析可离线单测。
#include <windows.h>
#include <cstdint>
#include <vector>

namespace veyra::gfx {

// 取出 `monitor` 对应显示器的 EDID。失败返回空向量。
// 备注：HDR 模式下 DXGI 的 MaxLuminance 是满量程填充值，唯一可靠来源是这个。
std::vector<uint8_t> readMonitorEdid(HMONITOR monitor);

} // namespace veyra::gfx
