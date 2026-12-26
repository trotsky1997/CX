#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {

// This exact fixed inline scalar storage is used by both bounded wrappers.
// Strict checks direct local array access; wrapper invariants are separate.
using ScalarCollectionStorage = int[16];

} // namespace cx
