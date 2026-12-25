// SPDX-License-Identifier: Apache-2.0
// Compile-only: current safe conversion proof does not track this runtime value.
int auxiliary() {
    int value = 7;
    unsigned int converted = value;
    return 0;
}
