// SPDX-License-Identifier: MIT
// Copyright (c) 2019-2022 Hans-Kristian Arntzen for Valve Corporation
// FP16 16x16x16 subset of the AMD shader-intrinsic interface used in
// dxil-spirv's WMMA tests. See third_party/dxil-spirv/UPSTREAM.json.
RWByteAddressBuffer amdMatrixInstructions : register(u0, space2147420894);

struct MatrixAccumulator {
    float element[8];
};

uint matrixInstruction(uint phase, uint immediate, uint x, uint y) {
    // Opcode 0x28, instruction tag 5, AGS driver-reserved UAV space.
    uint instruction = 0x50000028u | (phase << 24) | (immediate << 8);
    uint result;
    amdMatrixInstructions.InterlockedCompareExchange(instruction, x, y, result);
    return result;
}

void setMatrixOperand(uint operand, uint4 low, uint4 high) {
    uint index = operand << 8;
    matrixInstruction(0, index, low.x, low.y);
    matrixInstruction(0, index + 1, low.z, low.w);
    matrixInstruction(0, index + 16, high.x, high.y);
    matrixInstruction(0, index + 17, high.z, high.w);
}

MatrixAccumulator matrixMultiplyAdd(uint4 a, uint4 b, MatrixAccumulator acc) {
    setMatrixOperand(1, a, 0);
    setMatrixOperand(2, b, 0);
    setMatrixOperand(3, asuint(float4(acc.element[0], acc.element[1], acc.element[2], acc.element[3])),
                        asuint(float4(acc.element[4], acc.element[5], acc.element[6], acc.element[7])));
    matrixInstruction(1, 5, 0, 0); // FP16 A and B, FP32 accumulation.
    [unroll] for (uint i = 0; i < 8; ++i) {
        acc.element[i] = asfloat(matrixInstruction(2, (i / 4) * 16 + i % 4, 0, 0));
    }
    return acc;
}
