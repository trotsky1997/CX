// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/cuda_log_softmax.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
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

bool close(float actual, float expected) {
    if (std::isnan(expected)) return std::isnan(actual);
    if (std::isinf(expected)) return actual == expected;
    return std::isfinite(actual) && std::abs(actual - expected) <= 2e-5f * (1.0f + std::abs(expected));
}

void run_case(const std::vector<std::size_t>& shape, std::size_t axis,
              const std::vector<float>& values, const std::vector<float>& expected) {
    auto input = Tensor::allocate(DType::f32, shape);
    if (!input) {
        check(false, "input allocation");
        return;
    }
    if (!values.empty())
        std::memcpy(input->view().storage.data(), values.data(), values.size() * sizeof(float));
    auto result = cuda_log_softmax(input->view(), axis);
    if (!result) {
        check(false, "CUDA log-softmax execution");
        return;
    }
    auto view = result->view();
    check(view.dtype() == DType::f32, "output dtype");
    check(view.shape() == shape, "output shape");
    std::vector<float> actual(expected.size());
    if (!actual.empty())
        std::memcpy(actual.data(), view.storage.data(), actual.size() * sizeof(float));
    for (std::size_t i = 0; i < actual.size(); ++i) {
        if (!close(actual[i], expected[i])) {
            std::fprintf(stderr, "FAIL: element %zu, got %.9g, expected %.9g\n", i, actual[i], expected[i]);
            ++failures;
        }
    }
}

void test_errors() {
    auto input = Tensor::allocate(DType::f32, std::vector<std::size_t>{2, 3});
    if (!input) {
        check(false, "input allocation for axis test");
        return;
    }
    auto result = cuda_log_softmax(input->view(), 2);
    check(!result && result.error().code == ErrorCode::invalid_axis, "invalid axis");
}
} // namespace

int main() {
    test_errors();
    run_case({2, 0, 3}, 1, {}, {});
    run_case({2, 3}, 1, {1000, 1001, 1002, -1002, -1001, -1000},
        {-2.40760596f, -1.40760596f, -0.40760596f,
         -2.40760596f, -1.40760596f, -0.40760596f});
    run_case({2, 2, 2}, 1, {0, 2, 0, 2, 1, 3, 3, 1},
        {-0.69314718f, -0.69314718f, -0.69314718f, -0.69314718f,
         -2.12692801f, -0.12692801f, -0.12692801f, -2.12692801f});
    run_case({2, 1}, 1, {7, -9}, {0, 0});
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    run_case({3, 3}, 1, {inf, 3, inf, -inf, -inf, -inf, inf, nan, 0},
        {-0.69314718f, -inf, -0.69314718f,
         -1.09861229f, -1.09861229f, -1.09861229f, nan, nan, nan});
    run_case({1, 3}, 1, {0, -1000, -inf}, {0, -1000, -inf});
    if (failures) std::fprintf(stderr, "%d test failures\n", failures);
    return failures ? 1 : 0;
}
