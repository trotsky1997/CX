// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_buffer_storage.hpp>
const int& escape() noexcept {
    cx::ScalarBufferStorage storage{1, 2, 3, 4};
    return storage[0];
}
int main() { return escape(); }
