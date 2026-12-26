// SPDX-License-Identifier: Apache-2.0
#include <cx/core/scalar_buffer_storage.hpp>
int main() {
    cx::ScalarBufferStorage storage{1, 2, 3, 4};
    return storage[4];
}
