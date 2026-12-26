// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_result_storage.hpp>
int exercise(bool choose) noexcept {
    cx::ScalarResultStorage value{.value = 42};
    if (choose) { value.error = 17; } else { value.value = 19; }
    return value.value;
}
int main() { return exercise(true); }
