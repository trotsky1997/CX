// SPDX-License-Identifier: Apache-2.0
// Compile-only: escaping an automatic object's lifetime is not a proof.
const int& escaped() {
    const int owner = 7;
    return owner;
}
