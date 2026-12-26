#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {

// Exactly one member is active after explicit initialization. Selection of
// the active member is the caller's responsibility when using raw storage.
// The same representation is used by ScalarResult's guarded operations.
union ScalarResultStorage {
    int value;
    int error;
};

} // namespace cx
