// SPDX-License-Identifier: Apache-2.0
int auxiliary() {
    thread_local int value = 11;
    return value;
}
