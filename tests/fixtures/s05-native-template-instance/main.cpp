// SPDX-License-Identifier: Apache-2.0
namespace primary {
template<class T>
T identity(T value) {
    return value;
}
}
int main() {
    int first = primary::identity<int>(42);
    int second = primary::identity(42);
    int repeated = primary::identity(first);
    if (first != 42) return 1;
    if (second != 42) return 2;
    if (repeated != 42) return 3;
    return repeated;
}
