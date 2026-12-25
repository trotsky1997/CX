// SPDX-License-Identifier: Apache-2.0
int main() {
    const int owner = 42;
    int copy = auto(owner);
    if (using I = int; copy == 42) {
        I result = auto{copy};
        return result;
    } else {
        return 17;
    }
}
