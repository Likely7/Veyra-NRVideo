// SPDX-License-Identifier: GPL-3.0-only
// A diagonal times a non-symmetric dense matrix detects errors in both
// operand order and the driver's lane layout. The host checks all 256 values.
void verifyMatrixLayout(uint lane, RWByteAddressBuffer destination) {
    uint column = lane % 16, first = (lane / 16) * 8;
    uint4 diagonal = 0, dense = 0;
    [unroll] for (uint i = 0; i < 8; ++i) {
        uint row = first + i;
        diagonal[i / 2] |= f32tof16(row == column ? column + 1.0 : 0.0) << (16 * (i % 2));
        dense[i / 2] |= f32tof16(float(16 * row + column + 1)) << (16 * (i % 2));
    }
    MatrixAccumulator product = matrixMultiplyAdd(diagonal, dense, (MatrixAccumulator)0);
    [unroll] for (uint i = 0; i < 8; ++i)
        destination.Store(((first + i) * 16 + column) * 4, asuint(product.element[i]));
}
