#pragma once
// SPDX-License-Identifier: Apache-2.0
namespace cx {

// Caller-owned scalar storage, not a heap allocator or container. An
// initialized vacancy contains no live value. Assigning one scalar member
// starts that alternative's lifetime and ends the other. Native Strict
// may prove direct active-member operations on the actual local union.
union ResourceSlot {
    int vacant;
    int value;
};

} // namespace cx
