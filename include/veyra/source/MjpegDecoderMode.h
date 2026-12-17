#pragma once

namespace veyra::source {
// Values 0 to 2 are saved in the UI preferences. Older capture URLs have no
// decoder field and retain the original environment-based opt-ins.
enum class MjpegDecoderMode { Stock = 0, CpuFast = 1, Gpu = 2, Legacy = 3 };
}
