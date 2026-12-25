// SPDX-License-Identifier: Apache-2.0
// Separate real translation unit. It is linked but not called by main;
// external-call proof is intentionally outside this initial scalar scope.
int auxiliary() {
    int value = 7;
    value = 11;
    return value;
}
