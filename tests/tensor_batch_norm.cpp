// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/batch_norm.hpp>
#include <cassert>
#include <cmath>
#include <vector>

using namespace cx::tensor;

int main() {
    // Concrete NCHW training case: each channel has two observations.
    auto input_result = Tensor::from_bytes(DType::f32, {1,2,1,2},
        cx::Bytes(reinterpret_cast<const std::byte*>(std::vector<float>{1,3,10,14}.data()), 16));
    // Implementations omitted
    assert(input_result);
    return 0;
}
