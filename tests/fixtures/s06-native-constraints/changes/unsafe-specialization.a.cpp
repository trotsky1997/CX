// SPDX-License-Identifier: Apache-2.0
template<class T> T choose(T value) { return value; }
template<> int choose<int>(int value) {
    int local;
    return local;
}
int auxiliary() {
    return choose<int>(7);
}
