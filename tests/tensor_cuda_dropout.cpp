// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/cuda_dropout.hpp>

#include <cassert>
#include <cstdint>
#include <vector>

using namespace cx::tensor;

int main() {
    auto input = Tensor::allocate(DType::f32, {8});
    assert(input);
    auto values = reinterpret_cast<float*>(input->view().storage.data());
    for (int i = 0; i < 8; ++i) values[i] = static_cast<float>(i + 1);

    auto first = cuda_dropout(input->view(), 0.5f, 12345u, true);
    auto second = cuda_dropout(input->view(), 0.5f, 12345u, true);
    if (!first || !second) return 77; // CUDA is an optional test dependency.
    auto out = reinterpret_cast<const float*>(std::as_const(*first).output.view().storage.data());
    auto mask = reinterpret_cast<const std::uint8_t*>(std::as_const(*first).mask.view().storage.data());
    auto out2 = reinterpret_cast<const float*>(std::as_const(*second).output.view().storage.data());
    auto mask2 = reinterpret_cast<const std::uint8_t*>(std::as_const(*second).mask.view().storage.data());
    for (int i = 0; i < 8; ++i) {
        assert(mask[i] <= 1);
        assert(mask[i] == mask2[i]);
        assert(out[i] == out2[i]);
        assert(out[i] == (mask[i] ? values[i] * 2.0f : 0.0f));
    }
    auto backward = cuda_dropout_backward(first->output.view(), first->mask.view(), 0.5f);
    assert(backward);
    const auto grad = reinterpret_cast<const float*>(std::as_const(*backward).view().storage.data());
    for (int i = 0; i < 8; ++i)
        assert(grad[i] == (mask[i] ? out[i] * 2.0f : 0.0f));

    auto inference = cuda_dropout(input->view(), 0.5f, 9u, false);
    assert(inference);
    const auto inferred = reinterpret_cast<const float*>(std::as_const(inference->output).view().storage.data());
    const auto inferred_mask = reinterpret_cast<const std::uint8_t*>(std::as_const(inference->mask).view().storage.data());
    for (int i = 0; i < 8; ++i) {
        assert(inferred[i] == values[i]);
        assert(inferred_mask[i] == 1);
    }
    return 0;
}
