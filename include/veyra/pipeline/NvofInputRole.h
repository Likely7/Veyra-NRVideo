#pragma once

namespace veyra::pipeline {

// Optical flow keeps two BGRA frames. The new frame is written into the texture
// that is not holding the previous one, so the previous frame does not have to
// be copied. `currentIsB` starts true: the first frame lands in B, and every
// later frame swaps which texture is current.
inline bool nvofWritesB(bool currentIsB) { return currentIsB; }

inline bool nvofAdvance(bool currentIsB) { return !currentIsB; }

}
