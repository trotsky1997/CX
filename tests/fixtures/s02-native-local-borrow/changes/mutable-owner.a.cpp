// SPDX-License-Identifier: Apache-2.0
// Compile-only: mutable owner/alias is outside the current readonly proof.
int auxiliary() {
    int owner = 7;
    const int& ref = owner;
    owner = 8;
    return ref;
}
