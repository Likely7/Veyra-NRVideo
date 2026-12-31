// BWDIF deinterlacing of one NV12/P010 plane, one field per dispatch.
//
// HLSL port of FFmpeg libavfilter/bwdifdsp.c and vf_bwdif.c (n9.0.2), integer
// for integer, so the result matches the software filter.
// Copyright (C) 2016 Thomas Mundt <loudmax@yahoo.de>
// Based on YADIF, Copyright (C) 2006-2011 Michael Niedermayer <michaelni@gmx.at>
//               2010 James Darnley <james.darnley@gmail.com>
// With use of the Weston 3 Field Deinterlacing Filter algorithm,
// Copyright (C) 2012 British Broadcasting Corporation, All Rights Reserved.
// Author of the de-interlace algorithm: Jim Easterbrook for BBC R&D, based on
// the process described by Martin Weston for BBC R&D.
// Licensed under LGPL-2.1-or-later; see THIRD_PARTY_NOTICES.md.

// Array views, so a slice of a decoder's texture array binds the same way.
Texture2DArray<uint2> previousPicture : register(t0);
Texture2DArray<uint2> currentPicture : register(t1);
Texture2DArray<uint2> nextPicture : register(t2);
RWTexture2D<uint2> outputPlane : register(u0);
cbuffer Constants : register(b0) {
    uint width;       // of this plane
    uint height;
    uint keptLines;   // 0: the even lines are this field, 1: the odd ones
    uint secondField; // the field shown second
    uint spatialOnly; // no neighbouring picture on one side (first and last field)
    uint sampleShift; // P010 keeps its 10 bits at the top of 16
    uint sampleMax;
    uint reserved;
};

static const int2 kLowFrequency = int2(4309, 213);
static const int3 kHighFrequency = int3(5570, 3801, 1016);
static const int2 kSpatial = int2(5077, 981);

int2 previousAt(int x, int y) { return int2(previousPicture.Load(int4(x, y, 0, 0)) >> sampleShift); }
int2 currentAt(int x, int y) { return int2(currentPicture.Load(int4(x, y, 0, 0)) >> sampleShift); }
int2 nextAt(int x, int y) { return int2(nextPicture.Load(int4(x, y, 0, 0)) >> sampleShift); }
// The two pictures whose lines of the missing field lie closest in time.
int2 beforeAt(int x, int y) { return secondField ? currentAt(x, y) : previousAt(x, y); }
int2 afterAt(int x, int y) { return secondField ? nextAt(x, y) : currentAt(x, y); }

#ifdef BWDIF_WITH_NNEDI
#include "DeinterlaceNnedi.hlsli"
#endif

int2 interpolate(int x, int y)
{
    const int h = int(height);
    const int below = y + 1 < h ? y + 1 : y - 1;
    const int above = y > 0 ? y - 1 : y + 1;
    const int2 c = currentAt(x, above);
    const int2 e = currentAt(x, below);
    if (spatialOnly) {
        const int below3 = y + 3 < h ? y + 3 : y - 1;
        const int above3 = y > 2 ? y - 3 : y + 1;
        return clamp((kSpatial.x * (c + e) - kSpatial.y * (currentAt(x, above3) + currentAt(x, below3))) >> 13, 0, int(sampleMax));
    }

    const int2 before = beforeAt(x, y);
    const int2 after = afterAt(x, y);
    const int2 d = (before + after) >> 1;
    const int2 temporal0 = abs(before - after);
    const int2 temporal1 = (abs(previousAt(x, above) - c) + abs(previousAt(x, below) - e)) >> 1;
    const int2 temporal2 = (abs(nextAt(x, above) - c) + abs(nextAt(x, below) - e)) >> 1;
    const int2 still = max(temporal0 >> 1, max(temporal1, temporal2));
    if (all(still == 0)) return d;

    int2 difference = still;
    int2 value = (c + e) >> 1;
    if (y >= 2 && y + 3 <= h) {
        const int2 outer2Above = beforeAt(x, y - 2) + afterAt(x, y - 2);
        const int2 outer2Below = beforeAt(x, y + 2) + afterAt(x, y + 2);
        const int2 b = (outer2Above >> 1) - c;
        const int2 f = (outer2Below >> 1) - e;
        const int2 dc = d - c;
        const int2 de = d - e;
        const int2 high = max(max(de, dc), min(b, f));
        const int2 low = min(min(de, dc), max(b, f));
        difference = max(difference, max(low, -high));
        if (y >= 4 && y + 5 <= h) {
            const int2 outer3 = currentAt(x, y - 3) + currentAt(x, y + 3);
            const int2 outer4 = beforeAt(x, y - 4) + afterAt(x, y - 4) + beforeAt(x, y + 4) + afterAt(x, y + 4);
            const int2 mixed = (((kHighFrequency.x * (before + after) - kHighFrequency.y * (outer2Above + outer2Below)
                + kHighFrequency.z * outer4) >> 2) + kLowFrequency.x * (c + e) - kLowFrequency.y * outer3) >> 13;
            const int2 spatial = (kSpatial.x * (c + e) - kSpatial.y * outer3) >> 13;
            value = select(abs(c - e) > temporal0, mixed, spatial);
        }
    }
#ifdef BWDIF_WITH_NNEDI
    const float share = nnediShare[int2(x, y / 2)];
    if (share > 0) value.x = int(round(lerp(value.x, nnediGuess(int2(x, (y - 1) / 2)) * sampleMax / 255, share)));
#endif
    value = clamp(clamp(value, d - difference, d + difference), 0, int(sampleMax));
    return select(still == 0, d, value);
}

#ifdef BWDIF_WITH_NNEDI
// A line of the field and a missing one together, so that no thread waits for its neighbour's network.
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width || id.y >= height / 2) return;
    const int2 kept = int2(id.x, id.y * 2 + keptLines), missing = int2(id.x, id.y * 2 + 1 - keptLines);
    outputPlane[kept] = currentPicture.Load(int4(kept, 0, 0));
    outputPlane[missing] = uint2(interpolate(missing.x, missing.y)) << sampleShift;
}
#else
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= width || id.y >= height) return;
    if ((id.y & 1) == keptLines) outputPlane[id.xy] = currentPicture.Load(int4(id.xy, 0, 0));
    else outputPlane[id.xy] = uint2(interpolate(int(id.x), int(id.y))) << sampleShift;
}
#endif
