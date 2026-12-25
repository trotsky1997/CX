// SPDX-License-Identifier: Apache-2.0
struct AuxCell { int value; int tag; };
const int& auxiliary() {
    AuxCell first{7, 13};
    return first.value;
}
