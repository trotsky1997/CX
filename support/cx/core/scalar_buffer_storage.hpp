#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {
// The four-cell production block uses this exact fixed scalar array type.
// No owner, allocation, dynamic extent, or pointer lifetime is implied.
using ScalarBufferStorage = int[4];
}
