// SPDX-License-Identifier: Apache-2.0
int auxiliary() {
    for (int i = 0; i < 3; ++i) {
        break missing;
    }
    return 11;
}
