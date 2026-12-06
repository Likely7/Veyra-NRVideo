// SPDX-License-Identifier: GPL-3.0-or-later
// Exact 2:1 specialization of NrDownsampleEncode: cuts groupshared LDS from 32.2 KB
// down to 11.2 KB (3x SM occupancy on 4K->1080p / 1440p->720p) with bit-exact output.
#define VEYRA_RESOLVE_2X
#include "NrDownsampleEncode.hlsl"
