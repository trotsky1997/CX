#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {

// Actual physical storage shared by all bounded byte/text owners.
// The current Native target has eight-bit unsigned char.
using ByteStorage = unsigned char[64];

} // namespace cx
