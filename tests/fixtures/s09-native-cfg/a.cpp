// SPDX-License-Identifier: Apache-2.0
int auxiliary() {
    int value = 0;
    int skipped = 0;
    outer: for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 2; ++j) {
            if (i == 0) continue outer;
            if (i == 2) break outer;
            value = 11;
        }
        if (i == 0) skipped = 1;
        if (i == 2) skipped = 2;
    }
    if (skipped != 0) return 7;
    return value;
}
