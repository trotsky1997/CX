// SPDX-License-Identifier: Apache-2.0
template<class T>
T bad(T value) {
    return value + 1;
}
int auxiliary() {
    return bad<int>(7);
}
