// SPDX-License-Identifier: Apache-2.0
int select(unsigned int value) = delete("choose signed input");
int select(int value) { return value; }
int auxiliary() {
    const int owner = 11;
    int copy = auto(owner);
    if (using I = int; copy == 11) {
        I result = auto{copy};
        return select(result);
    } else {
        return 19;
    }
}
