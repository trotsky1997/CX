// SPDX-License-Identifier: Apache-2.0
struct AuxCell {
    int value;
    AuxCell(int initial) : value(initial) {}
};
int auxiliary() {
    AuxCell first(11);
    return first.value;
}
