// SPDX-License-Identifier: Apache-2.0
struct AuxCell { int value; int tag; };
int auxiliary() {
    AuxCell first{7, 13};
    AuxCell second = first;
    return second.value;
}
