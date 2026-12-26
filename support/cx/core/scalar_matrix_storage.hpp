#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {
// The concrete Native matrix owns exactly sixteen i32 cells. Strict clients
// may directly use this same fixed array type for admitted constant accesses.
using ScalarMatrixStorage = int[16];
} // namespace cx

