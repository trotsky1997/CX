// SPDX-License-Identifier: Apache-2.0
namespace primary {
using Number = int;
Number answer() {
    Number value = 42;
    return value;
}
}
namespace stable = primary;
using Number = stable::Number;
int main() {
    Number result = stable::answer();
    {
        using Number = int;
        Number result = 7;
        if (result != 7) return 1;
    }
    if (result != 42) return 2;
    return result;
}
