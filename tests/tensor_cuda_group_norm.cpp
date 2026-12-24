// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/cuda_group_norm.hpp"

#include <cuda_runtime.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

namespace {
using namespace cx::tensor;

int failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        ++failures;
    }
}

Result<Tensor> make_tensor(std::vector<std::size_t> shape,
                           std::initializer_list<float> values) {
    auto tensor = Tensor::allocate(DType::f32, shape);
    if (!tensor) return tensor;
    if (values.size())
        std::memcpy(tensor->view().storage.data(), values.begin(), values.size() * sizeof(float));
    return tensor;
}

float read_value(const TensorView& view, std::size_t index) {
    float value;
    const auto* bytes = reinterpret_cast<const unsigned char*>(view.storage.data());
    std::memcpy(&value, bytes + index * sizeof(float), sizeof(value));
    return value;
}

void test_affine_groups() {
    // Two samples, four channels, two spatial elements per channel.
    auto input = make_tensor({2, 4, 1, 2}, {
        1, 2, 3, 4, 5, 6, 7, 8,
        8, 7, 6, 5, 4, 3, 2, 1});
    auto scale = make_tensor({4}, {1, 2, -1, 0.5f});
    auto bias = make_tensor({4}, {0, 1, 2, -1});
    check(input && scale && bias, "allocate affine test tensors");
    if (!input || !scale || !bias) return;

    constexpr float epsilon = 0.001f;
    auto result = cuda_group_norm(input->view(), 2, scale->view(), bias->view(), epsilon);
    check(bool(result), "CUDA group normalization succeeds");
    if (!result) return;
    check(result->view().layout.shape == input->view().layout.shape, "output shape");
    const double scales[] = {1, 2, -1, 0.5};
    const double biases[] = {0, 1, 2, -1};
    const auto source = input->view();
    const auto actual = result->view();
    // Independently compute population statistics with a two-pass reference.
    for (std::size_t group = 0; group < 4; ++group) {
        double mean = 0;
        for (std::size_t i = 0; i < 4; ++i) mean += read_value(source, group * 4 + i);
        mean /= 4;
        double variance = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const double delta = read_value(source, group * 4 + i) - mean;
            variance += delta * delta;
        }
        variance /= 4;
        for (std::size_t i = 0; i < 4; ++i) {
            const std::size_t index = group * 4 + i;
            const std::size_t channel = (index / 2) % 4;
            const double expected = (read_value(source, index) - mean) /
                std::sqrt(variance + epsilon) * scales[channel] + biases[channel];
            check(std::abs(read_value(actual, index) - expected) < 2e-6, "affine group value");
        }
    }
}

void test_constant_groups() {
    auto input = make_tensor({1, 2, 1, 2}, {3, 3, -2, -2});
    auto scale = make_tensor({2}, {2, 3});
    auto bias = make_tensor({2}, {4, -5});
    check(input && scale && bias, "allocate constant test tensors");
    if (!input || !scale || !bias) return;
    auto result = cuda_group_norm(input->view(), 2, scale->view(), bias->view(), 0.01f);
    check(bool(result), "constant groups with positive epsilon");
    if (result) {
        const auto view = result->view();
        for (std::size_t i = 0; i < 4; ++i)
            check(read_value(view, i) == (i < 2 ? 4.0f : -5.0f), "constant group equals bias");
    }
    check(!cuda_group_norm(input->view(), 2, scale->view(), bias->view(), 0),
          "zero variance and zero epsilon rejected");
}

void test_invalid_arguments() {
    auto input = make_tensor({1, 2, 1, 2}, {1, 2, 3, 4});
    auto scale = make_tensor({2}, {1, 1});
    auto bias = make_tensor({2}, {0, 0});
    auto wrong = make_tensor({1}, {1});
    auto nonfinite = make_tensor({2}, {1, std::numeric_limits<float>::infinity()});
    check(input && scale && bias && wrong && nonfinite, "allocate invalid test tensors");
    if (!input || !scale || !bias || !wrong || !nonfinite) return;
    check(!cuda_group_norm(input->view(), 0, scale->view(), bias->view(), 1), "zero groups rejected");
    check(!cuda_group_norm(input->view(), 3, scale->view(), bias->view(), 1), "nondividing groups rejected");
    check(!cuda_group_norm(input->view(), 1, wrong->view(), bias->view(), 1), "wrong scale length rejected");
    check(!cuda_group_norm(input->view(), 1, scale->view(), wrong->view(), 1), "wrong bias length rejected");
    check(!cuda_group_norm(input->view(), 1, scale->view(), bias->view(), -1), "negative epsilon rejected");
    check(!cuda_group_norm(input->view(), 1, scale->view(), bias->view(),
          std::numeric_limits<float>::quiet_NaN()), "NaN epsilon rejected");
    check(!cuda_group_norm(input->view(), 1, nonfinite->view(), bias->view(), 1), "nonfinite scale rejected");
    check(!cuda_group_norm(input->view(), 1, scale->view(), nonfinite->view(), 1), "nonfinite bias rejected");
    check(!cuda_group_norm(scale->view(), 1, scale->view(), bias->view(), 1), "rank-one input rejected");
    auto bad_input = make_tensor({1, 2, 1, 1}, {1, std::numeric_limits<float>::quiet_NaN()});
    check(bool(bad_input), "allocate nonfinite input");
    if (bad_input)
        check(!cuda_group_norm(bad_input->view(), 1, scale->view(), bias->view(), 1), "nonfinite input rejected");
}

void test_empty() {
    auto input = make_tensor({0, 2, 3, 4}, {});
    auto scale = make_tensor({2}, {1, 1});
    auto bias = make_tensor({2}, {0, 0});
    check(input && scale && bias, "allocate empty test tensors");
    if (!input || !scale || !bias) return;
    auto result = cuda_group_norm(input->view(), 1, scale->view(), bias->view(), 0);
    check(bool(result), "empty normalization succeeds");
    if (result) check(result->view().layout.shape == input->view().layout.shape, "empty output shape");
    check(!cuda_group_norm(input->view(), 3, scale->view(), bias->view(), 0), "empty input still validates groups");
}

} // namespace

int main() {
    test_invalid_arguments();
    test_empty();
    int devices = 0;
    const cudaError_t status = cudaGetDeviceCount(&devices);
    if (status == cudaErrorNoDevice || (status == cudaSuccess && devices == 0)) {
        std::fprintf(stderr, "SKIP: CUDA device unavailable\n");
        return failures ? 1 : 0;
    }
    if (status != cudaSuccess) {
        std::fprintf(stderr, "cudaGetDeviceCount: %s\n", cudaGetErrorString(status));
        return 1;
    }
    test_affine_groups();
    test_constant_groups();
    if (failures) std::fprintf(stderr, "%d checks failed\n", failures);
    return failures ? 1 : 0;
}
