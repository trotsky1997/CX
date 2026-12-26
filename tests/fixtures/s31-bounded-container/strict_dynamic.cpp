// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_buffer_storage.hpp>
int inspect(int index) noexcept {
    cx::ScalarBufferStorage storage{1, 2, 3, 4};
    return storage[index];
}
int main() { return inspect(2); }
