// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_index_select.hpp>
#include <cx/tensor/index_ops.hpp>
#include <cassert>
#include <cstdint>
#include <vector>

using namespace cx::tensor;

// Source-only unit test entry point. Integrate this translation unit with the
// existing CUDA-enabled test runner and invoke cx_test_cuda_index_select().
int main() {
    auto devices = cuda_device_count();
    if (!devices || !*devices) return 0;

    const Shape shape{2, 3, 2};
    const std::vector<float> values{0,1,2,3,4,5,6,7,8,9,10,11};
    auto host = Tensor::from_bytes(DType::f32, shape,
        cx::Bytes(reinterpret_cast<const std::byte*>(values.data()), values.size() * sizeof(float)));
    assert(host);
    auto device = CudaTensor::from_view(host.value().view());
    assert(device);

    const std::vector<std::int64_t> selection{2, 0};
    auto actual_device = cuda_index_select(device.value(), 1, selection);
    assert(actual_device);
    auto actual = actual_device.value().download();
    assert(actual);
    auto expected = index_select(host.value().view(), 1, selection);
    assert(expected);
    const auto actual_bytes = actual.value().view().storage;
    const auto expected_bytes = expected.value().view().storage;
    assert(actual_bytes.size() == expected_bytes.size());
    for (std::size_t i = 0; i < actual_bytes.size(); ++i)
        assert(actual_bytes[i] == expected_bytes[i]);

    const std::vector<std::int64_t> empty;
    auto zero_axis = cuda_index_select(device.value(), 1, empty);
    assert(zero_axis);
    assert(zero_axis.value().shape() == Shape({2, 0, 2}));
}
