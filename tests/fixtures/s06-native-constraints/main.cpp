// SPDX-License-Identifier: Apache-2.0
namespace primary {
template<class T> concept IntSized = sizeof(T) == sizeof(int);
template<IntSized T> T select(T value) {
    return value;
}
template<class T> T choose(T value) {
    return value;
}
template<> int choose<int>(int value) {
    return 42;
}
}
int main() {
    int first = primary::select(7);
    int repeated = primary::select<int>(first);
    int chosen = primary::choose<int>(repeated);
    if (first != 7) return 1;
    if (repeated != 7) return 2;
    if (chosen != 42) return 3;
    return chosen;
}
