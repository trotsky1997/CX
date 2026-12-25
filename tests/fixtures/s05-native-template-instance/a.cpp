// SPDX-License-Identifier: Apache-2.0
// Independent actual TU with its own selected template instance.
namespace independent {
template<class T>
T identity(T value) {
    return value;
}
}
int auxiliary() {
    int first = independent::identity<int>(11);
    int second = independent::identity(11);
    int repeated = independent::identity(first);
    if (first != 11) return 1;
    if (second != 11) return 2;
    if (repeated != 11) return 3;
    return repeated;
}
