// SPDX-License-Identifier: Apache-2.0
// Independent closed constrained calls, linked but not called by main.
namespace independent {
template<class T> concept IntSized = sizeof(T) == sizeof(int);
template<IntSized T> T select(T value) {
    return value;
}
template<class T> T choose(T value) {
    return value;
}
template<> int choose<int>(int value) {
    return 11;
}
}
int auxiliary() {
    int first = independent::select(7);
    int repeated = independent::select<int>(first);
    int chosen = independent::choose<int>(repeated);
    if (first != 7) return 1;
    if (repeated != 7) return 2;
    if (chosen != 11) return 3;
    return chosen;
}
