// SPDX-License-Identifier: Apache-2.0
// Compile-only failing source; must never be linked or executed.
int auxiliary() {
    int never_initialized;
    return never_initialized;
}
