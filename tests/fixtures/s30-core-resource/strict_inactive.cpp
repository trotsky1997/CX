// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_result_storage.hpp>
int main() {
    cx::ScalarResultStorage value{.value = 42};
    value.error = 17;
    return value.value;
}
