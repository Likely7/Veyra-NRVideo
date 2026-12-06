#pragma once
#include <cstdint>
#include <vector>
namespace veyra::sink {
struct RgbaImage { uint32_t width = 0, height = 0; std::vector<uint8_t> pixels; };
}
