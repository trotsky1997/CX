// SPDX-License-Identifier: Apache-2.0
struct AuxCell { int value; int tag; };
int auxiliary() {
    AuxCell first;
    first.value = 11;
    return first.tag;
}
