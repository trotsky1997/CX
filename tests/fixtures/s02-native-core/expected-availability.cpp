// SPDX-License-Identifier: Apache-2.0
#include <expected>
#ifndef __cpp_lib_expected
#error selected real standard library does not expose expected
#endif
int main() {
    std::expected<int,int> result(42);
    return result.value()!=42;
}
