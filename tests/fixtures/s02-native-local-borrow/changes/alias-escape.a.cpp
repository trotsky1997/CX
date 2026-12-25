// SPDX-License-Identifier: Apache-2.0
// Compile-only: an alias does not extend the automatic owner's lifetime.
const int& escaped() {
    const int owner = 7;
    const int& ref = owner;
    return ref;
}
