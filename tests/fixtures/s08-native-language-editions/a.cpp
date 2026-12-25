// SPDX-License-Identifier: Apache-2.0
int auxiliary() {
    const int owner = 11;
    int copy = auto(owner);
    if (using I = int; copy == 11) {
        I result = auto{copy};
        return result;
    } else {
        return 19;
    }
}
